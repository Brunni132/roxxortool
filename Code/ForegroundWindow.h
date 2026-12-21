#pragma once

// Tracks the foreground window, to know when a remote desktop client is in use
namespace ForegroundWindow {
	void init();
	void terminate();

	// True if the foreground window is a remote desktop client (TeamViewer, RustDesk, mstsc, Chrome Remote Desktop)
	bool isRemoteDesktop();
}
