#include "Precompiled.h"
#include "UiCommon.h"

#include <cmath>

// Windows 10 functions, looked up at runtime so that the program still starts on older versions
static const auto pGetDpiForWindow = reinterpret_cast<UINT(WINAPI*)(HWND)>(
	GetProcAddress(GetModuleHandleA("user32.dll"), "GetDpiForWindow"));
static const auto pSetThreadDpiAwarenessContext = reinterpret_cast<DPI_AWARENESS_CONTEXT(WINAPI*)(DPI_AWARENESS_CONTEXT)>(
	GetProcAddress(GetModuleHandleA("user32.dll"), "SetThreadDpiAwarenessContext"));
static const auto pSystemParametersInfoForDpi = reinterpret_cast<BOOL(WINAPI*)(UINT, UINT, PVOID, UINT, UINT)>(
	GetProcAddress(GetModuleHandleA("user32.dll"), "SystemParametersInfoForDpi"));

static UINT systemDpi() {
	HDC screen = GetDC(NULL);
	const UINT dpi = GetDeviceCaps(screen, LOGPIXELSY);
	ReleaseDC(NULL, screen);
	return dpi;
}

UINT Ui::getDpi(HWND hWnd) {
	return pGetDpiForWindow ? pGetDpiForWindow(hWnd) : systemDpi();
}

int Ui::scale(int value, UINT dpi) {
	return MulDiv(value, dpi, USER_DEFAULT_SCREEN_DPI);
}

DPI_AWARENESS_CONTEXT Ui::beginPerMonitorDpi() {
	return pSetThreadDpiAwarenessContext ? pSetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2) : NULL;
}

void Ui::endPerMonitorDpi(DPI_AWARENESS_CONTEXT previous) {
	if (previous) pSetThreadDpiAwarenessContext(previous);
}

HFONT Ui::createSystemFont(UINT dpi, double sizeFactor) {
	NONCLIENTMETRICSW metrics = { sizeof(metrics) };
	if (pSystemParametersInfoForDpi) {
		pSystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0, dpi);
	}
	else {
		// Given at the system DPI before Windows 10
		SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0);
		metrics.lfMessageFont.lfHeight = MulDiv(metrics.lfMessageFont.lfHeight, dpi, systemDpi());
	}
	metrics.lfMessageFont.lfHeight = lround(metrics.lfMessageFont.lfHeight * sizeFactor);
	metrics.lfMessageFont.lfQuality = CLEARTYPE_QUALITY;
	return CreateFontIndirectW(&metrics.lfMessageFont);
}

// Callable while other files initialize their statics, unlike the pointers above
bool Ui::isWindows10OrLater() {
	static const bool result = GetProcAddress(GetModuleHandleA("user32.dll"), "SetThreadDpiAwarenessContext") != nullptr;
	return result;
}
