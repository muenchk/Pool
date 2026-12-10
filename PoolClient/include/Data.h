#pragma once

#include "CommonLib/Data.h"

using namespace CommonLib;


namespace ClientN
{
	class DataClient : public std::enable_shared_from_this<DataClient>, public CommonLib::IData
	{
	private:
		/// <summary>
		/// central hashmap for storing forms 
		/// </summary>
		boost::unordered_map<FormID, Ref<ISerializable>> _hashmap;
		/// <summary>
		/// lock for the central hashmap
		/// </summary>
		std::shared_mutex _hashmapLock;

		FormCreateCallback _formCreateCallback = nullptr;
		FormDeleteCallback _formDeleteCallback = nullptr;

		LoadResolver* _lresolve = nullptr;

		friend class LoadResolver;

		/// <summary>
		/// the begin of the current session
		/// </summary>
		std::chrono::steady_clock::time_point _sessionBegin = std::chrono::steady_clock::now();
		/// <summary>
		/// total runtime up till the last savefile
		/// </summary>
		std::chrono::nanoseconds _runtime = std::chrono::nanoseconds(0);

		/// <summary>
		/// pointer to the global settings holder for this session
		/// </summary>
		std::shared_ptr<ISettings> _settings;

		Ref<TaskController> _taskController;
		Ref<ExecutionHandler> _executionHandler;

	public:
		DataClient();
		virtual ~DataClient();

		// Inherited via IData
		void Init() override;
		void Dispose() override;
		std::shared_ptr<IData> GetShared() override;
		void SetFormCreateCallback(FormCreateCallback callback) override;
		void SetFormDeleteCallback(FormDeleteCallback callback) override;
		Ref<ISerializable> CreateFormRaw(uint64_t type) override;
		Ref<ISerializable> CreateForm(Buffer::ArrayBuffer& buffer) override;
		bool RegisterFormRaw(Ref<ISerializable> form, bool needsFormID) override;
		bool DeleteFormRaw(Ref<ISerializable>, bool queueDeletion) override;
		void DeleteQueuedForms() override;
		Ref<ISerializable> ResolveFormIDRaw(FormID formid) override;
		std::deque<Ref<ISerializable>> GetFormsOfTypeRaw(uint64_t type) override;
		std::shared_ptr<IFunction> CreateFunction(uint64_t functionType) override;
		std::shared_ptr<IFunction> CreateFunction(Buffer::ArrayBuffer& buffer) override;
		bool Load(std::shared_ptr<ISettings> settings) override;
		void CreateSession(std::shared_ptr<ISettings> settings) override;
		void Save(std::shared_ptr<IFunction> callback) override;
		void Run() override;
		void Stop(bool stopHandlers) override;
		Ref<TaskController> GetTaskController() override;
		Ref<ExecutionHandler> GetExecutionHandler() override;
		std::shared_ptr<ISettings> GetSettings() override;
		size_t GetHashmapSize() override;
		void Visit(std::function<VisitAction(Ref<ISerializable>)> visitor) override;
	};
}
