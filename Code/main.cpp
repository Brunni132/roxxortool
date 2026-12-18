#include "Precompiled.h"
#include "Config.h"
#include "AudioMixer.h"
#include "ColorEffectsWindow.h"
#include "Main.h"
#include "ForegroundWindow.h"
#include "KbdHook.h"
#include "MouseHook.h"
#include "StatusWindow.h"
#include "Utilities.h"
#include <atomic>
#include <thread>

static void killAlreadyExisting() {
	TCHAR szFileName[MAX_PATH];
	GetModuleFileName(NULL, szFileName, MAX_PATH);
	const TCHAR *exeFnOnly = extractFileNameFromPath(szFileName);
	const DWORD processId = GetCurrentProcessId();

	HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
	if (snapshot == INVALID_HANDLE_VALUE) return;

	PROCESSENTRY32 entry = { sizeof(entry) };
	for (BOOL found = Process32First(snapshot, &entry); found; found = Process32Next(snapshot, &entry)) {
		if (_stricmp(entry.szExeFile, exeFnOnly) != 0 || entry.th32ProcessID == processId) continue;
		// May fail, e.g. if the other instance runs elevated and we don't
		if (HANDLE hProcess = OpenProcess(PROCESS_TERMINATE, FALSE, entry.th32ProcessID)) {
			TerminateProcess(hProcess, 0);
			CloseHandle(hProcess);
		}
	}

	CloseHandle(snapshot);
}

// Works from the folder of the exe, so that config.json is always the one next to it,
// whatever the current directory was (e.g. System32 when started at login)
static void selectWorkingDirectory() {
	TCHAR exeDir[MAX_PATH];
	if (!GetModuleFileName(NULL, exeDir, MAX_PATH)) return;
	exeDir[extractFileNameFromPath(exeDir) - exeDir] = '\0'; // keep up to the last backslash
	SetCurrentDirectory(exeDir);
}

// Starts a process, optionally waits for it to exit, and closes its handles
static bool runProcess(const TCHAR* application, TCHAR* commandLine, bool waitForExit) {
	STARTUPINFO si = { sizeof(si) };
	PROCESS_INFORMATION pi;
	if (!CreateProcess(application, commandLine, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) return false;

	if (waitForExit) WaitForSingleObject(pi.hProcess, INFINITE);
	CloseHandle(pi.hThread);
	CloseHandle(pi.hProcess);
	return true;
}

void Main::editConfigThenRelaunch() {
	TCHAR editCommand[] = "notepad.exe config.json"; // CreateProcess may modify the command line
	runProcess(NULL, editCommand, true);

	TCHAR exePath[MAX_PATH];
	GetModuleFileName(NULL, exePath, MAX_PATH);
	runProcess(exePath, NULL, false); // The new instance kills this one
}

void Main::editConfigAndRelaunch() {
	// The app keeps running meanwhile. Opened once: a second editor would relaunch the app twice
	static std::atomic<bool> editorOpen = false;
	if (editorOpen.exchange(true)) return;
	if (StatusWindow::verboseStatusMessages) {
		StatusWindow::showMessage("The app will restart after you close the text editor", 2000);
	}
	// Not on the worker thread, which would be blocked until the editor is closed
	std::thread([] {
		editConfigThenRelaunch();
		editorOpen = false;
	}).detach();
}

int APIENTRY WinMain(HINSTANCE hInstance,
					 HINSTANCE hPrevInstance,
					 LPTSTR    lpCmdLine,
					 int       nCmdShow) {
	MSG msg;

	SetPriorityClass(GetCurrentProcess(), HIGH_PRIORITY_CLASS);
	killAlreadyExisting();
	selectWorkingDirectory();
	config.readFile();

#ifdef _DEBUG
	AllocConsole();
	SetConsoleOutputCP(CP_UTF8);
	AttachConsole(GetCurrentProcessId());
	freopen("CON", "w", stdout);
#endif

	TaskManager::init();
	TaskManager::RunLater([] { AudioMixer::init(config.logarithmicVolume); }); // used from the worker thread only
	KbdHook::start();
	MouseHook::start();
	ForegroundWindow::init();
	ColorEffectsWindow::init();

	// Main message loop:
	while (GetMessage(&msg, NULL, 0, 0)) {
		TranslateMessage(&msg);
		DispatchMessage(&msg);
	}

	KbdHook::terminate();
	MouseHook::terminate();
	ForegroundWindow::terminate();
	TaskManager::terminate();
	return (int) msg.wParam;
}

