#pragma once

#include <string>

struct ModifierState;

// A key combination, written like "Ctrl+Win+R" in config.json: modifiers (Ctrl, Win, Alt, Shift, Caps, or one side like
// RWin) then a key, in any case. Keys used for typing (letters, digits, arrows, Space...) need a modifier. An empty string
// leaves it unassigned.
struct Shortcut {
	BYTE vkCode = 0; // 0 if unassigned
	int modifiers = 0; // Mod:: flags
	int sides = 0; // modifiers that must be one side (e.g. RWin, which also sets Mod::Win): bits of Shortcut.cpp's modifierNames

	Shortcut() = default;
	Shortcut(const char* text); // for defaults: the text must be valid

	// False with an error message if the text is invalid
	static bool parse(const char* text, Shortcut& result, std::string& error);
	std::string toString() const;

	// Whether this key, with the modifiers currently pressed, triggers the shortcut. The `allowed` modifiers (Mod:: flags)
	// may be pressed too.
	bool matches(DWORD vkCode, const ModifierState& pressed, int allowed = 0) const;

	static bool fromJson(const JsonValue& value, Shortcut& result, std::string& error);
	JsonWriterNode toJson() const;
};

// A single key, written like "RWin" or "F13" in config.json. Unlike Shortcut, any key is accepted, including a modifier
// alone, which must then have a side: "LWin", "RCtrl", "RShift"... An empty string means none.
struct Key {
	BYTE vkCode = 0; // 0 if none

	Key() = default;
	Key(const char* text); // for defaults: the text must be valid

	// False with an error message if the text is invalid
	static bool parse(const char* text, Key& result, std::string& error);
	std::string toString() const;

	static bool fromJson(const JsonValue& value, Key& result, std::string& error);
	JsonWriterNode toJson() const;
};
