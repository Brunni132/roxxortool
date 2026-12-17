#pragma once

#include <string>

struct ModifierState;

// A key combination, written like "Ctrl+Win+R" in config.json: at least one modifier (Ctrl, Win, Alt, Shift, Caps) then
// a key, in any case. An empty string leaves the shortcut unassigned.
struct Shortcut {
	BYTE vkCode = 0; // 0 if unassigned
	int modifiers = 0; // Mod:: flags

	Shortcut() = default;
	Shortcut(const char* text); // for defaults: the text must be valid

	// False with an error message if the text is invalid
	static bool parse(const char* text, Shortcut& result, std::string& error);
	std::string toString() const;

	// Whether this key, with the modifiers currently pressed, triggers the shortcut
	bool matches(DWORD vkCode, const ModifierState& pressed) const;

	static bool fromJson(const JsonValue& value, Shortcut& result, std::string& error);
	JsonWriterNode toJson() const;
};
