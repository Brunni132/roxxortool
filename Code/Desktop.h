#pragma once

#include <functional>

namespace Desktop {
	void ShowStartMenu();
	void FocusTaskBar(function<void()> andRun = nullptr);
	void ShowTaskView(); // Asynchronous, like the desktop switches
	void SwitchToDesktop(int index); // Zero-based
	void SwitchToAdjacentDesktop(int direction); // -1 left, +1 right
	void ToggleDarkTheme(bool appsOnly); // Blocks until running apps were notified
}
