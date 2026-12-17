#include "Precompiled.h"
#include "AltGrMapping.h"

using std::string;

// The French shortcuts
const AltGrMapping& AltGrMapping::defaults() {
	static const AltGrMapping mappings = { {
		{ L'E', L"é" },                  // é
		{ L'C', L"ç" },                  // ç
		{ L'A', L"à" },                  // à
		{ L';', L"…" },                  // …
		{ L'[', L"« " },            // « followed by an unbreakable space
		{ L']', L" »" },            // » preceded by an unbreakable space
		{ L' ', L" " },                  // unbreakable space
		{ L'U', L"`", { { L'A', L"à" }, { L'E', L"è" }, { L'I', L"ì" }, { L'O', L"ò" }, { L'U', L"ù" }, { L' ', L"`" } } },
		{ L'I', L"^", { { L'A', L"â" }, { L'E', L"ê" }, { L'I', L"î" }, { L'O', L"ô" }, { L'U', L"û" }, { L' ', L"^" } } },
		{ L'O', L"¨", { { L'A', L"ä" }, { L'E', L"ë" }, { L'I', L"ï" }, { L'O', L"ö" }, { L'U', L"ü" }, { L' ', L"¨" } } },
		{ L'P', L"´", { { L'A', L"á" }, { L'E', L"é" }, { L'I', L"í" }, { L'O', L"ó" }, { L'U', L"ú" }, { L' ', L"´" } } },
		{ L'N', L"~", { { L'N', L"ñ" }, { L' ', L"~" } } },
	} };
	return mappings;
}

static std::wstring fromUtf8(const char* text) {
	std::wstring result(MultiByteToWideChar(CP_UTF8, 0, text, -1, nullptr, 0), L'\0');
	MultiByteToWideChar(CP_UTF8, 0, text, -1, result.data(), int(result.size()));
	result.pop_back(); // terminating null
	return result;
}

// As the contents of a JSON string (without the quotes): UTF-8, with invisible characters escaped so that they show in the file
static string toJsonString(const std::wstring& text) {
	string result;
	for (WCHAR c : text) {
		if (c == L'"' || c == L'\\') result += string("\\") + char(c);
		else if (c < 0x20 || c == 0xA0 || (c >= 0x2000 && c <= 0x200F) || c == 0x202F) {
			char escaped[8];
			sprintf_s(escaped, "\\u%04x", c);
			result += escaped;
		}
		else {
			char utf8[4];
			result.append(utf8, WideCharToMultiByte(CP_UTF8, 0, &c, 1, utf8, sizeof(utf8), nullptr, nullptr));
		}
	}
	return result;
}

static bool parseAltGrKey(const char* text, WCHAR& key, string& error) {
	const std::wstring wide = fromUtf8(text);
	if (wide.size() != 1) {
		error = string("\"") + text + "\" should be a single character (the one typed by the key)";
		return false;
	}
	key = wide[0];
	return true;
}

bool AltGrMapping::fromJson(const JsonValue& value, AltGrMapping& result, string& error) {
	if (value.getTag() != JSON_TAG_OBJECT) {
		error = "expected an object";
		return false;
	}
	result.entries.clear();
	for (auto node : value) {
		Entry entry;
		if (!parseAltGrKey(node->key, entry.key, error)) return false;

		if (node->value.getTag() == JSON_TAG_STRING) {
			entry.text = fromUtf8(node->value.toString());
		}
		else if (node->value.getTag() == JSON_TAG_OBJECT) {
			for (auto outcomeNode : node->value) {
				Outcome outcome;
				if (!parseAltGrKey(outcomeNode->key, outcome.key, error)) return false;
				if (outcomeNode->value.getTag() != JSON_TAG_STRING) {
					error = string("\"") + node->key + "\" > \"" + outcomeNode->key + "\" should be a text";
					return false;
				}
				outcome.text = fromUtf8(outcomeNode->value.toString());
				if (outcome.key == L' ') entry.text = outcome.text;
				entry.deadKeyOutcomes.push_back(outcome);
			}
			if (entry.deadKeyOutcomes.empty()) {
				error = string("\"") + node->key + "\" is an empty dead key";
				return false;
			}
		}
		else {
			error = string("\"") + node->key + "\" should be a text, or an object for a dead key";
			return false;
		}
		result.entries.push_back(entry);
	}
	return true;
}

JsonWriterNode AltGrMapping::toJson() const {
	// An empty node isn't written at all, so write {} explicitly to keep the feature disabled
	if (entries.empty())
		return JsonWriterNode("{}");
	JsonWriterNode node;
	for (const Entry& entry : entries) {
		const string key = toJsonString(std::wstring(1, entry.key));
		if (entry.deadKeyOutcomes.empty()) {
			JsonWriterNode text('"' + toJsonString(entry.text) + '"');
			node.put(key, text);
		}
		else {
			JsonWriterNode outcomes;
			for (const Outcome& outcome : entry.deadKeyOutcomes) {
				JsonWriterNode text('"' + toJsonString(outcome.text) + '"');
				outcomes.put(toJsonString(std::wstring(1, outcome.key)), text);
			}
			node.put(key, outcomes);
		}
	}
	return node;
}
