#pragma once

// Types the AltGr (right Alt) shortcuts defined in config.altGrMappings, including dead keys
struct LayoutTranslator {
	// Both return true if the key must be eaten
	bool processKeyDown(int vkCode, bool shiftPressed);
	bool processKeyUp(int vkCode);

private:
	const AltGrMapping::Entry* pendingDeadKey = nullptr; // waiting for the next key
	bool isRAltDown = false;
	bool didForcePressLCtrl = false;
	vector<int> keysToEatOnPressup;

	void type(const std::wstring& text, bool uppercase);
};

extern LayoutTranslator altGrTranslator;
