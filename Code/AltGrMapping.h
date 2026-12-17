#pragma once

#include <string>
#include <vector>

// AltGr (right Alt) shortcuts (none if empty). In config.json, an object where:
// - each key is the character typed by the key on your layout ("E", ";", "[", " "...),
// - each value is either the text to type (uppercased if Shift is held), or for a dead key, an object mapping the next key
//   to its text. A dead key's " " entry is its own text, typed before any next key that isn't listed.
struct AltGrMapping {
	struct Outcome { WCHAR key; std::wstring text; };
	struct Entry {
		WCHAR key;
		std::wstring text;
		std::vector<Outcome> deadKeyOutcomes; // non-empty for a dead key
	};
	std::vector<Entry> entries;

	static const AltGrMapping& defaults(); // French accents and punctuation
	static bool fromJson(const JsonValue& value, AltGrMapping& result, std::string& error);
	JsonWriterNode toJson() const;
};
