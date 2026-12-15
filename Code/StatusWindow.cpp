#include "Precompiled.h"
#include "StatusWindow.h"

#include <dwmapi.h>
#include <uxtheme.h>

#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "uxtheme.lib")

#define szWindowClass "Brunni.media.volume.6.0.0"
#define szWindowTitle ""

// Sizes are in pixels at 100% scaling
constexpr int fontSize = 14;

static bool alreadyRegistered = false;
static HWND g_hWnd;
static char text[100];
static int windowWidth, windowHeight;
static bool hasBackdrop, darkTheme;

// Flyouts follow the "Windows mode" (taskbar) theme rather than the application one
static bool isSystemThemeDark() {
	DWORD usesLightTheme = 0, size = sizeof(usesLightTheme);
	RegGetValueA(HKEY_CURRENT_USER, "Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
		"SystemUsesLightTheme", RRF_RT_REG_DWORD, NULL, &usesLightTheme, &size);
	return !usesLightTheme;
}

// Acrylic background and rounded corners, like the Windows 11 flyouts
static void applyAppearance(HWND hWnd) {
	darkTheme = isSystemThemeDark();
	const BOOL useDarkMode = darkTheme;
	DwmSetWindowAttribute(hWnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &useDarkMode, sizeof(useDarkMode));

	const DWM_WINDOW_CORNER_PREFERENCE corners = DWMWCP_ROUND;
	DwmSetWindowAttribute(hWnd, DWMWA_WINDOW_CORNER_PREFERENCE, &corners, sizeof(corners));

	const MARGINS wholeWindow = { -1, -1, -1, -1 };
	DwmExtendFrameIntoClientArea(hWnd, &wholeWindow);

	// Fails before Windows 11 22H2, in which case we paint an opaque background ourselves
	const DWM_SYSTEMBACKDROP_TYPE backdrop = DWMSBT_TRANSIENTWINDOW;
	hasBackdrop = SUCCEEDED(DwmSetWindowAttribute(hWnd, DWMWA_SYSTEMBACKDROP_TYPE, &backdrop, sizeof(backdrop)));

	// DWM only renders the backdrop for windows that look active, which ours never is
	SendMessage(hWnd, WM_NCACTIVATE, TRUE, 0);
}

static void paint(HWND hWnd) {
	PAINTSTRUCT ps;
	HDC windowDc = BeginPaint(hWnd, &ps);
	RECT rect;
	GetClientRect(hWnd, &rect);

	// Plain GDI doesn't write the alpha channel, so text has to be composited in an off-screen 32-bit buffer
	HDC dc;
	HPAINTBUFFER buffer = BeginBufferedPaint(windowDc, &rect, BPBF_TOPDOWNDIB, NULL, &dc);
	if (buffer) {
		if (hasBackdrop) {
			BufferedPaintClear(buffer, NULL); // fully transparent: the backdrop shows through
		}
		else {
			HBRUSH background = CreateSolidBrush(darkTheme ? RGB(44, 44, 44) : RGB(243, 243, 243));
			FillRect(dc, &rect, background);
			DeleteObject(background);
			BufferedPaintSetAlpha(buffer, NULL, 255);
		}

		HFONT font = CreateFontW(-MulDiv(fontSize, GetDpiForWindow(hWnd), USER_DEFAULT_SCREEN_DPI), 0, 0, 0, FW_NORMAL,
			FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
			DEFAULT_PITCH, L"Segoe UI Variable Text");
		HGDIOBJ previousFont = SelectObject(dc, font);

		WCHAR wideText[numberof(text)] = L"";
		MultiByteToWideChar(CP_ACP, 0, text, -1, wideText, numberof(wideText));

		HTHEME theme = OpenThemeData(hWnd, L"WINDOW");
		if (theme) {
			DTTOPTS options = { sizeof(options) };
			options.dwFlags = DTT_COMPOSITED | DTT_TEXTCOLOR;
			options.crText = darkTheme ? RGB(255, 255, 255) : RGB(27, 27, 27);
			DrawThemeTextEx(theme, dc, 0, 0, wideText, -1, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX, &rect, &options);
			CloseThemeData(theme);
		}

		SelectObject(dc, previousFont);
		DeleteObject(font);
		EndBufferedPaint(buffer, TRUE);
	}
	EndPaint(hWnd, &ps);
}

static LRESULT CALLBACK WndProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam) {
	switch (message) {
	case WM_PAINT:
		paint(hWnd);
		break;

	case WM_ERASEBKGND:
		return 1;

	case WM_NCACTIVATE:
		return DefWindowProc(hWnd, message, TRUE, lParam);

	case WM_SETTINGCHANGE:
		applyAppearance(hWnd);
		InvalidateRect(hWnd, NULL, FALSE);
		break;

	case WM_TIMER:
		DestroyWindow(hWnd);
		break;

	case WM_DESTROY:
		g_hWnd = NULL;
		break;

	default:
		return DefWindowProc(hWnd, message, wParam, lParam);
	}
	return 0;
}

static ATOM MyRegisterClass(HINSTANCE hInstance)
{
	WNDCLASSEX wcex;

	wcex.cbSize = sizeof(WNDCLASSEX);

	wcex.style			= CS_HREDRAW | CS_VREDRAW;
	wcex.lpfnWndProc	= (WNDPROC)WndProc;
	wcex.cbClsExtra		= 0;
	wcex.cbWndExtra		= 0;
	wcex.hInstance		= hInstance;
	wcex.hIcon			= NULL;
	wcex.hCursor		= LoadCursor(NULL, IDC_ARROW);
	wcex.hbrBackground	= NULL;
	wcex.lpszMenuName	= NULL;
	wcex.lpszClassName	= szWindowClass;
	wcex.hIconSm		= NULL;

	return RegisterClassEx(&wcex);
}

// Needs the text variable to be set to the message text to show
// If the text is an empty string, the window is hidden if active / nothing is shown
// A width of 0 covers the whole monitor
static void showMessageInternal(int delayMs, int width = 200, int height = 50) {
	const bool isEmptyMessage = !text[0];

	if (g_hWnd && (windowWidth != width || windowHeight != height)) {
		KillTimer(g_hWnd, 0);
		DestroyWindow(g_hWnd);
	}

	windowWidth = width, windowHeight = height;
	if (g_hWnd) {
		KillTimer(g_hWnd, 0);
		SetTimer(g_hWnd, 0, delayMs, NULL);
	}
	if (isEmptyMessage) return;

	// Work in real pixels so that the window stays sharp on scaled displays
	const DPI_AWARENESS_CONTEXT previousContext = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

	MONITORINFO monitorInfo = { sizeof(monitorInfo) };
	GetMonitorInfo(MonitorFromWindow(GetForegroundWindow(), MONITOR_DEFAULTTOPRIMARY), &monitorInfo);
	const RECT& monitor = monitorInfo.rcMonitor;

	const bool isNewWindow = !g_hWnd;
	if (isNewWindow) {
		if (!alreadyRegistered)
			MyRegisterClass(GetModuleHandle(NULL));
		alreadyRegistered = true;
		// Never takes the focus away from the application in use, and doesn't appear in Alt+Tab
		g_hWnd = CreateWindowEx(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, szWindowClass, szWindowTitle, WS_POPUP,
			monitor.left, monitor.top, 0, 0, NULL, NULL, GetModuleHandle(NULL), 0);
	}

	if (g_hWnd) {
		// Move to the target monitor first, to know which scaling applies there
		SetWindowPos(g_hWnd, HWND_TOPMOST, monitor.left, monitor.top, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
		const UINT dpi = GetDpiForWindow(g_hWnd);
		const int realWidth = width ? MulDiv(width, dpi, USER_DEFAULT_SCREEN_DPI) : monitor.right - monitor.left;
		const int realHeight = width ? MulDiv(height, dpi, USER_DEFAULT_SCREEN_DPI) : monitor.bottom - monitor.top;
		SetWindowPos(g_hWnd, HWND_TOPMOST,
			(monitor.right + monitor.left - realWidth) / 2,
			(monitor.bottom + monitor.top - realHeight) / 2,
			realWidth, realHeight, SWP_NOACTIVATE);

		if (isNewWindow) {
			applyAppearance(g_hWnd);
			ShowWindow(g_hWnd, SW_SHOWNOACTIVATE);
			SetTimer(g_hWnd, 0, delayMs, NULL);
		}
		InvalidateRect(g_hWnd, NULL, FALSE);
		UpdateWindow(g_hWnd);
	}

	SetThreadDpiAwarenessContext(previousContext);
}

void StatusWindow::showPgControlsBlocked(bool blocked) {
	strcpy_s(text, blocked ? "PgUp/PgDown/Home/End blocked: use CapsLock + arrows only" : "PgUp/PgDown/Home/End restored");
	showMessageInternal(2000, 450);
}

void StatusWindow::showBrightness(int brightnessLevel) {
	sprintf_s(text, "Brightness: %d", brightnessLevel);
	showMessageInternal(2000);
}

void StatusWindow::showVolume(bool logarithmic, double volumeLevel) {
	if (logarithmic) {
		// Int vs double
		if (volumeLevel - floor(volumeLevel) < DBL_EPSILON)
			sprintf_s(text, "Volume: %d dB", (int)volumeLevel);
		else
			sprintf_s(text, "Volume: %.1f dB", volumeLevel);
	}
	else {
		sprintf_s(text, "Volume: %d %%", (int)round(volumeLevel));
	}
	showMessageInternal(2000);
}

void StatusWindow::ShowBlocked() {
	strcpy_s(text, "CapsLock set; ignoring keystroke");
	showMessageInternal(2000, 0, 0);
}

void StatusWindow::showMessage(const char *message, int timeToLeaveOpen) {
	strcpy_s(text, message);
	showMessageInternal(timeToLeaveOpen);
}

void StatusWindow::hideMessage() {
	showMessage("", 0);
}
