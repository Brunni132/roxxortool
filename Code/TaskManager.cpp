#include "Precompiled.h"
#include "KbdHook.h"
#include "MouseHook.h"
#include "Utilities.h"
#include <mutex>

using std::list;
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
static std::mutex queueMutex; // Protects actionQueue

static DWORD WINAPI ActionWorkerThread(LPVOID lpParam) {
	while (!exitRequested) {
		auto now = CurrentTime();
		// One at a time: the queue may change while we're not holding the lock
		for (;;) {
			function<void()> taskFn;
			{
				std::lock_guard lock(queueMutex);
				auto it = actionQueue.begin();
				while (it != actionQueue.end() && it->executionTime > now) ++it;
				if (it == actionQueue.end()) break;
				taskFn = it->taskFn;
				actionQueue.erase(it);
			}
			taskFn(); // Without the lock, as it may add or cancel tasks
		}

		DWORD timeout;
		{
			std::lock_guard lock(queueMutex);
			timeout = actionQueue.empty() ? INFINITE : 10;
		}
		WaitForSingleObjectEx(hQueueReadyEvent, timeout, true);
	}

	return 0;
}

static HWINEVENTHOOK foregroundHook;
static bool remoteDesktopActive;

static bool isRemoteWindow(const WindowAttributes& hWnd) {
	auto* className = hWnd.getClassName();
	return !strcmp(className, "TV_CClientWindowClass")
		|| !strcmp(className, "RustdeskMultiWindow")
		|| !strcmp(className, "TscShellContainerClass") // Microsoft Remote Desktop (mstsc)
		|| (!strcmp(className, "Chrome_WidgetWin_1") && !strcmp(hWnd.getTitle(), "Chrome Remote Desktop"));
}

static void CALLBACK onForegroundWindowChange(HWINEVENTHOOK, DWORD, HWND hWnd, LONG, LONG, DWORD, DWORD) {
	WindowAttributes atts(hWnd);
	// There's a bug in Windows 11 (as of december 2026) where it will send the "alt+tab" window as active last, even though we've moved to the next window.
	// We could also use SetWinEventHook(EVENT_SYSTEM_SWITCHEND, EVENT_SYSTEM_SWITCHEND, ...);
	if (!strcmp(atts.getClassName(), "XamlExplorerHostIslandWindow")) return;

#ifdef _DEBUG
	printf("Switched to window: %s\n", atts.getClassName());
#endif

	const bool remoteWindow = isRemoteWindow(atts);
	remoteDesktopActive = remoteWindow;
	if (remoteWindow) {
		RunNamedOnSameThread(TASKID_REFRESH_HOOKS, 100, [] {
			KbdHook::refresh();
			MouseHook::refresh();
		}, nullptr);
	}
	else CancelNamedOnSameThread(TASKID_REFRESH_HOOKS);
}

bool TaskManager::IsRemoteWindowActive() {
	if (!foregroundHook) return isRemoteWindow(GetForegroundWindow());
	return remoteDesktopActive;
}

void TaskManager::init() {
	foregroundHook = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND,
		NULL, onForegroundWindowChange, 0, 0, WINEVENT_OUTOFCONTEXT);
	remoteDesktopActive = isRemoteWindow(GetForegroundWindow());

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

void TaskManager::CancelNamed(NamedTask taskId) {
	{
		std::lock_guard lock(queueMutex);
		actionQueue.remove_if([taskId](const Action& action) { return action.taskName == taskId; });
	}
	CancelNamedOnSameThread(taskId);
}

void TaskManager::Run(function<void()> code) {
	RunNamedLater(TASKID_UNNAMED, code, 0);
}

void TaskManager::RunNamed(NamedTask taskName, function<void()> code) {
	RunNamedLater(taskName, code, 0);
}

void TaskManager::RunLater(function<void()> code, int delayMs) {
	RunNamedLater(TASKID_UNNAMED, code, delayMs);
}

void TaskManager::RunNamedLater(NamedTask taskName, function<void()> code, int delay) {
	if (taskName != TASKID_UNNAMED) CancelNamed(taskName);

	{
		std::lock_guard lock(queueMutex);
		actionQueue.push_back(Action(taskName, code, CurrentTime() + delay));
	}
	SetEvent(hQueueReadyEvent);
}
