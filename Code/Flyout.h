#pragma once

#include <uxtheme.h>

#include "UiCommon.h"

// The look of the status window (acrylic, rounded corners, system theme), for the other flyouts too.
// Normal windows only need UiCommon.h.
namespace Flyout {
	void applyStyle(HWND hWnd); // Call again on WM_SETTINGCHANGE
	void paintBackground(HPAINTBUFFER buffer, const RECT& rect);
	// Flyouts use a bigger text than normal windows, like the ones of the shell
	constexpr double TEXT_SIZE_FACTOR = 1.2;
	HFONT createFont(UINT dpi); // the system font, at TEXT_SIZE_FACTOR
	bool isDark();
	COLORREF accentColor(); // For controls
	// UTF-8 text that keeps the alpha channel of a buffered paint. The color is the theme's unless given
	void drawText(HWND hWnd, HDC dc, const char* text, RECT rect, UINT format, bool dimmed = false, COLORREF color = CLR_INVALID);
	// Antialiased rounded rectangle (or its outline, if thickness is given) blended over the pixels of a buffered paint.
	// GDI shapes would stay transparent over the backdrop, as GDI doesn't write the alpha channel.
	void fillRoundRect(RGBQUAD* pixels, int stride, const RECT& clip,
		double left, double top, double right, double bottom, double radius, COLORREF color, BYTE opacity, double outline = 0);
}
