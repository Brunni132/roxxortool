#pragma once

#include <uxtheme.h>

// The look of the status window (acrylic, rounded corners, system theme), for other windows too.
// Implemented in StatusWindow.cpp.
namespace Flyout {
	void applyStyle(HWND hWnd); // Call again on WM_SETTINGCHANGE
	void paintBackground(HPAINTBUFFER buffer, const RECT& rect);
	HFONT createFont(UINT dpi);
	UINT getDpi(HWND hWnd);
	// Windows created in between are per-monitor DPI aware
	DPI_AWARENESS_CONTEXT beginPerMonitorDpi();
	void endPerMonitorDpi(DPI_AWARENESS_CONTEXT previous);
	bool isDark();
	COLORREF accentColor(); // For controls
	// UTF-8 text that keeps the alpha channel of a buffered paint
	void drawText(HWND hWnd, HDC dc, const char* text, RECT rect, UINT format, bool dimmed = false);
}
