// Helpers not used anymore, or only by the legacy code below
static void sendAltShift() {
	// Replace by Alt+Shift
	bool needLWin = pressed.lWin, needRWin = pressed.rWin;
	kbddown(VK_LMENU);
	if (needLWin) kbdup(VK_LWIN);
	if (needRWin) kbdup(VK_RWIN);
	kbdpress(VK_LSHIFT);
	if (needLWin) kbddown(VK_LWIN);
	if (needRWin) kbddown(VK_RWIN);
	kbdup(VK_LMENU);
}

void sendNextPageCommand() {
	bool needsAlt = !pressed.alt();
	if (needsAlt) kbddown(VK_LMENU);
	kbdpress(VK_RIGHT);
	if (needsAlt) kbdup(VK_LMENU);
}

static UINT getCurrentLayout() {
	HWND fore = GetForegroundWindow();
	UINT tpid = GetWindowThreadProcessId(fore, NULL);
	HKL hKL = GetKeyboardLayout(tpid);
	return LOWORD(hKL);
}

template<size_t Size>
static void listToString(char dest[Size], std::vector<std::string> strings) {
	strcpy_s(dest, Size, "[");
	for (size_t i = 0; i < strings.size(); i++) {
		if (i > 0) strcat_s(dest, Size, ", ");
		strcat_s(dest, Size, strings[i].c_str());
	}
	strcat_s(dest, Size, "]");
}

int legacy_handleMacKeyboard(bool isDown, bool isUp, DWORD nKey) {
	// Eat accidental left/right presses after home/end on Mac
	static int eatNextCorrespondingKey;
	static ULONGLONG releaseTime;
	static const struct { int original; int modified; } keyboardEatTable[] = {
		VK_LEFT, VK_HOME,
		VK_RIGHT, VK_END,
		VK_UP, VK_PRIOR,
		VK_DOWN, VK_NEXT,
		VK_BACK, VK_DELETE
	};

	if (isDown && nKey == eatNextCorrespondingKey) {
		// Key to be eaten
		ULONGLONG nowTime = GetTickCount64();
		eatNextCorrespondingKey = 0;
		if (nowTime - releaseTime <= 10) {
			return 1;
		}
	}
	else if (isUp) {
		for (int i = 0; i < numberof(keyboardEatTable); i++) {
			if (nKey == keyboardEatTable[i].original) {
				eatNextCorrespondingKey = keyboardEatTable[i].modified;
				releaseTime = GetTickCount64();
				break;
			}
			else if (nKey == keyboardEatTable[i].modified) {
				eatNextCorrespondingKey = keyboardEatTable[i].original;
				releaseTime = GetTickCount64();
				break;
			}
		}
	}
	return 0;
}

int legacy_handleJapaneseKeyboards(bool isDown, bool isUp, KBDLLHOOKSTRUCT* kbd) {
	if (config.japaneseMacKeyboard) {
		if (kbd->vkCode == 0xEB) {
			// 英 -> Lwin
			if (isDown) kbddown(VK_LWIN, 0x5B);
			if (isUp) kbdup(VK_LWIN, 0x5B);
			return 1;
		}
		if (kbd->vkCode == VK_CAPITAL) {
			// Caps -> ctrl
			if (isDown) kbddown(VK_LCONTROL, 0x1D);
			if (isUp) kbdup(VK_LCONTROL, 0x1D);
			return 1;
		}
		if (kbd->vkCode == VK_LWIN) {
			// Lwin -> Loption
			if (isDown) kbddown(VK_LMENU, 0x38);
			if (isUp) kbdup(VK_LMENU, 0x38);
			return 1;
		}
		if (kbd->vkCode == VK_LCONTROL && kbd->scanCode == 0x1D) {
			// Lctrl -> Caps
			if (isDown) kbddown(VK_CAPITAL, 0x3A);
			if (isUp) kbdup(VK_CAPITAL, 0x3A);
			return 1;
		}
		if (kbd->vkCode == 0xFF) {
			// かな -> Ralt
			if (isDown) {
				kbddown(VK_RMENU, 0x38, KEYEVENTF_EXTENDEDKEY);
			}
			if (isUp) {
				kbdup(VK_RMENU, 0x38, KEYEVENTF_EXTENDEDKEY);
			}
			return 1;
		}
		if (kbd->vkCode == VK_LMENU) {
			// Loption -> Ctrl
			if (isDown) kbddown(VK_LCONTROL, 0x1D);
			if (isUp) kbdup(VK_LCONTROL, 0x1D);
			return 1;
		}
		// If a key has been remapped, we'll never go further (return 1)
	}

	if (config.japaneseWindowsKeyboard) {
		if (kbd->vkCode == 0xEB) {
			// 無変換 -> Lalt
			if (isDown) kbddown(VK_LMENU, 0x38);
			if (isUp) kbdup(VK_LMENU, 0x38);
			return 1;
		}
		if (kbd->vkCode == 0xFF && kbd->scanCode == 0x79) {
			// 変換 -> Ralt
			if (isDown) kbddown(VK_RMENU, 0x38, KEYEVENTF_EXTENDEDKEY);
			if (isUp) kbdup(VK_RMENU, 0x38, KEYEVENTF_EXTENDEDKEY);
			return 1;
		}
		if (kbd->vkCode == 0xFF && kbd->scanCode == 0x70) {
			// ｶﾀｶﾅ -> Rwin
			if (isDown) kbddown(VK_RWIN, 0x5C);
			if (isUp) kbdup(VK_RWIN, 0x5C);
			return 1;
		}
		// If a key has been remapped, we'll never go further (return 1)
	}

	if (config.japaneseMacBookPro) {
		static bool virtualFnIsDown = false;
		static int fnRemappings[][2] = {
			{ VK_LEFT, VK_HOME },
			{ VK_RIGHT, VK_END },
			{ VK_UP, VK_PRIOR },
			{ VK_DOWN, VK_NEXT },
			{ VK_BACK, VK_DELETE },
			{ VK_F7, VK_MEDIA_PREV_TRACK },
			{ VK_F8, VK_MEDIA_PLAY_PAUSE },
			{ VK_F9, VK_MEDIA_NEXT_TRACK },
			{ VK_F10, VK_VOLUME_MUTE },
			{ VK_F11, VK_VOLUME_DOWN },
			{ VK_F12, VK_VOLUME_UP },
		};
		static bool virtualKeysActive[numberof(fnRemappings)] = { 0 };
		if (kbd->vkCode == VK_CAPITAL) {
			// Fn
			if (isDown) virtualFnIsDown = true;
			if (isUp) {
				virtualFnIsDown = false;
				// Release all keys that were pressed during the time Fn was down
				for (int i = 0; i < numberof(virtualKeysActive); i++) {
					if (virtualKeysActive[i]) kbdup(fnRemappings[i][1]);
					virtualKeysActive[i] = false;
				}
			}
			return 1;
		}
		if (virtualFnIsDown) {
			int foundIndex = -1;
			for (int i = 0; i < numberof(fnRemappings); i++) {
				if (kbd->vkCode == fnRemappings[i][0]) {
					foundIndex = i;
					break;
				}
			}
			if (foundIndex >= 0) {
				int destKey = fnRemappings[foundIndex][1];
				if (isDown) {
					virtualKeysActive[foundIndex] = true;
					kbddown(destKey);
					return 1;
				}
				if (isUp) {
					virtualKeysActive[foundIndex] = false;
					kbdup(destKey);
					return 1;
				}
			}
		}
		if (kbd->vkCode == 0xEB) {
			// 英 -> Lcommand
			if (isDown) kbddown(VK_LWIN, 0x5B);
			if (isUp) kbdup(VK_LWIN, 0x5B);
			return 1;
		}
		if (kbd->vkCode == VK_LWIN) {
			// Lcommand -> Lalt
			if (isDown) kbddown(VK_LMENU, 0x38);
			if (isUp) kbdup(VK_LMENU, 0x38);
			return 1;
		}
		if (kbd->vkCode == 0xFF) {
			// かな -> Ralt
			if (isDown) {
				kbddown(VK_RMENU, 0x38, KEYEVENTF_EXTENDEDKEY);
			}
			if (isUp) {
				kbdup(VK_RMENU, 0x38, KEYEVENTF_EXTENDEDKEY);
			}
			return 1;
		}
		if (kbd->vkCode == VK_LMENU) {
			// Loption -> Ctrl
			if (isDown) kbddown(VK_LCONTROL, 0x1D);
			if (isUp) kbdup(VK_LCONTROL, 0x1D);
			return 1;
		}
		if (kbd->vkCode == VK_LCONTROL && kbd->scanCode == 0x1D) {
			// Lctrl -> Caps
			if (isDown) kbddown(VK_CAPITAL, 0x3A);
			if (isUp) kbdup(VK_CAPITAL, 0x3A);
			return 1;
		}
		// If a key has been remapped, we'll never go further (return 1)
	}

	return 0;
}

static void legacy_showStatusInfo() {
	TaskManager::RunLater([] {
		std::vector<std::string> infos;

		if (pressed.lCtrl) infos.push_back("lCtrl");
		if (pressed.rCtrl) infos.push_back("rCtrl");
		if (pressed.lWin) infos.push_back("lWin");
		if (pressed.rWin) infos.push_back("rWin");
		if (pressed.lShift) infos.push_back("lShift");
		if (pressed.rShift) infos.push_back("rShift");
		if (pressed.lAlt) infos.push_back("lAlt");

		for (int i = 0x00; i <= 0xff; i++) {
			if (GetAsyncKeyState(i) & 0x8000) {
				char buf[256];
				sprintf_s(buf, "key=%02x(%c)", i, i);
				infos.push_back(buf);
			}
		}

		char destBuffer[1024];
		listToString<1024>(destBuffer, infos);
		MessageBoxA(NULL, destBuffer, "RoxxorTool debug info", MB_ICONINFORMATION);
	}, 500);
}

void legacy_selectInputMethod() {
	//		TCHAR name[1024];
	//		HKL keyboards[10];
	//		int count = GetKeyboardLayoutList(10, keyboards);
	//		for (int i = 0; i < count; i++)
	//			printf("Keybd: %x\n", keyboards[i]);
	//		// printf("Enabled: %x", ActivateKeyboardLayout(keyboards[1], KLF_ACTIVATE | KLF_SETFORPROCESS));
	//		SystemParametersInfo(SPI_SETDEFAULTINPUTLANG, 0, keyboards[0], SPIF_SENDCHANGE);
	//		//GetKeyboardLayoutName(name);
	//		//HKL hkl1 = LoadKeyboardLayout("00000409", KLF_REPLACELANG | KLF_ACTIVATE | KLF_SUBSTITUTE_OK | KLF_REORDER);
	//		//ActivateKeyboardLayout(hkl1, 0);
	//		//printf("Current keyboard: %s\n", name);
	//		return 1;
}
