#include "Precompiled.h"
#include "ForegroundWindow.h"
#include "KbdHook.h"
#include "MouseHook.h"
#include "Utilities.h"

static HWINEVENTHOOK foregroundHook;
static bool remoteDesktopActive;

static bool isRemoteWindow(const WindowAttributes& hWnd) {
	auto* className = hWnd.getClassName();
	return !strcmp(className, "TV_CClientWindowClass")
		|| !strcmp(className, "RustdeskMultiWindow")
		|| !strcmp(className, "TscShellContainerClass") // Microsoft Remote Desktop (mstsc)
		|| (!strcmp(className, "Chrome_WidgetWin_1") && !strcmp(hWnd.getTitle(), "Chrome Remote Desktop"));
}

static void CALLBACK onForegroundWindowChange(HWINEVENTHOOK, DWORD, HWND hWnd, LONG, LONG, DWORD, DWORD) {
	KbdHook::onForegroundWindowChange();

	WindowAttributes atts(hWnd);
	// There's a bug in Windows 11 (as of december 2026) where it will send the "alt+tab" window as active last, even though we've moved to the next window.
	// We could also use SetWinEventHook(EVENT_SYSTEM_SWITCHEND, EVENT_SYSTEM_SWITCHEND, ...);
	if (!strcmp(atts.getClassName(), "XamlExplorerHostIslandWindow")) return;

#ifdef _DEBUG
	printf("Switched to window: %s\n", atts.getClassName());
#endif

	const bool remoteWindow = isRemoteWindow(atts);
	remoteDesktopActive = remoteWindow;
	if (remoteWindow) {
		TaskManager::RunNamedLaterOnSameThread(TASKID_REFRESH_HOOKS, [] {
			KbdHook::refresh();
			MouseHook::refresh();
		}, 100);
	}
	else TaskManager::CancelNamedOnSameThread(TASKID_REFRESH_HOOKS);
}

void ForegroundWindow::init() {
	foregroundHook = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND,
		NULL, onForegroundWindowChange, 0, 0, WINEVENT_OUTOFCONTEXT);
	remoteDesktopActive = isRemoteWindow(GetForegroundWindow());
}

void ForegroundWindow::terminate() {
	if (foregroundHook) UnhookWinEvent(foregroundHook);
	foregroundHook = NULL;
}

bool ForegroundWindow::isRemoteDesktop() {
	if (!foregroundHook) return isRemoteWindow(GetForegroundWindow());
	return remoteDesktopActive;
}
