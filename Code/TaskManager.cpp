#include "Precompiled.h"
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
	// The tasks use COM (audio, virtual desktops, ShellExecute)
	CoInitialize(NULL);
	while (!exitRequested) {
		// One at a time: the queue may change while we're not holding the lock
		for (;;) {
			function<void()> taskFn;
			{
				std::lock_guard lock(queueMutex);
				const auto now = CurrentTime();
				auto it = std::find_if(actionQueue.begin(), actionQueue.end(), [now](const Action& action) { return action.executionTime <= now; });
				if (it == actionQueue.end()) break;
				taskFn = std::move(it->taskFn);
				actionQueue.erase(it);
			}
			taskFn(); // Without the lock, as it may add or cancel tasks
		}

		// Sleep until the next task is due, or until a task is added
		uint64_t timeout = INFINITE;
		{
			std::lock_guard lock(queueMutex);
			const auto now = CurrentTime();
			for (const Action& action : actionQueue) {
				timeout = (std::min)(timeout, action.executionTime > now ? action.executionTime - now : 0); // parentheses: Windows defines a min macro
			}
		}
		WaitForSingleObjectEx(hQueueReadyEvent, static_cast<DWORD>(timeout), true);
	}

	CoUninitialize();
	return 0;
}

void TaskManager::init() {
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
	exitRequested = true;
	SetEvent(hQueueReadyEvent);
	WaitForSingleObject(hThread, INFINITE);
	CloseHandle(hThread);
	hThread = NULL;
}

uint64_t TaskManager::CurrentTime() {
	return GetTickCount64();
}

void TaskManager::CancelNamed(NamedTask taskName) {
	{
		std::lock_guard lock(queueMutex);
		actionQueue.remove_if([taskName](const Action& action) { return action.taskName == taskName; });
	}
	CancelNamedOnSameThread(taskName);
}

void TaskManager::RunLater(function<void()> code, int delayMs) {
	RunNamedLater(TASKID_UNNAMED, code, delayMs);
}

void TaskManager::RunNamedLater(NamedTask taskName, function<void()> code, int delayMs) {
	if (taskName != TASKID_UNNAMED) CancelNamed(taskName);

	{
		std::lock_guard lock(queueMutex);
		actionQueue.push_back(Action(taskName, code, CurrentTime() + delayMs));
	}
	SetEvent(hQueueReadyEvent);
}
