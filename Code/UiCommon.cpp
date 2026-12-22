#include "Precompiled.h"
#include "UiCommon.h"

#include <cmath>

HFONT Ui::createSystemFont(UINT dpi, double sizeFactor) {
	NONCLIENTMETRICSW metrics = { sizeof(metrics) };
	SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0, dpi);
	metrics.lfMessageFont.lfHeight = lround(metrics.lfMessageFont.lfHeight * sizeFactor);
	metrics.lfMessageFont.lfQuality = CLEARTYPE_QUALITY;
	return CreateFontIndirectW(&metrics.lfMessageFont);
}

const char* Ui::registerClass(const char* className, WNDPROC wndProc, UINT style) {
	WNDCLASSA windowClass = {};
	windowClass.style = style;
	windowClass.lpfnWndProc = wndProc;
	windowClass.hInstance = GetModuleHandle(NULL);
	windowClass.hCursor = LoadCursor(NULL, IDC_ARROW);
	windowClass.lpszClassName = className;
	RegisterClassA(&windowClass); // fails harmlessly once registered
	return className;
}

HWND Ui::createCentered(const char* className, const char* title, DWORD style, DWORD exStyle, SIZE (*clientSize)(UINT dpi)) {
	PerMonitorDpiScope perMonitorDpi;
	MONITORINFO monitor = { sizeof(monitor) };
	GetMonitorInfo(MonitorFromWindow(GetForegroundWindow(), MONITOR_DEFAULTTOPRIMARY), &monitor);
	const RECT& area = monitor.rcWork;
	// Created on that screen first, to get its DPI
	HWND hWnd = CreateWindowExA(exStyle, className, title, style, area.left, area.top, 1, 1, NULL, NULL, GetModuleHandle(NULL), NULL);
	if (!hWnd) return NULL;
	const UINT dpi = GetDpiForWindow(hWnd);
	const SIZE client = clientSize(dpi);
	RECT rect = { 0, 0, client.cx, client.cy };
	AdjustWindowRectExForDpi(&rect, style, FALSE, exStyle, dpi);
	const int width = rect.right - rect.left, height = rect.bottom - rect.top;
	SetWindowPos(hWnd, NULL, (area.left + area.right - width) / 2, (area.top + area.bottom - height) / 2, width, height,
		SWP_NOZORDER | SWP_NOACTIVATE);
	return hWnd;
}
