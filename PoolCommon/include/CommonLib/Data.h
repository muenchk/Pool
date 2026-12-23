#pragma once

#include "CommonLib/Serializable.h"
#include "CommonLib/Settings.h"
#include "CommonLib/Function.h"

#include <memory>

namespace CommonLib
{
	class LoadResolver;
	class TaskController;
	class ExecutionHandler;

	using FormCreateCallback = std::function<void(Ref<ISerializable>, uint64_t type)>;
	using FormDeleteCallback = std::function<void(FormID formid, uint64_t type)>;

	class IData
	{
	protected:
		// static

		/// <summary>
		/// runtime registry for Function-classes. factory functions for the classes are registered with their respective classid
		/// </summary>
		static inline std::unordered_map<uint64_t, IFunctionFactory*> _functionFactories;
		/// <summary>
		/// runtime registry for serializable forms.
		/// </summary>
		static inline std::unordered_map<uint64_t, ISerializableFactory*> _formFactories;

	protected:

		/// <summary>
		/// creates a new form without registering it
		/// </summary>
		/// <typeparam name="T"></typeparam>
		/// <typeparam name=""></typeparam>
		/// <returns></returns>
		template <class T, typename = std::enable_if<std::is_base_of<ISerializable, T>::value>>
		Ref<T> MakeForm()
		{
			if constexpr (requires { T::kFormType; }) {
				// if theres a static type var we look that up
				if (_formFactories.contains(T::kFormType)) {
					return _formFactories.at(T::kFormType)->CreateForm(this)->As<T>();
				}
			} else {
				// otherwise we need to get the type using a temporary object
				uint64_t type = T().GetType();
				if (_formFactories.contains(type)) {
					return _formFactories.at(type)->CreateForm(this)->As<T>();
				}
			}
			// if no factory was registered return empty
			return nullptr;
		}

		Ref<ISerializable> MakeForm(uint64_t type)
		{
			if (_formFactories.contains(type)) {
				return _formFactories.at(type)->CreateForm(this);
			}
			// if no factory was registered return empty
			return nullptr;
		}

	public:
		IData();
		virtual ~IData();

		virtual void Init() = 0;

		/// <summary>
		/// Clear out all forms and memory used
		/// </summary>
		virtual void Dispose() = 0;
		/// <summary>
		/// Returns a shared pointer to this instance
		/// </summary>
		/// <returns></returns>
		virtual std::shared_ptr<IData> GetShared() = 0;
		/// <summary>
		/// sets a callback called whenever a new form is created. It does not fire during save load
		/// </summary>
		/// <param name="callback"></param>
		virtual uint32_t SetFormCreateCallback(FormCreateCallback callback) = 0;
		/// <summary>
		/// removes a form create callback
		/// </summary>
		/// <param name="callback"></param>
		virtual void UnsetFormCreateCallback(uint32_t id) = 0;
		/// <summary>
		/// sets a callback called whenever a form is deleted. It does not fire during load
		/// </summary>
		/// <param name="callback"></param>
		virtual uint32_t SetFormDeleteCallback(FormDeleteCallback callback) = 0;
		/// <summary>
		/// Removes a form delete callback
		/// </summary>
		/// <param name="callback"></param>
		virtual void UnsetFormDeleteCallback(uint32_t id) = 0;

		static void RegisterFormFactory(uint64_t formType, ISerializableFactory* factory);

		static void RegisterFunctionFactory(uint64_t functionType, IFunctionFactory* factory);

		virtual Ref<ISerializable> CreateFormRaw(uint64_t type) = 0;
		/// <summary>
		/// Creates a new form and registers it with the storage
		/// </summary>
		/// <typeparam name="T">The type of form to be created</typeparam>
		/// <typeparam name=""></typeparam>
		/// <returns>a registered form, or nullptr if the form cannot be created</returns>
		template <class T>
			requires std::is_base_of_v<ISerializable, T> && (std::is_same<ISerializable, T>::value == false)
		Ref<T> CreateForm()
		{
			uint64_t type = 0;
			if constexpr (requires { T::kFormType; }) {
				type = T::kFormType;
			} else
				type = T().GetType();
			auto form = CreateFormRaw(type);
			if (form)
				return form->As<T>();
			else
				return nullptr;
		}

		virtual Ref<ISerializable> CreateForm(Buffer::ArrayBuffer& buffer) = 0;
		virtual Ref<ISerializable> CreateFormOnTheFly(Buffer::ArrayBuffer& buffer) = 0;

		virtual bool RegisterFormRaw(Ref<ISerializable> form, bool needsFormID = false) = 0;
		/// <summary>
		/// Registers an exsting form with the storage (optionally gives the form a new form id)
		/// </summary>
		/// <typeparam name="T">Type of form to be registered</typeparam>
		/// <typeparam name=""></typeparam>
		/// <param name="form">The form to be registered</param>
		/// <param name="needsFormID">Whether the form needs an id before it is registered</param>
		/// <returns></returns>
		template <class T>
			requires std::is_base_of_v<ISerializable, T>
		bool RegisterForm(Ref<T> form, bool needsFormID = false)
		{
			return RegisterFormRaw(form, needsFormID);
		}

		virtual bool DeleteFormRaw(Ref<ISerializable>, bool queueDeletion = true) = 0;
		virtual bool DeleteFormRaw(FormID, bool queueDeletion = true) = 0;

		template <class T>
			requires std::is_base_of_v<ISerializable, T>
		bool DeleteForm(Ref<T> form, bool queueDeletetion = true)
		{
			return DeleteFormRaw(form, queueDeletetion);
		}

		virtual void DeleteQueuedForms() = 0;

		virtual Ref<ISerializable> ResolveFormIDRaw(FormID formid) = 0;

		template <class T>
			requires std::is_base_of_v<ISerializable, T>
		Ref<T> ResolveFormID(FormID formid)
		{
			auto form = ResolveFormIDRaw(formid);
			if (form)
				return form->As<T>();
			return nullptr;
		}

		virtual std::deque<Ref<ISerializable>> GetFormsOfTypeRaw(uint64_t type) = 0;

		template <class T>
			requires std::is_base_of_v<ISerializable, T> && (std::is_same<ISerializable, T>::value == false)
		std::deque<Ref<T>> GetFormsOfType()
		{
			uint64_t type = 0;
			if constexpr (requires { T::kFormType; }) {
				type = T::kFormType;
			} else
				type = T().GetType();
			auto forms = GetFormsOfTypeRaw(type);
			std::deque<Ref<T>> res;
			res.resize(forms.size());
			for (int64_t i = 0; i < forms.size(); i++)
				res[i] = forms[i]->As<T>();
			return res;
		}

		template <class T>
			requires std::is_base_of_v<IFunctionFactory, T>
		std::shared_ptr<T> CreateFunction()
		{
			if constexpr (requires { T::GetTypeStatic(); }) {
				// if theres a static type var we look that up
				if (_functionFactories.contains(T::GetTypeStatic())) {
					return _functionFactories.at(T::GetTypeStatic())->CreateForm(this);
				}
			} else {
				// otherwise we need to get the type using a temporary object
				uint64_t type = T().GetType();
				if (_functionFactories.contains(type)) {
					return _functionFactories.at(type)->CreateForm(this);
				}
			}
			// if no factory was registered return empty
			return nullptr;
		}

		template <class T, class U>
			requires std::is_base_of_v<IFunctionFactory, T> && std::is_base_of_v<IFunction, U>
		std::shared_ptr<U> CreateFunction()
		{
			return dynamic_pointer_cast<U>(T::GetSingleton()->CreateFunction(this));
		}

		virtual std::shared_ptr<IFunction> CreateFunction(uint64_t functionType) = 0;

		virtual std::shared_ptr<IFunction> CreateFunction(Buffer::ArrayBuffer& buffer) = 0;

		virtual bool Load(std::shared_ptr<ISettings> settings) = 0;

		virtual void CreateSession(std::shared_ptr<ISettings> settings) = 0;

		virtual void Save(std::shared_ptr<IFunction> callback) = 0;

		virtual void Run() = 0;
		virtual void Stop(bool stopHandlers = true) = 0;

		virtual Ref<TaskController> GetTaskController() = 0;
		virtual Ref<ExecutionHandler> GetExecutionHandler() = 0;

		virtual std::shared_ptr<ISettings> GetSettings() = 0;

		virtual size_t GetHashmapSize() = 0;

		enum class VisitAction
		{
			None,
			DeleteForm,
		};
		/// <summary>
		/// Applies the [visitor] function to all forms in the hashmap
		/// </summary>
		/// <param name="visitor">predicate that is applied to all database entries</param>
		virtual void Visit(std::function<VisitAction(Ref<ISerializable>)> visitor) = 0;
	};

	class Data : public std::enable_shared_from_this<Data>, public IData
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

		/// <summary>
		/// List of forms that could not be immediately be deleted
		/// </summary>
		ts_deque<Ref<ISerializable>> _deletequeue;

		std::atomic_flag _callbackCreateLock = ATOMIC_FLAG_INIT;
		std::atomic_flag _callbackDeleteLock = ATOMIC_FLAG_INIT;
		uint32_t _nextCallbackID;
		boost::unordered_flat_map<int, FormCreateCallback> _formCreateCallback;
		boost::unordered_flat_map<int, FormDeleteCallback> _formDeleteCallback;

		/// <summary>
		/// number of reeserved form ids
		/// </summary>
		uint64_t _reservedFormIDs = 1000000;
		/// <summary>
		/// formid given to the next form that is created
		/// </summary>
		uint64_t _nextFormID = _reservedFormIDs;
		/// <summary>
		/// lock for giving form ids 
		/// </summary>
		std::atomic_flag _nextFormIDLock = ATOMIC_FLAG_INIT;

		LoadResolver* _lresolve = nullptr;

		friend class LoadResolver;
		/// <summary>
		/// map of all available saves and their pathes
		/// </summary>
		std::map<int32_t, std::filesystem::path> _availableSaves;
		/// <summary>
		/// list of saves that the current save depends on
		/// </summary>
		std::vector<int32_t> _priorSaves;
		/// <summary>
		/// number of the next save
		/// </summary>
		int32_t _saveNumber = 1;
		/// <summary>
		/// number of the savefile that has been loaded
		/// </summary>
		int32_t _loadedSaveNumber = 0;

		static const uint32_t saveversion = 0x1;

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

		struct LoadSaveAction
		{
			bool active = false;
			uint64_t totalRecords = 0;
			uint64_t currentRecord = 0;
			uint64_t bytes = 0;
			std::mutex _savelock;
			bool loaded = false;
			bool error = false;

			std::string status = "Idling...";
		};

		LoadSaveAction _loadSave;

		Ref<ISerializable> ReadFormAndRegister(Buffer::ArrayBuffer& buffer);

		/// <summary>
		/// returns the name of the savefile and migrates internal state to the next save number
		/// </summary>
		std::string GetSaveName();
		/// <summary>
		/// only returns the name of the next save file
		/// </summary>
		/// <returns></returns>
		std::string GetSaveNameOnly();

		/// <summary>
		/// loads the savefile at the given path
		/// </summary>
		/// <param name="path"></param>
		/// <param name="settings"></param>
		/// <param name="ignorepriorsaves"></param>
		void LoadIntern(std::filesystem::path path, bool ignorepriorsaves = false);

		/// <summary>
		/// writes a save. A backup is a complete save written to the backup path that leaves the regular save state alone.
		/// </summary>
		/// <returns>whether the file was written</returns>
		bool SaveIntern(std::shared_ptr<IFunction> callback, bool backup);
		/// <summary>
		/// deletes the oldest backups beyond DataSettings::_backupsToKeep
		/// </summary>
		void PruneBackups();

	public:
		Data();
		virtual ~Data();

		virtual void Init();

		/// <summary>
		/// Clear out all forms and memory used
		/// </summary>
		virtual void Dispose();
		/// <summary>
		/// Returns a shared pointer to this instance
		/// </summary>
		/// <returns></returns>
		virtual std::shared_ptr<IData> GetShared();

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

		static Data* GetSingleton();

		virtual Ref<ISerializable> CreateFormRaw(uint64_t type);

		virtual Ref<ISerializable> CreateForm(Buffer::ArrayBuffer& buffer);
		virtual Ref<ISerializable> CreateFormOnTheFly(Buffer::ArrayBuffer& buffer);

		virtual bool RegisterFormRaw(Ref<ISerializable> form, bool needsFormID = false);

		virtual bool DeleteFormRaw(Ref<ISerializable> form, bool queueDeletion = true);
		virtual bool DeleteFormRaw(FormID formid, bool queueDeletion = true);

		virtual void DeleteQueuedForms();

		virtual Ref<ISerializable> ResolveFormIDRaw(FormID formid);

		virtual std::deque<Ref<ISerializable>> GetFormsOfTypeRaw(uint64_t type);

		virtual std::shared_ptr<IFunction> CreateFunction(uint64_t functionType);

		virtual std::shared_ptr<IFunction> CreateFunction(Buffer::ArrayBuffer& buffer);

		virtual bool Load(std::shared_ptr<ISettings> settings);

		virtual void CreateSession(std::shared_ptr<ISettings> settings);

		virtual void Save(std::shared_ptr<IFunction> callback);

		/// <summary>
		/// Creates a full backup (complete save, independent of earlier saves) in the backup path and deletes the oldest
		/// ones beyond _backupsToKeep. The regular save numbering and the incremental chain are not changed.
		/// </summary>
		/// <returns>whether the backup was written</returns>
		bool CreateBackup();

		/// <summary>
		/// save files (number -> path) named <saveFileName>_<number><saveExtension> in [directory]
		/// </summary>
		static std::map<int32_t, std::filesystem::path> FindSaveFiles(const std::filesystem::path& directory, const DataSettings& settings);

		/// <summary>
		/// Copies backup [number] (0: the last one) from the backup path into the save path as the newest save, so the next
		/// Load() picks it up. Nothing is changed if the backup does not exist.
		/// </summary>
		static bool RestoreBackup(std::shared_ptr<ISettings> settings, int32_t number = 0);

		virtual void Run();
		virtual void Stop(bool stopHandlers = true);

		virtual Ref<TaskController> GetTaskController();
		virtual Ref<ExecutionHandler> GetExecutionHandler();

		virtual std::shared_ptr<ISettings> GetSettings();

		virtual size_t GetHashmapSize();

		/// <summary>
		/// Applies the [visitor] function to all forms in the hashmap
		/// </summary>
		/// <param name="visitor">predicate that is applied to all database entries</param>
		virtual void Visit(std::function<VisitAction(Ref<ISerializable>)> visitor);
	};
}
