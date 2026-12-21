#pragma once

#include <uxtheme.h>

// The look of the status window (acrylic, rounded corners, system theme), for other windows too.
// Implemented in StatusWindow.cpp.
namespace Flyout {
	void applyStyle(HWND hWnd); // Call again on WM_SETTINGCHANGE
	void paintBackground(HPAINTBUFFER buffer, const RECT& rect);
	HFONT createFont(UINT dpi, int size = 14); // size in pixels at 100% scale
	UINT getDpi(HWND hWnd);
	// Windows created in between are per-monitor DPI aware
	DPI_AWARENESS_CONTEXT beginPerMonitorDpi();
	void endPerMonitorDpi(DPI_AWARENESS_CONTEXT previous);
	bool isDark();
	COLORREF accentColor(); // For controls
	// UTF-8 text that keeps the alpha channel of a buffered paint. The color is the theme's unless given
	void drawText(HWND hWnd, HDC dc, const char* text, RECT rect, UINT format, bool dimmed = false, COLORREF color = CLR_INVALID);
	// Antialiased rounded rectangle (or its outline, if thickness is given) blended over the pixels of a buffered paint.
	// GDI shapes would stay transparent over the backdrop, as GDI doesn't write the alpha channel.
	void fillRoundRect(RGBQUAD* pixels, int stride, const RECT& clip,
		double left, double top, double right, double bottom, double radius, COLORREF color, BYTE opacity, double outline = 0);
}
