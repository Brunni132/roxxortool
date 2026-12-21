#include "Precompiled.h"
#include "QuickMenuWindow.h"
#include "AdvancedWindow.h"
#include "ColorEffectsWindow.h"
#include "Config.h"
#include "Desktop.h"
#include "Flyout.h"
#include "Main.h"

#include <windowsx.h>

static const struct Item {
	const char* icon; // Segoe Fluent Icons (Windows 11) or Segoe MDL2 Assets (Windows 10), same code points
	const char* label;
} items[] = {
	{ "", "Edit configuration" },
	{ "", "Toggle system theme" },
	{ "", "Screen colors" },
	{ "", "Advanced options" },
};
constexpr int ITEM_COUNT = numberof(items), COLUMN_COUNT = 2, ROW_COUNT = (ITEM_COUNT + COLUMN_COUNT - 1) / COLUMN_COUNT;

// Sizes are in pixels at 100% scaling
constexpr int PADDING = 16, BUTTON_WIDTH = 112, BUTTON_HEIGHT = 112, BUTTON_GAP = 12, BUTTON_RADIUS = 6;
constexpr int ICON_SIZE = 24, ICON_TOP = 18, ICON_HEIGHT = 36, LABEL_MARGIN = 8;

static HWND window;
static int focused, pressed = -1;
static bool showFocus;

static int scale(int value, UINT dpi) {
	return MulDiv(value, dpi, USER_DEFAULT_SCREEN_DPI);
}

static RECT buttonRect(int i, UINT dpi) {
	const int left = scale(PADDING + i % COLUMN_COUNT * (BUTTON_WIDTH + BUTTON_GAP), dpi);
	const int top = scale(PADDING + i / COLUMN_COUNT * (BUTTON_HEIGHT + BUTTON_GAP), dpi);
	return { left, top, left + scale(BUTTON_WIDTH, dpi), top + scale(BUTTON_HEIGHT, dpi) };
}

static SIZE windowSize(UINT dpi) {
	return { scale(2 * PADDING + COLUMN_COUNT * BUTTON_WIDTH + (COLUMN_COUNT - 1) * BUTTON_GAP, dpi),
		scale(2 * PADDING + ROW_COUNT * BUTTON_HEIGHT + (ROW_COUNT - 1) * BUTTON_GAP, dpi) };
}

static int buttonAt(POINT point, UINT dpi) {
	for (int i = 0; i < ITEM_COUNT; i++) {
		const RECT rect = buttonRect(i, dpi);
		if (PtInRect(&rect, point)) return i;
	}
	return -1;
}

// Closes the menu first, so that it doesn't stay in front of what the action opens
static void run(int i) {
	DestroyWindow(window);
	if (i == 0) Main::editConfigAndRelaunch();
	else if (i == 1) {
		const bool appsOnly = config.toggleDarkTheme == ThemeToggle::AppsOnly;
		TaskManager::RunLater([appsOnly] { Desktop::ToggleDarkTheme(appsOnly); }, 0); // notifying every app can take a while
	}
	else if (i == 2) ColorEffectsWindow::showWindow();
	else if (i == 3) AdvancedWindow::show();
}

static void paint(HWND hWnd) {
	PAINTSTRUCT ps;
	HDC windowDc = BeginPaint(hWnd, &ps);
	RECT rect;
	GetClientRect(hWnd, &rect);
	HDC dc;
	HPAINTBUFFER buffer = BeginBufferedPaint(windowDc, &rect, BPBF_TOPDOWNDIB, NULL, &dc);
	RGBQUAD* pixels;
	int stride;
	if (buffer && SUCCEEDED(GetBufferedPaintBits(buffer, &pixels, &stride))) {
		Flyout::paintBackground(buffer, rect);
		const UINT dpi = Flyout::getDpi(hWnd);
		const bool dark = Flyout::isDark();
		HFONT font = Flyout::createFont(dpi);
		HFONT iconFont = CreateFontW(-scale(ICON_SIZE, dpi), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
			OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe Fluent Icons");
		LOGFONTW iconFontInfo;
		// Windows 10 doesn't have Segoe Fluent Icons, and font substitution would pick a font without the icons
		GetObjectW(iconFont, sizeof(iconFontInfo), &iconFontInfo);
		HGDIOBJ previousFont = SelectObject(dc, iconFont);
		WCHAR face[LF_FACESIZE];
		GetTextFaceW(dc, LF_FACESIZE, face);
		if (wcscmp(face, L"Segoe Fluent Icons")) {
			SelectObject(dc, previousFont);
			DeleteObject(iconFont);
			wcscpy_s(iconFontInfo.lfFaceName, L"Segoe MDL2 Assets");
			iconFont = CreateFontIndirectW(&iconFontInfo);
			previousFont = SelectObject(dc, iconFont);
		}

		for (int i = 0; i < ITEM_COUNT; i++) {
			const RECT button = buttonRect(i, dpi);
			Flyout::fillRoundRect(pixels, stride, rect, button.left, button.top, button.right, button.bottom, scale(BUTTON_RADIUS, dpi),
				RGB(255, 255, 255), dark ? (pressed == i ? 15 : 30) : (pressed == i ? 120 : 200));
			if (showFocus && focused == i) {
				const double margin = scale(3, dpi);
				Flyout::fillRoundRect(pixels, stride, rect, button.left - margin, button.top - margin, button.right + margin, button.bottom + margin,
					scale(BUTTON_RADIUS, dpi) + margin, dark ? RGB(255, 255, 255) : RGB(0, 0, 0), 255, scale(2, dpi));
			}

			SelectObject(dc, iconFont);
			RECT icon = { button.left, button.top + scale(ICON_TOP, dpi), button.right, button.top + scale(ICON_TOP + ICON_HEIGHT, dpi) };
			Flyout::drawText(hWnd, dc, items[i].icon, icon, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
			SelectObject(dc, font);
			RECT label = { button.left + scale(LABEL_MARGIN, dpi), icon.bottom, button.right - scale(LABEL_MARGIN, dpi), button.bottom };
			Flyout::drawText(hWnd, dc, items[i].label, label, DT_CENTER | DT_WORDBREAK | DT_NOPREFIX);
		}

		SelectObject(dc, previousFont);
		DeleteObject(iconFont);
		DeleteObject(font);
	}
	if (buffer) EndBufferedPaint(buffer, TRUE);
	EndPaint(hWnd, &ps);
}

static LRESULT CALLBACK WndProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam) {
	switch (message) {
	case WM_PAINT:
		paint(hWnd);
		return 0;

	case WM_ERASEBKGND:
		return 1;

	case WM_LBUTTONDOWN:
		pressed = buttonAt({ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) }, Flyout::getDpi(hWnd));
		if (pressed >= 0) focused = pressed;
		showFocus = false;
		SetCapture(hWnd);
		InvalidateRect(hWnd, NULL, FALSE);
		return 0;

	case WM_LBUTTONUP: {
		const int released = buttonAt({ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) }, Flyout::getDpi(hWnd));
		const bool clicked = pressed >= 0 && released == pressed;
		ReleaseCapture();
		if (clicked) run(released);
		return 0;
	}

	case WM_CAPTURECHANGED:
		pressed = -1;
		InvalidateRect(hWnd, NULL, FALSE);
		return 0;

	case WM_KEYDOWN:
		showFocus = true;
		if (wParam == VK_ESCAPE) DestroyWindow(hWnd);
		else if (wParam == VK_TAB) focused = (focused + (GetKeyState(VK_SHIFT) < 0 ? ITEM_COUNT - 1 : 1)) % ITEM_COUNT;
		else if (wParam == VK_LEFT) focused = (focused + ITEM_COUNT - 1) % ITEM_COUNT;
		else if (wParam == VK_RIGHT) focused = (focused + 1) % ITEM_COUNT;
		else if (wParam == VK_UP || wParam == VK_DOWN) focused = (focused + (wParam == VK_UP ? ITEM_COUNT - COLUMN_COUNT : COLUMN_COUNT)) % ITEM_COUNT;
		else if (wParam == VK_RETURN || wParam == VK_SPACE) {
			run(focused);
			return 0;
		}
		InvalidateRect(hWnd, NULL, FALSE);
		return 0;

	case WM_ACTIVATE:
		// Closes when clicking elsewhere, like the flyouts of Windows
		if (LOWORD(wParam) == WA_INACTIVE) PostMessage(hWnd, WM_CLOSE, 0, 0);
		return 0;

	case WM_DPICHANGED: {
		const RECT* suggested = reinterpret_cast<RECT*>(lParam);
		const SIZE size = windowSize(LOWORD(wParam));
		SetWindowPos(hWnd, NULL, suggested->left, suggested->top, size.cx, size.cy, SWP_NOZORDER | SWP_NOACTIVATE);
		InvalidateRect(hWnd, NULL, FALSE);
		return 0;
	}

	case WM_SETTINGCHANGE:
		Flyout::applyStyle(hWnd);
		InvalidateRect(hWnd, NULL, FALSE);
		return 0;

	case WM_DESTROY:
		window = NULL;
		return 0;
	}
	return DefWindowProc(hWnd, message, wParam, lParam);
}

void QuickMenuWindow::show() {
	if (window) {
		DestroyWindow(window); // a second press closes it
		return;
	}

	static bool registered = false;
	if (!registered) {
		WNDCLASSA windowClass = {};
		windowClass.lpfnWndProc = WndProc;
		windowClass.hInstance = GetModuleHandle(NULL);
		windowClass.hCursor = LoadCursor(NULL, IDC_ARROW);
		windowClass.lpszClassName = "RoxxorTool.QuickMenuWindow";
		registered = RegisterClassA(&windowClass) != 0;
	}

	// Real pixels, so that it stays sharp on scaled screens
	const DPI_AWARENESS_CONTEXT previousContext = Flyout::beginPerMonitorDpi();

	// Centered on the screen in use
	MONITORINFO monitor = { sizeof(monitor) };
	GetMonitorInfo(MonitorFromWindow(GetForegroundWindow(), MONITOR_DEFAULTTOPRIMARY), &monitor);
	const RECT& area = monitor.rcWork;
	window = CreateWindowExA(WS_EX_TOPMOST, "RoxxorTool.QuickMenuWindow", "RoxxorTool", WS_POPUP,
		area.left, area.top, 1, 1, NULL, NULL, GetModuleHandle(NULL), NULL); // on that screen, to get its DPI
	if (window) {
		// Opened with the keyboard, so the focus shows right away
		focused = 0;
		showFocus = true;
		const SIZE size = windowSize(Flyout::getDpi(window));
		SetWindowPos(window, NULL, (area.left + area.right - size.cx) / 2, (area.top + area.bottom - size.cy) / 2,
			size.cx, size.cy, SWP_NOZORDER | SWP_NOACTIVATE);
		Flyout::applyStyle(window);
		ShowWindow(window, SW_SHOW);
		SetForegroundWindow(window);
	}

	Flyout::endPerMonitorDpi(previousContext);
}
