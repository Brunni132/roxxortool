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

void Config::process(ProcessContext& context, JsonNode *obj, JsonWriterNode *serializer) {
	bool success =
		DEFINE_PROPERTY(closeWindowWith, Shortcut("Win+Q"))
		|| DEFINE_PROPERTY(minimizeWindowWith, Shortcut("Win+H"))
		|| DEFINE_PROPERTY(settingsMenuWith, Shortcut("Ctrl+Win+R"))
		|| DEFINE_PROPERTY(toggleMicWith, Shortcut("Win+Alt+M"))
		|| DEFINE_PROPERTY(focusTaskbarWith, Shortcut("Win+Esc"))
		|| DEFINE_PROPERTY(replaceStartMenuWith, Shortcut(""))
		|| DEFINE_PROPERTY(replaceCopilotKeyWith, Key(""))
		|| DEFINE_PROPERTY(altTabWithMouseButtons, false)
		|| DEFINE_PROPERTY(toggleDarkTheme, ThemeToggle::Both)
		|| DEFINE_PROPERTY(openQuickAccessWith, Shortcut(""))
		|| DEFINE_PROPERTY(openUserFolderWith, Shortcut(""))
		|| DEFINE_PROPERTY(openThisPcWith, Shortcut(""))
		|| DEFINE_PROPERTY(toggleHideFoldersWith, Shortcut("Ctrl+H"))
		|| DEFINE_PROPERTY(contextMenuWith, Key(""))
		|| DEFINE_PROPERTY(contextMenuOpensExtendedMenu, false)
		|| DEFINE_PROPERTY(capsLock, CapsLockMode::Notify)
		|| DEFINE_PROPERTY(decreaseBrightnessWith, Shortcut("Ctrl+Win+F9"))
		|| DEFINE_PROPERTY(increaseBrightnessWith, Shortcut("Ctrl+Win+F10"))
		|| DEFINE_PROPERTY(brightnessIncrementQuantity, 5)
		|| DEFINE_PROPERTY(brightnessCacheDuration, 3000L)
		|| DEFINE_PROPERTY(wmiLogarithmicBrightness, false)
		|| DEFINE_PROPERTY(useDdcCi, true)
		|| DEFINE_PROPERTY(captureHardwareVolumeKeys, false)
		|| DEFINE_PROPERTY(logarithmicVolume, false)
		|| DEFINE_PROPERTY(volumeIncrementQuantity, 1.5f)
		|| DEFINE_PROPERTY(decreaseVolumeWith, Shortcut("Ctrl+Win+Down"))
		|| DEFINE_PROPERTY(increaseVolumeWith, Shortcut("Ctrl+Win+Up"))
		|| DEFINE_PROPERTY(stopMediaWith, Shortcut("Ctrl+Win+F5"))
		|| DEFINE_PROPERTY(previousTrackWith, Shortcut("Ctrl+Win+F6"))
		|| DEFINE_PROPERTY(nextTrackWith, Shortcut("Ctrl+Win+F7"))
		|| DEFINE_PROPERTY(playPauseWith, Shortcut("Ctrl+Win+F8"))
		|| DEFINE_PROPERTY(scrollAccelerationEnabled, false)
		|| DEFINE_PROPERTY(scrollAccelerationBaseValue, 0)
		|| DEFINE_PROPERTY(scrollAccelerationFactor, 0.0f)
		|| DEFINE_PROPERTY(scrollAccelerationIntertia, 50)
		|| DEFINE_PROPERTY(scrollAccelerationMaxScrollFactor, 2000.0f)
		|| DEFINE_PROPERTY(scrollAccelerationSendMultipleMessages, false)
		|| DEFINE_PROPERTY(switchAppsWithCtrlNumpad, false)
		|| DEFINE_PROPERTY(noNumPad, false)
		|| DEFINE_PROPERTY(selectLastTaskWithWinT, false)
		|| DEFINE_PROPERTY(iAmAMac, false)
		|| DEFINE_PROPERTY(selectHiraganaByDefault, false)
		|| DEFINE_PROPERTY(selectHiraganaDelay, 200)
		|| DEFINE_PROPERTY(suspendSystemWith, Shortcut(""))
		|| DEFINE_PROPERTY(startScreenSaverWith, Shortcut(""))
		|| DEFINE_PROPERTY(capsPageControls, false)
		|| DEFINE_PROPERTY(capsDesktopSwitcher, false)
		|| DEFINE_PROPERTY(keyboardResetDelay, 1.5f)
		|| DEFINE_PROPERTY(stickyAltTabWith, Shortcut(""))
		|| DEFINE_PROPERTY(taskViewWith, Shortcut(""))
		|| DEFINE_PROPERTY(japaneseWindowsKeyboard, false)
		|| DEFINE_PROPERTY(japaneseMacBookPro, false)
		|| DEFINE_PROPERTY(japaneseMacKeyboard, false)
		|| DEFINE_PROPERTY(altGrMappingsEnabled, false)
		|| DEFINE_PROPERTY(altGrMappings, AltGrMapping::defaults());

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
