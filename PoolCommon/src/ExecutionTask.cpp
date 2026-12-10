#include "CommonLib/ExecutionTask.h"

namespace CommonLib
{


	bool ExecutionTaskTemplate::ReadData(Buffer::ArrayBuffer& buffer, LoadResolver* resolver)
	{
		return false;
	}

	void ExecutionTaskTemplate::InitializeEarly(LoadResolver* resolver)
	{
	}

	void ExecutionTaskTemplate::InitializeLate(LoadResolver* resolver)
	{
	}

	void ExecutionTaskTemplate::Delete()
	{
	}

	void ExecutionTaskTemplate::Clear()
	{
	}

	uint32_t ExecutionTaskTemplate::GetType()
	{
		return 0;
	}

	size_t ExecutionTaskTemplate::Hash()
	{
		return size_t();
	}
}
