
#pragma once

// Flags for ModifierState::matches (MOD_* is taken by Windows for RegisterHotKey)
namespace Mod {
	enum : int { Ctrl = 1 << 0, Win = 1 << 1, Shift = 1 << 2, Alt = 1 << 3, Caps = 1 << 4 };
}

// Modifier keys currently pressed, as seen by the keyboard hook
struct ModifierState {
	bool lCtrl = false, rCtrl = false, lWin = false, rWin = false, lShift = false, rShift = false, lAlt = false, rAlt = false, caps = false;

	// Every key tracked here
	static constexpr BYTE keys[] = { VK_LCONTROL, VK_RCONTROL, VK_LWIN, VK_RWIN, VK_LSHIFT, VK_RSHIFT, VK_LMENU, VK_RMENU, VK_CAPITAL };

	bool ctrl() const { return lCtrl || rCtrl; }
	bool win() const { return lWin || rWin; }
	bool shift() const { return lShift || rShift; }
	bool alt() const { return lAlt || rAlt; }

	// True if all the `required` modifiers are pressed, and no other except those in `allowed` (Mod:: flags)
	bool matches(int required, int allowed = 0) const {
		const int active = (ctrl() ? Mod::Ctrl : 0) | (win() ? Mod::Win : 0) | (shift() ? Mod::Shift : 0) | (alt() ? Mod::Alt : 0) | (caps ? Mod::Caps : 0);
		return (active & required) == required && (active & ~(required | allowed)) == 0;
	}

	// Ignores keys that are not modifiers
	void update(DWORD vkCode, bool isDown) {
		if (auto flag = flagFor(vkCode)) this->*flag = isDown;
	}

	// Whether this modifier key is pressed (false for other keys)
	bool isDown(DWORD vkCode) const {
		auto flag = flagFor(vkCode);
		return flag && this->*flag;
	}

	void reset() { *this = {}; }

	// Reads the real state, for when the hook missed events. Caps can't be read, as we may eat it so that Windows doesn't
	// know it's held: it is either set as released or left as is.
	void resync(bool releaseCaps) {
		for (BYTE vkCode : keys) {
			if (vkCode != VK_CAPITAL) update(vkCode, GetAsyncKeyState(vkCode) < 0);
			else if (releaseCaps) update(vkCode, false);
		}
	}

private:
	static bool ModifierState::* flagFor(DWORD vkCode) {
		switch (vkCode) {
			case VK_LCONTROL: return &ModifierState::lCtrl;
			case VK_RCONTROL: return &ModifierState::rCtrl;
			case VK_LWIN: return &ModifierState::lWin;
			case VK_RWIN: return &ModifierState::rWin;
			case VK_LSHIFT: return &ModifierState::lShift;
			case VK_RSHIFT: return &ModifierState::rShift;
			case VK_LMENU: return &ModifierState::lAlt;
			case VK_RMENU: return &ModifierState::rAlt;
			case VK_CAPITAL: return &ModifierState::caps;
			default: return nullptr;
		}
	}
};

// A key or mouse button held for less than this is a tap, longer is a hold: contextMenuWith only acts on a tap, and the side
// button held longer is taken as a "next" button (closes Alt+Tab)
constexpr DWORD TAP_MAX_DURATION_MS = 300;

namespace KbdHook {
	const ModifierState& modifiers();
	// Sends a release for every modifier considered down (a reset, for when the focus moves while they're held)
	void releaseModifiers();

	void start();
	void refresh();
	void terminate();
	// Called by ForegroundWindow, to resync the keys the hook may have missed
	void onForegroundWindowChange();
	// The last key press seen by the hook (not counting the ones we send), for the Advanced window. vkCode is 0 before any.
	BYTE lastKeyPress(); // vkCode, 0 before any
}

