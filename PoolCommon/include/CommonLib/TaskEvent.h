/*
* Copyright		@Kai Münch		2026
*/

#pragma once

#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>

namespace CommonLib
{
	class TaskController;
	struct TaskRun;

	/// <summary>
	/// A one-shot signal that a task can wait for without blocking its worker thread.
	///
	/// - Inside a TaskController task, Wait() suspends the task (its stack is kept) and the worker thread runs other tasks.
	///   The task continues, on any worker, after Set() or when the timeout has passed.
	/// - On any other thread, Wait() blocks the thread.
	///
	/// This is what makes nested requests safe: a task that waits for an answer never occupies a thread, so the
	/// tasks that produce the answer can always run.
	/// </summary>
	class TaskEvent : public std::enable_shared_from_this<TaskEvent>
	{
	public:
		static std::shared_ptr<TaskEvent> Create() { return std::make_shared<TaskEvent>(); }

		/// <summary>
		/// Signals the event and wakes the waiting task or thread. Can be called from any thread, any number of times.
		/// </summary>
		void Set();
		/// <summary>
		/// Whether Set() has been called
		/// </summary>
		bool IsSet();
		/// <summary>
		/// Waits until the event is set.
		/// </summary>
		/// <param name="timeout">longest time to wait; the default waits forever</param>
		/// <returns>true if the event was set, false if the timeout passed first</returns>
		bool Wait(std::chrono::milliseconds timeout = std::chrono::milliseconds::max());

	private:
		friend class TaskController;

		std::mutex _mutex;
		std::condition_variable _cv;
		bool _set = false;
		/// <summary>
		/// true while a suspended task waits for this event
		/// </summary>
		bool _isParked = false;
		TaskRun* _parkedRun = nullptr;
		TaskController* _controller = nullptr;

		/// <summary>
		/// worker side: the task [run] has suspended itself and waits for this event
		/// </summary>
		void Parked(TaskController* controller, std::shared_ptr<TaskRun> run);
		/// <summary>
		/// timer side: the deadline of the waiting task has passed
		/// </summary>
		void TimedOut();
	};
}
