#include "Precompiled.h"
#include "Shortcut.h"
#include "KbdHook.h"

// In the order they are written. With a side, the modifier must be that key (Shortcut::sides).
static const struct { const char* name; int flag; BYTE vkCode; } modifierNames[] = {
	{ "Ctrl", Mod::Ctrl, 0 }, { "LCtrl", Mod::Ctrl, VK_LCONTROL }, { "RCtrl", Mod::Ctrl, VK_RCONTROL },
	{ "Win", Mod::Win, 0 }, { "LWin", Mod::Win, VK_LWIN }, { "RWin", Mod::Win, VK_RWIN },
	{ "Alt", Mod::Alt, 0 }, { "LAlt", Mod::Alt, VK_LMENU }, { "RAlt", Mod::Alt, VK_RMENU },
	{ "Shift", Mod::Shift, 0 }, { "LShift", Mod::Shift, VK_LSHIFT }, { "RShift", Mod::Shift, VK_RSHIFT },
	{ "Caps", Mod::Caps, 0 },
};
constexpr int modifierCount = int(std::size(modifierNames));

// Keys that are not a letter, a digit or a function key (the first name of a key is the one written).
// Any other key can be given by its virtual-key code, like 0xC1.
static const struct { const char* name; BYTE vkCode; } keyNames[] = {
	{ "Esc", VK_ESCAPE }, { "Escape", VK_ESCAPE }, { "Space", VK_SPACE }, { "Tab", VK_TAB }, { "Enter", VK_RETURN },
	{ "Backspace", VK_BACK }, { "Insert", VK_INSERT }, { "Delete", VK_DELETE }, { "Del", VK_DELETE },
	{ "Home", VK_HOME }, { "End", VK_END }, { "PgUp", VK_PRIOR }, { "PageUp", VK_PRIOR }, { "PgDn", VK_NEXT }, { "PageDown", VK_NEXT },
	{ "Left", VK_LEFT }, { "Up", VK_UP }, { "Right", VK_RIGHT }, { "Down", VK_DOWN },
	{ "PrintScreen", VK_SNAPSHOT }, { "Pause", VK_PAUSE }, { "ContextMenu", VK_APPS },
	// Punctuation keys, named after the US layout: on others, the same physical key may print another character
	{ "Period", VK_OEM_PERIOD }, { "Dot", VK_OEM_PERIOD }, { "Comma", VK_OEM_COMMA }, { "Minus", VK_OEM_MINUS }, { "Plus", VK_OEM_PLUS },
	{ "Semicolon", VK_OEM_1 }, { "Slash", VK_OEM_2 }, { "Backquote", VK_OEM_3 }, { "LeftBracket", VK_OEM_4 },
	{ "Backslash", VK_OEM_5 }, { "RightBracket", VK_OEM_6 }, { "Quote", VK_OEM_7 },
	// Not on a US keyboard: Oem102 is the extra key next to left Shift on European keyboards (<> on many)
	{ "Oem8", VK_OEM_8 }, { "Oem102", VK_OEM_102 },
};

// Keys used for typing or moving around, which would be eaten everywhere if a shortcut used them alone
static bool needsModifier(BYTE vkCode) {
	switch (vkCode) {
		case VK_SPACE: case VK_TAB: case VK_RETURN: case VK_BACK: case VK_DELETE: case VK_ESCAPE:
		case VK_HOME: case VK_END: case VK_PRIOR: case VK_NEXT: case VK_LEFT: case VK_UP: case VK_RIGHT: case VK_DOWN:
			return true;
		default:
			return (vkCode >= 'A' && vkCode <= 'Z') || (vkCode >= '0' && vkCode <= '9')
				|| (vkCode >= VK_OEM_1 && vkCode <= VK_OEM_3) || (vkCode >= VK_OEM_4 && vkCode <= VK_OEM_8) || vkCode == VK_OEM_102;
	}
}

static BYTE keyFromName(const std::string& name) {
	if (name.size() == 1) {
		const char c = (char)toupper((unsigned char)name[0]);
		if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) return c;
	}
	if (name.size() >= 2 && toupper((unsigned char)name[0]) == 'F') {
		const int number = atoi(name.c_str() + 1);
		if (number >= 1 && number <= 24 && std::to_string(number) == name.substr(1)) return BYTE(VK_F1 + number - 1);
	}
	// A virtual-key code: 0x01 to 0xFE
	if (name.size() >= 3 && name.size() <= 4 && name[0] == '0' && tolower((unsigned char)name[1]) == 'x'
		&& isxdigit((unsigned char)name[2]) && (name.size() == 3 || isxdigit((unsigned char)name[3]))) {
		const long code = strtol(name.c_str() + 2, nullptr, 16);
		if (code >= 0x01 && code <= 0xFE) return BYTE(code);
	}
	for (const auto& key : keyNames)
		if (!_stricmp(key.name, name.c_str())) return key.vkCode;
	return 0;
}

// The name written for a key (the first one of the tables)
static std::string nameOfKey(BYTE vkCode) {
	if ((vkCode >= 'A' && vkCode <= 'Z') || (vkCode >= '0' && vkCode <= '9')) return std::string(1, char(vkCode));
	if (vkCode >= VK_F1 && vkCode <= VK_F24) return "F" + std::to_string(vkCode - VK_F1 + 1);
	for (const auto& key : keyNames)
		if (key.vkCode == vkCode) return key.name;
	char code[5];
	sprintf_s(code, "0x%02X", vkCode);
	return code;
}

Shortcut::Shortcut(const char* text) {
	std::string error;
	const bool valid = parse(text, *this, error);
	assert(valid);
}

bool Shortcut::parse(const char* text, Shortcut& result, std::string& error) {
	result = Shortcut();
	if (!*text) return true;

	std::string remaining = text;
	for (;;) {
		const size_t plus = remaining.find('+');
		std::string part = remaining.substr(0, plus);
		part.erase(0, part.find_first_not_of(' '));
		part.erase(part.find_last_not_of(' ') + 1);

		if (plus == std::string::npos) {
			result.vkCode = keyFromName(part);
			const BYTE vk = result.vkCode;
			if (!vk) error = "unknown key \"" + part + "\" in \"" + text + "\"";
			else if ((vk >= VK_SHIFT && vk <= VK_MENU) || vk == VK_CAPITAL || vk == VK_LWIN || vk == VK_RWIN || (vk >= VK_LSHIFT && vk <= VK_RMENU))
				error = "\"" + part + "\" in \"" + text + "\" is a modifier: write it before the key, like \"RShift+F1\"";
			else if (!result.modifiers && needsModifier(vk)) error = "\"" + std::string(text) + "\" needs at least one modifier (Ctrl, Win, Alt, Shift or Caps), as the key is used for typing";
			if (!error.empty()) result = Shortcut();
			return error.empty();
		}

		int index = -1;
		for (int i = 0; i < modifierCount; i++)
			if (!_stricmp(modifierNames[i].name, part.c_str())) index = i;
		if (index < 0) {
			error = "unknown modifier \"" + part + "\" in \"" + text + "\" (expected Ctrl, Win, Alt, Shift or Caps, or one side like RWin)";
			return false;
		}
		result.modifiers |= modifierNames[index].flag;
		if (modifierNames[index].vkCode) result.sides |= 1 << index;
		remaining.erase(0, plus + 1);
	}
}

std::string Shortcut::toString() const {
	if (!vkCode) return "";
	int sidedFlags = 0;
	for (int i = 0; i < modifierCount; i++)
		if (sides & 1 << i) sidedFlags |= modifierNames[i].flag;
	std::string text;
	for (int i = 0; i < modifierCount; i++) {
		const auto& modifier = modifierNames[i];
		const bool written = modifier.vkCode ? (sides & 1 << i) != 0 : (modifiers & modifier.flag) && !(sidedFlags & modifier.flag);
		if (written) text += std::string(modifier.name) + "+";
	}
	return text + nameOfKey(vkCode);
}

bool Shortcut::matches(DWORD vkCode, const ModifierState& pressed, int allowed) const {
	if (!this->vkCode || vkCode != this->vkCode) return false;
	// Right Alt comes with a Left Ctrl on AltGr layouts (and with altGrMappings), so Ctrl doesn't prevent Alt shortcuts
	if (modifiers & Mod::Alt) allowed |= Mod::Ctrl;
	for (int i = 0; i < modifierCount; i++)
		if ((sides & 1 << i) && !pressed.isDown(modifierNames[i].vkCode)) return false;
	return pressed.matches(modifiers, allowed);
}

bool Shortcut::fromJson(const JsonValue& value, Shortcut& result, std::string& error) {
	if (value.getTag() != JSON_TAG_STRING) {
		error = "expected a shortcut such as \"Win+Q\", or \"\" to leave it unassigned";
		return false;
	}
	return parse(value.toString(), result, error);
}

JsonWriterNode Shortcut::toJson() const {
	return JsonWriterNode("\"" + toString() + "\"");
}

Key::Key(const char* text) {
	std::string error;
	const bool valid = parse(text, *this, error);
	assert(valid);
}

bool Key::parse(const char* text, Key& result, std::string& error) {
	result = Key();
	if (!*text) return true;

	std::string name = text;
	name.erase(0, name.find_first_not_of(' '));
	name.erase(name.find_last_not_of(' ') + 1);
	// Modifiers as keys always have a side
	for (const auto& modifier : modifierNames)
		if (modifier.vkCode && !_stricmp(modifier.name, name.c_str())) result.vkCode = modifier.vkCode;
	if (!result.vkCode) result.vkCode = keyFromName(name);
	if (!result.vkCode) error = "unknown key \"" + name + "\" (expected a single key such as \"RWin\", \"LShift\" or \"F13\")";
	return result.vkCode != 0;
}

std::string Key::toString() const {
	if (!vkCode) return "";
	for (const auto& modifier : modifierNames)
		if (modifier.vkCode == vkCode) return modifier.name;
	return nameOfKey(vkCode);
}

bool Key::fromJson(const JsonValue& value, Key& result, std::string& error) {
	if (value.getTag() != JSON_TAG_STRING) {
		error = "expected a key such as \"RWin\", or \"\" for none";
		return false;
	}
	return parse(value.toString(), result, error);
}

JsonWriterNode Key::toJson() const {
	return JsonWriterNode("\"" + toString() + "\"");
}
