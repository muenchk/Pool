#pragma once

#include "CommonLib/Execution.h"
#include "CommonLib/Executable.h"
#include "CommonLib/Network/Computer.h"
#include "CommonLib/Network/OrganizationalUnit.h"

namespace CommonLib
{
	class ExecutionTaskTemplate : public ISerializable
	{
		static const uint32_t version = 0x1;
	private:
		enum class IConditionType
		{
			Always = 0,
			Finished = 1,
		};

		struct ICondition
		{
		public:
			virtual IConditionType GetType() = 0;

			virtual bool Evaluate(Ref<IInput> input, Ref<Executable> executable, Ref<Execution> execution) = 0;
			virtual bool Finished(Ref<IInput> input, Ref<Executable> executable, Ref<Execution> execution) = 0;
		};
		struct ConditionAlways : public ICondition
		{
			// Inherited via ICondition
			virtual IConditionType GetType() override { return IConditionType::Always; }
			virtual bool Evaluate(Ref<IInput> input, Ref<Executable> executable, Ref<Execution> execution) override { return true; }
			virtual bool Finished(Ref<IInput> input, Ref<Executable> executable, Ref<Execution> execution) override { return false; }
		};
		struct ConditionFinishedAlways : public ICondition
		{
			virtual IConditionType GetType() override { return IConditionType::Finished; }

			virtual bool Evaluate(Ref<IInput> input, Ref<Executable> executable, Ref<Execution> execution) override { return true; }
			virtual bool Finished(Ref<IInput> input, Ref<Executable> executable, Ref<Execution> execution) override { return true; }
		};

		struct TaskNode;

		struct Alternative
		{
			TaskNode* node;
			ICondition* condition;
		};

		struct TaskNode
		{
			uint32_t id = 0;
			
			Ref<IInput> input;
			Ref<Executable> executable;
			Ref<Execution> execution;

			std::vector<Alternative> _nextCommands;
		};

		std::vector<Alternative> _rootCommands;

		std::vector<TaskNode*> _nodes;

		std::set<Ref<Network::OrganizationalUnit>> _executeOn;

	public:
		// Inherited via ISerializable
		virtual bool ReadData(Buffer::ArrayBuffer& buffer, LoadResolver* resolver) override;
		virtual void InitializeEarly(LoadResolver* resolver) override;
		virtual void InitializeLate(LoadResolver* resolver) override;
		virtual void Delete() override;
		virtual void Clear() override;
		virtual uint32_t GetType() override;
		virtual size_t Hash() override;
	};

	class ExecutionTask : public ExecutionTaskTemplate
	{
		static const uint32_t version = 0x1;
	private:
		/// <summary>
		/// current index in [_nodes]
		/// </summary>
		uint32_t _currentNodeID = 0;

		enum class TaskResult
		{
			Success,
			Fail,
			Running,
			None,
		};

		TaskResult _result = TaskResult::None;

		Ref<Network::Computer> _executingMachine = nullptr;



	public:

	};
}
