#include "Precompiled.h"
#include "KbdHook.h"
#include "MouseHook.h"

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

struct WindowAttributes {
	WindowAttributes(HWND hWnd_) : hWnd(hWnd_) {}

	const char* getTitle() const {
		if (!titleInited) {
			titleInited = true;
			GetWindowText(hWnd, title, numberof(title));
		}
		return title;
	}

	const char* getClassName() const {
		if (!classNameInited) {
			classNameInited = true;
			GetClassName(hWnd, className, numberof(className));
		}
		return className;
	}

private:
	HWND hWnd;
	mutable bool titleInited = false, classNameInited = false;
	mutable char title[128] = "", className[128] = "";
};

static bool isRemoteWindow(const WindowAttributes& hWnd) {
	auto* className = hWnd.getClassName();
	return !strcmp(className, "TV_CClientWindowClass")
		|| !strcmp(className, "RustdeskMultiWindow")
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
		NULL, onForegroundWindowChange, 0, 0, WINEVENT_OUTOFCONTEXT);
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

void TaskManager::CancelNamed(NamedTask taskId) {
	// TODO proper mutex
	for (auto it = actionQueue.begin(); it != actionQueue.end(); ) {
		auto &action = *it;
		if (action.taskName == taskId) it = actionQueue.erase(it);
		else ++it;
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

	actionQueue.push_back(Action(taskName, code, CurrentTime() + delay));
	SetEvent(hQueueReadyEvent);
}
