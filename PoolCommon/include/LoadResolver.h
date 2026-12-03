#pragma once

#include "Serializable.h"

#include <deque>

namespace CommonLib
{
	class Settings;
	class TaskController;
	class Data;
	class IFunction;

	class LoadResolver
	{
	public:
		LoadResolver(Data* data) {
			_data = data;
		}

		using TaskFn = std::function<void()>;

		class TaskDelegate
		{
		public:
			virtual void Run() = 0;
			virtual void Dispose() = 0;
		};

		std::string GetCurrent();
		void SetCurrent(std::string str);
		std::shared_ptr<Settings> GetSettings();
		TaskController* GetTaskController();
		ISerializable* ResolveFormID(FormID formid);

		bool ResetTasks();

		/// <summary>
		/// adds task to queue
		/// </summary>
		/// <param name="a_task">task to add to queue</param>
		void AddTask(TaskFn a_task);
		/// <summary>
		/// adds task to queue
		/// </summary>
		/// <param name="a_task">task to add to queue</param>
		void AddTask(TaskDelegate* a_task);

		/// <summary>
		/// adds a task to the late queue
		/// </summary>
		/// <param name="a_task">task to add to late queue</param>
		void AddLateTask(TaskFn a_task);
		/// <summary>
		/// adds a task to the late queue
		/// </summary>
		/// <param name="a_task">task to add to late queue</param>
		void AddLateTask(TaskDelegate* a_task);

		Ref<ISerializable> ResolveFormIDRaw(FormID formid);

		template <class T, typename = std::enable_if<std::is_base_of<ISerializable, T>::value>>
		Ref<T> ResolveFormID(FormID formid)
		{
			Ref<ISerializable> form = ResolveFormIDRaw(formid);
			if (form)
				return form->As<T>();
			else
				return nullptr;
		}

		std::shared_ptr<Data> GetData();

		bool IsFinalSave();
		void SetFinalSave(bool final = true);

		/// <summary>
		/// returns the total number of tasks waiting in queue
		/// </summary>
		/// <returns>number of waiting tasks</returns>
		size_t TaskCount() { return _tasks.size() + _latetasks.size(); }
		size_t TaskCountEarly() { return _tasks.size(); }
		size_t TaskCountLate() { return _latetasks.size(); }

		/// <summary>
		/// Executes all tasks waiting in the queue
		/// </summary>
		/// <param name="progress">variable incremented and overwritten for each resolved task</param>
		void ResolveEarly(uint64_t& progress);
		/// <summary>
		/// Executes all tasks waiting in the late queue
		/// </summary>
		/// <param name="progress">variable incremented and overwritten for each resolved task</param>
		void ResolveLate(uint64_t& progress);

		std::shared_ptr<IFunction> CreateFunction(uint64_t functionType);

		std::shared_ptr<IFunction> CreateFunction(Buffer::ArrayBuffer& buffer);

	private:
		std::string _current = "";
		Data* _data = nullptr;

		bool _resetTasks = false;
		bool _finalSave = false;

		/// <summary>
		/// task queue for regular tasks
		/// </summary>
		std::deque<TaskDelegate*> _tasks;
		/// <summary>
		/// task queue for late tasks
		/// </summary>
		std::deque<TaskDelegate*> _latetasks;
		/// <summary>
		/// mutex for access to task queues
		/// </summary>
		std::mutex _lock;
	};
}
