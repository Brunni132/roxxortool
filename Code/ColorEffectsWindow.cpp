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

// A flyout, like the status window. Sizes are in pixels at 100% scaling
// Each row: name | slider | value. The window width follows from the columns. The track is inset by THUMB_RADIUS
// in its column, so the visible gap between the text and the track is COLUMN_GAP + THUMB_RADIUS
constexpr int PADDING = 20, ROW_HEIGHT = 36, NAME_WIDTH = 100, SLIDER_WIDTH = 280, VALUE_WIDTH = 60, COLUMN_GAP = 4;
constexpr int WIDTH = PADDING + NAME_WIDTH + COLUMN_GAP + SLIDER_WIDTH + COLUMN_GAP + VALUE_WIDTH + PADDING;
constexpr int BUTTON_GAP = 14, BUTTON_WIDTH = 84, BUTTON_HEIGHT = 26, BUTTON_RADIUS = 4;
constexpr int CHECKBOX_SIZE = 18, CHECKBOX_RADIUS = 4, CHECKBOX_GAP = 6, CHECK_SIZE = 11;
constexpr int CHECKBOX_WIDTH = 150; // the box and its label, which is what can be clicked and gets the focus ring
constexpr int THUMB_RADIUS = 9, THUMB_DOT_RADIUS = 4, THUMB_DOT_DRAGGED_RADIUS = 6, TRACK_THICKNESS = 4;
constexpr int PAGE_STEP = 5; // a click beside the thumb, PgUp/PgDn or Left/Right (without Shift): 0.05, or 500 K

static HWND window;
static int draggedSlider = -1;
// Keyboard focus and mouse presses: the sliders, then the buttons, in the order of the row. The focus ring only shows once
// the keyboard was used, like in Windows
enum { TOGGLE = SETTING_COUNT, UNCLIP, RESET, ITEM_COUNT };
static int focused, pressed = -1;
static bool showFocus;

struct Layout {
	UINT dpi;
	int scale(int value) const { return Ui::scale(value, dpi); }
	RECT row(int i, int left, int right) const {
		const int top = scale(PADDING + i * ROW_HEIGHT);
		return { scale(left), top, scale(right), top + scale(ROW_HEIGHT) };
	}
	RECT name(int i) const { return row(i, PADDING, PADDING + NAME_WIDTH); }
	RECT value(int i) const { return row(i, WIDTH - PADDING - VALUE_WIDTH, WIDTH - PADDING); }
	// A slider (i < SETTING_COUNT), the "Disable temporarily" checkbox with its label, or a button
	RECT item(int i) const {
		if (i < SETTING_COUNT) return row(i, PADDING + NAME_WIDTH + COLUMN_GAP, WIDTH - PADDING - VALUE_WIDTH - COLUMN_GAP);
		const int top = scale(PADDING + SETTING_COUNT * ROW_HEIGHT + BUTTON_GAP);
		RECT rect = { scale(WIDTH - PADDING - BUTTON_WIDTH), top, scale(WIDTH - PADDING), top + scale(BUTTON_HEIGHT) }; // Reset
		if (i == UNCLIP) OffsetRect(&rect, -scale(BUTTON_WIDTH + BUTTON_GAP), 0);
		if (i == TOGGLE) {
			rect.left = scale(PADDING);
			rect.right = rect.left + scale(CHECKBOX_WIDTH);
		}
		return rect;
	}
	int itemAt(POINT point) const {
		for (int i = 0; i < ITEM_COUNT; i++) {
			const RECT rect = item(i);
			if (PtInRect(&rect, point)) return i;
		}
		return -1;
	}
	RECT checkbox() const {
		const RECT row = item(TOGGLE);
		const int top = (row.top + row.bottom - scale(CHECKBOX_SIZE)) / 2;
		return { row.left, top, row.left + scale(CHECKBOX_SIZE), top + scale(CHECKBOX_SIZE) };
	}
	// Range of the center of the thumb (the same for all sliders)
	int trackLeft() const { return item(0).left + scale(THUMB_RADIUS); }
	int trackRight() const { return item(0).right - scale(THUMB_RADIUS); }
	int thumbX(int i) const {
		const Setting& s = settings[i];
		return trackLeft() + MulDiv(s.value - s.minimum, trackRight() - trackLeft(), s.maximum - s.minimum);
	}
	int valueAt(int i, int x) const {
		const Setting& s = settings[i];
		return s.minimum + int(lround(double(x - trackLeft()) * (s.maximum - s.minimum) / (trackRight() - trackLeft())));
	}
	static SIZE size(UINT dpi) {
		return { Ui::scale(WIDTH, dpi), Ui::scale(PADDING + SETTING_COUNT * ROW_HEIGHT + BUTTON_GAP + BUTTON_HEIGHT + PADDING, dpi) };
	}
};

static Layout layoutOf(HWND hWnd) {
	return { GetDpiForWindow(hWnd) };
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

static void activate(int item) {
	if (item == RESET) resetAll();
	else if (item == UNCLIP) unclip();
	else if (item == TOGGLE) toggleDisabled();
}

static void paint(HWND hWnd) {
	Flyout::Painter p(hWnd);
	if (!p) return;
	const Layout layout = { p.dpi };
	const COLORREF accent = p.accent(), contrast = p.contrast();
	for (int i = 0; i < SETTING_COUNT; i++) {
		char text[64];
		describe(i, text);
		p.text(names[i], layout.name(i), DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
		p.text(text, layout.value(i), DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

		// Track, in the accent color up to the thumb
		const RECT slider = layout.item(i);
		const double y = (slider.top + slider.bottom) / 2.0, half = layout.scale(TRACK_THICKNESS) / 2.0;
		const double x = layout.thumbX(i);
		p.fill(layout.trackLeft() - half, y - half, layout.trackRight() + half, y + half, half, contrast, p.dark ? 140 : 115);
		p.fill(layout.trackLeft() - half, y - half, x, y + half, half, accent, 255);

		// Thumb: a ring around an accent dot, which grows while dragged
		const double ring = layout.scale(THUMB_RADIUS);
		const double dot = layout.scale(draggedSlider == i ? THUMB_DOT_DRAGGED_RADIUS : THUMB_DOT_RADIUS);
		p.fill(x - ring - 1, y - ring - 1, x + ring + 1, y + ring + 1, ring + 1, contrast, 30);
		p.fill(x - ring, y - ring, x + ring, y + ring, ring, p.dark ? RGB(69, 69, 69) : RGB(255, 255, 255), 255);
		p.fill(x - dot, y - dot, x + dot, y + dot, dot, accent, 255);
	}

	for (int i : { UNCLIP, RESET }) {
		const bool enabled = i == RESET || clips();
		const RECT button = layout.item(i);
		p.button(button, layout.scale(BUTTON_RADIUS), pressed == i, enabled);
		p.text(i == RESET ? "Reset" : "Unclip", button, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX, !enabled);
	}

	// "Disable temporarily" checkbox: filled with the accent color and a check mark when checked, else an outline
	const RECT box = layout.checkbox();
	const double boxRadius = layout.scale(CHECKBOX_RADIUS);
	if (disabled) {
		p.fill(box, boxRadius, accent, pressed == TOGGLE ? 200 : 255);
		p.icon("\uE73E", box, CHECK_SIZE, p.dark ? RGB(0, 0, 0) : RGB(255, 255, 255)); // contrasts with the accent color, lighter in dark mode
	}
	else {
		p.fill(box, boxRadius, contrast, pressed == TOGGLE ? 25 : 10);
		p.fill(box, boxRadius, contrast, 140, layout.scale(1));
	}
	RECT label = layout.item(TOGGLE);
	label.left = box.right + layout.scale(CHECKBOX_GAP);
	p.text("Disable temporarily", label, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

	if (showFocus) p.focusRing(layout.item(focused), layout.scale(BUTTON_RADIUS));
}

static LRESULT CALLBACK WndProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam) {
	switch (message) {
	case WM_PAINT:
		paint(hWnd);
		return 0;

	case WM_LBUTTONDOWN: {
		const Layout layout = layoutOf(hWnd);
		const POINT point = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
		const int item = layout.itemAt(point);
		SetCapture(hWnd);
		if (item >= 0 && item < SETTING_COUNT) {
			// The thumb is dragged; beside it, the value moves by a step towards the click
			const int thumbX = layout.thumbX(item);
			focused = item;
			if (abs(point.x - thumbX) <= layout.scale(THUMB_RADIUS)) draggedSlider = item;
			else setValue(item, settings[item].value + (point.x > thumbX ? PAGE_STEP : -PAGE_STEP));
		}
		else if (item >= 0 && (item != UNCLIP || clips())) focused = pressed = item;
		showFocus = false;
		InvalidateRect(hWnd, NULL, FALSE);
		return 0;
	}

	case WM_MOUSEMOVE:
		if (draggedSlider >= 0) setValue(draggedSlider, layoutOf(hWnd).valueAt(draggedSlider, GET_X_LPARAM(lParam)));
		return 0;

	case WM_LBUTTONUP:
		if (pressed >= 0 && layoutOf(hWnd).itemAt({ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) }) == pressed) activate(pressed);
		ReleaseCapture(); // ends the drag or the press in WM_CAPTURECHANGED
		return 0;

	case WM_CAPTURECHANGED:
		draggedSlider = pressed = -1;
		InvalidateRect(hWnd, NULL, FALSE);
		return 0;

	case WM_KEYDOWN:
		showFocus = true;
		if (wParam == VK_ESCAPE) DestroyWindow(hWnd);
		else if (wParam == VK_TAB) focused = (focused + (GetKeyState(VK_SHIFT) < 0 ? ITEM_COUNT - 1 : 1)) % ITEM_COUNT;
		else if (wParam == VK_UP || wParam == VK_DOWN) focused = (focused + (wParam == VK_UP ? ITEM_COUNT - 1 : 1)) % ITEM_COUNT;
		else if (focused < SETTING_COUNT && (wParam == VK_LEFT || wParam == VK_RIGHT)) {
			const int step = GetKeyState(VK_SHIFT) < 0 ? 1 : PAGE_STEP; // Shift: fine step
			setValue(focused, settings[focused].value + (wParam == VK_RIGHT ? step : -step));
		}
		else if (wParam == VK_SPACE || wParam == VK_RETURN) activate(focused);
		InvalidateRect(hWnd, NULL, FALSE);
		return 0;

	case WM_DESTROY:
		window = NULL;
		return 0;
	}
	return Flyout::defWindowProc(hWnd, message, wParam, lParam);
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

	window = Flyout::create("RoxxorTool.ColorEffectsWindow", "Screen colors", WndProc, Layout::size);
}
