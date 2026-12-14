#include "Precompiled.h"
#include "MouseHook.h"
#include "KbdHook.h"
#include "Config.h"
#include "Utilities.h"
#include "Desktop.h"
#include <CommCtrl.h>

static HHOOK hHook;
static vector<WPARAM> mouseEventsToIgnore;

static void addForIgnore(WPARAM eventType) {
	mouseEventsToIgnore.push_back(eventType);
}

static void cancelAltTab() {
	kbdpress(VK_ESCAPE, 0);
	// Avoid running on the same thread because it can cause lock up the OS for a while in case of delays in the processing
	TaskManager::RunLater([=] {
		INPUT input;
		ZeroMemory(&input, sizeof(input));
		input.type = INPUT_MOUSE;
		input.mi.mouseData = XBUTTON2;
		input.mi.dwFlags = MOUSEEVENTF_XDOWN;
		addForIgnore(WM_XBUTTONDOWN);
		SendInput(1, &input, sizeof(input));

		input.mi.dwFlags = MOUSEEVENTF_XUP;
		addForIgnore(WM_XBUTTONUP);
		SendInput(1, &input, sizeof(input));
		//extern void sendNextPageCommand();
		//sendNextPageCommand();
	}, 20);
}

static void showStickyAltTab() {
	constexpr int cancelableAfterMs = 250;
	TaskManager::RunNamedOnSameThread(TASKID_TASK_SWITCH, cancelableAfterMs, cancelAltTab, nullptr);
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

#ifdef _DEBUG
static const char *buttonName(WPARAM wParam) {
	switch (wParam) {
		case WM_XBUTTONDOWN: return "WM_XBUTTONDOWN";
		case WM_XBUTTONUP: return "WM_XBUTTONUP";
		case WM_XBUTTONDBLCLK: return "WM_XBUTTONDBLCLK";
		case WM_MOUSEWHEEL: return "WM_MOUSEWHEEL";
		default: return "";
	}
}
#endif

LRESULT CALLBACK LowLevelMouseProc_AltTab(int nCode, WPARAM wParam, LPARAM lParam) {
	// Unlike the keyboard hook, the mouse hook is called and processed properly even if MS TSC is the active window
	// So we let the host do the job and ignore anything on the guest
//	if (TaskManager::isBeingRemoteDesktopd && !config.processAltTabWithMouseButtonsEvenFromRdp) {
//#ifdef _DEBUG
//		printf("Ignoring mouse event because in remote desktop session\n");
//#endif
//		return CallNextHookEx(NULL, nCode, wParam, lParam);
//	}

//#ifdef _DEBUG
//	{
//		MSLLHOOKSTRUCT *mllStruct = (MSLLHOOKSTRUCT*)lParam;
//		bool injected = mllStruct->flags & LLMHF_INJECTED || mllStruct->flags & LLMHF_LOWER_IL_INJECTED;
//		printf("Mouse%s, w=%llx (%s), for ignore=%zd\n", injected ? " (inj.)" : "", wParam, buttonName(wParam), mouseEventsToIgnore.size());
//	}
//#endif

	// See if we should ignore the event
	for (auto it = mouseEventsToIgnore.begin(); it != mouseEventsToIgnore.end(); ++it) {
		if (*it == wParam) {
#ifdef _DEBUG
			MSLLHOOKSTRUCT *mllStruct = (MSLLHOOKSTRUCT*)lParam;
			printf("Ignored event %s! (%d)\n", buttonName(wParam), GET_WHEEL_DELTA_WPARAM(mllStruct->mouseData));
#endif
			mouseEventsToIgnore.erase(it);
			return CallNextHookEx(NULL, nCode, wParam, lParam);
		}
	}

	if (config.altTabWithMouseButtons && nCode >= 0 && (wParam == WM_XBUTTONDOWN || wParam == WM_XBUTTONUP)) {
		if (TaskManager::IsBeingRemoteDesktopd()) {
			// TODO move the focus on a window in order to do alt-tab
		}

		MSLLHOOKSTRUCT *mllStruct = (MSLLHOOKSTRUCT*)lParam;
		bool isGoingDown = wParam == WM_XBUTTONDOWN, isGoingUp = wParam == WM_XBUTTONUP;
		int button = mllStruct->mouseData >> 16;

		if (button & XBUTTON2) {
			if (isGoingDown) {
				if (KbdHook::ctrlDown()) {
					// TODO: documentation: ctrl+XBUTTON2 with altTabWithMouseButtons => Win+Tab
					TaskManager::RunLaterOnSameThread(Desktop::ShowTaskView);
					return 1;
				}

				if (TaskManager::IsBeingRemoteDesktopd()) {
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

	if (config.scrollAccelerationEnabled && nCode >= 0 && wParam == WM_MOUSEWHEEL) {
		MSLLHOOKSTRUCT *mllStruct = (MSLLHOOKSTRUCT*)lParam;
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
			TaskManager::Run([=] {
				INPUT input;
				ZeroMemory(&input, sizeof(input));
				input.type = INPUT_MOUSE;
				input.mi.mouseData = mouseDelta;
				input.mi.dwExtraInfo = 0x8;
				input.mi.dwFlags = MOUSEEVENTF_WHEEL;
				SendInput(1, &input, sizeof(input));
				//printf("INJECTED %d\n", GET_WHEEL_DELTA_WPARAM(mllStruct->mouseData));
			});
			return 1;
		}
		else if (config.scrollAccelerationSendMultipleMessages && consecutiveScrolls >= 1.5f) {
			int messageCount = int(roundf(consecutiveScrolls - 1.0f));
			TaskManager::Run([=] {
				INPUT input;
				ZeroMemory(&input, sizeof(input));
				input.type = INPUT_MOUSE;
				input.mi.mouseData = mouseDelta;
				input.mi.dwFlags = MOUSEEVENTF_WHEEL;
				//printf("Sending %d messages\n", messageCount);
				for (int i = 0; i < messageCount; i++) SendInput(1, &input, sizeof(input));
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
