#include "Precompiled.h"
#include "ColorEffectsWindow.h"
#include "Flyout.h"
#include "StatusWindow.h"
#include "Utilities.h"

#include <magnification.h>
#include <windowsx.h>
#include <cmath>
#include <algorithm>
#include <array>

// Black level, addition, multiplication and saturation are in hundredths, temperature in hundreds of kelvins
static struct Setting {
	const char* registryValue;
	int minimum, maximum, neutral;
	int value;
} settings[] = {
	{ "ColorBlackLevel", -50, 50, 0, 0 },
	{ "ColorAddition", -50, 50, 0, 0 },
	{ "ColorMultiplication", 20, 200, 100, 100 },
	{ "ColorSaturation", 0, 200, 100, 100 },
	{ "ColorTemperature", 25, 100, 65, 65 },
};
enum { BLACK_LEVEL, ADDITION, MULTIPLICATION, SATURATION, TEMPERATURE, SETTING_COUNT };
static bool disabled; // With the "Temp. disable" checkbox checked, the screen is shown unmodified. Not saved: the colors come back when the app restarts

// Below this brightness of white (in hundredths, multiplication + addition), the settings aren't applied,
// as the screen would be too dark to see anything, including this window to fix them
constexpr int MIN_WHITE = 20;

// Tanner Helland's approximation of the color of a black body, from 0 to 255
static void blackBodyColor(double kelvin, double rgb[3]) {
	const double t = kelvin / 100;
	rgb[0] = t <= 66 ? 255 : 329.698727446 * pow(t - 60, -0.1332047592);
	rgb[1] = t <= 66 ? 99.4708025861 * log(t) - 161.1195681661 : 288.1221695283 * pow(t - 60, -0.0755148492);
	rgb[2] = t >= 66 ? 255 : t <= 19 ? 0 : 138.5177312231 * log(t - 10) - 305.0447927307;
}

static void apply() {
	auto valueOf = [](int i) { return disabled ? settings[i].neutral : settings[i].value; };
	if (valueOf(MULTIPLICATION) + valueOf(ADDITION) < MIN_WHITE) {
		StatusWindow::showMessage("Not applying screen colors, would be invisible.", 1000);
		return;
	}

	// The Magnification API isn't even loaded until the colors are actually changed. Once they were, it is needed to restore
	// them. Only one app can set a color effect at a time, so this also leaves it to others.
	static bool initialized = false;
	if (!initialized) {
		bool neutral = true;
		for (int i = 0; i < SETTING_COUNT; i++) neutral = neutral && valueOf(i) == settings[i].neutral;
		if (neutral) return;
	}

	// Loaded at runtime: the Magnification API doesn't have this before Windows 8
	if (!initialized) printf("Using magnification API\n");
	static const HMODULE dll = LoadLibraryA("Magnification.dll");
	if (!dll) return;
	static const auto magInitialize = reinterpret_cast<BOOL(WINAPI*)()>(GetProcAddress(dll, "MagInitialize"));
	static const auto magSetFullscreenColorEffect = reinterpret_cast<BOOL(WINAPI*)(MAGCOLOREFFECT*)>(
		GetProcAddress(dll, "MagSetFullscreenColorEffect"));
	if (!magInitialize || !magSetFullscreenColorEffect) return;
	if (!initialized && !(initialized = magInitialize())) return;

	// 6500 K changes nothing; the strongest channel stays at 1 so that the color never saturates
	double factors[3], reference[3];
	blackBodyColor(valueOf(TEMPERATURE) * 100.0, factors);
	blackBodyColor(settings[TEMPERATURE].neutral * 100.0, reference);
	for (int c = 0; c < 3; c++) factors[c] = (std::max)(0.0, factors[c] / reference[c]);
	const double strongest = *std::max_element(factors, factors + 3);

	// Each color is a row vector [r g b a 1] multiplied by the matrices, so the last row holds the offsets.
	// Applied in this order: black level, multiplication, addition, saturation, temperature
	using Matrix = std::array<std::array<double, 5>, 5>;
	auto identity = [] { Matrix m = {}; for (int i = 0; i < 5; i++) m[i][i] = 1; return m; };
	auto multiply = [](const Matrix& a, const Matrix& b) {
		Matrix result = {};
		for (int i = 0; i < 5; i++) for (int j = 0; j < 5; j++) for (int k = 0; k < 5; k++) result[i][j] += a[i][k] * b[k][j];
		return result;
	};
	static const double luminance[3] = { 0.2126, 0.7152, 0.0722 }; // Rec. 709 weights of red, green and blue
	const double saturation = valueOf(SATURATION) / 100.0;
	// Black level: moves black while white stays where it is. Above 0 lifts the darks (clearer), below 0 crushes them (darker)
	const double blackLevel = valueOf(BLACK_LEVEL) / 100.0;
	Matrix blackLevelMatrix = identity(), levels = identity(), saturationMatrix = identity(), temperature = identity();
	for (int c = 0; c < 3; c++) {
		blackLevelMatrix[c][c] = 1 - blackLevel;
		blackLevelMatrix[4][c] = blackLevel;
		levels[c][c] = valueOf(MULTIPLICATION) / 100.0;
		levels[4][c] = valueOf(ADDITION) / 100.0;
		// Mixed with the gray of the same luminance: 0 gives gray, 1 changes nothing
		for (int to = 0; to < 3; to++) saturationMatrix[c][to] = luminance[c] * (1 - saturation) + (c == to ? saturation : 0);
		temperature[c][c] = factors[c] / strongest;
	}
	const Matrix total = multiply(multiply(multiply(blackLevelMatrix, levels), saturationMatrix), temperature);
	MAGCOLOREFFECT effect;
	for (int i = 0; i < 5; i++) for (int j = 0; j < 5; j++) effect.transform[i][j] = float(total[i][j]);
	magSetFullscreenColorEffect(&effect);
}

// Window drawn like the status window. Sizes are in pixels at 100% scaling
// Each row: name | slider | value. The window width follows from the columns. The track is inset by THUMB_RADIUS
// in its column, so the visible gap between the text and the track is COLUMN_GAP + THUMB_RADIUS
constexpr int PADDING = 20, ROW_HEIGHT = 36, NAME_WIDTH = 90, SLIDER_WIDTH = 314, VALUE_WIDTH = 48, COLUMN_GAP = 4;
constexpr int WIDTH = PADDING + NAME_WIDTH + COLUMN_GAP + SLIDER_WIDTH + COLUMN_GAP + VALUE_WIDTH + PADDING;
constexpr int BUTTON_GAP = 8, BUTTON_WIDTH = 96, BUTTON_HEIGHT = 30, BUTTON_RADIUS = 4;
constexpr int CHECKBOX_SIZE = 20, CHECKBOX_RADIUS = 4, CHECKBOX_GAP = 8, CHECK_SIZE = 12;
constexpr int CHECKBOX_WIDTH = 155; // the box and its label, which is what can be clicked and gets the focus ring
constexpr int THUMB_RADIUS = 10, THUMB_DOT_RADIUS = 5, THUMB_DOT_DRAGGED_RADIUS = 7, TRACK_THICKNESS = 4;
constexpr int PAGE_STEP = 5; // a click beside the thumb, PgUp/PgDn or Ctrl+Left/Right: 0.05, or 500 K

static HWND window;
static int draggedSlider = -1;
static bool resetPressed, unclipPressed, togglePressed;
// Keyboard focus: the sliders, then the buttons. The focus ring only shows once the keyboard was used, like in Windows
enum { FOCUS_TOGGLE = SETTING_COUNT, FOCUS_UNCLIP, FOCUS_RESET, FOCUS_COUNT }; // in the order of the row
static int focused;
static bool showFocus;

struct Layout {
	UINT dpi;
	int scale(int value) const { return MulDiv(value, dpi, USER_DEFAULT_SCREEN_DPI); }
	RECT name(int i) const {
		const int top = scale(PADDING + i * ROW_HEIGHT);
		return { scale(PADDING), top, scale(PADDING + NAME_WIDTH), top + scale(ROW_HEIGHT) };
	}
	RECT slider(int i) const {
		const RECT row = name(i);
		return { scale(PADDING + NAME_WIDTH + COLUMN_GAP), row.top, scale(WIDTH - PADDING - VALUE_WIDTH - COLUMN_GAP), row.bottom };
	}
	RECT value(int i) const {
		const RECT row = name(i);
		return { scale(WIDTH - PADDING - VALUE_WIDTH), row.top, scale(WIDTH - PADDING), row.bottom };
	}
	// Range of the center of the thumb (the same for all sliders)
	int trackLeft() const { return slider(0).left + scale(THUMB_RADIUS); }
	int trackRight() const { return slider(0).right - scale(THUMB_RADIUS); }
	int thumbX(int i) const {
		const Setting& s = settings[i];
		return trackLeft() + MulDiv(s.value - s.minimum, trackRight() - trackLeft(), s.maximum - s.minimum);
	}
	int valueAt(int i, int x) const {
		const Setting& s = settings[i];
		return s.minimum + int(lround(double(x - trackLeft()) * (s.maximum - s.minimum) / (trackRight() - trackLeft())));
	}
	RECT reset() const {
		const int top = scale(PADDING + SETTING_COUNT * ROW_HEIGHT + BUTTON_GAP);
		return { scale(WIDTH - PADDING - BUTTON_WIDTH), top, scale(WIDTH - PADDING), top + scale(BUTTON_HEIGHT) };
	}
	RECT unclip() const { // left of Reset
		RECT rect = reset();
		OffsetRect(&rect, -scale(BUTTON_WIDTH + BUTTON_GAP), 0);
		return rect;
	}
	RECT toggle() const { // the "Temp. disable" checkbox and its label, at the start of the row
		RECT rect = reset();
		rect.left = scale(PADDING);
		rect.right = rect.left + scale(CHECKBOX_WIDTH);
		return rect;
	}
	RECT checkbox() const {
		const RECT row = toggle();
		const int top = (row.top + row.bottom - scale(CHECKBOX_SIZE)) / 2;
		return { row.left, top, row.left + scale(CHECKBOX_SIZE), top + scale(CHECKBOX_SIZE) };
	}
	SIZE size() const {
		return { scale(WIDTH), scale(PADDING + SETTING_COUNT * ROW_HEIGHT + BUTTON_GAP + BUTTON_HEIGHT + PADDING) };
	}
};

static Layout layoutOf(HWND hWnd) {
	return { Flyout::getDpi(hWnd) };
}

static const char* const names[SETTING_COUNT] = { "Black level", "Addition", "Multiplication", "Saturation", "Temperature" };

static void describe(int i, char (&text)[64]) {
	const int value = settings[i].value;
	if (i == TEMPERATURE) sprintf_s(text, "%d K", value * 100);
	else sprintf_s(text, "%.2f", value / 100.0);
}

static void setValue(int i, int value) {
	Setting& setting = settings[i];
	value = std::clamp(value, setting.minimum, setting.maximum);
	if (value == setting.value) return;
	setting.value = value;
	disabled = false; // the change is shown
	const DWORD stored = value;
	RegSetKeyValueA(HKEY_CURRENT_USER, SETTINGS_REGISTRY_KEY, setting.registryValue, REG_DWORD, &stored, sizeof(stored));
	apply();
	InvalidateRect(window, NULL, FALSE);
}

static void resetAll() {
	for (int i = 0; i < SETTING_COUNT; i++) setValue(i, settings[i].neutral);
}

// White goes over 1 when multiplication + addition > 1
static bool clips() {
	return settings[MULTIPLICATION].value + settings[ADDITION].value > 100;
}

// Lowers the multiplication just enough for white to stay white
static void unclip() {
	if (clips()) setValue(MULTIPLICATION, 100 - settings[ADDITION].value);
}

static void toggleDisabled() {
	disabled = !disabled;
	apply();
	InvalidateRect(window, NULL, FALSE);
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
		const Layout layout = layoutOf(hWnd);
		const bool dark = Flyout::isDark();
		const COLORREF accent = Flyout::accentColor(), contrast = dark ? RGB(255, 255, 255) : RGB(0, 0, 0);
		auto fill = [&](double left, double top, double right, double bottom, double radius, COLORREF color, BYTE opacity, double outline = 0) {
			Flyout::fillRoundRect(pixels, stride, rect, left, top, right, bottom, radius, color, opacity, outline);
		};
		HFONT font = Flyout::createFont(layout.dpi);
		HGDIOBJ previousFont = SelectObject(dc, font);

		for (int i = 0; i < SETTING_COUNT; i++) {
			char text[64];
			describe(i, text);
			Flyout::drawText(hWnd, dc, names[i], layout.name(i), DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
			Flyout::drawText(hWnd, dc, text, layout.value(i), DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

			// Track, in the accent color up to the thumb
			const RECT slider = layout.slider(i);
			const double y = (slider.top + slider.bottom) / 2.0, half = layout.scale(TRACK_THICKNESS) / 2.0;
			const double x = layout.thumbX(i);
			fill(layout.trackLeft() - half, y - half, layout.trackRight() + half, y + half, half, contrast, dark ? 140 : 115);
			fill(layout.trackLeft() - half, y - half, x, y + half, half, accent, 255);

			// Thumb: a ring around an accent dot, which grows while dragged
			const double ring = layout.scale(THUMB_RADIUS);
			const double dot = layout.scale(draggedSlider == i ? THUMB_DOT_DRAGGED_RADIUS : THUMB_DOT_RADIUS);
			fill(x - ring - 1, y - ring - 1, x + ring + 1, y + ring + 1, ring + 1, contrast, 30);
			fill(x - ring, y - ring, x + ring, y + ring, ring, dark ? RGB(69, 69, 69) : RGB(255, 255, 255), 255);
			fill(x - dot, y - dot, x + dot, y + dot, dot, accent, 255);
		}

		auto drawButton = [&](const RECT& button, const char* text, bool pressed, bool enabled = true) {
			fill(button.left, button.top, button.right, button.bottom, layout.scale(BUTTON_RADIUS),
				RGB(255, 255, 255), dark ? (pressed || !enabled ? 15 : 30) : (pressed || !enabled ? 120 : 200));
			Flyout::drawText(hWnd, dc, text, button, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX, !enabled);
		};
		drawButton(layout.unclip(), "Unclip", unclipPressed, clips());
		drawButton(layout.reset(), "Reset", resetPressed);

		// "Temp. disable" checkbox: filled with the accent color and a check mark when checked (disabled), else an outline
		const RECT box = layout.checkbox(), toggle = layout.toggle();
		const double boxRadius = layout.scale(CHECKBOX_RADIUS);
		if (disabled) fill(box.left, box.top, box.right, box.bottom, boxRadius, accent, togglePressed ? 200 : 255);
		else {
			fill(box.left, box.top, box.right, box.bottom, boxRadius, contrast, togglePressed ? 25 : 10);
			fill(box.left, box.top, box.right, box.bottom, boxRadius, contrast, 140, layout.scale(1));
		}
		if (disabled) {
			// Segoe MDL2 Assets: on Windows 10 and 11
			HFONT iconFont = CreateFontW(-layout.scale(CHECK_SIZE), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
				OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe MDL2 Assets");
			SelectObject(dc, iconFont);
			Flyout::drawText(hWnd, dc, "\uE73E", box, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX, false,
				dark ? RGB(0, 0, 0) : RGB(255, 255, 255)); // contrasts with the accent color, which is lighter in dark mode
			SelectObject(dc, font);
			DeleteObject(iconFont);
		}
		RECT label = toggle;
		label.left = box.right + layout.scale(CHECKBOX_GAP);
		Flyout::drawText(hWnd, dc, "Disable temporarily", label, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
		if (showFocus) {
			const RECT item = focused == FOCUS_UNCLIP ? layout.unclip() : focused == FOCUS_TOGGLE ? layout.toggle()
				: focused == FOCUS_RESET ? layout.reset() : layout.slider(focused);
			const double margin = layout.scale(3);
			fill(item.left - margin, item.top - margin, item.right + margin, item.bottom + margin, layout.scale(BUTTON_RADIUS) + margin,
				contrast, 255, layout.scale(2));
		}

		SelectObject(dc, previousFont);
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

	case WM_LBUTTONDOWN: {
		const Layout layout = layoutOf(hWnd);
		const POINT point = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
		SetCapture(hWnd);
		for (int i = 0; i < SETTING_COUNT; i++) {
			const RECT slider = layout.slider(i);
			if (!PtInRect(&slider, point)) continue;
			// The thumb is dragged; beside it, the value moves by a step towards the click
			const int thumbX = layout.thumbX(i);
			focused = i;
			if (abs(point.x - thumbX) <= layout.scale(THUMB_RADIUS)) draggedSlider = i;
			else setValue(i, settings[i].value + (point.x > thumbX ? PAGE_STEP : -PAGE_STEP));
		}
		const RECT reset = layout.reset();
		resetPressed = PtInRect(&reset, point) != FALSE;
		if (resetPressed) focused = FOCUS_RESET;
		const RECT unclipButton = layout.unclip();
		unclipPressed = PtInRect(&unclipButton, point) && clips();
		if (unclipPressed) focused = FOCUS_UNCLIP;
		const RECT toggle = layout.toggle();
		togglePressed = PtInRect(&toggle, point) != FALSE;
		if (togglePressed) focused = FOCUS_TOGGLE;
		showFocus = false;
		InvalidateRect(hWnd, NULL, FALSE);
		return 0;
	}

	case WM_MOUSEMOVE:
		if (draggedSlider >= 0) setValue(draggedSlider, layoutOf(hWnd).valueAt(draggedSlider, GET_X_LPARAM(lParam)));
		return 0;

	case WM_LBUTTONUP: {
		const Layout layout = layoutOf(hWnd);
		const RECT reset = layout.reset(), unclipButton = layout.unclip(), toggle = layout.toggle();
		const POINT point = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
		if (resetPressed && PtInRect(&reset, point)) resetAll();
		if (unclipPressed && PtInRect(&unclipButton, point)) unclip();
		if (togglePressed && PtInRect(&toggle, point)) toggleDisabled();
		ReleaseCapture(); // ends the drag in WM_CAPTURECHANGED
		return 0;
	}

	case WM_CAPTURECHANGED:
		draggedSlider = -1;
		resetPressed = unclipPressed = togglePressed = false;
		InvalidateRect(hWnd, NULL, FALSE);
		return 0;

	case WM_KEYDOWN:
		showFocus = true;
		if (wParam == VK_ESCAPE) DestroyWindow(hWnd);
		else if (wParam == VK_TAB) focused = (focused + (GetKeyState(VK_SHIFT) < 0 ? FOCUS_COUNT - 1 : 1)) % FOCUS_COUNT;
		else if (focused < SETTING_COUNT && (wParam == VK_LEFT || wParam == VK_RIGHT)) {
			const int step = GetKeyState(VK_CONTROL) < 0 ? PAGE_STEP : 1; // Ctrl: big step, like PgUp/PgDn
			setValue(focused, settings[focused].value + (wParam == VK_RIGHT ? step : -step));
		}
		else if (focused < SETTING_COUNT && (wParam == VK_PRIOR || wParam == VK_NEXT)) {
			setValue(focused, settings[focused].value + (wParam == VK_PRIOR ? PAGE_STEP : -PAGE_STEP));
		}
		else if (wParam == VK_SPACE || wParam == VK_RETURN) {
			if (focused == FOCUS_RESET) resetAll();
			else if (focused == FOCUS_UNCLIP) unclip();
			else if (focused == FOCUS_TOGGLE) toggleDisabled();
		}
		InvalidateRect(hWnd, NULL, FALSE);
		return 0;

	case WM_ACTIVATE:
		// Closes when clicking elsewhere, like the flyouts of Windows
		if (LOWORD(wParam) == WA_INACTIVE) PostMessage(hWnd, WM_CLOSE, 0, 0);
		return 0;

	case WM_DPICHANGED: {
		const RECT* suggested = reinterpret_cast<RECT*>(lParam);
		const SIZE size = Layout{ LOWORD(wParam) }.size();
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

void ColorEffectsWindow::init() {
	for (Setting& setting : settings) {
		DWORD value, size = sizeof(value);
		if (RegGetValueA(HKEY_CURRENT_USER, SETTINGS_REGISTRY_KEY, setting.registryValue, RRF_RT_REG_DWORD, NULL, &value, &size) == ERROR_SUCCESS)
			setting.value = std::clamp(int(value), setting.minimum, setting.maximum);
	}

	// Discard settings that would produce a black screen.
	apply();
}

void ColorEffectsWindow::showWindow() {
	if (window) {
		SetForegroundWindow(window);
		return;
	}

	static bool registered = false;
	if (!registered) {
		WNDCLASSA windowClass = {};
		windowClass.lpfnWndProc = WndProc;
		windowClass.hInstance = GetModuleHandle(NULL);
		windowClass.hCursor = LoadCursor(NULL, IDC_ARROW);
		windowClass.lpszClassName = "RoxxorTool.ColorEffectsWindow";
		registered = RegisterClassA(&windowClass) != 0;
	}

	// Real pixels, so that it stays sharp on scaled screens
	const DPI_AWARENESS_CONTEXT previousContext = Flyout::beginPerMonitorDpi();

	// Centered on the screen in use
	MONITORINFO monitor = { sizeof(monitor) };
	GetMonitorInfo(MonitorFromWindow(GetForegroundWindow(), MONITOR_DEFAULTTOPRIMARY), &monitor);
	const RECT& area = monitor.rcWork;
	window = CreateWindowExA(WS_EX_TOPMOST, "RoxxorTool.ColorEffectsWindow", "Screen colors", WS_POPUP,
		area.left, area.top, 1, 1, NULL, NULL, GetModuleHandle(NULL), NULL); // on that screen, to get its DPI
	if (window) {
		const SIZE size = layoutOf(window).size();
		SetWindowPos(window, NULL, (area.left + area.right - size.cx) / 2, (area.top + area.bottom - size.cy) / 2,
			size.cx, size.cy, SWP_NOZORDER | SWP_NOACTIVATE);
		Flyout::applyStyle(window);
		ShowWindow(window, SW_SHOW);
		SetForegroundWindow(window);
	}

	Flyout::endPerMonitorDpi(previousContext);
}
