#pragma once

// Screen color adjustment (black level, addition, multiplication, saturation, temperature), applied through the Magnification API
// so that it also works on HDR screens. Must be used from the main thread.
namespace ColorEffectsWindow {
	void init(); // Applies the saved settings
	void showWindow(); // Window with a slider per setting
}
