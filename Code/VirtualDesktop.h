#pragma once

namespace VirtualDesktop {
	void SwitchToDesktop(int index); // Zero-based
	void SwitchToAdjacentDesktop(int direction); // -1 left, +1 right
}
