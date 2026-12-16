#pragma once

namespace StatusWindow {
	inline constexpr bool verboseStatusMessages = false;

	extern void showBrightness(int brightnessLevel);
	extern void showVolume(bool logarithmic, double volumeLevel);
	extern void showCapsLock(bool enabled);
	extern void ShowBlocked();

	extern void showMessage(const char *message, int timeToLeaveOpen);
	extern void hideMessage();
}
