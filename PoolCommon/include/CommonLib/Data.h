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

	class Data : public std::enable_shared_from_this<Data>
	{
		// static

		/// <summary>
		/// runtime registry for Function-classes. factory functions for the classes are registered with their respective classid
		/// </summary>
		static inline std::unordered_map<uint64_t, IFunctionFactory*> _functionFactories;
		/// <summary>
		/// runtime registry for serializable forms.
		/// </summary>
		static inline std::unordered_map<uint64_t, ISerializableFactory*> _formFactories;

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

		FormCreateCallback _formCreateCallback = nullptr;
		FormDeleteCallback _formDeleteCallback = nullptr;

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
		std::shared_ptr<Settings> _settings;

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

	public:
		Data();
		~Data();

		void Init();

		/// <summary>
		/// Clear out all forms and memory used
		/// </summary>
		void Dispoe();
		/// <summary>
		/// Returns a shared pointer to this instance
		/// </summary>
		/// <returns></returns>
		std::shared_ptr<Data> GetShared();

		/// <summary>
		/// sets a callback called whenever a new form is created. It does not fire during save load
		/// </summary>
		/// <param name="callback"></param>
		void SetFormCreateCallback(FormCreateCallback callback);
		/// <summary>
		/// sets a callback called whenever a form is deleted. It does not fire during load
		/// </summary>
		/// <param name="callback"></param>
		void SetFormDeleteCallback(FormDeleteCallback callback);

		static Data* GetSingleton();

		static void RegisterFormFactory(uint64_t formType, ISerializableFactory* factory);

		static void RegisterFunctionFactory(uint64_t functionType, IFunctionFactory* factory);

		/// <summary>
		/// Creates a new form and registers it with the storage
		/// </summary>
		/// <typeparam name="T">The type of form to be created</typeparam>
		/// <typeparam name=""></typeparam>
		/// <returns>a registered form, or nullptr if the form cannot be created</returns>
		template <class T>
			requires std::is_base_of_v<ISerializable, T>
		Ref<T> CreateForm()
		{
			auto form = MakeForm<T>();
			if (!form)
				return nullptr;
			FormID formid = 0;
			{
				Spinlock guard(_nextFormIDLock);
				formid = _nextFormID++;
			}
			form->SetFormID(formid);
			{
				std::unique_lock<std::shared_mutex> guard(_hashmapLock);
				_hashmap.insert_or_assign(formid, dynamic_pointer_cast<ISerializable>(form));
			}
			form->SetChanged();
			if (_formCreateCallback)
				_formCreateCallback(form, form->GetType());
			return form;
		}

		Ref<ISerializable> CreateForm(Buffer::ArrayBuffer& buffer);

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
			if (form) {
				if (needsFormID || form->GetFormID() == 0) {
					FormID formid = 0;
					{
						Spinlock guard(_nextFormIDLock);
						formid = _nextFormID++;
					}
					form->SetFormID(formid);
				}

				std::unique_lock<std::shared_mutex> guard(_hashmapLock);
				_hashmap.insert_or_assign(form->GetFormID(), dynamic_pointer_cast<ISerializable>(form));

				return true;
			}
			return false;
		}

		template <class T>
			requires std::is_base_of_v<ISerializable, T>
		bool DeleteForm(Ref<T> form, bool queueDeletetion = true)
		{
			if (form) {
				if (form->CanDelete()) {
					// if the form is in an earlier save file we cannot delete it right now but instead need to save that the form was deleted. We can delete it after the next save
					if (form->WasSaved() == false) {
						{
							std::unique_lock<std::shared_mutex> guard(_hashmapLock);

							form->SetFlag(ISerializable::SerializableFlags::Deleted);
							form->Clear();
							_hashmap.erase(form->GetFormID());
						}
						if (_formDeleteCallback)
							_formDeleteCallback(form->GetFormID(), form->GetType());

					} else {
						form->SetFlag(ISerializable::SerializableFlags::Deleted);

						if (_formDeleteCallback)
							_formDeleteCallback(form->GetFormID(), form->GetType());
					}
					return true;
				} else {
					// save that the form should be deleted
					if (queueDeletetion)
						_deletequeue.push_back(form);
					return true;
				}
			} else {
				return false;
			}
		}

		void DeleteQueuedForms();

		Ref<ISerializable> ResolveFormIDRaw(FormID formid);

		template <class T>
			requires std::is_base_of_v<ISerializable, T>
		Ref<T> ResolveFormID(FormID formid)
		{
			std::shared_lock<std::shared_mutex> guard(_hashmapLock);
			if (auto itr = _hashmap.find(formid); itr != _hashmap.end()) {
				if (itr->second)
				{
					return itr->second->As<T>();
				}
			}
			return nullptr;
		}

		template <class T>
			requires std::is_base_of_v<ISerializable, T> && (std::is_same<ISerializable, T>::value == false)
		std::deque<Ref<T>> GetFormsOfType()
		{
			uint64_t type = 0;
			if constexpr (requires { T::kFormType; }) {
				type = T::kFormType;
			} else
				type = T().GetType();
			std::deque<Ref<T>> vec;
			std::shared_lock<std::shared_mutex> guard(_hashmapLock);
			for (auto& [_, form] : _hashmap) {
				if (form->GetType() == type) {
					if (auto t = form->As<T>(); t) {
						vec.push_back(t);
					}
				}
			}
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

		std::shared_ptr<IFunction> CreateFunction(uint64_t functionType);

		std::shared_ptr<IFunction> CreateFunction(Buffer::ArrayBuffer& buffer);

		bool Load(std::shared_ptr<Settings> settings);

		void CreateSession(std::shared_ptr<Settings> settings);

		void Save(std::shared_ptr<IFunction> callback);

		void Run();
		void Stop(bool stopHandlers = true);

		Ref<TaskController> GetTaskController();
		Ref<ExecutionHandler> GetExecutionHandler();

		std::shared_ptr<Settings> GetSettings();

		size_t GetHashmapSize();

		
		enum class VisitAction
		{
			None,
			DeleteForm,
		};
		/// <summary>
		/// Applies the [visitor] function to all forms in the hashmap
		/// </summary>
		/// <param name="visitor">predicate that is applied to all database entries</param>
		void Visit(std::function<VisitAction(Ref<ISerializable>)> visitor);
	};
}
