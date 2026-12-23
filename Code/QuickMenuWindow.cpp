#include "Precompiled.h"
#include "QuickMenuWindow.h"
#include "AdvancedWindow.h"
#include "ColorEffectsWindow.h"
#include "Config.h"
#include "Desktop.h"
#include "Flyout.h"
#include "KbdHook.h"
#include "Main.h"

#include <windowsx.h>

using Ui::scale;

static const struct Item {
	const char* icon; // Segoe Fluent Icons (Windows 11) or Segoe MDL2 Assets (Windows 10), same code points
	const char* label;
} items[] = {
	{ "", "Edit configuration" },
	{ "", "Toggle system theme" },
	{ "", "Screen colors" },
	{ "", "About & advanced…" },
};
constexpr int ITEM_COUNT = numberof(items), COLUMN_COUNT = 2, ROW_COUNT = (ITEM_COUNT + COLUMN_COUNT - 1) / COLUMN_COUNT;

// Sizes are in pixels at 100% scaling
constexpr int PADDING = 16, BUTTON_WIDTH = 112, BUTTON_HEIGHT = 112, BUTTON_GAP = 12, BUTTON_RADIUS = 6;
constexpr int ICON_SIZE = 24, ICON_TOP = 18, ICON_HEIGHT = 36, LABEL_MARGIN = 8;

static HWND window;
static int focused, pressed = -1;
static bool showFocus;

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
	Flyout::Painter p(hWnd);
	if (!p) return;
	for (int i = 0; i < ITEM_COUNT; i++) {
		const RECT button = buttonRect(i, p.dpi);
		p.button(button, p.scale(BUTTON_RADIUS), pressed == i);
		if (showFocus && focused == i) p.focusRing(button, p.scale(BUTTON_RADIUS));
		const RECT icon = { button.left, button.top + p.scale(ICON_TOP), button.right, button.top + p.scale(ICON_TOP + ICON_HEIGHT) };
		p.icon(items[i].icon, icon, ICON_SIZE);
		const RECT label = { button.left + p.scale(LABEL_MARGIN), icon.bottom, button.right - p.scale(LABEL_MARGIN), button.bottom };
		p.text(items[i].label, label, DT_CENTER | DT_WORDBREAK | DT_NOPREFIX);
	}
}

static LRESULT CALLBACK WndProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam) {
	switch (message) {
	case WM_PAINT:
		paint(hWnd);
		return 0;

	case WM_LBUTTONDOWN:
		pressed = buttonAt({ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) }, GetDpiForWindow(hWnd));
		if (pressed >= 0) focused = pressed;
		showFocus = false;
		SetCapture(hWnd);
		InvalidateRect(hWnd, NULL, FALSE);
		return 0;

	case WM_LBUTTONUP: {
		const int released = buttonAt({ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) }, GetDpiForWindow(hWnd));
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

	case WM_DESTROY:
		window = NULL;
		return 0;
	}
	return Flyout::defWindowProc(hWnd, message, wParam, lParam);
}

void QuickMenuWindow::show(function<void()> afterReleasingModifiers) {
	if (window) {
		DestroyWindow(window); // a second press closes it
		return;
	}

	// Opened with the keyboard, so the focus shows right away
	focused = 0;
	showFocus = true;
	window = Flyout::create("RoxxorTool.QuickMenuWindow", "RoxxorTool", WndProc, windowSize);

	// The menu takes the focus while the modifiers of the shortcut (or any held with the mouse button) may still be down:
	// they are released, even if the menu was closed in the meantime
	TaskManager::RunLaterOnSameThread([afterReleasingModifiers] {
		KbdHook::releaseModifiers();
		if (afterReleasingModifiers) afterReleasingModifiers();
	}, 10);
}
