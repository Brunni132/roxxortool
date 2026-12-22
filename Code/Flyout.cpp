#include "Precompiled.h"
#include "Flyout.h"

#include <dwmapi.h>
#include <uxtheme.h>
#include <algorithm>
#include <cmath>

#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "uxtheme.lib")

constexpr BYTE LIGHT_TINT_OPACITY = 128; // white over the Windows 11 backdrop in light mode
constexpr BYTE COLOR_TINT_OPACITY = 180; // accent color over the Windows 11 backdrop
constexpr BYTE WIN10_TINT_OPACITY = 204; // Windows 10 gives an untinted blur, so it needs more

// Read again by applyStyle, at the creation of a flyout and when the settings change
static bool isWindows11, darkTheme, useAccentColor;
static COLORREF taskbarAccentColor;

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
void Flyout::applyStyle(HWND hWnd) {
	darkTheme = isSystemThemeDark();
	useAccentColor = darkTheme && isAccentColorOnTaskbar() && readTaskbarAccentColor(taskbarAccentColor);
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
	else {
		const COLORREF tint = useAccentColor ? taskbarAccentColor : darkTheme ? RGB(31, 31, 31) : RGB(242, 242, 242);
		enableWindows10Acrylic(hWnd, tint, WIN10_TINT_OPACITY);
	}

	// DWM only renders the backdrop for windows that look active, which ours never is
	SendMessage(hWnd, WM_NCACTIVATE, TRUE, 0);
}

static void paintBackground(HPAINTBUFFER buffer, RGBQUAD* pixels, int stride, const RECT& rect) {
	// Windows 11's own light backdrop is rather gray, so whiten it
	const bool lightTint = isWindows11 && !darkTheme;
	if (isWindows11 && (useAccentColor || lightTint)) {
		// Let some of the backdrop show through the color
		const COLORREF tint = lightTint ? RGB(255, 255, 255) : taskbarAccentColor;
		const BYTE alpha = lightTint ? LIGHT_TINT_OPACITY : COLOR_TINT_OPACITY;
		const RGBQUAD premultiplied = {
			BYTE(GetBValue(tint) * alpha / 255),
			BYTE(GetGValue(tint) * alpha / 255),
			BYTE(GetRValue(tint) * alpha / 255),
			alpha
		};
		for (int y = 0; y < rect.bottom; y++)
			std::fill_n(pixels + y * stride, rect.right, premultiplied);
	}
	else {
		BufferedPaintClear(buffer, NULL); // fully transparent: the backdrop shows through
	}
}

bool Flyout::isDark() {
	return darkTheme;
}

HWND Flyout::create(const char* className, const char* title, WNDPROC wndProc, SIZE (*size)(UINT dpi)) {
	HWND hWnd = Ui::createCentered(Ui::registerClass(className, wndProc), title, WS_POPUP, WS_EX_TOPMOST, size);
	if (!hWnd) return NULL;
	SetWindowLongPtr(hWnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(size)); // for WM_DPICHANGED
	applyStyle(hWnd);
	ShowWindow(hWnd, SW_SHOW);
	SetForegroundWindow(hWnd);
	return hWnd;
}

LRESULT Flyout::defWindowProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam) {
	switch (message) {
	case WM_ERASEBKGND:
		return 1;

	case WM_ACTIVATE:
		if (LOWORD(wParam) == WA_INACTIVE) PostMessage(hWnd, WM_CLOSE, 0, 0);
		return 0;

	case WM_DPICHANGED:
		if (const auto size = reinterpret_cast<SIZE(*)(UINT)>(GetWindowLongPtr(hWnd, GWLP_USERDATA))) {
			const RECT* suggested = reinterpret_cast<RECT*>(lParam);
			const SIZE newSize = size(LOWORD(wParam));
			SetWindowPos(hWnd, NULL, suggested->left, suggested->top, newSize.cx, newSize.cy, SWP_NOZORDER | SWP_NOACTIVATE);
			InvalidateRect(hWnd, NULL, FALSE);
			return 0;
		}
		break;

	case WM_SETTINGCHANGE:
		applyStyle(hWnd);
		InvalidateRect(hWnd, NULL, FALSE);
		return 0;
	}
	return DefWindowProc(hWnd, message, wParam, lParam);
}

Flyout::Painter::Painter(HWND hWnd) : dpi(GetDpiForWindow(hWnd)), dark(darkTheme), hWnd(hWnd) {
	HDC windowDc = BeginPaint(hWnd, &ps);
	GetClientRect(hWnd, &rect);
	buffer = BeginBufferedPaint(windowDc, &rect, BPBF_TOPDOWNDIB, NULL, &dc);
	font = createFont(dpi);
	theme = OpenThemeData(hWnd, L"WINDOW");
	if (buffer && SUCCEEDED(GetBufferedPaintBits(buffer, &pixels, &stride))) {
		paintBackground(buffer, pixels, stride, rect);
		previousFont = SelectObject(dc, font);
	}
	else pixels = nullptr;
}

Flyout::Painter::~Painter() {
	if (previousFont) SelectObject(dc, previousFont);
	DeleteObject(font);
	if (theme) CloseThemeData(theme);
	if (buffer) EndBufferedPaint(buffer, TRUE);
	EndPaint(hWnd, &ps);
}

COLORREF Flyout::Painter::accent() const {
	// Windows uses a lighter shade on dark backgrounds
	COLORREF color = RGB(0, 120, 212);
	readAccentPalette(darkTheme ? 1 : 4, color);
	return color;
}

void Flyout::Painter::text(const char* text, RECT rect, UINT format, bool dimmed, COLORREF color) {
	if (!theme) return;
	WCHAR wideText[256];
	MultiByteToWideChar(CP_UTF8, 0, text, -1, wideText, numberof(wideText));
	DTTOPTS options = { sizeof(options) };
	options.dwFlags = DTT_COMPOSITED | DTT_TEXTCOLOR;
	options.crText = color != CLR_INVALID ? color
		: dimmed ? (dark ? RGB(120, 120, 120) : RGB(160, 160, 160)) : dark ? RGB(255, 255, 255) : RGB(27, 27, 27);
	DrawThemeTextEx(theme, dc, 0, 0, wideText, -1, format, &rect, &options);
}

void Flyout::Painter::icon(const char* glyph, RECT rect, int size, COLORREF color) {
	HFONT iconFont = CreateFontW(-scale(size), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
		OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe Fluent Icons");
	SelectObject(dc, iconFont);
	// Windows 10 doesn't have Segoe Fluent Icons, and font substitution would pick a font without the icons
	WCHAR face[LF_FACESIZE];
	GetTextFaceW(dc, LF_FACESIZE, face);
	if (wcscmp(face, L"Segoe Fluent Icons")) {
		LOGFONTW info;
		GetObjectW(iconFont, sizeof(info), &info);
		wcscpy_s(info.lfFaceName, L"Segoe MDL2 Assets");
		SelectObject(dc, font);
		DeleteObject(iconFont);
		iconFont = CreateFontIndirectW(&info);
		SelectObject(dc, iconFont);
	}
	text(glyph, rect, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX, false, color);
	SelectObject(dc, font);
	DeleteObject(iconFont);
}

void Flyout::Painter::button(const RECT& r, double radius, bool pressed, bool enabled) {
	const bool dimmed = pressed || !enabled;
	fill(r, radius, RGB(255, 255, 255), dark ? (dimmed ? 15 : 30) : (dimmed ? 120 : 200));
}

void Flyout::Painter::focusRing(const RECT& around, double radius) {
	const double margin = scale(3);
	fill(around.left - margin, around.top - margin, around.right + margin, around.bottom + margin, radius + margin, contrast(), 255, scale(2));
}

// Blended over the premultiplied pixels
void Flyout::Painter::fill(double left, double top, double right, double bottom, double radius, COLORREF color, BYTE opacity, double outline) {
	const RECT& clip = rect;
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
