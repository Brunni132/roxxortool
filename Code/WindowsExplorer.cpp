#include "Precompiled.h"
#include "WindowsExplorer.h"
#include "StatusWindow.h"
#include <psapi.h>
#include <userenv.h>
#include <shlobj.h>

bool WindowsExplorer::isActive() {
	HWND hWnd;
	DWORD processId = 0;
	HANDLE hProcess;
	char processName[MAX_PATH] = "";

	// Get the active window process name
	hWnd = GetForegroundWindow();
	GetWindowThreadProcessId(hWnd, &processId);
	hProcess = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, processId);
	if (!hProcess) return false;
	GetProcessImageFileName(hProcess, processName, numberof(processName));
	CloseHandle(hProcess);

	const size_t length = strlen(processName);
	return length >= 13 && !_stricmp(processName + length - 13, "\\explorer.exe");
}

void WindowsExplorer::toggleShowHideFolders() {
	// Shows or hides both hidden files and protected operating system files. SHGetSetSettings stores the setting itself.
	SHELLSTATE state = {};
	SHGetSetSettings(&state, SSF_SHOWALLOBJECTS | SSF_SHOWSUPERHIDDEN, FALSE);
	state.fShowAllObjects = !state.fShowAllObjects;
	state.fShowSuperHidden = state.fShowAllObjects;
	SHGetSetSettings(&state, SSF_SHOWALLOBJECTS | SSF_SHOWSUPERHIDDEN, TRUE);
	StatusWindow::showMessage(state.fShowAllObjects ? "System files: shown" : "System files: hidden", 1000);
}

void WindowsExplorer::showHomeFolderWindow() {
	TCHAR szHomeDirBuf[MAX_PATH] = { 0 };
	HANDLE hToken = 0;
	StatusWindow::showMessage("Home folder", 1000);
	OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &hToken);
	DWORD BufSize = MAX_PATH;
	GetUserProfileDirectory(hToken, szHomeDirBuf, &BufSize);
	CloseHandle(hToken);
	ShellExecuteA(NULL, "open", szHomeDirBuf, "", NULL, SW_SHOW);
}

void WindowsExplorer::showQuickAccessWindow() {
	StatusWindow::showMessage("Quick access", 1000);
	// Quick Access (named Home on Windows 11)
	ShellExecuteA(NULL, "open", "shell:::{679f85cb-0220-4080-b29b-5540cc05aab6}", NULL, NULL, SW_SHOW);
}

void WindowsExplorer::showThisPcWindow() {
	StatusWindow::showMessage("This PC", 1000);
	ShellExecuteA(NULL, "open", "shell:::{20D04FE0-3AEA-1069-A2D8-08002B30309D}", NULL, NULL, SW_SHOW);
}
