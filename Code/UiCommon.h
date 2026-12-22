#pragma once

// What every window of the app needs, flyouts or not: DPI handling and the system font.
// The flyout look is in Flyout.h.
namespace Ui {
	UINT getDpi(HWND hWnd);
	// A size in pixels at 100% scaling, at the given DPI
	int scale(int value, UINT dpi);
	// Windows created in between are per-monitor DPI aware
	DPI_AWARENESS_CONTEXT beginPerMonitorDpi();
	void endPerMonitorDpi(DPI_AWARENESS_CONTEXT previous);
	// The system's UI font (the one of message boxes) at the given DPI, times sizeFactor.
	// It follows the text size accessibility setting.
	HFONT createSystemFont(UINT dpi, double sizeFactor = 1);
	// Before Windows 10 there's no per-monitor DPI, acrylic or immersive dark mode
	bool isWindows10OrLater();
}
