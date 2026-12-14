#pragma once

#include <functional>

namespace Desktop {
	void ShowStartMenu();
	void FocusTaskBar(std::function<void()> andRun);
	void ShowTaskView();
	void SwitchToDesktop(int index); // Zero-based
	void SwitchToAdjacentDesktop(int direction); // -1 left, +1 right
}
