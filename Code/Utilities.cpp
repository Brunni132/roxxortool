#include "Precompiled.h"
#include "Utilities.h"

using namespace std;

void installHook(HHOOK& hook, int type, HOOKPROC proc) {
	if (hook) UnhookWindowsHookEx(hook);
	hook = SetWindowsHookEx(type, proc, GetModuleHandle(NULL), 0);
}

const TCHAR* extractFileNameFromPath(const TCHAR* fullPath) {
	const TCHAR* lastSlash = fullPath;

	while (*fullPath) {
		if (*fullPath == '\\' || *fullPath == '/')
			lastSlash = fullPath + 1;
		fullPath++;
	}

	return lastSlash;
}

// MapVirtualKey reports these without the extended prefix, giving the numpad key instead of the dedicated one
static bool isNavigationKey(int vkCode) {
	return (vkCode >= VK_PRIOR && vkCode <= VK_DOWN) // PgUp, PgDn, End, Home, arrows
		|| vkCode == VK_INSERT || vkCode == VK_DELETE;
}

// Virtual key code -> scan code, with 0xE0 in the high byte for extended keys
struct ScanCodeTable {
	WORD codes[256];

	ScanCodeTable() {
		for (int vkCode = 0; vkCode < numberof(codes); vkCode++) {
			codes[vkCode] = static_cast<WORD>(MapVirtualKey(vkCode, MAPVK_VK_TO_VSC_EX));
			if (isNavigationKey(vkCode)) codes[vkCode] |= 0xE000;
		}
	}
};

WORD lookupScanCode(int vkCode) {
	static const ScanCodeTable table; // computed on first use
	return table.codes[LOBYTE(vkCode)];
}
