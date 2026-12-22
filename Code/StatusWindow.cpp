#include "Precompiled.h"
#include "StatusWindow.h"
#include "Flyout.h"

#include <dwmapi.h>
#include <uxtheme.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <memory>
#include <string>

#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "uxtheme.lib")

#define szWindowClass "Brunni.media.volume.6.0.0"
#define szWindowTitle ""

// Sizes are in pixels at 100% scaling
constexpr int horizontalPadding = 32;
constexpr int minimumWidth = 200; // keeps short messages from resizing the window at every change
constexpr int windowHeight = 50;
constexpr int bottomMargin = 48; // above the taskbar, like the Windows 11 volume and brightness flyouts
constexpr DWORD FADE_DURATION_MS = 300; // the animations block, hence the separate UI thread
constexpr int SLIDE_DISTANCE = 50; // how far the window slides while fading in or out
constexpr BYTE LIGHT_TINT_OPACITY = 128; // white over the Windows 11 backdrop in light mode
constexpr BYTE COLOR_TINT_OPACITY = 180; // accent color over the Windows 11 backdrop
constexpr BYTE WIN10_TINT_OPACITY = 204; // Windows 10 gives an untinted blur, so it needs more

static bool alreadyRegistered = false;
static HWND g_hWnd;
static char text[100];
static bool isWindows11, darkTheme, useAccentColor;
static COLORREF accentColor;

// Windows 10 functions, looked up at runtime so that the program still starts on older versions
static const auto pGetDpiForWindow = reinterpret_cast<UINT(WINAPI*)(HWND)>(
	GetProcAddress(GetModuleHandleA("user32.dll"), "GetDpiForWindow"));
static const auto pSetThreadDpiAwarenessContext = reinterpret_cast<DPI_AWARENESS_CONTEXT(WINAPI*)(DPI_AWARENESS_CONTEXT)>(
	GetProcAddress(GetModuleHandleA("user32.dll"), "SetThreadDpiAwarenessContext"));
static const auto pSystemParametersInfoForDpi = reinterpret_cast<BOOL(WINAPI*)(UINT, UINT, PVOID, UINT, UINT)>(
	GetProcAddress(GetModuleHandleA("user32.dll"), "SystemParametersInfoForDpi"));
// Before Windows 10 there's no acrylic, so the window is plain and opaque
static const bool isWindows10OrLater = pSetThreadDpiAwarenessContext != nullptr;

static UINT getDpi(HWND hWnd) {
	if (pGetDpiForWindow) return pGetDpiForWindow(hWnd);
	HDC screen = GetDC(NULL);
	const UINT dpi = GetDeviceCaps(screen, LOGPIXELSY);
	ReleaseDC(NULL, screen);
	return dpi;
}

static const char* PERSONALIZE_KEY ="Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize";

// Flyouts follow the "Windows mode" (taskbar) theme rather than the application one
static bool isSystemThemeDark() {
	DWORD usesLightTheme = 0, size = sizeof(usesLightTheme);
	RegGetValueA(HKEY_CURRENT_USER, PERSONALIZE_KEY,
		"SystemUsesLightTheme", RRF_RT_REG_DWORD, NULL, &usesLightTheme, &size);
	return !usesLightTheme;
}

// "Show accent color on Start and taskbar", which Windows only offers in dark mode
static bool isAccentColorOnTaskbar() {
	DWORD enabled = 0, size = sizeof(enabled);
	RegGetValueA(HKEY_CURRENT_USER, PERSONALIZE_KEY, "ColorPrevalence", RRF_RT_REG_DWORD, NULL, &enabled, &size);
	return enabled != 0;
}

// Shades of the accent color, index 0 to 7: light 3 to 1, accent, dark 1 to 3, complement
static bool readAccentPalette(int index, COLORREF& color) {
	BYTE palette[8 * 4]; // RGBA
	DWORD size = sizeof(palette);
	if (RegGetValueA(HKEY_CURRENT_USER, "Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Accent",
		"AccentPalette", RRF_RT_REG_BINARY, NULL, palette, &size) != ERROR_SUCCESS || size != sizeof(palette)) return false;

	const BYTE* shade = palette + index * 4;
	color = RGB(shade[0], shade[1], shade[2]);
	return true;
}

// The taskbar uses a darker shade of the accent color
static bool readTaskbarAccentColor(COLORREF& color) {
	return readAccentPalette(5, color);
}

// Windows 10 has no public API for acrylic, so this relies on the undocumented one used by its own shell
static void enableWindows10Acrylic(HWND hWnd, COLORREF tint, BYTE alpha) {
	struct AccentPolicy { int state; int flags; DWORD gradientColor; int animationId; };
	struct CompositionAttributeData { int attribute; void* data; SIZE_T size; };
	constexpr int ACCENT_ENABLE_ACRYLICBLURBEHIND = 4, WCA_ACCENT_POLICY = 19;

	using SetWindowCompositionAttributeFn = BOOL(WINAPI*)(HWND, CompositionAttributeData*);
	static const auto setWindowCompositionAttribute = reinterpret_cast<SetWindowCompositionAttributeFn>(
		GetProcAddress(GetModuleHandleA("user32.dll"), "SetWindowCompositionAttribute"));
	if (!setWindowCompositionAttribute) return;

	// The color is in ABGR order
	AccentPolicy policy = { ACCENT_ENABLE_ACRYLICBLURBEHIND, 0, DWORD(alpha) << 24 | tint, 0 };
	CompositionAttributeData data = { WCA_ACCENT_POLICY, &policy, sizeof(policy) };
	setWindowCompositionAttribute(hWnd, &data);
}

// Acrylic background, plus rounded corners on Windows 11, like the system flyouts
static void applyAppearance(HWND hWnd) {
	darkTheme = isSystemThemeDark();
	useAccentColor = darkTheme && isAccentColorOnTaskbar() && readTaskbarAccentColor(accentColor);
	const BOOL useDarkMode = darkTheme;
	DwmSetWindowAttribute(hWnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &useDarkMode, sizeof(useDarkMode));

	const DWM_WINDOW_CORNER_PREFERENCE corners = DWMWCP_ROUND;
	DwmSetWindowAttribute(hWnd, DWMWA_WINDOW_CORNER_PREFERENCE, &corners, sizeof(corners));

	// Only Windows 11 knows this attribute
	const DWM_SYSTEMBACKDROP_TYPE backdrop = DWMSBT_TRANSIENTWINDOW;
	isWindows11 = SUCCEEDED(DwmSetWindowAttribute(hWnd, DWMWA_SYSTEMBACKDROP_TYPE, &backdrop, sizeof(backdrop)));

	if (isWindows11) {
		const MARGINS wholeWindow = { -1, -1, -1, -1 };
		DwmExtendFrameIntoClientArea(hWnd, &wholeWindow);
	}
	else if (isWindows10OrLater) {
		const COLORREF tint = useAccentColor ? accentColor : darkTheme ? RGB(31, 31, 31) : RGB(242, 242, 242);
		enableWindows10Acrylic(hWnd, tint, WIN10_TINT_OPACITY);
	}

	// DWM only renders the backdrop for windows that look active, which ours never is
	SendMessage(hWnd, WM_NCACTIVATE, TRUE, 0);
}

static void paintBackground(HPAINTBUFFER buffer, const RECT& rect) {
	// Windows 11's own light backdrop is rather gray, so whiten it
	const bool lightTint = isWindows11 && !darkTheme;
	if (isWindows11 && (useAccentColor || lightTint)) {
		// Let some of the backdrop show through the color
		const COLORREF tint = lightTint ? RGB(255, 255, 255) : accentColor;
		const BYTE alpha = lightTint ? LIGHT_TINT_OPACITY : COLOR_TINT_OPACITY;
		RGBQUAD* pixels;
		int stride; // in pixels, can be wider than the window
		if (SUCCEEDED(GetBufferedPaintBits(buffer, &pixels, &stride))) {
			const RGBQUAD premultiplied = {
				BYTE(GetBValue(tint) * alpha / 255),
				BYTE(GetGValue(tint) * alpha / 255),
				BYTE(GetRValue(tint) * alpha / 255),
				alpha
			};
			for (int y = 0; y < rect.bottom; y++)
				std::fill_n(pixels + y * stride, rect.right, premultiplied);
		}
	}
	else {
		BufferedPaintClear(buffer, NULL); // fully transparent: the backdrop shows through
	}
}

static void getWideText(WCHAR (&wideText)[numberof(text)]) {
	MultiByteToWideChar(CP_UTF8, 0, text, -1, wideText, numberof(wideText)); // Literals are UTF-8 (/utf-8)
}

// Width of the window needed to display the current text, in real pixels
static int measureWindowWidth(HWND hWnd, UINT dpi) {
	WCHAR wideText[numberof(text)] = L"";
	getWideText(wideText);

	HDC dc = GetDC(hWnd);
	HFONT font = Flyout::createFont(dpi);
	HGDIOBJ previousFont = SelectObject(dc, font);
	SIZE size = {};
	GetTextExtentPoint32W(dc, wideText, (int)wcslen(wideText), &size);
	SelectObject(dc, previousFont);
	DeleteObject(font);
	ReleaseDC(hWnd, dc);

	return std::max<int>(size.cx + 2 * MulDiv(horizontalPadding, dpi, USER_DEFAULT_SCREEN_DPI),
		MulDiv(minimumWidth, dpi, USER_DEFAULT_SCREEN_DPI));
}

static void draw(HWND hWnd, HDC windowDc) {
	RECT rect;
	GetClientRect(hWnd, &rect);
	WCHAR wideText[numberof(text)] = L"";
	getWideText(wideText);
	const COLORREF textColor = darkTheme ? RGB(255, 255, 255) : RGB(27, 27, 27);
	const UINT format = DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX;
	HFONT font = Flyout::createFont(getDpi(hWnd));

	if (!isWindows10OrLater) {
		HBRUSH brush = CreateSolidBrush(darkTheme ? RGB(31, 31, 31) : RGB(242, 242, 242));
		FillRect(windowDc, &rect, brush);
		DeleteObject(brush);
		HGDIOBJ previousFont = SelectObject(windowDc, font);
		SetBkMode(windowDc, TRANSPARENT);
		SetTextColor(windowDc, textColor);
		DrawTextW(windowDc, wideText, -1, &rect, format);
		SelectObject(windowDc, previousFont);
		DeleteObject(font);
		return;
	}

	// Plain GDI doesn't write the alpha channel, so text has to be composited in an off-screen 32-bit buffer
	HDC dc;
	HPAINTBUFFER buffer = BeginBufferedPaint(windowDc, &rect, BPBF_TOPDOWNDIB, NULL, &dc);
	if (buffer) {
		paintBackground(buffer, rect);
		HGDIOBJ previousFont = SelectObject(dc, font);

		HTHEME theme = OpenThemeData(hWnd, L"WINDOW");
		if (theme) {
			DTTOPTS options = { sizeof(options) };
			options.dwFlags = DTT_COMPOSITED | DTT_TEXTCOLOR;
			options.crText = textColor;
			DrawThemeTextEx(theme, dc, 0, 0, wideText, -1, format, &rect, &options);
			CloseThemeData(theme);
		}

		SelectObject(dc, previousFont);
		EndBufferedPaint(buffer, TRUE);
	}
	DeleteObject(font);
}

static void paint(HWND hWnd) {
	PAINTSTRUCT ps;
	draw(hWnd, BeginPaint(hWnd, &ps));
	EndPaint(hWnd, &ps);
}

// Slides the window up into place while fading it in, or down while fading it out, like the Windows volume flyout.
// The window must already be at its final place.
static void animate(HWND hWnd, bool show) {
	RECT rect;
	GetWindowRect(hWnd, &rect);
	const int distance = MulDiv(SLIDE_DISTANCE, getDpi(hWnd), USER_DEFAULT_SCREEN_DPI);
	SetWindowLong(hWnd, GWL_EXSTYLE, GetWindowLong(hWnd, GWL_EXSTYLE) | WS_EX_LAYERED);

	const auto start = std::chrono::steady_clock::now();
	for (bool first = true;; first = false) {
		const double t = (std::min)(1.0, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() / FADE_DURATION_MS);
		// Fraction of the way to fully shown: fast then slowing down when showing, the opposite when hiding
		const double shown = show ? 1 - pow(1 - t, 3) : 1 - pow(t, 3);
		SetLayeredWindowAttributes(hWnd, 0, BYTE(lround(shown * 255)), LWA_ALPHA);
		SetWindowPos(hWnd, NULL, rect.left, rect.top + lround((1 - shown) * distance), 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
		if (first && show) {
			ShowWindow(hWnd, SW_SHOWNOACTIVATE);
			UpdateWindow(hWnd);
		}
		if (t >= 1) break;
		DwmFlush(); // waits for the next frame
	}

	if (show) { // a layered window doesn't get the Windows 11 backdrop
		SetWindowLong(hWnd, GWL_EXSTYLE, GetWindowLong(hWnd, GWL_EXSTYLE) & ~WS_EX_LAYERED);
		RedrawWindow(hWnd, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW | RDW_FRAME);
	}
}

static LRESULT CALLBACK WndProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam) {
	switch (message) {
	case WM_PAINT:
		paint(hWnd);
		break;

	case WM_ERASEBKGND:
		return 1;

	case WM_LBUTTONDOWN: // dismissed at once, without fading
		DestroyWindow(hWnd);
		break;

	case WM_NCACTIVATE:
		return DefWindowProc(hWnd, message, TRUE, lParam);

	case WM_SETTINGCHANGE:
		applyAppearance(hWnd);
		InvalidateRect(hWnd, NULL, FALSE);
		break;

	case WM_TIMER:
		KillTimer(hWnd, 0);
		animate(hWnd, false);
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
static void showMessageInternal(int delayMs) {
	const bool isEmptyMessage = !text[0];

	if (g_hWnd) {
		KillTimer(g_hWnd, 0);
		SetTimer(g_hWnd, 0, delayMs, NULL);
	}
	if (isEmptyMessage) return;

	// Work in real pixels so that the window stays sharp on scaled displays
	const DPI_AWARENESS_CONTEXT previousContext = pSetThreadDpiAwarenessContext ? pSetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2) : NULL;

	const HMONITOR targetMonitor = MonitorFromWindow(GetForegroundWindow(), MONITOR_DEFAULTTOPRIMARY);
	MONITORINFO monitorInfo = { sizeof(monitorInfo) };
	GetMonitorInfo(targetMonitor, &monitorInfo);
	const RECT& monitor = monitorInfo.rcMonitor;
	const RECT& workArea = monitorInfo.rcWork; // without the taskbar

	// Moving a visible window to another monitor before knowing its final size would show it jumping around
	if (g_hWnd && MonitorFromWindow(g_hWnd, MONITOR_DEFAULTTONEAREST) != targetMonitor) {
		DestroyWindow(g_hWnd);
	}

	const bool isNewWindow = !g_hWnd;
	if (isNewWindow) {
		if (!alreadyRegistered)
			MyRegisterClass(GetModuleHandle(NULL));
		alreadyRegistered = true;
		// Never takes the focus away from the application in use, and doesn't appear in Alt+Tab
		g_hWnd = CreateWindowEx(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, szWindowClass, szWindowTitle, WS_POPUP,
			monitor.left, monitor.top, 1, 1, NULL, NULL, GetModuleHandle(NULL), 0); // hidden for now
		if (g_hWnd) applyAppearance(g_hWnd);
	}

	if (g_hWnd) {
		const UINT dpi = getDpi(g_hWnd);
		const int realWidth = measureWindowWidth(g_hWnd, dpi);
		const int realHeight = MulDiv(windowHeight, dpi, USER_DEFAULT_SCREEN_DPI);
		SetWindowPos(g_hWnd, HWND_TOPMOST,
			(monitor.right + monitor.left - realWidth) / 2,
			workArea.bottom - realHeight - MulDiv(bottomMargin, dpi, USER_DEFAULT_SCREEN_DPI),
			realWidth, realHeight, SWP_NOACTIVATE);

		if (isNewWindow) {
			animate(g_hWnd, true);
			SetTimer(g_hWnd, 0, delayMs, NULL);
		}
		InvalidateRect(g_hWnd, NULL, FALSE);
		UpdateWindow(g_hWnd);
	}

	if (previousContext) pSetThreadDpiAwarenessContext(previousContext);
}

// The window lives on its own thread, so that animating it never delays the keyboard and mouse hooks
struct Request {
	std::string message;
	int delayMs;
};

static DWORD WINAPI uiThread(LPVOID queueReadyEvent) {
	MSG msg;
	PeekMessage(&msg, NULL, WM_USER, WM_USER, PM_NOREMOVE); // creates the message queue
	SetEvent(queueReadyEvent);

	while (GetMessage(&msg, NULL, 0, 0) > 0) {
		if (!msg.hwnd && msg.message == WM_APP) {
			const std::unique_ptr<Request> request(reinterpret_cast<Request*>(msg.lParam));
			strcpy_s(text, request->message.c_str());
			showMessageInternal(request->delayMs);
		}
		else DispatchMessage(&msg);
	}
	return 0;
}

static DWORD startUiThread() {
	const HANDLE queueReady = CreateEvent(NULL, FALSE, FALSE, NULL);
	DWORD threadId = 0;
	CloseHandle(CreateThread(NULL, 0, uiThread, queueReady, 0, &threadId));
	WaitForSingleObject(queueReady, INFINITE);
	CloseHandle(queueReady);
	return threadId;
}

// Can be called from any thread
static void post(const char* message, int delayMs) {
	static const DWORD uiThreadId = startUiThread();
	auto request = std::make_unique<Request>(Request{ message, delayMs });
	if (PostThreadMessage(uiThreadId, WM_APP, 0, reinterpret_cast<LPARAM>(request.get()))) request.release();
}

void StatusWindow::showBrightness(int brightnessLevel) {
	char message[sizeof(text)];
	sprintf_s(message, "Brightness: %d", brightnessLevel);
	post(message, 2000);
}

void StatusWindow::showVolume(bool logarithmic, double volumeLevel) {
	char message[sizeof(text)];
	if (logarithmic) {
		// Int vs double
		if (volumeLevel - floor(volumeLevel) < DBL_EPSILON)
			sprintf_s(message, "Volume: %d dB", (int)volumeLevel);
		else
			sprintf_s(message, "Volume: %.1f dB", volumeLevel);
	}
	else {
		sprintf_s(message, "Volume: %d %%", (int)round(volumeLevel));
	}
	post(message, 2000);
}

void StatusWindow::ShowBlocked() {
	post("CapsLock on; ignoring keystroke", 1000);
}

void StatusWindow::showCapsLock(bool enabled) {
	post(enabled ? "CAPS LOCK ON" : "Caps lock off", 1000);
}

void StatusWindow::showMessage(const char *message, int timeToLeaveOpen) {
	post(message, timeToLeaveOpen);
}

// The same look for other windows
void Flyout::applyStyle(HWND hWnd) {
	applyAppearance(hWnd);
}

void Flyout::paintBackground(HPAINTBUFFER buffer, const RECT& rect) {
	::paintBackground(buffer, rect);
}

// The system's UI font (the one of message boxes), at the window's DPI. It follows the text size accessibility setting.
HFONT Flyout::createFont(UINT dpi, double scale) {
	NONCLIENTMETRICSW metrics = { sizeof(metrics) };
	if (pSystemParametersInfoForDpi) {
		pSystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0, dpi);
	}
	else {
		// Given at the system DPI before Windows 10
		SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0);
		HDC screen = GetDC(NULL);
		const int systemDpi = GetDeviceCaps(screen, LOGPIXELSY);
		ReleaseDC(NULL, screen);
		metrics.lfMessageFont.lfHeight = MulDiv(metrics.lfMessageFont.lfHeight, dpi, systemDpi);
	}
	metrics.lfMessageFont.lfHeight = lround(metrics.lfMessageFont.lfHeight * scale);
	metrics.lfMessageFont.lfQuality = CLEARTYPE_QUALITY;
	return CreateFontIndirectW(&metrics.lfMessageFont);
}

UINT Flyout::getDpi(HWND hWnd) {
	return ::getDpi(hWnd);
}

DPI_AWARENESS_CONTEXT Flyout::beginPerMonitorDpi() {
	return pSetThreadDpiAwarenessContext ? pSetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2) : NULL;
}

void Flyout::endPerMonitorDpi(DPI_AWARENESS_CONTEXT previous) {
	if (previous) pSetThreadDpiAwarenessContext(previous);
}

bool Flyout::isDark() {
	return darkTheme;
}

COLORREF Flyout::accentColor() {
	// Windows uses a lighter shade on dark backgrounds
	COLORREF color = RGB(0, 120, 212);
	readAccentPalette(darkTheme ? 1 : 4, color);
	return color;
}

void Flyout::drawText(HWND hWnd, HDC dc, const char* text, RECT rect, UINT format, bool dimmed, COLORREF color) {
	WCHAR wideText[256];
	MultiByteToWideChar(CP_UTF8, 0, text, -1, wideText, numberof(wideText));
	HTHEME theme = OpenThemeData(hWnd, L"WINDOW");
	if (!theme) return;
	DTTOPTS options = { sizeof(options) };
	options.dwFlags = DTT_COMPOSITED | DTT_TEXTCOLOR;
	options.crText = color != CLR_INVALID ? color
		: dimmed ? (darkTheme ? RGB(120, 120, 120) : RGB(160, 160, 160)) : darkTheme ? RGB(255, 255, 255) : RGB(27, 27, 27);
	DrawThemeTextEx(theme, dc, 0, 0, wideText, -1, format, &rect, &options);
	CloseThemeData(theme);
}

// Antialiased rounded rectangle, blended over the premultiplied pixels (GDI shapes would stay transparent on the backdrop)
void Flyout::fillRoundRect(RGBQUAD* pixels, int stride, const RECT& clip,
	double left, double top, double right, double bottom, double radius, COLORREF color, BYTE opacity, double outline) {
	const double centerX = (left + right) / 2, centerY = (top + bottom) / 2;
	const double innerHalfWidth = (right - left) / 2 - radius, innerHalfHeight = (bottom - top) / 2 - radius;
	const int fromY = (std::max)(int(floor(top)), int(clip.top)), toY = (std::min)(int(ceil(bottom)), int(clip.bottom));
	const int fromX = (std::max)(int(floor(left)), int(clip.left)), toX = (std::min)(int(ceil(right)), int(clip.right));
	for (int y = fromY; y < toY; y++) {
		for (int x = fromX; x < toX; x++) {
			// Signed distance from the pixel center to the edge
			const double dx = fabs(x + 0.5 - centerX) - innerHalfWidth, dy = fabs(y + 0.5 - centerY) - innerHalfHeight;
			const double distance = hypot((std::max)(dx, 0.0), (std::max)(dy, 0.0)) + (std::min)((std::max)(dx, dy), 0.0) - radius;
			// An outline is the shape minus the same shape shrunk by its thickness
			const double coverage = std::clamp(0.5 - distance, 0.0, 1.0) - (outline > 0 ? std::clamp(0.5 - distance - outline, 0.0, 1.0) : 0);
			const double alpha = coverage * opacity / 255;
			if (alpha <= 0) continue;
			RGBQUAD& pixel = pixels[y * stride + x];
			pixel.rgbRed = BYTE(GetRValue(color) * alpha + pixel.rgbRed * (1 - alpha) + 0.5);
			pixel.rgbGreen = BYTE(GetGValue(color) * alpha + pixel.rgbGreen * (1 - alpha) + 0.5);
			pixel.rgbBlue = BYTE(GetBValue(color) * alpha + pixel.rgbBlue * (1 - alpha) + 0.5);
			pixel.rgbReserved = BYTE(255 * alpha + pixel.rgbReserved * (1 - alpha) + 0.5);
		}
	}
}
