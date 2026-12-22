#include "Precompiled.h"
#include "AdvancedWindow.h"
#include "Flyout.h"
#include "ForegroundWindow.h"
#include "KbdHook.h"
#include "Shortcut.h"

#include <dwmapi.h>
#include <shellapi.h>
#include <windowsx.h>

static const char* REPOSITORY_URL = "https://github.com/Brunni132/roxxortool";

// Sizes are in pixels at 100% scaling
constexpr int PADDING = 16, LINE_HEIGHT = 20, LABEL_WIDTH = 150, CLIENT_WIDTH = 520;
constexpr UINT REFRESH_TIMER = 1, REFRESH_MS = 200; // the debugging info is live

static HWND window;
static RECT linkRect; // where the repository link was drawn
static bool dark;

// A line without a value is a section title, and an empty one a blank line
struct Line {
	std::string label, value;
	bool isLink = false;
};

static int scale(int value, UINT dpi) {
	return MulDiv(value, dpi, USER_DEFAULT_SCREEN_DPI);
}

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

// The modifiers held as Windows sees them, or as RoxxorTool's keyboard hook sees them (what the shortcuts use). They differ
// when a key is stuck on one side, or for a key we eat (e.g. Caps used as a modifier).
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
	return format("%s, class %s%s", toUtf8(title).c_str(), toUtf8(className).c_str(),
		ForegroundWindow::isRemoteDesktop() ? " (remote desktop)" : "");
}

static std::vector<Line> lines() {
	return {
		{ "About" },
		{ "RoxxorTool", buildText() },
		{ "Source code", REPOSITORY_URL, true },
		{ "" },
		{ "Debugging" },
		{ "Admin", isElevated() ? "yes" : "no" },
		{ "Modifiers (Windows)", modifiersHeld(true) },
		{ "Modifiers (seen)", modifiersHeld(false) },
		{ "Last pressed key", lastKey() },
		{ "Foreground window", foregroundWindow() },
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
		const UINT dpi = Flyout::getDpi(hWnd);
		HFONT font = Flyout::createFont(dpi, 1); // a normal window: the system size as is
		HGDIOBJ previousFont = SelectObject(dc, font);
		int top = scale(PADDING, dpi);
		for (const Line& line : lines()) {
			const int bottom = top + scale(LINE_HEIGHT, dpi);
			if (line.value.empty()) {
				// Section title
				drawText(dc, line.label, { scale(PADDING, dpi), top, rect.right - scale(PADDING, dpi), bottom }, accentColor);
			}
			else {
				const RECT label = { scale(PADDING, dpi), top, scale(PADDING + LABEL_WIDTH, dpi), bottom };
				const RECT value = { label.right, top, rect.right - scale(PADDING, dpi), bottom };
				drawText(dc, line.label, label, dimmedColor);
				drawText(dc, line.value, value, line.isLink ? accentColor : textColor);
				if (line.isLink) {
					SIZE size = {};
					GetTextExtentPoint32A(dc, line.value.c_str(), int(line.value.size()), &size); // the link is ASCII
					linkRect = { value.left, top, value.left + size.cx, bottom };
				}
			}
			top = bottom;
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

static bool isOverLink(HWND hWnd) {
	POINT point;
	GetCursorPos(&point);
	ScreenToClient(hWnd, &point);
	return PtInRect(&linkRect, point) != FALSE;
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
		if (LOWORD(lParam) == HTCLIENT && isOverLink(hWnd)) {
			SetCursor(LoadCursor(NULL, IDC_HAND));
			return TRUE;
		}
		break;

	case WM_LBUTTONUP:
		if (isOverLink(hWnd)) {
			// ShellExecute can be slow
			TaskManager::RunLater([] { ShellExecuteA(NULL, "open", REPOSITORY_URL, NULL, NULL, SW_SHOWNORMAL); });
		}
		return 0;

	case WM_KEYDOWN:
		if (wParam == VK_ESCAPE) DestroyWindow(hWnd);
		return 0;

	case WM_GETMINMAXINFO:
		// Resizable horizontally only: the height is what the lines need
		if (!IsIconic(hWnd)) {
			RECT windowRect, clientRect;
			GetWindowRect(hWnd, &windowRect);
			GetClientRect(hWnd, &clientRect);
			MINMAXINFO* info = reinterpret_cast<MINMAXINFO*>(lParam);
			info->ptMinTrackSize.y = info->ptMaxTrackSize.y =
				clientSize(Flyout::getDpi(hWnd)).cy + (windowRect.bottom - windowRect.top) - clientRect.bottom;
		}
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

	static bool registered = false;
	if (!registered) {
		WNDCLASSA windowClass = {};
		windowClass.style = CS_HREDRAW | CS_VREDRAW; // the values are cut to the width
		windowClass.lpfnWndProc = WndProc;
		windowClass.hInstance = GetModuleHandle(NULL);
		windowClass.hCursor = LoadCursor(NULL, IDC_ARROW);
		windowClass.lpszClassName = "RoxxorTool.AdvancedWindow";
		registered = RegisterClassA(&windowClass) != 0;
	}

	// Real pixels, so that it stays sharp on scaled screens
	const DPI_AWARENESS_CONTEXT previousContext = Flyout::beginPerMonitorDpi();

	// Centered on the screen in use
	MONITORINFO monitor = { sizeof(monitor) };
	GetMonitorInfo(MonitorFromWindow(GetForegroundWindow(), MONITOR_DEFAULTTOPRIMARY), &monitor);
	const RECT& area = monitor.rcWork;
	window = CreateWindowExA(0, "RoxxorTool.AdvancedWindow", "RoxxorTool - Advanced", WS_OVERLAPPEDWINDOW & ~WS_MAXIMIZEBOX,
		area.left, area.top, 1, 1, NULL, NULL, GetModuleHandle(NULL), NULL); // on that screen, to get its DPI
	if (window) {
		// The client area gets the wanted size: the frame is what the window has around its (empty) client area
		RECT windowRect, clientRect;
		GetWindowRect(window, &windowRect);
		GetClientRect(window, &clientRect);
		const SIZE client = clientSize(Flyout::getDpi(window));
		const int width = client.cx + (windowRect.right - windowRect.left) - clientRect.right;
		const int height = client.cy + (windowRect.bottom - windowRect.top) - clientRect.bottom;
		SetWindowPos(window, NULL, (area.left + area.right - width) / 2, (area.top + area.bottom - height) / 2,
			width, height, SWP_NOZORDER | SWP_NOACTIVATE);
		applyTheme(window);
		SetTimer(window, REFRESH_TIMER, REFRESH_MS, NULL);
		ShowWindow(window, SW_SHOW);
		SetForegroundWindow(window);
	}

	Flyout::endPerMonitorDpi(previousContext);
}
