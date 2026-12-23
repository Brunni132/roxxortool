#pragma once

// settingsMenuWith (Ctrl+Win+R): big buttons to edit the configuration, toggle the theme, adjust the
// screen colors or open the Advanced window.
// A second press closes it.
// Must be used from the main thread.
namespace QuickMenuWindow {
	// Once open, releases the modifiers still held 10 ms later, then calls afterReleasingModifiers (if given). When the
	// call closes the menu instead, neither happens.
	void show(function<void()> afterReleasingModifiers = nullptr);
}
