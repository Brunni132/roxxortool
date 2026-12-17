# The Roxxor Tool

~Many small tools to improve your workflow on Windows.~

I decided to publicly release a tool that I've been developing and improving ever since I have got a computer. I have a little nostalgic love for Windows, I know it isn't common, but anyway. And let's admit it, this OS is far from perfect in its default configuration. But it is fairly easy to implement the things missing by yourself.

This tool focuses on very basic functionality that is usually not covered by other tools (else I would simply have used them in the first place). So let's go on with a list of tweaks, associated with their key (which you'll use to enable it in the configuration file).

Options ending with `With` take a shortcut: at least one modifier among Ctrl, Win, Alt, Shift and Caps, then a key (a letter, a digit, F1 to F24, Esc, Space, Tab, Enter, Backspace, Insert, Delete, Home, End, PgUp, PgDn, Left, Up, Right, Down, PrintScreen, Pause or Apps), joined with `+` as in `"Ctrl+Win+R"`. Use `""` to leave it unassigned.

- `closeWindowWith` (default "Win+Q"): press the shortcut to issue an Alt+F4 (better explained this way ^^), basically closing the active window when allowed by the app. Much more comfortable combination to use, especially after coming back from Mac (note though that this only closes the current window, not the full app, but in most cases it's still closer to Mac's Cmd+Q than Cmd+W).
- `minimizeWindowWith` (default "Win+H"): press the shortcut to minimize the current window. Very practical once you get used to it: just activate a window, do what you need on it, then press Win+H to come back to how you were before, like an alt-tab but without cluttering the desktop (and minimized windows take much less resources since they don't refresh). Note that it's similar to Win+Down but without the "restore size" step if the window was maximized.
- `altTabWithMouseButtons`: press the forward button on your mouse to open the app selector. Press for longer to do a standard forward command.
	-> Press Ctrl and the forward mouse button to open the task switcher (Win+Tab) instead. Note that it works with TeamViewer and RustDesk, allowing you to "escape" the input focus to the guest.
- `toggleDarkTheme`: what the "Toggle dark/light theme" button of the Ctrl+Win+R menu affects. `"both"` (default) toggles the theme of apps and of Windows (task bar/start menu/etc.), `"appsonly"` only that of apps. An info popup will confirm the effect.
- `brightnessControl`: enables controlling the brightness of your screen through Ctrl+Win+F9 and F10. It can be used either for your internal panel (possibly replacing the manufacturer tool if it proves to be badly designed or a resource hog like often), either for your external screen. The screen affected by this command is the one on which the active window is. Note that this won't work on a TV since the DDC/CI protocol is not supported. It will work on most monitors though, but you might have to enable the DDC/CI option somewhere from the OSD to enable for that. Try it if the brightness is stuck to 0.
	- Shift can be held to make smaller increments.
	- Driven by `brightnessIncrementQuantity`, `brightnessCacheDuration` (time in ms in which the brightness is kept in memory before querying again the panel's current brightness; this is useful if you use the adaptive display feature -- try setting it to 0 to see what I mean).
	- If `wmiLogarithmicBrightness` is set to true (and `brightnessControl` active), and the target panel is the internal LCD (i.e. your mouse/active app is on this monitor when you press the shortcut), applies a non linear curve to compensate for the poor driver. With this setting, changing from 10% to 15% will have the same visual effect as changing from 90% to 95%, unlike with the default Bootcamp implementation. As implied, mostly suited to Macs.
	- `useDdcCi` can be set to false (true by default) if you find that your external monitor is not stable when sending those commands. In this case, setting the brightness of the internal panel will still work.
- `altGrMappingsEnabled` (false by default) and `altGrMappings`: Right Alt (AltGr) shortcuts, enabling easy access to latin-international characters on top of an English (US) keyboard. Aimed at coders; the default mapping provides French-speakers with the most used accented characters. Useful since the MS KLC is not really supported anymore and doesn't create touch keyboards. Disabled by default, as it would override what AltGr types on layouts that use it (e.g. € on AZERTY or German keyboards); set `altGrMappingsEnabled` to true to use it. The default mapping does this:
	- Right Alt + E = é (or É with Shift when pressing E)
	- Right Alt + C = ç
	- Right Alt + A = à
	- Right Alt + U = \` (dead key; then press another key like A to get à, E to get è, etc. or space to insert the \` char)
	- Right Alt + I = ^ (dead key; A=â, E=ê, I=î, O=ô, U=û, space=^)
	- Right Alt + O = ¨ (dead key; A=ä, E=ë, I=ï, O=ö, U=ü, space=¨)
	- Right Alt + P = ´ (dead key; A=á, E=é, I=í, O=ó, U=ú, space=´)
	- Right Alt + N = ~ (dead key; N=ñ, space=~)
	- Right Alt + ; (semi-colon) = … (horizontal ellipsis)
	- Right Alt + [ = French opening guillemet followed with unbreakable space
	- Right Alt + ] = French closing guillemet preceded with unbreakable space
	- Right Alt + space = unbreakable space
	- You may change these shortcuts or define your own. Each key is the character typed by the key (on your layout), and each value is either the text to type (Shift types it in uppercase), or for a dead key, an object mapping the next key to its text, where `" "` is the dead key's own text (also typed before any other key that isn't listed). Invisible characters such as the unbreakable space are written `\\00A0`. Example:
		```json
		"altGrMappings": {
			"E": "é",
			"[": "« ",
			"U": { "A": "à", "E": "è", " ": "`" }
		}
		```
- `smoothVolumeControl`: modifies the handling of the volume, optionally replacing by a logarithmic scale if `logarithmicVolume` is true.
	- Uses `volumeIncrementQuantity`: for a single press, uses this value; for a press with Shift, does it 1 unit always. Note that Shift is not taken in account with the standard volume control keys.
	- So if `logarithmicVolume` is true, this means that unlike the linear scale, where a change from 50% to 100% is perceived the same as from 1% to 2% by your ear, a logarithmic scale will prove more handy when quickly adjusting the volume. However, some sound cards (very common in 2026) already translate scalar volume into a logarithmic perception, so you may prefer setting this to false.
- `toggleMicWith` (default "Win+Alt+M"): press the shortcut to toggle the microphone (on and off), practical during a call. The status window will pop up to indicate the current state.
- `useSoftMediaKeys`: adds special hotkeys for system media keys. Useful on keyboards having no media keys. Ctrl+Win+Home: stop, End: play/pause, PgUp: previous, PgDn: next, F11: vol-, F12: vol+. This is recommended to be left active in all cases as it will provide an alternative if your manufacturer uses nonstandard volume keys, or handles them in a way that cannot be caught (Macs are the only ones I know of currently).
- `scrollAccelerationEnabled`: enables acceleration of the mouse wheel, a bit like on macOS.
	- `scrollAccelerationBaseValue`: set it at 120 for a standard mouse, or less if you have a finer-grained mouse. The idea is, anything differing this delta of scrolling will not be counter for acceleration, which is useful if you want to ignore the touchpad (which has a finer grain).
	- `scrollAccelerationFactor`: good quality mouse wheel acceleration implementation. Set to a value > 0 (start with 0.5) to enable mouse wheel acceleration. You'll also probably want to set the inertia as described below since this depends on the stiffness of your wheel (if it's "easy" set it to a low value, if it's a gaming mouse you'll want something like 50~70, macOS uses 66 IIRC).
	- `scrollAccelerationIntertia`: this sets the scroll rate necessary to accelerate the scrolling. The smaller the value, the less you'll see acceleration, and the quicker it will stop once you release it. You can build momentum by scrolling repeatedly with a higher value (> 50).
	- `scrollAccelerationMaxScrollFactor`: limits the maximum scrolling rate.
	- `scrollAccelerationSendMultipleMessages`: by default it uses the precise scrolling as offered by Windows, but you may set this to true to simulate an accelerated scroll by multiple simple scroll actions.
- `switchAppsWithCtrlNumpad`: use Ctrl+[numpad 0] to [numpad 9] to bring up the last active window of the task of the same number in the superbar. Actually does what the system already provides with Ctrl+Win+[0-9] but few people know how great it is. If the given application is already the active one, will simply cycle between its windows in the opposite order of last activation. With a bit of habit, it can be very useful as an alternative to multi-desktops (and no comment about the fact that Windows 10 introduced them!), if you consider each application as a workspace. You then just have to memorize which app you want to access and press the corresponding number. The last window is usually what you want. Should it not be, just press repeatedly to cycle between windows.
	-> Uses `noNumPad` (if set to true you may also use Win+[0-9] to perform Ctrl+Win+[0-9], but then you have no alternative to do the basic Win+[0-9] done by the system; I still use that on my laptops as they have no numpad and I find the Win+[0-9] too unpredictable; should I really want to cycle against windows I'll use Win+T -- see `selectLastTaskWithWinT` -- and move with arrow keys to highlight the task and then press Up to navigate).
- `settingsMenuWith` (default "Ctrl+Win+R"): frankly, leave this assigned. If you press the shortcut, a menu opens with three buttons (use the mouse, or Left/Right and Enter):
	- Modify configuration: the configuration file will be opened with Notepad so you can freely modify the parameters, and once you close it the utility will be relaunched with the same privileges as it was originally given (that means administrator as well).
	- Toggle dark/light theme: see `toggleDarkTheme`.
	- Screen colors: adjust the colors of all screens (black level, addition, multiplication, saturation, temperature; black level moves black while keeping white: above 0 makes dark areas clearer, below 0 darker), also on HDR screens.
	-> Warning: until the editor (notepad) is closed, the RoxxorTool is inactive (no shortcuts, options etc. work).
- `iAmAMac`: various useful stuff if you have a Mac, especially portable.
	- Eats accidental key presses due to poor hardware handling of the Fn key (this bug has been there for years and is still present). For instance, if you press Fn+Right (=End) and you release Fn slightly before you release the right key, an additional Right key press will be registered, putting your cursor not at the end of the line but the beginning of the next one. When typing quickly, this can be a hassle. The same happens with all other keys (Delete vs Backspace, etc.). Your text editing skills should double after having enabled this option.
	- If using this administrator rights are recommended since the tool may easily get confused in case the system doesn't forward some events.
- `rightShiftContextMenu`: A quick press (less than 300ms) on the right shift key without other key in the meantime will trigger a virtual keypress on the "context menu" key, which is present on desktop keyboards yet absent from some laptops.
	- `rightShiftContextMenuOpensExtendedMenu`: opens the extended context menu instead of the default, simplified one (like on Windows 10, and with the extra options like "Copy as Path" on files). Unfortunately, this prevents menus from opening in some apps, so I would recommend against enabling this. Instead, just press the left shift key and then tap the right shift key to open the extended menu.
- `winEOpens`: what Win+E opens: `"no"` (left to Windows, default), `"quickaccess"` or `"userfolder"` (your profile folder; there is no option in Windows to make it the default).
- `winFOpens`: same as `winEOpens`, for Win+F.
- `selectLastTaskWithWinT`: press Win+T to switch focus to the taskbar, selecting the LAST task in the list (note: the system does it already but selects the FIRST one instead, or sometimes doesn't work on the first press). Since my taskbar has a lot of pinned shortcuts and the last ones are not accessible through Win+[0-9], this is a poor man's solution. Once you pressed Win+T, you may then navigate using the arrow keys, or Home and End to move to the first or last task. You may as well use a directional key to wrap around the last entry and select the first entry easily (for example if your taskbar is at the bottom, press Right once).
- `disableWinTabAnimation` (removed, but still commented out in the source code): when pressing Win+Tab (and not using another combination, such as swiping up with three/four fingers on your precision touchpad) the Task View appears without animation. Huge hack as it is, it actually removes animations then calls the Task View screen, then periodically checks that it is still active; when it's not it reenables animations. Note that this is done in a safe way, i.e. not persisted to your user profile.
- `selectHiraganaByDefault`: if set, when switching between languages with Win+Space or Left Alt+Left Shift, sends a Ctrl+Caps right behind so that hiragana mode is enabled if IME is japanese (for others doesn't do anything; for other complex IME you may not want to use this feature as it's tailored for Japanese and doesn't have a way to check what you're currently using).
- `selectHiraganaDelay`: because there is a delay before the IME gets active once you select Japanese, this tool will add a delay before setting the hiragana input mode. You can set how long in milliseconds (200 is default, but 100 should be good if you have a modern system).
- `suspendSystemWith` (unassigned by default, e.g. "Win+S"): suspends Windows by pressing the shortcut.
- `doNotUseWinSpace`: replaces Win+Space by Alt+Shift, the shortcut from older Windows versions. The advantage of Alt+Shift is that it switches only between the two last languages, where Win+Space goes to the next on the list, which is often unwanted especially since Windows sometimes temporarily adds unrelated languages during updates until a reboot.
- `capsLock`: `"notify"` (default) shows an indicator (popup window) when Caps Lock toggles, and when Caps Lock is used as a modifier (see below), holding it ~long-ish (300ms) doesn't toggle it, to prevent accidental presses. `"no"` leaves Caps Lock unchanged (no indicator, no 300ms limit). `"disable"` prevents Caps Lock from ever toggling. `"media"` works like `"notify"`, and while Caps Lock is on, it switches to a media keys mode: Space plays/pauses, F5 stops, F6/F7 go to the previous/next track, F8 plays/pauses, F9/F10 change the brightness (with `brightnessControl`), F11/F12 the volume (hold Shift for finer steps), and the letter keys are blocked with a reminder. Turn Caps Lock off to type again.
	- `capsPageControls`: allows to use Caps as an alternate Fn key. Then, you can use Caps+Up/Down to perform a PageUp / PageDown, and Caps+Left/Right to perform Home and End. Useful for some keyboards with unintuitive layouts, like Dell laptops.
		- Note: if you press Caps+Insert, this toggles the ability to use the real keys. Use this if your laptop has impractically-placed PgUp/PgDn/Home/End keys which you want to disable, so that you may only use Caps+arrows instead.
	- `capsDesktopSwitcher`: When enabled, you can use Caps Lock+J to move one desktop left, K for a desktop right and I for the task view (Win+Tab), even in a remote desktop app such as Chrome Remote Desktop.
	- Note: if any of the options above is enabled, Caps Lock only toggles on a short press, without having pressed any other key in the meantime (like `rightShiftContextMenu`), and never if `capsLock` is `"disable"`.
- `focusTaskbarWith` (default "Win+Esc"): press the shortcut to "take away" (escape) the focus of the current window (it will focus on the taskbar instead).
- `disableWinKey`: If set to non-zero, disables the Windows key but only for a short press; still allows it to open if the following char is pressed along it (key code is the value of disableWinKey -> example 32 means you need to press win+space and the start menu will show).
- `disableCopilotKey`: if set to true, replaces the Copilot (dedicated key) by a right Win key.
- `alternateWinKey`: If set to non-zero, the code of a key which will trigger the windows menu (ex. 129 = F18).

Additional (not as good, please shout out if you use them else I might remove them in the future):

- `toggleHideFolders`: press Ctrl+H from an explorer Window (note: currently not the desktop or an open file dialog opened from an app) to quickly toggle the display of hidden and system files and folders. You need to refresh the desktop afterwards. Other windows get refreshed immediately. Note that sometimes after a reboot you may need to press it.
- `startScreenSaverWithInsert`: turns this most usless key into something that may as well be less useful: it launches the screensaver and locks the workstation. This can be useful in strict environments where you want to use your screensaver as a workstation lock with high reliability (since even by moving the mouse a second after the screensaver has started, the password will be asked). I have implemented this after getting used to the Mac way (no lock, use a screensaver instead, and I had it assigned to Insert through the venerable Karabiner when the system APIs still allowed it), but since then Windows 10 I like the spotlight screen more. I think this feature doesn't work properly anymore (and locks the machine instead).
- `altGraveToStickyAltTab`: frankly this shouldn't be there, it only works on European and American keyboards, but yeah, you may use the Alt key + grave accent (which should be located right above the Tab key, on the leftmost corner) to bring the Alt+Tab menu and keep it open until you click elsewhere or press Escape. There is no magic behind this as the system already does that with Ctrl+Alt+Tab, but since I'm using it a lot I wanted to give it a dedicated key. But the `altTabWithMouseButtons` is much better in practice.
	-> I recommend tuning the options of your Alt+Tab view, especially if you've been used to non-Windows DEs. I make the icons bigger by tuning the registry under `HKCU\Software\Microsoft\Windows\CurrentVersion\Explorer\MultitaskingView\AltTabViewHost`, setting `Thumbnail_icon_size` to 00000030(hex), `Thumbnail_max_height_percent` to 00000010 and `Thumbnail_min_height_percent` to 00000010. See [this topic](https://answers.microsoft.com/en-us/insider/forum/insider_wintp-insider_personal/registry-customization-for-multitaskingview-mtv/806a0c84-b203-46fb-b23a-acc82dc0ecce) for more info.
- `japaneseWindowsKeyboard`: remaps some keys if you have a Japanese keyboard, so that the right alt key for example is replaced with the 変換 key, and the カタカナ・ひらがな・ローマ字 key acts as a right Windows key, and 無変換 acts as a left Alt key.
	- There are additional settings for Macs using Bootcamp: `japaneseMacBookPro` and `japaneseMacKeyboard`.

Note : both left and right ctrl+win keys can be used for shortcuts. If you want to send Win+Ctrl+F12 to Windows for example instead of the roxxortool, you can press Caps Lock at the same time.


Using the Roxxor Tool
---------------------

The Roxxor tool will usually find its way at ease on your system in three steps.

1. Unzipping it somewhere. Run it with the default configuration and try out.
2. Tweaking the config.json file (make sure it stays side by side with the executable). Enable, disable or customize the functionality according to your needs. Relaunch the executable to test it with your parameters. If settingsMenuWith is assigned, you can do so simply by pressing its shortcut (Ctrl+Win+R by default), then Enter. The program will relaunch itself with the updated configuration.
3. Once you are satisfied and like this utility, you may want to allow it run as administrator at startup. Loading the Roxxor Tool as administrator allows to capture hotkeys from within Administrator windows, such as the Task Manager, and ensure a smooth and consistent experience. This is done by putting the executable some place safe and shared, then setting up a scheduled task.

In order to do this, open the Task Scheduler (Win+R, taskschd.msc, RETURN). Create a new task (recommended at root "Task Scheduler Library") with the following parameters:
- Under the General tab, Choose "Run only when user is logged on"
- Tick "Run with highest privileges"
- Under the "Triggers" tab, add a new Trigger. Set it to begin "At log on". Do not tick anything else than "Enabled".
- Under the "Actions" tab, add a new action that is "Start a program". Click on "Browse" and select the location where you put the tool. Do not move it afterwards. Under "Start in", put the enclosing directory in which the program is located.
- Under the "Conditions" tab, do not tick anything. We want the task to run everywhere, indefinitely (you'll always be able to stop it if you need to, and killing the program from the Task Manager will do the job as well).
- Under the "Settings" tab, tick "Allow the task to be run on demand", "Run task as soon as possible after a scheduled start is missed", "If the running task does not end when requested, force it to stop" and under "If the task is already running, then the following rule applies" set "Stop the existing instance".
- Click OK. You can start and stop the task by right clicking it and selecting "Run". The status should change to "Running" (you may need to refresh the list).
