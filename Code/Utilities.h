#pragma once

constexpr ULONG_PTR ROXXOR_KEY_MARKER = 0x52585852; // RXXR

// Where the settings changed from the app itself are kept (HKEY_CURRENT_USER), as opposed to config.json
constexpr const char* SETTINGS_REGISTRY_KEY = "Software\\RoxxorTool";

void installHook(HHOOK& hook, int type, HOOKPROC proc);

// Returns the scan code of a virtual key, with 0xE0 in the high byte for extended keys
WORD lookupScanCode(int vkCode);

// Printable name of a key in the current keyboard layout (e.g. "Right Ctrl", "Num 4", "Page Down")
// If scanCode is 0 it is looked up from vkCode
std::string getKeyName(int vkCode, DWORD scanCode, bool extended);

// Sends all the inputs in one go, so nothing typed by the user can land in between.
// tagged: marks the inputs as ours, so that our hooks let them through. Untagged keys are processed by the hooks like real ones.
template<size_t N>
UINT MySendInput(INPUT(&&inputs)[N], bool tagged = true) {
	for (auto& input : inputs) {
		if (input.type == INPUT_MOUSE) {
			if (tagged) input.mi.dwExtraInfo = ROXXOR_KEY_MARKER;
		}
		else if (input.type == INPUT_KEYBOARD) {
			if (tagged) input.ki.dwExtraInfo = ROXXOR_KEY_MARKER;
			// A scan code of 0 means that it is looked up from the virtual key code (not for Unicode characters)
			if (input.ki.wScan == 0 && !(input.ki.dwFlags & KEYEVENTF_UNICODE)) {
				const WORD mapped = lookupScanCode(input.ki.wVk);
				input.ki.wScan = LOBYTE(mapped);
				if (HIBYTE(mapped) == 0xE0) input.ki.dwFlags |= KEYEVENTF_EXTENDEDKEY;
			}
		}
	}
	return SendInput(static_cast<UINT>(N), inputs, sizeof(INPUT));
}

// Fetches the title and class name of a window only when needed, and only once
struct WindowAttributes {
	WindowAttributes(HWND hWnd_) : hWnd(hWnd_) {}

	const char* getTitle() const {
		if (!titleInited) {
			titleInited = true;
			GetWindowText(hWnd, title, numberof(title));
		}
		return title;
	}

	const char* getClassName() const {
		if (!classNameInited) {
			classNameInited = true;
			GetClassName(hWnd, className, numberof(className));
		}
		return className;
	}

private:
	HWND hWnd;
	mutable bool titleInited = false, classNameInited = false;
	mutable char title[128] = "", className[128] = "";
};

// Shortcuts for MySendInput with a single key. A scan code of 0 means that it is looked up from the virtual key code.
// Codes: https://www.win.tue.nl/~aeb/linux/kbd/scancodes-1.html or https://www.codeproject.com/Articles/7305/Keyboard-Events-Simulation-using-keybd-event-funct
inline void kbddown(int vkCode, BYTE scanCode = 0, int flags = 0) {
	MySendInput({ { .type = INPUT_KEYBOARD, .ki = { .wVk = WORD(vkCode), .wScan = scanCode, .dwFlags = DWORD(flags) } } });
}

inline void kbdup(int vkCode, BYTE scanCode = 0, int flags = 0) {
	MySendInput({ { .type = INPUT_KEYBOARD, .ki = { .wVk = WORD(vkCode), .wScan = scanCode, .dwFlags = DWORD(flags | KEYEVENTF_KEYUP) } } });
}

inline void kbdpress(int vkCode, BYTE scanCode = 0, int flags = 0) {
	MySendInput({
		{ .type = INPUT_KEYBOARD, .ki = { .wVk = WORD(vkCode), .wScan = scanCode, .dwFlags = DWORD(flags) } },
		{ .type = INPUT_KEYBOARD, .ki = { .wVk = WORD(vkCode), .wScan = scanCode, .dwFlags = DWORD(flags | KEYEVENTF_KEYUP) } }
	});
}

extern const TCHAR* extractFileNameFromPath(const TCHAR* fullPath);
