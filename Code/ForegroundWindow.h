#pragma once

// Tracks the foreground window, to know when a remote desktop client is in use
namespace ForegroundWindow {
	void init();
	void terminate();

	// True if the foreground window is a remote desktop client (TeamViewer, RustDesk, mstsc, Chrome Remote Desktop)
	bool isRemoteDesktop();
	// Whether our keyboard and mouse hooks don't see the input sent to this window: Windows hides it from us when the window
	// belongs to an elevated (admin) app and we are not elevated ourselves. Also true when we can't tell.
	bool isHiddenFromHooks(HWND hWnd);
}
