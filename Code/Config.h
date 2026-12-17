#pragma once

#include "Ref.h"
#include "Shortcut.h"
#include <map>
#include <span>

extern char originalExeCommand[1024];

// Enum properties are written as strings in config.json; enumNames lists the accepted ones
template<typename E> struct EnumName { const char* name; E value; };

enum class ThemeToggle { AppsOnly, Both };
inline std::span<const EnumName<ThemeToggle>> enumNames(ThemeToggle) {
	static constexpr EnumName<ThemeToggle> names[] = { { "appsonly", ThemeToggle::AppsOnly }, { "both", ThemeToggle::Both } };
	return names;
}

enum class FolderShortcut { No, QuickAccess, UserFolder };
inline std::span<const EnumName<FolderShortcut>> enumNames(FolderShortcut) {
	static constexpr EnumName<FolderShortcut> names[] = { { "no", FolderShortcut::No }, { "quickaccess", FolderShortcut::QuickAccess }, { "userfolder", FolderShortcut::UserFolder } };
	return names;
}

enum class CapsLockMode { No, Notify, Disable, Media }; // Media: like Notify, and Caps Lock on switches to media keys
inline std::span<const EnumName<CapsLockMode>> enumNames(CapsLockMode) {
	static constexpr EnumName<CapsLockMode> names[] = { { "no", CapsLockMode::No }, { "notify", CapsLockMode::Notify }, { "disable", CapsLockMode::Disable }, { "media", CapsLockMode::Media } };
	return names;
}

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

	static bool fromJson(const JsonValue& value, AltGrMapping& result, std::string& error);
	JsonWriterNode toJson() const;
};

struct Config: public RefClass {
	// The right control key becomes the context menu key
	//bool rightCtrlContextMenu;
	Shortcut closeWindowWith;
	Shortcut minimizeWindowWith;
	bool scrollAccelerationEnabled;
	float scrollAccelerationFactor;
	int scrollAccelerationIntertia;
	float scrollAccelerationMaxScrollFactor;
	bool scrollAccelerationSendMultipleMessages;
	// If nonzero, ignores all scroll events that are not equal to this. Typically 120.
	int scrollAccelerationBaseValue;
	bool altTabWithMouseButtons;
	// Brightness control if a monitor supporting DDC/CI is connected.
	bool brightnessControl;
	int brightnessIncrementQuantity;
	// Keep the current brightness in cache for the following duration before rereading it (milliseconds)
	long brightnessCacheDuration;
	bool useDdcCi;
	// Set that to true on a Mac, it will use a logarithmic scale ofr the brightness setting.
	bool wmiLogarithmicBrightness;
	// Enables smoother, volume control (necessary if the keyboard has volume control), optionally logarithmic if logarithmicVolume is true
	bool smoothVolumeControl;
	bool logarithmicVolume;
	// For a single press, uses this value; for a press with Shift, does it 1 unit always.
	float volumeIncrementQuantity;
	Shortcut toggleMicWith;
	// What the "Toggle dark/light theme" button of the Ctrl+Win+R menu affects: "both" (apps and Windows/taskbar) or "appsonly"
	ThemeToggle toggleDarkTheme;
	// Ctrl+Win+Home: stop, End: play/pause, PgUp: previous, PgDn: next, F5: stop, F6: previous track, F7: next track, F8: play/pause, F11/F12 for volume down/up.
	bool useSoftMediaKeys;
	bool switchAppsWithCtrlNumpad;
	// Uses LWin+[0-9] instead of Ctrl+[num0-num9] to switch tasks
	bool noNumPad;
	Shortcut settingsMenuWith;
	// Mac specifics
	// Eat accidental left/right presses after home/end on Mac
	bool iAmAMac;
	// Also bring the context menu when pressing on Right Shift
	bool rightShiftContextMenu;
	bool rightShiftContextMenuOpensExtendedMenu;
	FolderShortcut winEOpens;
	FolderShortcut winFOpens;
	bool selectLastTaskWithWinT;
	// Sends Ctrl+Caps after Win+Space or Left Alt + Left Shift
	bool selectHiraganaByDefault;
	int selectHiraganaDelay;
	Shortcut suspendSystemWith;
	bool doNotUseWinSpace;
	bool altGrMappingsEnabled;
	AltGrMapping altGrMappings; // kept even when disabled, as an example
	// Toggle hidden folder view in explorer by pressing Ctrl+H
	bool toggleHideFolders;
	// Start screensaver using Insert key
	bool startScreenSaverWithInsert;
	bool altGraveToStickyAltTab;
	CapsLockMode capsLock;
	bool capsPageControls;
	// CapsLock+J/K: previous/next virtual desktop, CapsLock+I: task view
	bool capsDesktopSwitcher;
	// If set to non-zero, disables the win key but only for a short press, still allows it to open if the following char (key code is the value of disableWinKey) is pressed along with it
	int disableWinKey;
	bool disableCopilotKey; // left win + left shift + F23
	int alternateWinKey;
	Shortcut focusTaskbarWith;

	bool japaneseMacBookPro;
	bool japaneseMacKeyboard;
	bool japaneseWindowsKeyboard;

	// Reload the values from the config file. Will affect all members of this instance. Must be called at least once before use of the instance.
	void readFile();

private:
	struct ProcessContext {
		std::map<const char*, bool> found_props; // bool: whether they were read
		std::vector<std::string> errors;
	};

	template<typename T>
	bool processProperty(ProcessContext& context, JsonNode* for_read, JsonWriterNode* for_write, T& property, const char* property_name, const T& default_value = {});
	void process(ProcessContext& context, struct JsonNode *obj = NULL, struct JsonWriterNode *serializer = NULL);
	void writeSampleFile(const char *fname, bool showInExplorer);
};

// Common instance to normally query the config from.
extern Config config;

