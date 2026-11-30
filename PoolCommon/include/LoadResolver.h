#pragma once

#include "Serializable.h"

namespace CommonLib
{
	class Settings;
	class TaskController;

	class LoadResolver
	{
	private:
		std::string _current = "";
	public:
		std::string GetCurrent();
		void SetCurrent(std::string str);
		Settings* GetSettings();
		TaskController* GetTaskController();
		ISerializable* ResolveFormID(FormID formid);
	};
}
