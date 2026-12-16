#include "Precompiled.h"

using namespace std;

// Simply stores a pair eventId, callback
struct TaskInfo {
	UINT_PTR timerIdEvent;
	function<void()> callback;
	// Always executed, even if the task is canceled
	function<void()> onFinish;

	TaskInfo() : timerIdEvent(0), callback(nullptr) {}
	bool isValid() const { return timerIdEvent != 0; }
	void set(UINT_PTR timerIdEvent, function<void()> callback, function<void()> onFinish) {
		assert(!this->timerIdEvent && !this->callback && !this->onFinish);
		this->timerIdEvent = timerIdEvent;
		this->callback = callback;
		this->onFinish = onFinish;
	}
	// Cancels the task but doesn't execute the onFinish callback
	void clear() {
		timerIdEvent = 0;
		callback = nullptr;
		onFinish = nullptr;
	}
};

static map<UINT_PTR, function<void()>> timerCallbacks;
static bool lockOnNextAction = false;
// Timer event ID => task ID
static map<UINT_PTR, NamedTask> eventIdsToTaskId;
// Task ID => (timer event ID, other)
static map<NamedTask, TaskInfo> taskIdsToInfo;

void CALLBACK PerformOnTimer(HWND, UINT, UINT_PTR idEvent, DWORD) {
	auto it = timerCallbacks.find(idEvent);
	if (it == timerCallbacks.end()) return;

	KillTimer(NULL, idEvent);
	function<void()> callback = move(it->second);
	timerCallbacks.erase(it);
	callback();
}

void TaskManager::RunLaterOnSameThread(function<void()> code, int delayMs) {
	UINT_PTR idEvent = SetTimer(NULL, 0, delayMs, PerformOnTimer);
	if (idEvent) timerCallbacks.emplace(idEvent, move(code));
}

void CALLBACK PerformNamedOnTimer(HWND, UINT, UINT_PTR idEvent, DWORD) {
	auto it = eventIdsToTaskId.find(idEvent);
	if (it == eventIdsToTaskId.end()) return; // Canceled after WM_TIMER was queued
	KillTimer(NULL, idEvent);
	TaskInfo &task = taskIdsToInfo[it->second];
	eventIdsToTaskId.erase(it);
	function<void()> mainCb = task.callback;
	function<void()> finishCb = task.onFinish;

	// Won't be triggered again
	task.clear();
	mainCb();
	if (finishCb) finishCb();
}

void TaskManager::CancelNamedOnSameThread(NamedTask taskId) {
	TaskInfo &task = taskIdsToInfo[taskId];
	if (task.isValid()) {
		function<void()> finishCb = task.onFinish;
		KillTimer(NULL, task.timerIdEvent);
		eventIdsToTaskId.erase(task.timerIdEvent);

		task.clear();
		if (finishCb) finishCb();
	}
}

void TaskManager::RunNamedLaterOnSameThread(NamedTask taskId, function<void()> code, int delayMs, function<void()> onFinish) {
	assert(delayMs > 0);	// Race condition may occur otherwise
	CancelNamedOnSameThread(taskId);

	// The issue is that SetTimer always regenerates an ID and doesn't pass it back to the callback, so we need double linked lists
	UINT_PTR idEvent = SetTimer(NULL, 0, delayMs, PerformNamedOnTimer);
	if (!idEvent) {
		if (onFinish) onFinish();
		return;
	}
	eventIdsToTaskId[idEvent] = taskId;

	TaskInfo &task = taskIdsToInfo[taskId];
	task.set(idEvent, code, onFinish);
}

//void LockMachineOnNextAction() {
//	lockOnNextAction = true;
//}
//
//void DidPerformAnAction() {
//	if (lockOnNextAction) {
//		LockWorkStation();
//	}
//}
