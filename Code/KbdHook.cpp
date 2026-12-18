// Something to know: Ctrl+Win+Space switches between the last two languages
#include "Precompiled.h"
#include "KbdHook.h"
#include "AudioMixer.h"
#include "QuickMenuWindow.h"
#include "Config.h"
#include "KbdLayoutTranslators.h"
#include "Main.h"
#include "Monitor.h"
#include "WindowsExplorer.h"
#include "Desktop.h"
#include "Utilities.h"
#include "StatusWindow.h"
//#include "DisableAnimationsForWinTab.h"
#include "PowrProf.h"
#include "ForegroundWindow.h"

// A key (or mouse button) held for less than this is a tap, longer is a hold. Used to "cancel" caps lock & right shift unless the press is short.
constexpr DWORD TAP_MAX_DURATION_MS = 300;

static const char* PREVENT_NATIVE_KEYS_VALUE = "PreventNativeKeys";
static DWORD preventNativeKeys = false;

static ModifierState pressed;
const ModifierState& KbdHook::modifiers() { return pressed; }

enum Location { START, CURRENT, END };

bool shouldIgnoreWindow(HWND hWnd) {
	const WindowAttributes window(hWnd);
	auto* className = window.getClassName();

	return !strcmp(className, "Progman") ||
		!strcmp(className, "Shell_TrayWnd") ||
		!strcmp(className, "Windows.UI.Core.CoreWindow") ||
		!strcmp(className, "TopLevelWindowForOverflowXamlIsland") ||
		!strcmp(className, "XamlExplorerHostIslandWindow");
}

static void switchToHiragana() {
	//bool needsControl = !pressed.ctrl();
	//if (needsControl) kbddown(VK_RCONTROL);
	//kbdpress(VK_CAPITAL);
	//kbdpress(VK_CAPITAL);
	//if (needsControl) kbdup(VK_RCONTROL);
	//kbdpress(0x16); // 0x16 = VK_IME_ON

	kbddown(VK_LCONTROL, 0x1D); // https://sethclydesdale.github.io/genki-study-resources/help/writing/#microsoft-shortcuts:~:text=CTRL%2BCAPS%3A%20Change%20to%20Hiragana%20Input
	kbdpress(0xF2, 0x3A); // VK_DBE_HIRAGANA
	kbdup(VK_LCONTROL, 0x1D);
}

static void switchToHiraganaAsync() {
	TaskManager::RunNamedLater(TASKID_SWITCH_TO_HIRAGANA, [] {
		switchToHiragana();
	}, config.selectHiraganaDelay);
}

static void sendAltShift() {
	// Replace by Alt+Shift
	bool needLWin = pressed.lWin, needRWin = pressed.rWin;
	kbddown(VK_LMENU);
	if (needLWin) kbdup(VK_LWIN);
	if (needRWin) kbdup(VK_RWIN);
	kbdpress(VK_LSHIFT);
	if (needLWin) kbddown(VK_LWIN);
	if (needRWin) kbddown(VK_RWIN);
	kbdup(VK_LMENU);
}

void preventStartMenu() { // use that when releasing the Win key
	if (!pressed.shift()) kbdpress(VK_LSHIFT);
	// Should work as is, but left commented as not needed for now
//	kbdup(pressed.lWin ? VK_LWIN : VK_RWIN);
}

static void loadRegistryBackedVars() {
	DWORD size = sizeof(preventNativeKeys);
	RegGetValueA(HKEY_CURRENT_USER, SETTINGS_REGISTRY_KEY,
		PREVENT_NATIVE_KEYS_VALUE, RRF_RT_REG_DWORD, NULL, &preventNativeKeys, &size);
}

static void saveRegistryBackedVars() {
	if (RegSetKeyValueA(HKEY_CURRENT_USER, SETTINGS_REGISTRY_KEY,
		PREVENT_NATIVE_KEYS_VALUE, REG_DWORD, &preventNativeKeys, sizeof(preventNativeKeys)) != ERROR_SUCCESS) {
		printf("Failed to save PreventNativeKeys to the registry.\n");
	}
}

#include "KbdHook_legacy.hpp"

static HHOOK g_hHook;

// Caps+arrows: the arrows (Left, Up, Right, Down, in VK order) currently translated, and what they are translated into
static bool translatedArrows[4];
static const BYTE arrowTargets[4] = { VK_HOME, VK_PRIOR, VK_END, VK_NEXT };

static void releaseTranslatedArrows() {
	for (int i = 0; i < 4; i++) {
		if (translatedArrows[i]) kbdup(arrowTargets[i]);
		translatedArrows[i] = false;
	}
}
static HWINEVENTHOOK g_desktopSwitchHook;
static bool resetCapsLayer; // set when a Caps Lock release may have been missed

// The contextMenuWith key is eaten on press, so that a tap only sends the context menu key (e.g. no Shift tap reaching a
// remote desktop). It's sent once we know it's not a tap: held long enough, or with another
// key (not with a click or scroll: hold it longer for these).
enum class HeldBack { None, Pending, Sent };
static HeldBack contextMenuKey = HeldBack::None;

// False if the key wasn't held back
static bool sendHeldBackKey() {
	if (contextMenuKey != HeldBack::Pending) return false;
	contextMenuKey = HeldBack::Sent;
	kbddown(config.contextMenuWith.vkCode);
	return true;
}

#ifndef EVENT_SYSTEM_DESKTOPSWITCH
#define EVENT_SYSTEM_DESKTOPSWITCH 0x0020 // Windows 8 and later; never sent on Windows 7
#endif

// Resyncs the keys when the hook may have missed some: modifiers can be released in another window, and while the
// secure desktop (Ctrl+Alt+Del, UAC prompts) or an admin window is in front, the hook doesn't see the keys at all.
// The state of Caps Lock can't be read, so it's only forgotten when coming back from where the hook was blind, rather
// than at every window change (Caps+J switches desktops while Caps is held, for example).
// Called on the main thread (from its message loop), like the hook. Foreground changes come from ForegroundWindow.
static void CALLBACK onWinEvent(HWINEVENTHOOK, DWORD event, HWND hWnd, LONG, LONG, DWORD, DWORD) {
	static bool wasHidden = false; // whether the previous foreground window was hidden from the hook
	const bool forgetCaps = event == EVENT_SYSTEM_DESKTOPSWITCH || wasHidden;
	if (event == EVENT_SYSTEM_FOREGROUND) wasHidden = ForegroundWindow::isHiddenFromHooks(hWnd);

	pressed.resync(forgetCaps);
	if (forgetCaps) {
		releaseTranslatedArrows();
		resetCapsLayer = true;
		if (contextMenuKey == HeldBack::Sent) kbdup(config.contextMenuWith.vkCode);
		contextMenuKey = HeldBack::None;
	}
}

// Returns 0 if the key goes on to Windows (as CallNextHookEx), nonzero if it's eaten
static LRESULT processKey(int nCode, WPARAM wParam, LPARAM lParam) {
	// Not something for us
	if (nCode != HC_ACTION) return CallNextHookEx(NULL, nCode, wParam, lParam);

	KBDLLHOOKSTRUCT* kbd = (KBDLLHOOKSTRUCT*)lParam;
	DWORD nKey = kbd->vkCode;
	// "Sys" events are the ones with Alt held (or F10)
	const bool isDownWithoutAlt = wParam == WM_KEYDOWN, isSysDown = wParam == WM_SYSKEYDOWN;
	const bool isUpWithoutAlt = wParam == WM_KEYUP, isSysUp = wParam == WM_SYSKEYUP;
	const bool isDown = isDownWithoutAlt || isSysDown, isUp = isUpWithoutAlt || isSysUp;

	// Keys sent by the Caps layer (Caps+arrows) come while Caps is held: shortcuts still match them
	int capsLayerAllowed = 0;
	for (int i = 0; i < 4; i++)
		if (translatedArrows[i] && nKey == arrowTargets[i] && (kbd->flags & LLKHF_INJECTED)) capsLayerAllowed = Mod::Caps;

	// The shortcut's key is eaten, so with Win alone, its release would open the Start menu
	auto shortcutPressed = [&](const Shortcut& shortcut, int allowed = 0) {
		if (!isDown || !shortcut.matches(nKey, pressed, allowed | capsLayerAllowed)) return false;
		if (shortcut.modifiers == Mod::Win) preventStartMenu();
		return true;
	};

#ifdef _DEBUG
	{
		const char* type = isDownWithoutAlt ? "🔽" : isUpWithoutAlt ? "🔼" : isSysDown ? "S🔽" : isSysUp ? "S🔼" : "?";
		printf("%s: %s (vk=%02x sc=%02x%s%s)\n", type,
			getKeyName(nKey, kbd->scanCode, kbd->flags & LLKHF_EXTENDED).c_str(), nKey, kbd->scanCode,
			kbd->dwExtraInfo == ROXXOR_KEY_MARKER ? ", ours" : kbd->flags & LLKHF_INJECTED ? ", inj." : "",
			ForegroundWindow::isRemoteDesktop() ? ", remote" : "");
	}
#endif

	// Keep state for special keys
	if (isDown || isUp) pressed.update(nKey, isDown);

	// Win+L triggers a key down but not up, and no up for Win so get aware of that
	// if (isDown && nKey == 'L' && pressed.win()) {
	// 	pressed.lWin = pressed.rWin = false;
	// }

	// Do not process our keys to avoid recursive shortcuts processing
	if (kbd->dwExtraInfo == ROXXOR_KEY_MARKER) {
		return CallNextHookEx(NULL, nCode, wParam, lParam);
	}

	// Keyboard translation services, must be run before everything else
	if (config.japaneseMacBookPro || config.japaneseWindowsKeyboard || config.japaneseMacKeyboard) {
		if (legacy_handleJapaneseKeyboards(isDown, isUp, kbd)) return 1;
	}

	if (config.replaceCopilotKeyWith.vkCode) {
		static bool eatNextLwin = false, eatNextLshift = false;
		if (isDown && nKey == VK_F23) { // Copilot key
			eatNextLwin = eatNextLshift = false;
			kbdup(VK_LWIN);
			kbdup(VK_LSHIFT);

			eatNextLwin = eatNextLshift = true;
			kbddown(config.replaceCopilotKeyWith.vkCode);
			return 1;
		}
		else if (isUp && eatNextLshift && nKey == VK_LSHIFT) {
			eatNextLshift = false;
			return 1;
		}
		else if (isUp && eatNextLwin && nKey == VK_LWIN) {
			eatNextLwin = false;
			return 1;
		}
		else if (isUp && nKey == VK_F23) {
			kbdup(config.replaceCopilotKeyWith.vkCode);
			// The real Left Win and Shift ups come before this one. If one was missed (e.g. the hook was skipped while
			// debugging), the flag would eat the next real release of that key, leaving it stuck in Windows even after we quit
			eatNextLwin = eatNextLshift = false;
			return 1;
		}
	}

	if (shortcutPressed(config.focusTaskbarWith)) {
		kbdpress(VK_ESCAPE);
		TaskManager::RunLaterOnSameThread([] { Desktop::FocusTaskBar(); });
		return 1;
	}

	// A tap on the contextMenuWith key (no other key, short enough) opens the context menu, see HeldBack
	if (config.contextMenuWith.vkCode) {
		static DWORD pressTime = 0;
		static int pressCount = 0;
		if (nKey == config.contextMenuWith.vkCode) {
			if (isDown) {
				if (contextMenuKey == HeldBack::None) { // Not on auto-repeat
					contextMenuKey = HeldBack::Pending;
					pressTime = kbd->time;
					if (isSysDown) sendHeldBackKey(); // With Alt (Alt+Shift switches the layout)
					else TaskManager::RunLaterOnSameThread([count = ++pressCount] {
						if (count == pressCount) sendHeldBackKey();
					}, TAP_MAX_DURATION_MS);
				}
				return 1;
			}
			else if (isUp && contextMenuKey != HeldBack::None) {
				if (contextMenuKey == HeldBack::Sent) kbdup(nKey);
				else if (kbd->time - pressTime < TAP_MAX_DURATION_MS) {
					TaskManager::RunLater([] {
						bool needsLeftShift = config.contextMenuOpensExtendedMenu && !pressed.lShift;
						if (needsLeftShift) kbddown(VK_LSHIFT);
						kbdpress(VK_APPS);
						if (needsLeftShift) kbdup(VK_LSHIFT);
					});
				}
				contextMenuKey = HeldBack::None;
				return 1;
			}
		}
		// Note: you can tap right Shift while holding left Shift, which shows the classic or extended context menu.
		// Keys sent from the hook come after the current one, so it's sent again after the held back key, through the hook.
		else if (isDown && nKey != VK_LSHIFT && sendHeldBackKey()) {
			const DWORD flags = (kbd->flags & LLKHF_EXTENDED) ? KEYEVENTF_EXTENDEDKEY : 0;
			MySendInput({ { .type = INPUT_KEYBOARD, .ki = { .wVk = WORD(nKey), .wScan = WORD(kbd->scanCode), .dwFlags = flags } } }, false);
			return 1;
		}
	}

	// CapsLock used as a modifier. It is always eaten, and replayed on release (unless capsLock is "disable") only if it was
	// a tap: no other key pressed in the meantime and, unless capsLock is "no", released quickly enough, like contextMenuWith
	if (config.capsPageControls || config.capsDesktopSwitcher) {
		static bool capsIsDown = false, pressedAnotherKeySince = false;
		static DWORD capsPressTime = 0;
		if (resetCapsLayer) {
			capsIsDown = resetCapsLayer = false;
		}

		if (capsIsDown && isDown && nKey != VK_CAPITAL) pressedAnotherKeySince = true;

		if (config.capsPageControls) {
			// Prevent native keys from working, except with CapsLock (which is when we send our translations)
			if (preventNativeKeys && !capsIsDown && isDown && (nKey == VK_PRIOR || nKey == VK_NEXT || nKey == VK_HOME || nKey == VK_END)) return 1;

			if (isDown && pressed.matches(Mod::Caps) && nKey == VK_INSERT) {
				preventNativeKeys = preventNativeKeys == 0 ? 1 : 0;
				StatusWindow::showMessage(preventNativeKeys ? "PgUp/PgDown/Home/End blocked: use CapsLock + arrows only" : "PgUp/PgDown/Home/End restored", 2000);
				saveRegistryBackedVars();
				return 1;
			}
		}

		if (nKey == VK_CAPITAL) {
			if (isDown && !capsIsDown) { // Not on auto-repeat
				pressedAnotherKeySince = false;
				capsPressTime = kbd->time;
				// In case an arrow release was missed, which would leave its translation pressed. An arrow still held
				// is translated again on its next auto-repeat.
				releaseTranslatedArrows();
			}
			const bool quickEnough = config.capsLock == CapsLockMode::No || kbd->time - capsPressTime < TAP_MAX_DURATION_MS;
			if (capsIsDown && isUp && !pressedAnotherKeySince && quickEnough && config.capsLock != CapsLockMode::Disable) {
				TaskManager::RunLaterOnSameThread([] {
					kbdpress(VK_CAPITAL);
				});
			}
			capsIsDown = isDown;
			return 1;
		}

		// Caps+arrows. An arrow stays translated until released, even if Caps is released first
		if (config.capsPageControls && nKey >= VK_LEFT && nKey <= VK_DOWN && ((capsIsDown && isDown) || translatedArrows[nKey - VK_LEFT])) {
			translatedArrows[nKey - VK_LEFT] = isDown;
			// Sent without our marker, so that we process them too (e.g. a shortcut like Ctrl+Win+PgUp)
			MySendInput({
				{ .type = INPUT_KEYBOARD, .ki = { .wVk = WORD(arrowTargets[nKey - VK_LEFT]), .dwFlags = DWORD(isDown ? 0 : KEYEVENTF_KEYUP) } },
			}, false);
			if (isDown) return 1; // the arrow's release is eaten in LowLevelKeyboardProc, like for any key whose press was eaten
		}

		if (config.capsDesktopSwitcher && capsIsDown) {
			if (nKey == 'J' && isDown) {
				Desktop::SwitchToAdjacentDesktop(-1);
				return 1;
			}
			else if (nKey == 'K' && isDown) {
				Desktop::SwitchToAdjacentDesktop(+1);
				return 1;
			}
			else if (nKey == 'I' && isDown) {
				Desktop::ShowTaskView();
				return 1;
			}
		}
	}
	else if (config.capsLock == CapsLockMode::Disable) {
		if (nKey == VK_CAPITAL) return 1;
	}

	if (shortcutPressed(config.toggleMicWith)) {
		TaskManager::RunLater(AudioMixer::toggleMicrophone);
		return 1;
	}

	// Before the remote desktop check: the Left Ctrl added to Right Alt must be released, even if a remote desktop got
	// the focus in the meantime
	if (config.altGrMappingsEnabled && !config.altGrMappings.entries.empty() && isUp && altGrTranslator.processKeyUp(nKey)) return 1;

	// From there on, do not execute while in a remote desktop environment
	if (ForegroundWindow::isRemoteDesktop()) {
		return CallNextHookEx(NULL, nCode, wParam, lParam);
	}

	if (config.altGrMappingsEnabled && !config.altGrMappings.entries.empty() && isDown && altGrTranslator.processKeyDown(nKey, pressed.shift())) return 1;


	// capsLock "media": while Caps Lock is on, Space and F5-F12 work as media keys without Ctrl+Win, and letters are blocked
	const bool mediaMode = config.capsLock == CapsLockMode::Media && (GetKeyState(VK_CAPITAL) & 1) && pressed.matches(0, Mod::Shift);
	// Like everywhere, only presses are eaten here; their releases are eaten in LowLevelKeyboardProc
	if (mediaMode && isDown && nKey == VK_SPACE) {
		kbdpress(VK_MEDIA_PLAY_PAUSE);
		return 1;
	}
	if (mediaMode && isDown && nKey >= 'A' && nKey <= 'Z') {
		StatusWindow::ShowBlocked(); // reminds that the mode is on
		return 1;
	}

	// Brightness, volume and media: Shift may be held too (finer steps for brightness and volume), and in media mode,
	// the shortcut's key works alone
	auto mediaShortcutPressed = [&](const Shortcut& shortcut) {
		return shortcutPressed(shortcut, Mod::Shift) || (isDown && mediaMode && shortcut.vkCode && nKey == shortcut.vkCode);
	};
	if (mediaShortcutPressed(config.decreaseBrightnessWith)) {
		TaskManager::RunLater([] { Monitor::decreaseBrightnessBy(pressed.shift() ? 1 : config.brightnessIncrementQuantity); });
		return 1;
	}
	if (mediaShortcutPressed(config.increaseBrightnessWith)) {
		TaskManager::RunLater([] { Monitor::increaseBrightnessBy(pressed.shift() ? 1 : config.brightnessIncrementQuantity); });
		return 1;
	}
	if (mediaShortcutPressed(config.decreaseVolumeWith)) {
		TaskManager::RunLater([] { AudioMixer::decrementVolume(pressed.shift() ? 1 : config.volumeIncrementQuantity); });
		return 1;
	}
	if (mediaShortcutPressed(config.increaseVolumeWith)) {
		TaskManager::RunLater([] { AudioMixer::incrementVolume(pressed.shift() ? 1 : config.volumeIncrementQuantity); });
		return 1;
	}
	if (mediaShortcutPressed(config.stopMediaWith)) {
		kbdpress(VK_MEDIA_STOP);
		return 1;
	}
	if (mediaShortcutPressed(config.previousTrackWith)) {
		kbdpress(VK_MEDIA_PREV_TRACK);
		return 1;
	}
	if (mediaShortcutPressed(config.nextTrackWith)) {
		kbdpress(VK_MEDIA_NEXT_TRACK);
		return 1;
	}
	if (mediaShortcutPressed(config.playPauseWith)) {
		kbdpress(VK_MEDIA_PLAY_PAUSE);
		return 1;
	}

	// Insert -> start screen saver & lock
	if (shortcutPressed(config.startScreenSaverWith)) {
		//LockMachineOnNextAction();
		PostMessage(GetForegroundWindow(), WM_SYSCOMMAND, SC_SCREENSAVE, 0); // Doesn't block the hook
		return 1;
	}

	// Ctrl+H -> toggle hide/show hidden folders
	if (shortcutPressed(config.toggleHideFoldersWith)) {
		if (WindowsExplorer::isActive()) {
			WindowsExplorer::toggleShowHideFolders();
			// Refresh the explorer
			//kbdpress(VK_F5);
			return 1;
		}
	}

	// Logarithmic volume management
	if (config.captureHardwareVolumeKeys && isDown) {
		if (nKey == VK_VOLUME_DOWN) {
			TaskManager::RunLater([] { AudioMixer::decrementVolume(config.volumeIncrementQuantity); });
			return 1;
		}
		else if (nKey == VK_VOLUME_UP) {
			TaskManager::RunLater([] { AudioMixer::incrementVolume(config.volumeIncrementQuantity); });
			return 1;
		}
		else if (nKey == VK_VOLUME_MUTE) {
			TaskManager::RunLater(AudioMixer::toggleMute);
			return 1;
		}
	}

	// Reexecute ourselves on Ctrl+Win+R
	if (shortcutPressed(config.settingsMenuWith)) {
#ifdef _DEBUG
		const WindowAttributes window(GetForegroundWindow());
		printf("Current wnd class: %s, title: %s%s\n", window.getClassName(), window.getTitle(), ForegroundWindow::isRemoteDesktop() ? " (Remote Desktop)" : "");
#endif

		TaskManager::RunLaterOnSameThread(QuickMenuWindow::show);
		return 1;
	}

	if (config.selectLastTaskWithWinT) {
		if (pressed.matches(Mod::Win) && isDown && nKey == 'T') {
			//auto pressedKey = pressed.lWin ? VK_LWIN : VK_RWIN;
			// Let the normal Win+T operate, and later, move the cursor
			TaskManager::RunLater([=] {
				if (pressed.win()) kbdpress('T'); // Otherwise it would type a t
				//kbdup(pressedKey);
				kbdpress(VK_END);
				//kbddown(pressedKey);
			}, 100);
		}

		//static bool injectReturnAfterWinB = false;
		//if (pressed.matches(Mod::Win) && isDownWithoutAlt && nKey == 'B') {
		//	injectReturnAfterWinB = true;
		//}
		//else if (!pressed.win() && injectReturnAfterWinB) {
		//	injectReturnAfterWinB = false;
		//	TaskManager::RunLater([=] {
		//		kbdpress(VK_RETURN);
		//	}, 10);
		//}
	}

	// ShellExecute is slow and uses COM, which is refused from within the hook
	if (shortcutPressed(config.openQuickAccessWith)) {
		TaskManager::RunLater(WindowsExplorer::showQuickAccessWindow);
		return 1;
	}

	if (shortcutPressed(config.openUserFolderWith)) {
		TaskManager::RunLater(WindowsExplorer::showHomeFolderWindow);
		return 1;
	}

	if (shortcutPressed(config.openThisPcWith)) {
		TaskManager::RunLater(WindowsExplorer::showThisPcWindow);
		return 1;
	}

	if (shortcutPressed(config.minimizeWindowWith)) {
		HWND hWnd = GetForegroundWindow();
		if (!shouldIgnoreWindow(hWnd)) {
			ShowWindowAsync(hWnd, SW_MINIMIZE); // Doesn't wait for the window, which may be hung
		}
		return 1;
	}

	if (shortcutPressed(config.closeWindowWith)) {
		HWND hWnd = GetForegroundWindow();
		if (!shouldIgnoreWindow(hWnd)) {
			// Posted: waiting would block us on windows that ask to save changes (SublimeText) or are hung
			PostMessage(hWnd, WM_SYSCOMMAND, SC_CLOSE, 0);
		}

		//{
		//	// Normal machine
		//	bool needAlt = !pressed.lAlt;
		//	if (needAlt) kbddown(VK_LMENU);
		//	kbdup(VK_LWIN); // Temporarily release WIN since Win+Alt+F4 does nothing
		//	kbdpress(VK_F4); // +F4
		//	kbddown(VK_LWIN); // Re-enable WIN
		//	if (needAlt) kbdup(VK_LMENU);
		//}
		//else {
		//	// TeamViewer support
		//	if (!pressed.ctrl()) kbdpress(VK_RCONTROL); // To avoid bringing the menu
		//	SendMessage(GetForegroundWindow(), WM_CLOSE, 0, 0);
		//}
		return 1;
	}

	if (shortcutPressed(config.suspendSystemWith)) {
		// Not from the hook: it only returns after resume, and Windows can drop a hook that takes too long
		TaskManager::RunLater([] { SetSuspendState(false, false, false); });
		return 1;
	}

	if (config.selectHiraganaByDefault) {
		static uint8_t needSwitchToHiragana = 0;

		if (isDown) {
			if (nKey == VK_SPACE && pressed.win()) {
				needSwitchToHiragana = 1;
			}

			if (pressed.lShift && pressed.lAlt) {
				needSwitchToHiragana = 2;
			}
		}

		if (isUp) {
			if ((needSwitchToHiragana == 1 && !pressed.lWin && !pressed.rWin) ||
				(needSwitchToHiragana == 2 && !pressed.lAlt && !pressed.lShift)) {
				needSwitchToHiragana = 0;

				switchToHiraganaAsync();
			}
		}
	}

	if (config.iAmAMac) {
		if (legacy_handleMacKeyboard(isDown, isUp, nKey)) return 1;
	}

	// LWin+[0-9] -> Ctrl+Win+[0-9]
	if (config.noNumPad && !pressed.rCtrl) {
		if (pressed.lWin && nKey >= '0' && nKey <= '9' && isDownWithoutAlt) {
			if (!pressed.shift() && !pressed.ctrl() && config.switchAppsWithCtrlNumpad) {
				kbddown(VK_RCONTROL);
				kbdpress(nKey); // the real release of the digit is eaten, as its press was
				kbdup(VK_RCONTROL);
				return 1;
			}
		}
	}

	// Extra responsive version (shows win menu on key down)
	if (shortcutPressed(config.replaceStartMenuWith)) {
		Desktop::ShowStartMenu();
		return 1;
	}

	// A Win tap doesn't open the Start menu: unless another key was pressed with Win (Windows then doesn't open it),
	// a Ctrl tap is added before Win is released. The shortcut's key doesn't count, as it doesn't reach Windows.
	if (config.replaceStartMenuWith.vkCode && !pressed.shift() && !pressed.alt() && !pressed.ctrl()) {
		static bool eatNextWinKey = true;
		bool isWinKey = nKey == VK_LWIN || nKey == VK_RWIN;

		if (pressed.win() && !isWinKey) {
			if (nKey != config.replaceStartMenuWith.vkCode) eatNextWinKey = false;
		}
		else if (isWinKey && isUpWithoutAlt) {
			if (eatNextWinKey) {
				// Quickly tap Ctrl
				MySendInput({
					{.type = INPUT_KEYBOARD, .ki = {.wVk = VK_LCONTROL, .dwFlags = 0 } },
					{.type = INPUT_KEYBOARD, .ki = {.wVk = VK_LCONTROL, .dwFlags = KEYEVENTF_KEYUP } }
				});
			}
			eatNextWinKey = true;
			return 0;
		}
	}

	if (config.altGraveToStickyAltTab) {
		//` = OEM_3 (0xC0)
		if (nKey == VK_OEM_3 && !pressed.ctrl()) {
			// SYSKEYDOWN means Alt is pressed
			if (isSysDown) {
				kbddown(VK_RCONTROL);
				kbdpress(VK_TAB);
				kbdup(VK_RCONTROL);
				// Do not propagate the ` char (its release is eaten in LowLevelKeyboardProc)
				return 1;
			}
		}
	}

	//if (config.disableWinTabAnimation) {
	//	if (nKey == VK_TAB && pressed.win() && isDownWithoutAlt) {
	//		// Must be run in the main thread because it calls SetTimer!
	//		disableAnimationsForDurationOfWinTab();
	//	}
	//}

	if (nKey >= VK_NUMPAD0 && nKey <= VK_NUMPAD9 && config.switchAppsWithCtrlNumpad) {
		if (isDownWithoutAlt && pressed.ctrl()) {
			int taskId = nKey - VK_NUMPAD0 + '0';
			bool needsWin = !pressed.win();
			// Ctrl+Win+[taskId]
			if (needsWin) kbddown(VK_RWIN);
			kbdpress(taskId);
			if (needsWin) kbdup(VK_RWIN);
			return 1;
		}
	}

	// wParam will contain the virtual key code.
	return CallNextHookEx(NULL, nCode, wParam, lParam);
}

LRESULT CALLBACK LowLevelKeyboardProc(int nCode, WPARAM wParam, LPARAM lParam) {
	LRESULT result = processKey(nCode, wParam, lParam);

	// A key whose presses were all eaten gets its release eaten too, and a key with a press (or auto-repeat) that reached
	// Windows gets its release through. Otherwise Windows would consider it held, even after we quit: e.g. when the
	// modifiers changed between the press and the release. The handlers only decide for presses (except for remappings,
	// which eat both and send their own), and the presses we send ourselves don't count.
	const KBDLLHOOKSTRUCT* kbd = (const KBDLLHOOKSTRUCT*)lParam;
	const bool isDown = wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN;
	if (nCode == HC_ACTION && kbd->dwExtraInfo != ROXXOR_KEY_MARKER) {
		static bool held[256], windowsSawPress[256];
		const BYTE vkCode = LOBYTE(kbd->vkCode);
		if (isDown) {
			if (!held[vkCode]) windowsSawPress[vkCode] = false; // not an auto-repeat
			held[vkCode] = true;
			windowsSawPress[vkCode] |= result == 0;
		}
		else {
			if (held[vkCode] && !windowsSawPress[vkCode]) result = 1;
			held[vkCode] = false;
		}
	}

	// Any Caps Lock press that reaches Windows toggles it, whether it's a real one or one we sent
	if ((config.capsLock == CapsLockMode::Notify || config.capsLock == CapsLockMode::Media) && nCode == HC_ACTION && kbd->vkCode == VK_CAPITAL && result == 0) {
		static bool capsIsDown = false;
		if (isDown && !capsIsDown) { // Not on auto-repeat
			// Windows hasn't applied the toggle yet, so the new state is the opposite of the current one
			const bool enabled = !(GetKeyState(VK_CAPITAL) & 1);
			if (config.capsLock == CapsLockMode::Media) StatusWindow::showMessage(enabled ? "Media keys mode on" : "Media keys mode off", 1000);
			else StatusWindow::showCapsLock(enabled);
		}
		capsIsDown = isDown;
	}
	return result;
}

static void cancelAllKeys() {
	for (BYTE vkCode : ModifierState::keys) kbdup(vkCode);
	releaseTranslatedArrows();
	pressed.reset();
}

void KbdHook::refresh() {
	if (g_hHook) installHook(g_hHook, WH_KEYBOARD_LL, LowLevelKeyboardProc);
}

void KbdHook::start() {
	loadRegistryBackedVars();
	cancelAllKeys(); // can be useful in case the hook messed up something
	installHook(g_hHook, WH_KEYBOARD_LL, LowLevelKeyboardProc);
	if (!g_desktopSwitchHook) {
		g_desktopSwitchHook = SetWinEventHook(EVENT_SYSTEM_DESKTOPSWITCH, EVENT_SYSTEM_DESKTOPSWITCH,
			NULL, onWinEvent, 0, 0, WINEVENT_OUTOFCONTEXT);
	}
	if (config.decreaseBrightnessWith.vkCode || config.increaseBrightnessWith.vkCode)
		Monitor::init();
}

void KbdHook::onForegroundWindowChange(HWND hWnd) {
	onWinEvent(NULL, EVENT_SYSTEM_FOREGROUND, hWnd, 0, 0, 0, 0);
}

void KbdHook::terminate() {
	UnhookWindowsHookEx(g_hHook);
	g_hHook = NULL;
	if (g_desktopSwitchHook) UnhookWinEvent(g_desktopSwitchHook);
	g_desktopSwitchHook = NULL;
	cancelAllKeys();
}
