#pragma once

namespace Monitor {
	/**
	 * Initialize the system. Call this once at beginning.
	 */
	void init();
	/**
	 * Increase the brightness of the display under the mouse, and apply it to the
	 * display.
	 * @param by by how much to increase it; the value is clamped to the max
	 */
	void increaseBrightnessBy(int by);
	/**
	 * Decrease the brightness of the display under the mouse, and apply it to the
	 * display.
	 * @param by by how much to decrease it; the value is clamped to the min
	 */
	void decreaseBrightnessBy(int by);
}
