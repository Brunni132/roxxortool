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

	// On the worker thread: for anything slow, that must not block the hooks (the hooks run on the main thread)
	void RunLater(function<void()> code, int delayMs = 0);
	// Cancels any pending task with the same name first
	void RunNamedLater(NamedTask taskName, function<void()> code, int delayMs = 0);
	void CancelNamed(NamedTask taskName);

	// On the calling thread (through a timer), once the current message has been processed
	void RunLaterOnSameThread(function<void()> code, int delayMs = 0);
	// Cancels any pending task with the same name first. onFinish is always called, even if the task gets canceled.
	void RunNamedLaterOnSameThread(NamedTask taskName, function<void()> code, int delayMs, function<void()> onFinish = nullptr);
	void CancelNamedOnSameThread(NamedTask taskName);
}

