#pragma once

// What every window of the app needs, flyouts or not. The flyout look is in Flyout.h.
// Windows are per-monitor DPI aware, so that they stay sharp on scaled screens. Sizes given to these functions are in
// pixels at 100% scaling.
namespace Ui {
	inline int scale(int value, UINT dpi) { return MulDiv(value, dpi, USER_DEFAULT_SCREEN_DPI); }

	// The system's UI font (the one of message boxes), times sizeFactor. It follows the text size accessibility setting.
	HFONT createSystemFont(UINT dpi, double sizeFactor = 1);

	// Windows created during its lifetime are per-monitor DPI aware
	struct PerMonitorDpiScope {
		PerMonitorDpiScope() : previous(SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2)) {}
		~PerMonitorDpiScope() { SetThreadDpiAwarenessContext(previous); }
		DPI_AWARENESS_CONTEXT previous;
	};

	// Registers the class the first time. Returns the class name.
	const char* registerClass(const char* className, WNDPROC wndProc, UINT style = 0);

	// A hidden window centered on the screen in use, whose client area has the given size
	HWND createCentered(const char* className, const char* title, DWORD style, DWORD exStyle, SIZE (*clientSize)(UINT dpi));
}
