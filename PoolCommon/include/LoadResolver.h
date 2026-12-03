#pragma once

#include "Serializable.h"

namespace CommonLib
{
	class Settings;
	class TaskController;
	class Data;

	class LoadResolver
	{
	private:
		std::string _current = "";
		Data* _data = nullptr;

		bool _resetTasks = false;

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
	};
}
