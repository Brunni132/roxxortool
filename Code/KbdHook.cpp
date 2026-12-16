// Something to know: Ctrl+Win+Space switches between the last two languages
#include "Precompiled.h"
#include "KbdHook.h"
#include "AudioMixer.h"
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

static const char* SETTINGS_REGISTRY_KEY = "Software\\RoxxorTool";
static const char* PREVENT_NATIVE_KEYS_VALUE = "PreventNativeKeys";
static DWORD preventNativeKeys = false;

static ModifierState pressed;
const ModifierState& KbdHook::modifiers() { return pressed; }

// Codes: https://www.win.tue.nl/~aeb/linux/kbd/scancodes-1.html or https://www.codeproject.com/Articles/7305/Keyboard-Events-Simulation-using-keybd-event-funct
// A scan code of 0 means that it is looked up from the virtual key code
static void sendKeyEvent(int vkCode, BYTE scanCode, int flags, bool tagged = true) {
	if (scanCode == 0) {
		const WORD mapped = lookupScanCode(vkCode);
		scanCode = LOBYTE(mapped);
		if (HIBYTE(mapped) == 0xE0) flags |= KEYEVENTF_EXTENDEDKEY;
	}
	keybd_event(vkCode, scanCode, flags, tagged ? ROXXOR_KEY_MARKER : 0);
}

inline void kbddown(int vkCode, BYTE scanCode, int flags) {
	sendKeyEvent(vkCode, scanCode, flags);
}

inline void kbdup(int vkCode, BYTE scanCode, int flags) {
	sendKeyEvent(vkCode, scanCode, flags | KEYEVENTF_KEYUP);
}

inline void kbdpress(int vkCode, BYTE scanCode, int flags) {
	kbddown(vkCode, scanCode, flags);
	kbdup(vkCode, scanCode, flags);
}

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

void sendNextPageCommand() {
	bool needsAlt = !pressed.alt();
	if (needsAlt) kbddown(VK_LMENU, 0);
	kbdpress(VK_RIGHT, 0);
	if (needsAlt) kbdup(VK_LMENU, 0);
}

static void switchToHiragana() {
	//bool needsControl = !pressed.ctrl();
	//if (needsControl) kbddown(VK_RCONTROL, 0);
	//kbdpress(VK_CAPITAL, 0);
	//kbdpress(VK_CAPITAL, 0);
	//if (needsControl) kbdup(VK_RCONTROL, 0);
	//kbdpress(0x16, 0, 0); // 0x16 = VK_IME_ON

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
	kbddown(VK_LMENU, 0);
	if (needLWin) kbdup(VK_LWIN, 0);
	if (needRWin) kbdup(VK_RWIN, 0);
	kbdpress(VK_LSHIFT, 0);
	if (needLWin) kbddown(VK_LWIN, 0);
	if (needRWin) kbddown(VK_RWIN, 0);
	kbdup(VK_LMENU, 0);
}

static UINT getCurrentLayout() {
	HWND fore = GetForegroundWindow();
	UINT tpid = GetWindowThreadProcessId(fore, NULL);
	HKL hKL = GetKeyboardLayout(tpid);
	return LOWORD(hKL);
}

template<size_t Size>
static void listToString(char dest[Size], std::vector<std::string> strings) {
	strcpy_s(dest, Size, "[");
	for (int i = 0; i < strings.size(); i++) {
		if (i > 0) strcat_s(dest, Size, ", ");
		strcat_s(dest, Size, strings[i].c_str());
	}
	strcat_s(dest, Size, "]");
}

void preventStartMenu() { // use that when releasing the Win key
	if (!pressed.shift()) kbdpress(VK_LSHIFT, 0);
	// Should work as is, but left commented as not needed for now
//	kbdup(pressed.lWin ? VK_LWIN : VK_RWIN, 0);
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

LRESULT CALLBACK LowLevelKeyboardProc(int nCode, WPARAM wParam, LPARAM lParam) {
	// Not something for us
	if (nCode != HC_ACTION) return CallNextHookEx(NULL, nCode, wParam, lParam);

	KBDLLHOOKSTRUCT* kbd = (KBDLLHOOKSTRUCT*)lParam;
	DWORD nKey = kbd->vkCode;
	bool isDown = wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN;
	bool isUp = wParam == WM_KEYUP || wParam == WM_SYSKEYUP;

#ifdef _DEBUG
	{
		const char* type = wParam == WM_KEYDOWN ? "🔽" : wParam == WM_KEYUP ? "🔼"
			: wParam == WM_SYSKEYDOWN ? "S🔽" : wParam == WM_SYSKEYUP ? "S🔼" : "?";
		printf("%s: %s (vk=%02x sc=%02x%s%s)\n", type,
			getKeyName(nKey, kbd->scanCode, kbd->flags & LLKHF_EXTENDED).c_str(), nKey, kbd->scanCode,
			kbd->dwExtraInfo == ROXXOR_KEY_MARKER ? ", ours" : kbd->flags & LLKHF_INJECTED ? ", inj." : "",
			ForegroundWindow::isRemoteDesktop() ? ", remote" : "");
	}
#endif

	// Keep state for special keys
	if (isDown || isUp) pressed.update(nKey, isDown);

	// Win+L triggers a key down but not up, and no up for Win so get aware of that
	if (isDown && nKey == 'L' && pressed.win()) {
		pressed.lWin = pressed.rWin = false;
	}

	// Do not process our keys to avoid recursive shortcuts processing
	if (kbd->dwExtraInfo == ROXXOR_KEY_MARKER) {
		return CallNextHookEx(NULL, nCode, wParam, lParam);
	}

	// Keyboard translation services, must be run before everything else
	if (config.japaneseMacBookPro || config.japaneseWindowsKeyboard || config.japaneseMacKeyboard) {
		if (legacy_handleJapaneseKeyboards(isDown, isUp, kbd)) return 1;
	}

	if (config.disableCopilotKey) {
		static bool eatNextLwin = false, eatNextLshift = false;
		if (isDown && nKey == VK_F23) { // Copilot key
			eatNextLwin = eatNextLshift = false;
			kbdup(VK_LWIN, 0);
			kbdup(VK_LSHIFT, 0);

			eatNextLwin = eatNextLshift = true;
			// TODO: make this configurable (ex: "replaceCopilotKey": "rwin")
			kbddown(VK_RWIN, 0);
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
			kbdup(VK_RWIN, 0); // TODO: see above
			return 1;
		}
	}

	if (config.winEscToFocusTaskbar && isDown && pressed.win() && nKey == VK_ESCAPE) {
		kbdpress(VK_ESCAPE, 0);
		TaskManager::RunLaterOnSameThread([] { Desktop::FocusTaskBar(); });
		return 1;
	}

	// Injected keys (e.g. from Chrome Remote Desktop) are ignored: the machine they come from already handles right Shift
	if (config.rightShiftContextMenu && !(kbd->flags & LLKHF_INJECTED)) {
		static bool pressedAnotherKeySince = false;
		// Remappe Alt droit => context menu
		if (nKey == VK_RSHIFT) {
			if (wParam == WM_KEYDOWN) {
				pressedAnotherKeySince = false;
			}
			else if (wParam == WM_KEYUP && !pressedAnotherKeySince) {
				// Au keyup, on presse un context menu (93)
				TaskManager::RunLater([] {
					bool needsLeftShift = config.rightShiftContextMenuOpensExtendedMenu && !pressed.lShift;
					if (needsLeftShift) kbddown(VK_LSHIFT, 0);
					kbdpress(VK_APPS, 0);
					if (needsLeftShift) kbdup(VK_LSHIFT, 0);
				});
			}
		}
		else if (wParam == WM_KEYDOWN && nKey != VK_LSHIFT) // Note: you can tap rshift while holding lshift, which shows the classic or extended context menu
			pressedAnotherKeySince = true;
	}

	if (config.capsPageControls) {
		static bool capsIsDown = false, capsHasHadEffect = false;

		// Prevent native keys from working, except with CapsLock (which is when we send our translations)
		if (preventNativeKeys && !capsIsDown && isDown && (nKey == VK_PRIOR || nKey == VK_NEXT || nKey == VK_HOME || nKey == VK_END)) return 1;

		if (pressed.exactly(Mod::Ctrl | Mod::Win) && nKey == VK_INSERT) {
			if (wParam == WM_KEYDOWN) {
				preventNativeKeys = preventNativeKeys == 0 ? 1 : 0;
				StatusWindow::showPgControlsBlocked(preventNativeKeys);
				saveRegistryBackedVars();
			}
			return 1;
		}

		if (nKey == VK_CAPITAL) {
			if (capsIsDown && isUp && !capsHasHadEffect && !config.disableCapsLock) {
				TaskManager::RunLaterOnSameThread([] {
					kbdpress(VK_CAPITAL, 0);
				});
			}
			capsIsDown = isDown;
			capsHasHadEffect = false;
			return 1;
		}

		// Caps+arrows. An arrow stays translated until released, even if Caps is released first
		static bool translated[4]; // Left, Up, Right, Down (VK order)
		if (nKey >= VK_LEFT && nKey <= VK_DOWN && ((capsIsDown && isDown) || translated[nKey - VK_LEFT])) {
			static const int targets[] = { VK_HOME, VK_PRIOR, VK_END, VK_NEXT };
			translated[nKey - VK_LEFT] = isDown;
			// Sent without our marker, so that we process them too (e.g. Ctrl+Win+PgUp with useSoftMediaKeys)
			sendKeyEvent(targets[nKey - VK_LEFT], 0, isDown ? 0 : KEYEVENTF_KEYUP, false);
			capsHasHadEffect = true;
			// The arrow key-up goes through: harmless, and the arrow can't stick if it was pressed before Caps
			if (isDown) return 1;
		}

		if (capsIsDown) {
			if (nKey == 'J' && isDown) {
				Desktop::SwitchToAdjacentDesktop(-1);
				capsHasHadEffect = true;
				return 1;
			}
			else if (nKey == 'K' && isDown) {
				Desktop::SwitchToAdjacentDesktop(+1);
				capsHasHadEffect = true;
				return 1;
			}
			else if (nKey == 'I' && isDown) {
				Desktop::ShowTaskView();
				capsHasHadEffect = true;
				return 1;
			}
		}
	}
	else if (config.disableCapsLock) {
		if (nKey == VK_CAPITAL) return 1;
	}

	if (config.winAltMToggleMic && isDown && nKey == 'M' && pressed.exactly(Mod::Win | Mod::Alt, Mod::Ctrl)) {
		TaskManager::RunLaterOnSameThread(AudioMixer::toggleMicrophone);
		return 1;
	}

	// From there on, do not execute while in a remote desktop environment
	if (ForegroundWindow::isRemoteDesktop()) {
		return CallNextHookEx(NULL, nCode, wParam, lParam);
	}

	if (config.internationalUsKeyboardForFrench) {
		layoutTranslatorsRegister();
		if (isDown) {
			if (layoutTranslatorsEnUs.processKeyDown(nKey, pressed.shift())) return 1;
		}
		if (isUp) {
			if (layoutTranslatorsEnUs.processKeyUp(nKey)) return 1;
		}
	}


	// External monitor brightness change
	if (config.brightnessControl && pressed.exactly(Mod::Ctrl | Mod::Win, Mod::Shift)) {
		if (nKey == VK_F9) {
			if (isDown) {
				int qty = pressed.shift() ? 1 : config.brightnessIncrementQuantity;
				TaskManager::RunLaterOnSameThread([qty] { Monitor::decreaseBrightnessBy(qty); });
			}
			return 1;
		}
		else if (nKey == VK_F10) {
			if (isDown) {
				int qty = pressed.shift() ? 1 : config.brightnessIncrementQuantity;
				TaskManager::RunLaterOnSameThread([qty] { Monitor::increaseBrightnessBy(qty); });
			}
			return 1;
		}
	}

	if (config.useSoftMediaKeys && pressed.exactly(Mod::Ctrl | Mod::Win, Mod::Shift)) {
		if (nKey == VK_F5) {
			if (isDown) kbdpress(VK_MEDIA_STOP, 0);
			return 1;
		}
		else if (nKey == VK_F6) {
			if (isDown) kbdpress(VK_MEDIA_PREV_TRACK, 0);
			return 1;
		}
		else if (nKey == VK_F7) {
			if (isDown) kbdpress(VK_MEDIA_NEXT_TRACK, 0);
			return 1;
		}
		else if (nKey == VK_F8) {
			if (isDown) kbdpress(VK_MEDIA_PLAY_PAUSE, 0);
			return 1;
		}
		else if (nKey == VK_F11) {
			auto qty = pressed.shift() ? 1 : config.volumeIncrementQuantity;
			if (isDown) AudioMixer::decrementVolume(qty);
			return 1;
		}
		else if (nKey == VK_F12) {
			auto qty = pressed.shift() ? 1 : config.volumeIncrementQuantity;
			if (isDown) AudioMixer::incrementVolume(qty);
			return 1;
		}
	}

	// Insert -> start screen saver & lock
	if (config.startScreenSaverWithInsert && isDown && nKey == VK_INSERT) {
		//LockMachineOnNextAction();
		PostMessage(GetForegroundWindow(), WM_SYSCOMMAND, SC_SCREENSAVE, 0); // Doesn't block the hook
		return 1;
	}

	// Ctrl+H -> toggle hide/show hidden folders
	if (config.toggleHideFolders && isDown && pressed.ctrl() && nKey == 'H') {
		if (WindowsExplorer::isActive()) {
			WindowsExplorer::toggleShowHideFolders();
			// Refresh the explorer
			kbdpress(VK_F5, 0, 0);
		}
	}

	// Logarithmic volume management
	if (config.smoothVolumeControl && isDown) {
		int processed = 0;
		if (nKey == VK_VOLUME_DOWN) {
			// Molette -
			TaskManager::RunLaterOnSameThread([] { AudioMixer::decrementVolume(config.volumeIncrementQuantity); });
			processed = VK_VOLUME_DOWN;
		}
		else if (nKey == VK_VOLUME_UP) {
			// Molette +
			TaskManager::RunLaterOnSameThread([] { AudioMixer::incrementVolume(config.volumeIncrementQuantity); });
			processed = VK_VOLUME_UP;
		}

		// Relâche la touche, il ne faut pas que Windows la prenne
		if (processed != 0) {
			kbdup(processed, 0);
			return 1;
		}
	}

	// Reexecute ourselves on Ctrl+Win+R
	if (config.reloadConfigWithCtrlWinR && isDown && pressed.exactly(Mod::Ctrl | Mod::Win) && nKey == 'R') {
#ifdef _DEBUG
		const WindowAttributes window(GetForegroundWindow());
		printf("Current wnd class: %s, title: %s%s\n", window.getClassName(), window.getTitle(), ForegroundWindow::isRemoteDesktop() ? " (Remote Desktop)" : "");
#endif

		Main::editConfigAndRelaunch();
		return 1;
	}

	//if (config.reloadConfigWithCtrlWinR && isDown && pressed.exactly(Mod::Ctrl | Mod::Win) && nKey == 'D') {
	//	legacy_showStatusInfo();
	//	return 1;
	//}

	// Caps allowed -> case where we use capsPageControl to do Ctrl+Win+Caps+Up to do Ctrl+Win+PgUp (previous song)
	if (config.useSoftMediaKeys && isDown && pressed.exactly(Mod::Ctrl | Mod::Win, Mod::Caps)) {
		switch (nKey) {
			case VK_HOME:
				kbdpress(VK_MEDIA_STOP, 0);
				return 1;
			case VK_END:
				kbdpress(VK_MEDIA_PLAY_PAUSE, 0);
				return 1;
			case VK_PRIOR:
				kbdpress(VK_MEDIA_PREV_TRACK, 0);
				return 1;
			case VK_NEXT:
				kbdpress(VK_MEDIA_NEXT_TRACK, 0);
				return 1;
		}
	}

	if (config.winTSelectsLastTask) {
		if (pressed.exactly(Mod::Win) && isDown && nKey == 'T') {
			//auto pressedKey = pressed.lWin ? VK_LWIN : VK_RWIN;
			// Let the normal Win+T operate, and later, move the cursor
			TaskManager::RunLater([=] {
				if (pressed.win()) kbdpress('T', 0); // Otherwise it would type a t
				//kbdup(pressedKey, 0);
				kbdpress(VK_END, 0);
				//kbddown(pressedKey, 0);
			}, 100);
		}

		//static bool injectReturnAfterWinB = false;
		//if (pressed.exactly(Mod::Win) && wParam == WM_KEYDOWN && nKey == 'B') {
		//	injectReturnAfterWinB = true;
		//}
		//else if (!pressed.win() && injectReturnAfterWinB) {
		//	injectReturnAfterWinB = false;
		//	TaskManager::RunLater([=] {
		//		kbdpress(VK_RETURN, 0);
		//	}, 10);
		//}
	}

	// Win+E / Win+F -> Explorer. If both Win+E options are set, "your files" wins.
	if (isDown && (nKey == 'E' || nKey == 'F') && pressed.exactly(Mod::Win)) {
		const bool opensYourFiles = nKey == 'E' ? config.winEOpensYourFiles : config.winFOpensYourFiles;
		const bool opensThisPC = nKey == 'E' && config.winEOpensThisPC;
		if (opensYourFiles || opensThisPC) {
			preventStartMenu();
			if (opensYourFiles) WindowsExplorer::showHomeFolderWindow();
			else WindowsExplorer::showThisPcFolderWindow();
			return 1;
		}
	}

	if (config.winHHidesWindow && isDown && pressed.exactly(Mod::Win) && nKey == 'H') {
		preventStartMenu();

		HWND hWnd = GetForegroundWindow();
		if (!shouldIgnoreWindow(hWnd)) {
			ShowWindow(hWnd, SW_MINIMIZE);
		}
		return 1;
	}

	if (config.closeWindowWithWinQ && isDown && pressed.exactly(Mod::Win) && nKey == 'Q') {
		preventStartMenu();

		HWND hWnd = GetForegroundWindow();
		if (!shouldIgnoreWindow(hWnd)) {
			// If done synchronously, some windows (SublimeText) can cause issues when closing the window and it's asking for changes
			TaskManager::RunLater([=] {
				SendMessage(hWnd, WM_SYSCOMMAND, SC_CLOSE, 0);
			}, 0);
		}

		//{
		//	// Normal machine
		//	bool needAlt = !pressed.lAlt;
		//	if (needAlt) kbddown(VK_LMENU, 0);
		//	kbdup(VK_LWIN, 0); // Temporarily release WIN since Win+Alt+F4 does nothing
		//	kbdpress(VK_F4, 0); // +F4
		//	kbddown(VK_LWIN, 0); // Re-enable WIN
		//	if (needAlt) kbdup(VK_LMENU, 0);
		//}
		//else {
		//	// TeamViewer support
		//	if (!pressed.ctrl()) kbdpress(VK_RCONTROL, 0); // To avoid bringing the menu
		//	SendMessage(GetForegroundWindow(), WM_CLOSE, 0, 0);
		//}
		return 1;
	}

	if (config.winSSuspendsSystem && isDown && pressed.exactly(Mod::Win) && nKey == 'S') {
		// Not from the hook: it only returns after resume, and Windows can drop a hook that takes too long
		TaskManager::RunLater([] { SetSuspendState(false, false, false); });
		return 1;
	}

	if (config.selectHiraganaByDefault) {
		static uint8_t needSwitchToHiragana = 0;

		if (isDown) {
			if (!config.doNotUseWinSpace && nKey == VK_SPACE && pressed.win()) {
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

	if (config.doNotUseWinSpace && isDown && pressed.exactly(Mod::Win) && nKey == VK_SPACE) {
		// Replace by Alt+Shift
		sendAltShift();
		return 1;
	}

	if (config.iAmAMac) {
		if (legacy_handleMacKeyboard(isDown, isUp, nKey)) return 1;
	}

	// LWin+[0-9] -> Ctrl+Win+[0-9]
	if (config.noNumPad && !pressed.rCtrl) {
		if (pressed.lWin && nKey >= '0' && nKey <= '9' && wParam == WM_KEYDOWN) {
			if (!pressed.shift() && !pressed.ctrl() && config.multiDesktopLikeApplicationSwitcher) {
				kbddown(VK_RCONTROL, 0);
				kbddown(nKey, 0);
				kbdup(VK_RCONTROL, 0);
				return 1;
			}
		}
	}

	if (wParam == WM_KEYDOWN && nKey == config.alternateWinKey && config.alternateWinKey != 0) {
		Desktop::ShowStartMenu();
		return 1;
	}

	// Extra responsive version (shows win menu on key down)
	if (config.disableWinKey && !pressed.shift() && !pressed.alt() && !pressed.ctrl()) {
		static bool eatNextWinKey = true;
		bool isWinKey = nKey == VK_LWIN || nKey == VK_RWIN;

		if (pressed.win() && !isWinKey) {
			if (nKey == config.disableWinKey) {
				if (wParam == WM_KEYDOWN) {
					Desktop::ShowStartMenu();
				}
				return 1;
			}
			else {
				eatNextWinKey = false;
			}
		}
		else if (isWinKey && wParam == WM_KEYUP) {
			if (eatNextWinKey) {
				// Quickly tap Alt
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
			if (wParam == WM_SYSKEYDOWN) {
				kbddown(VK_RCONTROL, 0);
				kbdpress(VK_TAB, 0);
				kbdup(VK_RCONTROL, 0);
			}
			// Do not propagate the ` char
			if (wParam == WM_SYSKEYDOWN || wParam == WM_SYSKEYUP) return 1;
		}
	}

	//if (config.disableWinTabAnimation) {
	//	if (nKey == VK_TAB && pressed.win() && wParam == WM_KEYDOWN) {
	//		// Must be run in the main thread because it calls SetTimer!
	//		disableAnimationsForDurationOfWinTab();
	//	}
	//}

	if (nKey >= VK_NUMPAD0 && nKey <= VK_NUMPAD9 && config.multiDesktopLikeApplicationSwitcher) {
		if (wParam == WM_KEYDOWN && pressed.ctrl()) {
			int taskId = nKey - VK_NUMPAD0 + '0';
			bool needsWin = !pressed.win();
			// Ctrl+Win+[taskId]
			if (needsWin) kbddown(VK_RWIN, 0);
			kbdpress(taskId, 0);
			if (needsWin) kbdup(VK_RWIN, 0);
			return 1;
		}
	}

	// wParam will contain the virtual key code.
	return CallNextHookEx(NULL, nCode, wParam, lParam);
}

static void cancelAllKeys() {
	for (BYTE vkCode : ModifierState::keys) kbdup(vkCode, 0);
	pressed.reset();
}

void KbdHook::refresh() {
	if (g_hHook) installHook(g_hHook, WH_KEYBOARD_LL, LowLevelKeyboardProc);
}

void KbdHook::start() {
	loadRegistryBackedVars();
	cancelAllKeys(); // can be useful in case the hook messed up something
	installHook(g_hHook, WH_KEYBOARD_LL, LowLevelKeyboardProc);
	if (config.brightnessControl)
		Monitor::init(config.autoApplyGammaCurveDelay);
}

void KbdHook::terminate() {
	if (config.brightnessControl)
		Monitor::terminate();
	UnhookWindowsHookEx(g_hHook);
	g_hHook = NULL;
	cancelAllKeys();
}
