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

#define szWindowClass "Brunni.media.volume.6.0.0"
#define szWindowTitle ""

// Sizes are in pixels at 100% scaling
constexpr int horizontalPadding = 32;
constexpr int minimumWidth = 200; // keeps short messages from resizing the window at every change
constexpr int windowHeight = 50;
constexpr int bottomMargin = 48; // above the taskbar, like the Windows 11 volume and brightness flyouts
constexpr DWORD FADE_DURATION_MS = 300; // the animations block, hence the separate UI thread
constexpr int SLIDE_DISTANCE = 50; // how far the window slides while fading in or out

static bool alreadyRegistered = false;
static HWND g_hWnd;
static char text[100];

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
	const COLORREF textColor = Flyout::isDark() ? RGB(255, 255, 255) : RGB(27, 27, 27);
	const UINT format = DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX;
	HFONT font = Flyout::createFont(Ui::getDpi(hWnd));

	if (!Ui::isWindows10OrLater()) {
		HBRUSH brush = CreateSolidBrush(Flyout::isDark() ? RGB(31, 31, 31) : RGB(242, 242, 242));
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
		Flyout::paintBackground(buffer, rect);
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
	const int distance = MulDiv(SLIDE_DISTANCE, Ui::getDpi(hWnd), USER_DEFAULT_SCREEN_DPI);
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
		Flyout::applyStyle(hWnd);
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
	const DPI_AWARENESS_CONTEXT previousContext = Ui::beginPerMonitorDpi();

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
		if (g_hWnd) Flyout::applyStyle(g_hWnd);
	}

	if (g_hWnd) {
		const UINT dpi = Ui::getDpi(g_hWnd);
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

	Ui::endPerMonitorDpi(previousContext);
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
