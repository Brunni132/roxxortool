#include "Precompiled.h"
#include "Config.h"
#include "KbdLayoutTranslators.h"
#include "KbdHook.h"
#include "Utilities.h"

LayoutTranslator altGrTranslator;

// Whether the key typed the given character on the current layout (ignoring Shift)
static bool keyTypes(int vkCode, WCHAR character) {
	const SHORT scan = VkKeyScanW(character);
	return scan != -1 && LOBYTE(scan) == vkCode;
}

// Keys that type a character (letters, digits, numpad, punctuation, space)
static bool isCharacterKey(int vkCode) {
	return (vkCode >= 0x30 && vkCode <= 0x5A) || (vkCode >= 0x60 && vkCode <= 0x6F) || (vkCode >= 0xBA && vkCode <= 0xFE) || vkCode == VK_SPACE;
}

bool LayoutTranslator::processKeyUp(int vkCode) {
	if (vkCode == VK_RMENU) {
		isRAltDown = false;
		if (didForcePressLCtrl) {
			didForcePressLCtrl = false;
			kbdup(VK_LCONTROL);
		}
	}
	// The releases of the keys whose press was eaten are eaten in KbdHook's LowLevelKeyboardProc
	return false;
}

bool LayoutTranslator::processKeyDown(int vkCode, bool shiftPressed) {
	// If the release of Right Alt was missed (e.g. the hook was skipped while debugging), the Left Ctrl added for it would stay
	// pressed. Right Alt goes through to Windows, so its state there is reliable.
	if (didForcePressLCtrl && vkCode != VK_RMENU && GetAsyncKeyState(VK_RMENU) >= 0) {
		didForcePressLCtrl = isRAltDown = false;
		kbdup(VK_LCONTROL);
	}
	if (vkCode == VK_RMENU) {
		isRAltDown = true;
		// On a layout without AltGr, makes right Alt behave like AltGr (= Ctrl+Alt), so that it doesn't open menus
		if (!KbdHook::modifiers().lCtrl) {
			didForcePressLCtrl = true;
			kbddown(VK_LCONTROL);
		}
		return false;
	}
	if (!isCharacterKey(vkCode)) return false;

	if (!pendingDeadKey) {
		if (!isRAltDown) return false;
		for (const AltGrMapping::Entry& entry : config.altGrMappings.entries) {
			if (!keyTypes(vkCode, entry.key)) continue;
			if (entry.deadKeyOutcomes.empty()) type(entry.text, shiftPressed);
			else pendingDeadKey = &entry; // Wait for the next key
			return true;
		}
		return false;
	}

	// Key following a dead key
	const AltGrMapping::Entry& deadKey = *pendingDeadKey;
	pendingDeadKey = nullptr;
	for (const AltGrMapping::Outcome& outcome : deadKey.deadKeyOutcomes) {
		if (!keyTypes(vkCode, outcome.key)) continue;
		type(outcome.text, shiftPressed);
		return true;
	}
	// Not listed: type the dead key's own text, followed by the key itself (e.g. `x)
	type(deadKey.text, shiftPressed);
	return false;
}

void LayoutTranslator::type(const std::wstring& text, bool uppercase) {
	std::wstring toType = text;
	if (uppercase) CharUpperBuffW(toType.data(), DWORD(toType.size()));
#ifdef _DEBUG
	printf("Typing %zu character(s)\n", toType.size());
#endif
	for (WCHAR character : toType) {
		MySendInput({
			{ .type = INPUT_KEYBOARD, .ki = { .wScan = character, .dwFlags = KEYEVENTF_UNICODE } },
			{ .type = INPUT_KEYBOARD, .ki = { .wScan = character, .dwFlags = KEYEVENTF_UNICODE | KEYEVENTF_KEYUP } }
		});
	}
}
