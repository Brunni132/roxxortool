#pragma once

enum NamedTask {
	TASKID_UNNAMED = 0,
	TASKID_SWITCH_TO_HIRAGANA,
	TASKID_TASK_SWITCH,
	TASKID_REFRESH_HOOKS,
};

namespace TaskManager {

	void init();
	void terminate();

	uint64_t CurrentTime();
	bool IsBeingRemoteDesktopd();

	void Run(function<void()> code);
	void RunNamed(NamedTask name, function<void()> code);
	void RunLater(function<void()> code, int delayMs);
	// Cancels any task with the same name
	void RunNamedLater(NamedTask taskName, function<void()> code, int delayMs);
	void CancelNamed(NamedTask taskName);

	void RunLaterOnSameThread(function<void()> code, int delayMs = 0);
	void CancelNamedOnSameThread(NamedTask taskId);
	void RunNamedOnSameThread(NamedTask taskId, int delayMs, function<void()> code, function<void()> onFinish);
}

