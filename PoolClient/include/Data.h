#pragma once

#include "CommonLib/Data.h"
#include "CommonLib/Network/FormMessages.h"
#include "CommonLib/TaskEvent.h"

#include <atomic>
#include <chrono>
#include <functional>
#include <mutex>
#include <unordered_map>

using namespace CommonLib;


namespace ClientN
{
	/// <summary>
	/// The form store of the client and the agent. Neither of them manages forms on its own: a form is asked for by its id and
	/// comes from the server, which decides who may read what. Received forms are kept here.
	///
	/// Resolving:
	///  - ResolveFormIDRaw on a task (TaskController fiber) waits for the server's answer; the task is parked meanwhile, no thread is held.
	///    Forms that need more forms to read themselves (their ReadData / Initialize functions resolve ids) resolve those nested, the same way.
	///  - ResolveFormIDRaw / TryResolve on any other thread (the UI) never wait: they return nothing until the form has arrived (the request is
	///    started in the background, once) and the callback set with SetFormArrivedCallback tells that it is there.
	/// Forms the server refuses are not asked for again for a while.
	///
	/// Forms created here (the task controller, the execution handler) are local and are never sent to the server.
	/// </summary>
	class DataClient : public std::enable_shared_from_this<DataClient>, public CommonLib::IData
	{
	public:
		/// <summary>
		/// Sends a message to the server (set by the communication of the program)
		/// </summary>
		using Sender = std::function<bool(CommonLib::Network::Functions::IMessage&)>;
		using FormArrivedCallback = std::function<void(FormID)>;

		/// <summary>
		/// local forms get ids from this value on, server ids are far below
		/// </summary>
		static constexpr FormID kFirstLocalFormID = FormID(1) << 62;
		static constexpr std::chrono::seconds kRequestTimeout{ 20 };
		/// <summary>
		/// how long a form the server refused is not asked for again
		/// </summary>
		static constexpr std::chrono::seconds kRefusedBackoff{ 30 };

	private:
		/// <summary>
		/// central hashmap for storing forms 
		/// </summary>
		boost::unordered_map<FormID, Ref<ISerializable>> _hashmap;
		/// <summary>
		/// lock for the central hashmap
		/// </summary>
		std::shared_mutex _hashmapLock;

		std::atomic_flag _callbackCreateLock = ATOMIC_FLAG_INIT;
		std::atomic_flag _callbackDeleteLock = ATOMIC_FLAG_INIT;
		uint32_t _nextCallbackID;
		boost::unordered_flat_map<int, FormCreateCallback> _formCreateCallback;
		boost::unordered_flat_map<int, FormDeleteCallback> _formDeleteCallback;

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

		std::atomic<FormID> _nextLocalID{ kFirstLocalFormID };

		// ---- fetching forms from the server ----
		struct Fetch
		{
			FormID formid = 0;
			/// <summary>
			/// set when the answer has arrived
			/// </summary>
			std::shared_ptr<TaskEvent> answered = TaskEvent::Create();
			/// <summary>
			/// set when the form was built (or the request failed): everybody who waits for the form continues
			/// </summary>
			std::shared_ptr<TaskEvent> finished = TaskEvent::Create();
			CommonLib::Network::FormResult result = CommonLib::Network::FormResult::ServerError;
			std::string data;
		};
		std::mutex _fetchMutex;
		std::unordered_map<uint64_t, std::shared_ptr<Fetch>> _requests;  // by correspondence id
		std::unordered_map<FormID, std::shared_ptr<Fetch>> _fetching;    // by form id: one request per form
		std::unordered_map<FormID, std::chrono::steady_clock::time_point> _refused;
		std::atomic<uint64_t> _nextCorrespondence{ 1 };
		Sender _sender;
		FormArrivedCallback _arrived;

		/// <summary>
		/// Gets the form from the server and builds it. Parks the calling task (or blocks a plain thread).
		/// </summary>
		Ref<ISerializable> FetchForm(FormID formid);
		void DropDeleted(FormID formid);
		/// <summary>
		/// Reads the serialized form (type first), initializes it (nested resolves happen here) and stores it.
		/// </summary>
		Ref<ISerializable> BuildForm(FormID formid, const std::string& data);
		Ref<ISerializable> Lookup(FormID formid);

	public:
		DataClient();
		virtual ~DataClient();

		/// <summary>
		/// How requests reach the server
		/// </summary>
		void SetSender(Sender sender);
		/// <summary>
		/// Called (on a worker thread) after a form arrived, so the UI can redraw
		/// </summary>
		void SetFormArrivedCallback(FormArrivedCallback callback);
		/// <summary>
		/// The server's answer to a form request (message thread; only wakes the waiting task)
		/// </summary>
		void OnFormResponse(const CommonLib::Network::Functions::Server::RequestFormResponse& response);
		/// <summary>
		/// Drops all requests waiting for an answer (the connection is gone) and forgets what the server refused
		/// </summary>
		void OnDisconnect();

		/// <summary>
		/// Never waits: the form if it is here, otherwise nothing, and its request is started in the background (once). The callback tells when it arrived.
		/// </summary>
		Ref<ISerializable> TryResolveRaw(FormID formid);
		template <class T>
			requires std::is_base_of_v<ISerializable, T>
		Ref<T> TryResolve(FormID formid)
		{
			auto form = TryResolveRaw(formid);
			if (form)
				return form->As<T>();
			return nullptr;
		}

		// Inherited via IData
		void Init() override;
		void Dispose() override;
		std::shared_ptr<IData> GetShared() override;

		/// <summary>
		/// sets a callback called whenever a new form is created. It does not fire during save load
		/// </summary>
		/// <param name="callback"></param>
		virtual uint32_t SetFormCreateCallback(FormCreateCallback callback);
		/// <summary>
		/// removes a form create callback
		/// </summary>
		/// <param name="callback"></param>
		virtual void UnsetFormCreateCallback(uint32_t id);
		/// <summary>
		/// sets a callback called whenever a form is deleted. It does not fire during load
		/// </summary>
		/// <param name="callback"></param>
		virtual uint32_t SetFormDeleteCallback(FormDeleteCallback callback);
		/// <summary>
		/// Removes a form delete callback
		/// </summary>
		/// <param name="callback"></param>
		virtual void UnsetFormDeleteCallback(uint32_t id);
		Ref<ISerializable> CreateFormRaw(uint64_t type) override;
		Ref<ISerializable> CreateForm(Buffer::ArrayBuffer& buffer) override;
		Ref<ISerializable> CreateFormOnTheFly(Buffer::ArrayBuffer& buffer) override;
		bool RegisterFormRaw(Ref<ISerializable> form, bool needsFormID) override;
		bool DeleteFormRaw(Ref<ISerializable>, bool queueDeletion) override;
		bool DeleteFormRaw(FormID, bool queueDeletion) override;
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
