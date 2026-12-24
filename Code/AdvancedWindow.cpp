#include "Precompiled.h"
#include "AdvancedWindow.h"
#include "UiCommon.h"
#include "ForegroundWindow.h"
#include "KbdHook.h"
#include "Shortcut.h"

#include <dwmapi.h>
#include <shellapi.h>
#include <windowsx.h>

static const char* REPOSITORY_URL = "https://github.com/Brunni132/roxxortool";

// Sizes are in pixels at 100% scaling
constexpr int PADDING = 16, LINE_HEIGHT = 20, LABEL_WIDTH = 130, CLIENT_WIDTH = 520;
constexpr UINT REFRESH_TIMER = 1, REFRESH_MS = 200; // the debugging info is live
constexpr BYTE PINNED_OPACITY = 224;
static const char* PIN_TEXT = "Pin";

using Ui::scale;

static HWND window;
static RECT linkRect; // where the repository link was drawn
static RECT pinButtonRect; // where the pin button was drawn, empty once pinned
static bool dark;
// Keyboard focus on the pin button, as in the quick menu: Tab shows it, Enter or Space pins, a click hides it
static bool showFocus;

// An empty line is a blank line
struct Line {
	std::string label, value;
	bool isLink = false;
};

static std::string toUtf8(const WCHAR* text) {
	char result[512];
	WideCharToMultiByte(CP_UTF8, 0, text, -1, result, sizeof(result), NULL, NULL);
	return result;
}

static std::string format(const char* pattern, ...) {
	char result[256];
	va_list args;
	va_start(args, pattern);
	vsprintf_s(result, pattern, args);
	va_end(args);
	return result;
}

static std::string buildText() {
#if defined(_M_ARM64)
	const char* architecture = "ARM64";
#elif defined(_M_X64)
	const char* architecture = "x64";
#else
	const char* architecture = "x86";
#endif
#ifdef _DEBUG
	const char* configuration = "Debug";
#else
	const char* configuration = "Release";
#endif
	return format("Built on %s at %s, %s %s", __DATE__, __TIME__, architecture, configuration);
}

static bool isElevated() {
	HANDLE token;
	TOKEN_ELEVATION elevation = {};
	DWORD size;
	if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return false;
	GetTokenInformation(token, TokenElevation, &elevation, sizeof(elevation), &size);
	CloseHandle(token);
	return elevation.TokenIsElevated != 0;
}

// The modifiers held as Windows sees them, or as RoxxorTool's keyboard hook sees them (what the shortcuts use)
static std::string modifiersHeld(bool asWindowsSeesThem) {
	static const char* names[] = { "LCtrl", "RCtrl", "LWin", "RWin", "LShift", "RShift", "LAlt", "RAlt", "Caps" };
	static_assert(numberof(names) == numberof(ModifierState::keys), "one name per tracked key");
	std::string text;
	for (int i = 0; i < numberof(names); i++) {
		const BYTE vkCode = ModifierState::keys[i];
		// GetAsyncKeyState, as GetKeyState only follows the keys of the window that has the focus
		const bool down = asWindowsSeesThem ? GetAsyncKeyState(vkCode) < 0 : KbdHook::modifiers().isDown(vkCode);
		if (down) text += (text.empty() ? "" : ", ") + std::string(names[i]);
	}
	return text.empty() ? "none" : text;
}

// Both views only when they differ: a key stuck on one side, or a key we eat (e.g. Caps used as a modifier)
static std::string modifiers() {
	const std::string seen = modifiersHeld(false), windows = modifiersHeld(true);
	return seen == windows ? seen : "seen: " + seen + "  ·  Windows: " + windows;
}

static std::string lastKey() {
	Key key;
	key.vkCode = KbdHook::lastKeyPress();
	return key.vkCode ? key.toString() : "none yet";
}

static std::string foregroundWindow() {
	const HWND hWnd = GetForegroundWindow();
	if (!hWnd) return "none";
	WCHAR title[128] = L"", className[128] = L"";
	GetWindowTextW(hWnd, title, numberof(title));
	GetClassNameW(hWnd, className, numberof(className));
	return format("%s, class %s", toUtf8(title).c_str(), toUtf8(className).c_str());
}

static std::vector<Line> lines() {
	return {
		// Remote desktop is the state the shortcuts go by, which skips some windows (e.g. the Alt+Tab switcher): it can
		// differ from the foreground window
		{ "Status", format("Elevated: %s  ·  In remote desktop app: %s", isElevated() ? "yes" : "no",
			ForegroundWindow::isRemoteDesktop() ? "yes" : "no") },
		{ "Modifiers held", modifiers() },
		{ "Last pressed key", lastKey() },
		{ "Foreground window", foregroundWindow() },
		{ "" },
		{ "RoxxorTool", buildText() },
		{ "Source code", REPOSITORY_URL, true },
	};
}

static SIZE clientSize(UINT dpi) {
	return { scale(CLIENT_WIDTH, dpi), scale(2 * PADDING + int(lines().size()) * LINE_HEIGHT, dpi) };
}

static void drawText(HDC dc, const std::string& text, RECT rect, COLORREF color) {
	const int length = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, NULL, 0);
	std::vector<WCHAR> wide(length);
	MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, wide.data(), length);
	SetTextColor(dc, color);
	DrawTextW(dc, wide.data(), -1, &rect, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
}

// Opaque, unlike the flyouts: text drawn over a material can't use ClearType
static void paint(HWND hWnd) {
	PAINTSTRUCT ps;
	HDC windowDc = BeginPaint(hWnd, &ps);
	RECT rect;
	GetClientRect(hWnd, &rect);
	HDC dc;
	HPAINTBUFFER buffer = BeginBufferedPaint(windowDc, &rect, BPBF_COMPATIBLEBITMAP, NULL, &dc); // no flicker on refresh
	if (buffer) {
		const COLORREF textColor = dark ? RGB(255, 255, 255) : RGB(27, 27, 27), dimmedColor = dark ? RGB(160, 160, 160) : RGB(96, 96, 96);
		const COLORREF accentColor = dark ? RGB(96, 205, 255) : RGB(0, 95, 184);
		HBRUSH background = CreateSolidBrush(dark ? RGB(32, 32, 32) : RGB(243, 243, 243));
		FillRect(dc, &rect, background);
		DeleteObject(background);
		SetBkMode(dc, TRANSPARENT);
		const UINT dpi = GetDpiForWindow(hWnd);
		HFONT font = Ui::createSystemFont(dpi);
		HGDIOBJ previousFont = SelectObject(dc, font);
		int top = scale(PADDING, dpi);
		const int left = scale(PADDING, dpi), right = rect.right - scale(PADDING, dpi);

		// The pin button, at the right of the first line. It goes away once pinned (the window is then layered).
		pinButtonRect = {};
		if (!(GetWindowLong(hWnd, GWL_EXSTYLE) & WS_EX_LAYERED)) {
			SIZE size = {};
			GetTextExtentPoint32A(dc, PIN_TEXT, int(strlen(PIN_TEXT)), &size);
			pinButtonRect = { right - size.cx - scale(16, dpi), top - scale(2, dpi), right, top + scale(LINE_HEIGHT + 2, dpi) };
			HBRUSH fill = CreateSolidBrush(dark ? RGB(45, 45, 45) : RGB(251, 251, 251));
			HPEN border = CreatePen(PS_SOLID, 1, dark ? RGB(64, 64, 64) : RGB(222, 222, 222));
			HGDIOBJ previousBrush = SelectObject(dc, fill), previousPen = SelectObject(dc, border);
			RoundRect(dc, pinButtonRect.left, pinButtonRect.top, pinButtonRect.right, pinButtonRect.bottom, scale(8, dpi), scale(8, dpi));
			SelectObject(dc, previousBrush);
			SelectObject(dc, previousPen);
			DeleteObject(fill);
			DeleteObject(border);
			SetTextColor(dc, textColor);
			DrawTextA(dc, PIN_TEXT, -1, &pinButtonRect, DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_NOPREFIX);
		}

		for (const Line& line : lines()) {
			const int bottom = top + scale(LINE_HEIGHT, dpi);
			const RECT label = { left, top, left + scale(LABEL_WIDTH, dpi), bottom };
			// The first line makes room for the pin button
			const bool besideButton = pinButtonRect.right && top == scale(PADDING, dpi);
			const RECT value = { label.right, top, besideButton ? pinButtonRect.left - scale(8, dpi) : right, bottom };
			drawText(dc, line.label, label, dimmedColor);
			drawText(dc, line.value, value, line.isLink ? accentColor : textColor);
			if (line.isLink) {
				SIZE size = {};
				GetTextExtentPoint32A(dc, line.value.c_str(), int(line.value.size()), &size); // the link is ASCII
				linkRect = { value.left, top, value.left + size.cx, bottom };
			}
			top = bottom;
		}
		if (showFocus && pinButtonRect.right) {
			RECT ring = pinButtonRect;
			InflateRect(&ring, scale(3, dpi), scale(3, dpi));
			HPEN pen = CreatePen(PS_INSIDEFRAME, scale(2, dpi), textColor);
			HGDIOBJ previousBrush = SelectObject(dc, GetStockObject(NULL_BRUSH)), previousPen = SelectObject(dc, pen);
			RoundRect(dc, ring.left, ring.top, ring.right, ring.bottom, scale(12, dpi), scale(12, dpi));
			SelectObject(dc, previousBrush);
			SelectObject(dc, previousPen);
			DeleteObject(pen);
		}
		SelectObject(dc, previousFont);
		DeleteObject(font);
		EndBufferedPaint(buffer, TRUE);
	}
	EndPaint(hWnd, &ps);
}

// Follows the theme of the apps (Settings > Personalization > Colors), for the title bar too
static void applyTheme(HWND hWnd) {
	DWORD light = 1, size = sizeof(light);
	RegGetValueA(HKEY_CURRENT_USER, "Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", "AppsUseLightTheme",
		RRF_RT_REG_DWORD, NULL, &light, &size);
	dark = !light;
	const BOOL useDarkMode = dark;
	DwmSetWindowAttribute(hWnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &useDarkMode, sizeof(useDarkMode));
}

static bool isOver(HWND hWnd, const RECT& rect) {
	POINT point;
	GetCursorPos(&point);
	ScreenToClient(hWnd, &point);
	return PtInRect(&rect, point) != FALSE;
}

// Always on top and partly transparent, until the window is closed
static void pin(HWND hWnd) {
	SetWindowLong(hWnd, GWL_EXSTYLE, GetWindowLong(hWnd, GWL_EXSTYLE) | WS_EX_LAYERED);
	SetLayeredWindowAttributes(hWnd, 0, PINNED_OPACITY, LWA_ALPHA);
	SetWindowPos(hWnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
	showFocus = false; // the button is gone
	InvalidateRect(hWnd, NULL, FALSE);
}

static LRESULT CALLBACK WndProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam) {
	switch (message) {
	case WM_PAINT:
		paint(hWnd);
		return 0;

	case WM_ERASEBKGND:
		return 1;

	case WM_TIMER:
		InvalidateRect(hWnd, NULL, FALSE);
		return 0;

	case WM_SETCURSOR:
		if (LOWORD(lParam) == HTCLIENT && isOver(hWnd, linkRect)) {
			SetCursor(LoadCursor(NULL, IDC_HAND));
			return TRUE;
		}
		break;

	case WM_LBUTTONUP:
		showFocus = false;
		if (isOver(hWnd, pinButtonRect)) pin(hWnd);
		else if (isOver(hWnd, linkRect)) {
			// ShellExecute can be slow
			TaskManager::RunLater([] { ShellExecuteA(NULL, "open", REPOSITORY_URL, NULL, NULL, SW_SHOWNORMAL); });
		}
		InvalidateRect(hWnd, NULL, FALSE);
		return 0;

	case WM_KEYDOWN:
		if (wParam == VK_ESCAPE) DestroyWindow(hWnd);
		else if (wParam == VK_TAB && pinButtonRect.right) {
			showFocus = true;
			InvalidateRect(hWnd, NULL, FALSE);
		}
		else if ((wParam == VK_RETURN || wParam == VK_SPACE) && showFocus) pin(hWnd);
		return 0;

	case WM_DPICHANGED: {
		const RECT* suggested = reinterpret_cast<RECT*>(lParam);
		SetWindowPos(hWnd, NULL, suggested->left, suggested->top, suggested->right - suggested->left, suggested->bottom - suggested->top,
			SWP_NOZORDER | SWP_NOACTIVATE);
		InvalidateRect(hWnd, NULL, FALSE);
		return 0;
	}

	case WM_SETTINGCHANGE:
		applyTheme(hWnd);
		InvalidateRect(hWnd, NULL, FALSE);
		return 0;

	case WM_DESTROY:
		KillTimer(hWnd, REFRESH_TIMER);
		window = NULL;
		return 0;
	}
	return DefWindowProc(hWnd, message, wParam, lParam);
}

void AdvancedWindow::show() {
	if (window) {
		if (IsIconic(window)) ShowWindow(window, SW_RESTORE);
		SetForegroundWindow(window);
		return;
	}

	showFocus = false; // until Tab is pressed
	window = Ui::createCentered(Ui::registerClass("RoxxorTool.AdvancedWindow", WndProc, CS_HREDRAW | CS_VREDRAW), // the values are cut to the width
		"RoxxorTool - Advanced", WS_OVERLAPPEDWINDOW & ~WS_MAXIMIZEBOX, 0, clientSize);
	if (window) {
		applyTheme(window);
		SetTimer(window, REFRESH_TIMER, REFRESH_MS, NULL);
		ShowWindow(window, SW_SHOW);
		SetForegroundWindow(window);
	}
}
