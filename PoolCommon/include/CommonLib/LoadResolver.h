#pragma once

#include "CommonLib/Serializable.h"

#include <deque>

namespace CommonLib
{
	class ISettings;
	class TaskController;
	class Data;
	class IFunction;

	class LoadResolver
	{
	public:
		LoadResolver(IData* data) {
			_data = data;
		}

		using TaskFn = std::function<void()>;

		class TaskDelegate
		{
		public:
			virtual void Run() = 0;
			virtual void Dispose() = 0;
		};

		/// <summary>
		/// returns the currently active task
		/// </summary>
		/// <returns></returns>
		std::string GetCurrent();
		/// <summary>
		/// sets the currently active task
		/// </summary>
		/// <param name="str"></param>
		void SetCurrent(std::string str);
		/// <summary>
		/// returns the settings the current session was started with
		/// </summary>
		/// <returns></returns>
		std::shared_ptr<ISettings> GetSettings();
		/// <summary>
		/// Returns the task controller of the current session
		/// </summary>
		/// <returns></returns>
		Ref<TaskController> GetTaskController();
		/// <summary>
		/// looks up a form id and returns an ISerializable
		/// </summary>
		/// <param name="formid"></param>
		/// <returns></returns>
		Ref<ISerializable> ResolveFormIDRaw(FormID formid);
		/// <summary>
		/// Resolvesa given form id to the specified class. If the form does not exist or is not of the specified type, the function returns nullptr
		/// </summary>
		/// <typeparam name="T"></typeparam>
		/// <typeparam name=""></typeparam>
		/// <param name="formid"></param>
		/// <returns></returns>
		template <class T, typename = std::enable_if<std::is_base_of<ISerializable, T>::value>>
		Ref<T> ResolveFormID(FormID formid)
		{
			auto form = ResolveFormIDRaw(formid);
			if (form)
				return form->As<T>();
			else
				return nullptr;
		}

		/// <summary>
		/// returns wether tasks should be reset during load
		/// </summary>
		/// <returns></returns>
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

		/// <summary>
		/// Returns a shared pointer to data
		/// </summary>
		/// <returns></returns>
		std::shared_ptr<IData> GetData();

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
		IData* _data = nullptr;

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

		
		class Task : public TaskDelegate
		{
		public:
			Task(TaskFn&& a_fn);

			void Run() override;
			void Dispose() override;

		private:
			TaskFn _fn;
		};
	};
}
