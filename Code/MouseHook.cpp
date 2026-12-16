#include "Precompiled.h"
#include "MouseHook.h"
#include "KbdHook.h"
#include "Config.h"
#include "Utilities.h"
#include "Desktop.h"
#include "ForegroundWindow.h"
#include <CommCtrl.h>

// If the side button is pressed longer than that, it gets taken as a "next" button (closes alt+tab).
constexpr DWORD TAP_MAX_DURATION_MS = 300;

static HHOOK hHook;

static void cancelAltTab() {
	kbdpress(VK_ESCAPE);
	// Avoid running on the same thread because it can cause lock up the OS for a while in case of delays in the processing
	TaskManager::RunLater([] {
		MySendInput({
			{ .type = INPUT_MOUSE, .mi = { .mouseData = XBUTTON2, .dwFlags = MOUSEEVENTF_XDOWN } },
			{ .type = INPUT_MOUSE, .mi = { .mouseData = XBUTTON2, .dwFlags = MOUSEEVENTF_XUP } }
		});
	}, 20);
}

static void showStickyAltTab() {
	// Held longer than a tap: cancel the Alt+Tab and send a normal forward click instead
	TaskManager::RunNamedLaterOnSameThread(TASKID_TASK_SWITCH, cancelAltTab, TAP_MAX_DURATION_MS);
	TaskManager::RunLaterOnSameThread([] {
		MySendInput({
			{ .type = INPUT_KEYBOARD, .ki = { .wVk = VK_LCONTROL } },
			{ .type = INPUT_KEYBOARD, .ki = { .wVk = VK_LMENU } },
			{ .type = INPUT_KEYBOARD, .ki = { .wVk = VK_TAB } },
			{ .type = INPUT_KEYBOARD, .ki = { .wVk = VK_TAB, .dwFlags = KEYEVENTF_KEYUP } },
			{ .type = INPUT_KEYBOARD, .ki = { .wVk = VK_LCONTROL, .dwFlags = KEYEVENTF_KEYUP } },
			{ .type = INPUT_KEYBOARD, .ki = { .wVk = VK_LMENU, .dwFlags = KEYEVENTF_KEYUP } }
			});
	});
}

LRESULT CALLBACK LowLevelMouseProc_AltTab(int nCode, WPARAM wParam, LPARAM lParam) {
	if (nCode != HC_ACTION) return CallNextHookEx(NULL, nCode, wParam, lParam);

	const auto *mllStruct = reinterpret_cast<const MSLLHOOKSTRUCT *>(lParam);
	if (mllStruct->dwExtraInfo == ROXXOR_KEY_MARKER) {
		return CallNextHookEx(NULL, nCode, wParam, lParam);
	}

	if (config.altTabWithMouseButtons && (wParam == WM_XBUTTONDOWN || wParam == WM_XBUTTONUP)) {
		bool isGoingDown = wParam == WM_XBUTTONDOWN, isGoingUp = wParam == WM_XBUTTONUP;
		int button = mllStruct->mouseData >> 16;

		if (button & XBUTTON2) {
			if (isGoingDown) {
				// TODO: unfortunately that won't work with some clients like Chrome Remote Desktop.
				// We might want to see if raw input sees those events (https://learn.microsoft.com/en-us/windows/win32/inputdev/about-raw-input)
				// Note that raw events cannot be modified so it wouldn't replace the mouse/keyboard hooks.
				if (KbdHook::modifiers().ctrl()) {
					TaskManager::RunLaterOnSameThread(Desktop::ShowTaskView);
					return 1;
				}

				if (ForegroundWindow::isRemoteDesktop()) {
					Desktop::FocusTaskBar(showStickyAltTab);
				}
				else {
					showStickyAltTab();
				}
				return 1;
			}
			else if (isGoingUp) {
				TaskManager::CancelNamedOnSameThread(TASKID_TASK_SWITCH);
				return 1;
			}
		}
	}

	if (config.scrollAccelerationEnabled && wParam == WM_MOUSEWHEEL) {
		if (mllStruct->flags & LLMHF_INJECTED || mllStruct->flags & LLMHF_LOWER_IL_INJECTED) {
			return CallNextHookEx(NULL, nCode, wParam, lParam);
		}

		static DWORD lastWheelTime;
		static int lastMouseDelta = 0x7fffffff;
		static int dismissedIrregularScrollsFor = 0;
		static float consecutiveScrolls = 0;

		int mouseDelta = GET_WHEEL_DELTA_WPARAM(mllStruct->mouseData);
		//printf("PROCESSED %d\n", mouseDelta);
		if (config.scrollAccelerationBaseValue > 0) {
			//if (labs(mouseDelta) != labs(lastMouseDelta)) {
			//	dismissedIrregularScrollsFor = lastMouseDelta == 0x7fffffff ? 1 : 4;
			if (labs(mouseDelta) != labs(config.scrollAccelerationBaseValue)) {
				dismissedIrregularScrollsFor = 5;
			}
			if (dismissedIrregularScrollsFor > 0) {
				dismissedIrregularScrollsFor--;
				lastMouseDelta = mouseDelta;
				lastWheelTime = mllStruct->time;
				//printf("Dismissed trackpad\n");
				return CallNextHookEx(NULL, nCode, wParam, lParam);
			}
		}
		if (mouseDelta * lastMouseDelta < 0) {
			consecutiveScrolls = 0;
			//printf("RESETED (%d %d)\n", mouseDelta, lastMouseDelta);
		}
		else {
			//if (consecutiveScrolls <= 1) printf("\n\nWas reseted\n");
			//printf("Affected: %f (time diff=%d [%ld - %ld])\n", 1 - float(mllStruct->time - lastWheelTime) / config.scrollAccelerationIntertia, mllStruct->time - lastWheelTime, mllStruct->time, lastWheelTime);
			consecutiveScrolls += (1 - float(mllStruct->time - lastWheelTime) / config.scrollAccelerationIntertia) * config.scrollAccelerationFactor;
			consecutiveScrolls = max(0, min(config.scrollAccelerationMaxScrollFactor, consecutiveScrolls));
			//printf("Time: %lu - %lu = %lu (total %d)\n", mllStruct->time, lastWheelTime, mllStruct->time - lastWheelTime, consecutiveScrolls);
			//printf("%f\n", consecutiveScrolls);
		}
		lastMouseDelta = mouseDelta;
		lastWheelTime = mllStruct->time;

		if (!config.scrollAccelerationSendMultipleMessages && consecutiveScrolls > 1) {
			mouseDelta = int(mouseDelta * consecutiveScrolls);
			TaskManager::RunLater([=] {
				MySendInput({
					{ .type = INPUT_MOUSE, .mi = { .mouseData = static_cast<DWORD>(mouseDelta), .dwFlags = MOUSEEVENTF_WHEEL } }
				});
			});
			return 1;
		}
		else if (config.scrollAccelerationSendMultipleMessages && consecutiveScrolls >= 1.5f) {
			int messageCount = int(roundf(consecutiveScrolls - 1.0f));
			TaskManager::RunLater([=] {
				//printf("Sending %d messages\n", messageCount);
				for (int i = 0; i < messageCount; i++) {
					MySendInput({
						{ .type = INPUT_MOUSE, .mi = { .mouseData = static_cast<DWORD>(mouseDelta), .dwFlags = MOUSEEVENTF_WHEEL } }
					});
				}
			});
		}
	}

	return CallNextHookEx(NULL, nCode, wParam, lParam);
}

void MouseHook::refresh() {
	if (hHook) installHook(hHook, WH_MOUSE_LL, LowLevelMouseProc_AltTab);
}

void MouseHook::start() {
	if (config.altTabWithMouseButtons /*|| config.startScreenSaverWithInsert*/) {
		installHook(hHook, WH_MOUSE_LL, LowLevelMouseProc_AltTab);
	}
}

void MouseHook::terminate() {
	if (hHook) {
		UnhookWindowsHookEx(hHook);
		hHook = 0;
	}
}
