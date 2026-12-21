#pragma once

// The "Advanced" button of the quick settings menu: a regular window, which stays open, with live debugging info (keys,
// keyboard layout, foreground window) and the about info. Must be used from the main thread.
namespace AdvancedWindow {
	void show();
}
