#pragma once

#include <uxtheme.h>

#include "UiCommon.h"

// The look of the system flyouts (acrylic, rounded corners, system theme), for the status window, the quick menu and the
// screen colors window. Normal windows only need UiCommon.h.
namespace Flyout {
	// Flyouts use a bigger text than normal windows, like the ones of the shell
	constexpr double TEXT_SIZE_FACTOR = 1.2;
	inline HFONT createFont(UINT dpi) { return Ui::createSystemFont(dpi, TEXT_SIZE_FACTOR); }

	void applyStyle(HWND hWnd); // Call again on WM_SETTINGCHANGE (done by defWindowProc)
	bool isDark();

	// A flyout centered on the screen in use, shown and focused. Its size follows the DPI.
	HWND create(const char* className, const char* title, WNDPROC wndProc, SIZE (*size)(UINT dpi));
	// For the windows of create: closes when another window is activated (like the flyouts of Windows), follows the DPI
	// and the theme. Unhandled messages go to DefWindowProc.
	LRESULT defWindowProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam);

	// Paints a flyout (WM_PAINT) over its backdrop, in a 32-bit buffer: GDI doesn't write the alpha channel, so shapes are
	// drawn here and text through the theme API. The flyout font is selected. Draw only if it converts to true.
	class Painter {
	public:
		explicit Painter(HWND hWnd);
		~Painter();
		explicit operator bool() const { return pixels != nullptr; }

		const UINT dpi;
		const bool dark;
		int scale(int value) const { return Ui::scale(value, dpi); }
		COLORREF accent() const; // for controls
		COLORREF contrast() const { return dark ? RGB(255, 255, 255) : RGB(0, 0, 0); }

		// Antialiased rounded rectangle, or its outline if a thickness is given
		void fill(double left, double top, double right, double bottom, double radius, COLORREF color, BYTE opacity, double outline = 0);
		void fill(const RECT& r, double radius, COLORREF color, BYTE opacity, double outline = 0) {
			fill(r.left, r.top, r.right, r.bottom, radius, color, opacity, outline);
		}
		// UTF-8 text. The color is the theme's unless given
		void text(const char* text, RECT rect, UINT format, bool dimmed = false, COLORREF color = CLR_INVALID);
		// A glyph of Segoe Fluent Icons (Windows 11) or Segoe MDL2 Assets (Windows 10, same code points), centered
		void icon(const char* glyph, RECT rect, int size, COLORREF color = CLR_INVALID);
		void button(const RECT& rect, double radius, bool pressed, bool enabled = true); // its background
		void focusRing(const RECT& around, double radius);

	private:
		HWND hWnd;
		PAINTSTRUCT ps;
		RECT rect;
		HPAINTBUFFER buffer;
		HDC dc;
		RGBQUAD* pixels = nullptr;
		int stride = 0; // in pixels, can be wider than the window
		HFONT font;
		HGDIOBJ previousFont = NULL;
		HTHEME theme;
	};
}
