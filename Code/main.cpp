#include "Precompiled.h"
#include "Config.h"
#include "AudioMixer.h"
#include "Main.h"
#include "ForegroundWindow.h"
#include "KbdHook.h"
#include "MouseHook.h"
#include "StatusWindow.h"
#include "Utilities.h"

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

// Uses config.json from the current directory if there is one (e.g. when debugging from Visual Studio),
// otherwise the folder of the exe (e.g. when started at login, where the current directory is System32)
static void selectWorkingDirectory() {
	if (GetFileAttributes("config.json") != INVALID_FILE_ATTRIBUTES) return;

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
	KbdHook::terminate();
	MouseHook::terminate();
	StatusWindow::showMessage("The app will restart after you close the text editor", 4000);
	TaskManager::RunLater(editConfigThenRelaunch);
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

	AudioMixer::init(config.logarithmicVolume);
	KbdHook::start();
	MouseHook::start();
	TaskManager::init();
	ForegroundWindow::init();

	// Main message loop:
	while (GetMessage(&msg, NULL, 0, 0)) {
		TranslateMessage(&msg);
		DispatchMessage(&msg);
	}

	AudioMixer::terminate();
	KbdHook::terminate();
	MouseHook::terminate();
	ForegroundWindow::terminate();
	TaskManager::terminate();
	return (int) msg.wParam;
}

