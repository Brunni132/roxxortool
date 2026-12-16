#include "Precompiled.h"
#include "Config.h"
#include "Main.h"

Config config;

#define DEFINE_PROPERTY(name, default_value) processProperty(context, obj, serializer, name, ""#name, default_value)

// Shows the problem, opens config.json for editing, and restarts the app once the editor is closed
[[noreturn]] static void reportInvalidValue(const char* propertyName, const string& problem) {
	const string message = string("Invalid value for ") + propertyName + " in config.json: " + problem
		+ ".\nThe app will restart after you fix it and close the text editor.";
	MessageBox(NULL, message.c_str(), "Invalid config file", MB_ICONERROR);
	Main::editConfigThenRelaunch();
	exit(EXIT_FAILURE);
}

// The French shortcuts (written with \u escapes, as this file isn't compiled as UTF-8)
static const AltGrMapping& defaultAltGrMappings() {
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

void Config::process(ProcessContext& context, JsonNode *obj, JsonWriterNode *serializer) {
	//unsigned short defaultGammaCurve[3 * 256];
	//memset(defaultGammaCurve, 0, sizeof(defaultGammaCurve));

	bool success =
		DEFINE_PROPERTY(toggleHideFolders, true)
		//|| DEFINE_PROPERTY(rightCtrlContextMenu, false)
		|| DEFINE_PROPERTY(startScreenSaverWithInsert, false)
		|| DEFINE_PROPERTY(smoothVolumeControl, true)
		|| DEFINE_PROPERTY(logarithmicVolume, true)
		|| DEFINE_PROPERTY(volumeIncrementQuantity, 1.5f)
		|| DEFINE_PROPERTY(winAltMToggleMic, true)
		|| DEFINE_PROPERTY(toggleDarkTheme, ThemeToggle::Yes)
		|| DEFINE_PROPERTY(brightnessControl, true)
		|| DEFINE_PROPERTY(wmiLogarithmicBrightness, false)
		|| DEFINE_PROPERTY(useDdcCi, true)
		|| DEFINE_PROPERTY(brightnessIncrementQuantity, 5)
		|| DEFINE_PROPERTY(allowNegativeBrightness, false)
		|| DEFINE_PROPERTY(autoApplyGammaCurveDelay, 0)
		|| DEFINE_PROPERTY(useSoftMediaKeys, false)
		|| DEFINE_PROPERTY(forceReapplyGammaOnBrightnessChange, false)
		|| DEFINE_PROPERTY(reloadConfigWithCtrlWinR, true)
		|| DEFINE_PROPERTY(iAmAMac, false)
		|| DEFINE_PROPERTY(multiDesktopLikeApplicationSwitcher, true)
		|| DEFINE_PROPERTY(winEOpensThisPC, false)
		|| DEFINE_PROPERTY(winEOpensYourFiles, false)
		|| DEFINE_PROPERTY(winFOpensYourFiles, false)
		|| DEFINE_PROPERTY(winHHidesWindow, true)
		|| DEFINE_PROPERTY(noNumPad, false)
		|| DEFINE_PROPERTY(rightShiftContextMenu, false)
		|| DEFINE_PROPERTY(rightShiftContextMenuOpensExtendedMenu, false)
		|| DEFINE_PROPERTY(brightnessCacheDuration, 3000L)
		|| DEFINE_PROPERTY(closeWindowWithWinQ, false)
		|| DEFINE_PROPERTY(altGraveToStickyAltTab, false)
		|| DEFINE_PROPERTY(winTSelectsLastTask, false)
		|| DEFINE_PROPERTY(altTabWithMouseButtons, false)
		|| DEFINE_PROPERTY(selectHiraganaByDefault, false)
		|| DEFINE_PROPERTY(selectHiraganaDelay, 200)
		|| DEFINE_PROPERTY(japaneseMacBookPro, false)
		|| DEFINE_PROPERTY(japaneseWindowsKeyboard, false)
		|| DEFINE_PROPERTY(japaneseMacKeyboard, false)
		|| DEFINE_PROPERTY(winSSuspendsSystem, false)
		|| DEFINE_PROPERTY(doNotUseWinSpace, false)
		|| DEFINE_PROPERTY(altGrMappings, defaultAltGrMappings())
		|| DEFINE_PROPERTY(resetDefaultGammaCurve, false)
		|| DEFINE_PROPERTY(scrollAccelerationEnabled, false)
		|| DEFINE_PROPERTY(scrollAccelerationFactor, 0.0f)
		|| DEFINE_PROPERTY(scrollAccelerationIntertia, 50)
		|| DEFINE_PROPERTY(scrollAccelerationMaxScrollFactor, 2000.0f)
		|| DEFINE_PROPERTY(scrollAccelerationSendMultipleMessages, false)
		|| DEFINE_PROPERTY(scrollAccelerationBaseValue, 0)
		|| DEFINE_PROPERTY(capsPageControls, false)
		|| DEFINE_PROPERTY(capsDesktopSwitcher, false)
		|| DEFINE_PROPERTY(disableCapsLock, false)
		|| DEFINE_PROPERTY(disableWinKey, 0)
		|| DEFINE_PROPERTY(disableCopilotKey, false)
		|| DEFINE_PROPERTY(alternateWinKey, 0)
		|| DEFINE_PROPERTY(winEscToFocusTaskbar, true);

	if (obj && !success) {
		context.errors.push_back(string("Unrecognized entry ") + obj->key);
	}
}

template<typename T>
bool Config::processProperty(ProcessContext& context, JsonNode* for_read, JsonWriterNode* for_write, T& property, const char* property_name, const T& default_value) {
	if (!for_read && !for_write) {
		context.found_props[property_name] = false;
		if constexpr (std::is_array_v<T>) std::copy(std::begin(default_value), std::end(default_value), std::begin(property));
		else property = default_value;
	}
	else if (for_read && !strcmp(for_read->key, property_name)) {
		context.found_props[property_name] = true;

		if constexpr (std::is_same_v<T, bool>) {
			property = for_read->value.toBool();
		}
		else if constexpr (std::is_same_v<T, std::string>) {
			property = for_read->value.toString();
		}
		else if constexpr (std::is_arithmetic_v<T>) {
			property = static_cast<T>(for_read->value.toNumber());
		}
		else if constexpr (std::is_enum_v<T>) {
			const char* value = for_read->value.getTag() == JSON_TAG_STRING ? for_read->value.toString() : "";
			string expected;
			for (const auto& entry : enumNames(T{})) {
				if (!strcmp(entry.name, value)) {
					property = entry.value;
					return true;
				}
				expected += string(expected.empty() ? "\"" : ", \"") + entry.name + "\"";
			}
			reportInvalidValue(property_name, "expected " + expected);
		}
		else if constexpr (requires (const JsonValue& value, T& result, string& error) { T::fromJson(value, result, error); }) {
			string error;
			if (!T::fromJson(for_read->value, property, error)) reportInvalidValue(property_name, error);
		}
		else if constexpr (std::is_array_v<T>) { // raw arrays (e.g., int property[5])
			using ElementType = std::remove_extent_t<T>;
			constexpr size_t ArraySize = std::extent_v<T>;

			// The entry is recognized even when invalid, so the errors below are about its value
			if (for_read->value.getTag() != JSON_TAG_ARRAY) {
				context.errors.push_back(string(property_name) + ": expected an array");
				return true;
			}

			size_t index = 0;
			std::fill(std::begin(property), std::end(property), ElementType{});
			for (auto obj : for_read->value) {
				if (index >= ArraySize) {
					context.errors.push_back(string(property_name) + ": too many values (at most " + std::to_string(ArraySize) + ")");
					break;
				}
				property[index++] = static_cast<ElementType>(obj->value.toNumber());
			}
		}
		else {
			static_assert(always_false_v<T>, "Unsupported type passed to processProperty");
		}
		return true;
	}
	else if (for_write) {
		if constexpr (std::is_array_v<T>) {
			JsonWriterNode values;
			for (const auto& value : property) {
				JsonWriterNode valueNode(std::to_string(value));
				values.put(valueNode);
			}
			for_write->put(property_name, values);
		}
		else if constexpr (std::is_enum_v<T>) {
			for (const auto& entry : enumNames(T{}))
				if (entry.value == property) for_write->put(property_name, entry.name);
		}
		else if constexpr (requires { property.toJson(); }) {
			JsonWriterNode node = property.toJson();
			for_write->put(property_name, node);
		}
		else for_write->put(property_name, property);
	}
	return false;
}

void Config::readFile() {
	ProcessContext context;
	// Init to default values and count recognized properties
	process(context);

	// Read & parse file
	FILE *fp = fopen("config.json", "rb");
	if (!fp) {
		switch (MessageBox(NULL, "Cannot open config.json, do you want to create one for you?\nInspect it, then start the app again.", "Cannot start", MB_ICONWARNING | MB_OKCANCEL)) {
		case IDOK:
			writeSampleFile("config.json", true);
		case IDCANCEL:
			exit(EXIT_FAILURE);
			break;
		}
	}
	fseek(fp, 0, SEEK_END);
	size_t buffer_size = ftell(fp) + 1;
	fseek(fp, 0, SEEK_SET);
	char *buffer = (char *)malloc(buffer_size);
	fread(buffer, 1, buffer_size - 1, fp);
	fclose(fp);
	buffer[buffer_size - 1] = 0;
	// Skip the UTF-8 byte order mark that some editors (e.g. Notepad's "UTF-8 with BOM") put at the start
	char *json = buffer;
	if (!strncmp(json, "\xEF\xBB\xBF", 3)) json += 3;
	char *endptr;
	JsonValue value;
	JsonAllocator allocator;
	JsonParseStatus status = json_parse(json, &endptr, &value, allocator);
	if (status != JSON_PARSE_OK) {
		char error[1024];
		sprintf_s(error, "Error at %ld, status: %d\n", long(endptr - json), status);
		context.errors.push_back(error);
	}
	else {
		// Parse file itself
		for (auto obj : value)
			process(context, obj);

		for (auto prop : context.found_props) {
			if (!prop.second) {
				context.errors.push_back(string("Missing entry: ") + prop.first);
			}
		}
	}

	if (!context.errors.empty()) {
		std::string message("The following happened when loading the JSON config file:");
		for (string &error : context.errors) {
			message.append("\n- ").append(error);
		}
		message.append("\nThis can be normal after an update. We can fix the file for you if you click on Yes (current is renamed as config.old.json), start as is if you click on No, or quit if you click on Cancel.");

		switch (MessageBox(NULL, message.c_str(), "Invalid config file", MB_ICONWARNING | MB_YESNOCANCEL)) {
		case IDYES:
			DeleteFile("config.old.json");
			if (!MoveFile("config.json", "config.old.json")) {
				LPSTR messageBuffer = nullptr;
				size_t size = FormatMessageA(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
					NULL, GetLastError(), MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT), (LPSTR)&messageBuffer, 0, NULL);
				MessageBox(NULL, messageBuffer, "Unable to rename the file to config.old.json", MB_ICONEXCLAMATION);
				exit(EXIT_FAILURE);
			}
			else
				writeSampleFile("config.json", false);
			break;
		case IDCANCEL:
			exit(EXIT_FAILURE);
			break;
		case IDNO:
			break;
		}
	}
}

void Config::writeSampleFile(const char *fname, bool showInExplorer) {
	ProcessContext context;
	JsonWriterNode node;
	FILE *outFile = fopen(fname, "w");
	if (outFile) {
		process(context, nullptr, &node);
		writeJson(node, outFile);
		fclose(outFile);

		if (showInExplorer) {
			char directoryAnsi[1024];
			char fullCommand[1080];
			GetCurrentDirectory(numberof(directoryAnsi), directoryAnsi);
			sprintf_s(fullCommand, "/select,%s\\%s", directoryAnsi, fname);
			ShellExecute(NULL, "open", "explorer.exe", fullCommand, directoryAnsi, SW_SHOW);
		}
	}
	else {
		MessageBox(NULL, "Unable to create file in this directory, please check your rights", "Error", MB_ICONEXCLAMATION);
	}
}
