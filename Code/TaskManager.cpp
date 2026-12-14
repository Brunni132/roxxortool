#include "Precompiled.h"
#include "KbdHook.h"
#include "MouseHook.h"

using namespace std;
using namespace TaskManager;

struct Action {
	NamedTask taskName;
	function<void()> taskFn;
	uint64_t executionTime;

	Action(NamedTask taskName, function<void()> taskFn, uint64_t executionTime) : taskFn(taskFn), taskName(taskName), executionTime(executionTime) {}
};

static HANDLE hThread = NULL;
static HANDLE hQueueReadyEvent = NULL;
static bool exitRequested = false;
static list<Action> actionQueue;

static DWORD WINAPI ActionWorkerThread(LPVOID lpParam) {
	while (!exitRequested) {
		auto now = CurrentTime();
		// Not super fast: even if we add something in the middle the loop will terminate with the number of items that there was at the start
		// Then because the now is computed only once the newly added actions wouldn't be executed anyway (because planned in the future)
		// In any case it's not that bad because WaitForSingleObjectEx will do nothing since the event will already be set
		for (auto it = actionQueue.begin(); it != actionQueue.end(); ) {
			if (now >= (*it).executionTime) {
				Action action = *it;
				it = actionQueue.erase(it);
				action.taskFn();
			}
			else ++it;
		}

		WaitForSingleObjectEx(hQueueReadyEvent, actionQueue.empty() ? INFINITE : 10, true);
	}

	return 0;
}

static HWINEVENTHOOK foregroundHook;
static bool remoteDesktopActive;

static bool isRemoteWindow(HWND hWnd) {
	char className[128] = {};
	GetClassName(hWnd, className, numberof(className));
	// TODO: il faut afficher une fenêtre (comme celle du Brightness) et lui donner le focus, alors le Ctrl+Alt+Tab marchera.
	return !strcmp(className, "TV_CClientWindowClass")
		|| !strcmp(className, "RustdeskMultiWindow");
}

static void CALLBACK foregroundChanged(HWINEVENTHOOK, DWORD, HWND hWnd, LONG, LONG, DWORD, DWORD) {
	const bool remoteWindow = isRemoteWindow(hWnd);
	remoteDesktopActive = remoteWindow || GetSystemMetrics(SM_REMOTESESSION);
	if (remoteWindow) {
		KbdHook::refresh();
		MouseHook::refresh();
	}
}

bool TaskManager::IsBeingRemoteDesktopd() {
	if (!foregroundHook) return isRemoteWindow(GetForegroundWindow()) || GetSystemMetrics(SM_REMOTESESSION);
	return remoteDesktopActive;
}

void TaskManager::init() {
	foregroundHook = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND,
		NULL, foregroundChanged, 0, 0, WINEVENT_OUTOFCONTEXT);
	remoteDesktopActive = isRemoteWindow(GetForegroundWindow()) || GetSystemMetrics(SM_REMOTESESSION);

	assert(!hThread);           // Already inited
	exitRequested = false;

	hQueueReadyEvent = CreateEvent(NULL, false, false, NULL);
	hThread = CreateThread(
		NULL,                   // default security attributes
		0,                      // use default stack size  
		ActionWorkerThread,     // thread function name
		NULL,                   // argument to thread function 
		0,                      // use default creation flags 
		NULL);                  // returns the thread identifier 
}

void TaskManager::terminate() {
	if (foregroundHook) UnhookWinEvent(foregroundHook);
	exitRequested = true;
	SetEvent(hQueueReadyEvent);
	WaitForSingleObject(hThread, INFINITE);
	CloseHandle(hThread);
	hThread = NULL;
}

uint64_t TaskManager::CurrentTime() {
	return GetTickCount64();
}

extern void Internal_CancelTask(NamedTask taskId);

void TaskManager::CancelNamed(NamedTask taskId) {
	// TODO proper mutex
	for (auto it = actionQueue.begin(); it != actionQueue.end(); ) {
		auto &action = *it;
		if (action.taskName == taskId) it = actionQueue.erase(it);
		else ++it;
	}
	Internal_CancelTask(taskId);
}

void TaskManager::Run(std::function<void()> function) {
	RunNamedLater(TASKID_UNNAMED, function, 0);
}

void TaskManager::RunNamed(NamedTask taskName, std::function<void()> function) {
	RunNamedLater(taskName, function, 0);
}

void TaskManager::RunLater(std::function<void()> function, int delayMs) {
	RunNamedLater(TASKID_UNNAMED, function, delayMs);
}

void TaskManager::RunNamedLater(NamedTask taskName, std::function<void()> function, int delay) {
	if (taskName != TASKID_UNNAMED) CancelNamed(taskName);

	actionQueue.push_back(Action(taskName, function, CurrentTime() + delay));
	SetEvent(hQueueReadyEvent);
}
