#include "Precompiled.h"
#include "MouseHook.h"
#include "KbdHook.h"
#include "Config.h"
#include "Utilities.h"
#include "Desktop.h"
#include "ForegroundWindow.h"
#include <CommCtrl.h>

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

static void sendCtrlAltTab() {
	// A Ctrl or Alt already held is left as is: releasing it would make Windows think it's up while it's still held
	const bool needsCtrl = !KbdHook::modifiers().ctrl(), needsAlt = !KbdHook::modifiers().alt();
	if (needsCtrl) kbddown(VK_LCONTROL);
	if (needsAlt) kbddown(VK_LMENU);
	kbdpress(VK_TAB);
	if (needsAlt) kbdup(VK_LMENU);
	if (needsCtrl) kbdup(VK_LCONTROL);
}

static void showStickyAltTab() {
	// Held longer than a tap: cancel the Alt+Tab and send a normal forward click instead. Armed now, so that a release
	// coming before the Ctrl+Alt+Tab is sent still cancels it.
	TaskManager::RunNamedLaterOnSameThread(TASKID_TASK_SWITCH, cancelAltTab, TAP_MAX_DURATION_MS);
	if (ForegroundWindow::isRemoteDesktop()) {
		// The remote desktop client would catch Ctrl+Alt+Tab: the taskbar takes the focus first. The modifiers still held
		// are released 10 ms later (their state went to the client), then Ctrl+Alt+Tab is sent.
		TaskManager::RunLaterOnSameThread([] {
			SetForegroundWindow(FindWindow("Shell_TrayWnd", NULL));
			TaskManager::RunLaterOnSameThread([] {
				KbdHook::releaseModifiers();
				sendCtrlAltTab();
			}, 10);
		});
	}
	else {
		TaskManager::RunLaterOnSameThread(sendCtrlAltTab);
	}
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
				if (KbdHook::modifiers().ctrl()) {
					Desktop::ShowTaskView();
					return 1;
				}

				showStickyAltTab();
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
	if (config.altTabWithMouseButtons || config.scrollAccelerationEnabled) {
		installHook(hHook, WH_MOUSE_LL, LowLevelMouseProc_AltTab);
	}
}

void MouseHook::terminate() {
	if (hHook) {
		UnhookWindowsHookEx(hHook);
		hHook = 0;
	}
}
