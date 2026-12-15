#pragma once

inline void installHook(HHOOK &hook, int type, HOOKPROC proc) {
	if (hook) UnhookWindowsHookEx(hook);
	hook = SetWindowsHookEx(type, proc, GetModuleHandle(NULL), 0);
}

constexpr ULONG_PTR ROXXOR_KEY_MARKER = 0x52585852; // RXXR

template<size_t N>
UINT MySendInput(INPUT(&&inputs)[N]) {
	for (auto& input : inputs) {
		if (input.type == INPUT_MOUSE) input.mi.dwExtraInfo = ROXXOR_KEY_MARKER;
		else if (input.type == INPUT_KEYBOARD) input.ki.dwExtraInfo = ROXXOR_KEY_MARKER;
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

// Codes: https://www.win.tue.nl/~aeb/linux/kbd/scancodes-1.html or https://www.codeproject.com/Articles/7305/Keyboard-Events-Simulation-using-keybd-event-funct
void kbddown(int vkCode, BYTE scanCode, int flags = 0);
void kbdup(int vkCode, BYTE scanCode, int flags = 0);
void kbdpress(int vkCode, BYTE scanCode, int flags = 0);

extern bool lCtrlPressed, rCtrlPressed, lWinPressed, rWinPressed, lShiftPressed, rShiftPressed, lAltPressed;

extern const TCHAR* extractFileNameFromPath(const TCHAR* fullPath);
