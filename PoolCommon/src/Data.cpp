#include "CommonLib/Data.h"
#include "CommonLib/Utility.h"
#include "CommonLib/LZMAStreamBuf.h"
#include "CommonLib/LoadResolver.h"
#include "CommonLib/TaskController.h"
#include "CommonLib/ExecutionHandler.h"


#include <filesystem>
#include <fstream>
#include <exception>
#include <stdexcept>

namespace CommonLib
{
	IData::IData()
	{
	}
	IData::~IData()
	{
	}

	void IData::RegisterFormFactory(uint64_t formType, ISerializableFactory* factory)
	{
		loginfo("Registered form factory: {}", Utility::GetHex(formType));
		_formFactories.insert_or_assign(formType, factory);
	}

	void IData::RegisterFunctionFactory(uint64_t functionType, IFunctionFactory* factory)
	{
		loginfo("Registered callback factory: {}", Utility::GetHex(functionType));
		_functionFactories.insert_or_assign(functionType, factory);
	}

	Ref<ISerializable> Data::ReadFormAndRegister(Buffer::ArrayBuffer& buffer)
	{
		auto form = CreateForm(buffer);
		if (form) {
			RegisterForm(form);
			return form;
		}
		return nullptr;
	}

	std::string Data::GetSaveName()
	{
		std::string name = GetSaveNameOnly();

		if (_loadedSaveNumber > 0) {
			_priorSaves.push_back(_loadedSaveNumber);
		}
		_loadedSaveNumber = _saveNumber;
		_saveNumber++;
		return name;
	}

	std::string Data::GetSaveNameOnly()
	{
		return _settings->GetDataSettings()._saveFileName.string() + "_" + std::to_string(_saveNumber) + _settings->GetDataSettings()._saveExtension.string();
	}

// errors are thrown by value so that the catch (std::exception&) in LoadIntern sees them
#define READ_FILE(file, buffer, length, errormessage)                                                       \
	{                                                                                                       \
		const auto _pos = file.tellg();                                                                     \
		if (_pos < 0 || filelength - (size_t)_pos < (size_t)(length)) {                                     \
			_loadSave.error = true;                                                                         \
			throw std::runtime_error(std::string("Insufficient file length: ") + (errormessage));           \
		}                                                                                                   \
		file.read((char*)(buffer), (std::streamsize)(length));                                              \
		if (file.gcount() != (std::streamsize)(length) || file.bad()) {                                     \
			_loadSave.error = true;                                                                         \
			throw std::runtime_error(errormessage);                                                         \
		}                                                                                                   \
	}

	void Data::LoadIntern(std::filesystem::path path, bool ignorepriorsaves)
	{
		StartProfiling;
		if (!ignorepriorsaves) {
			_loadSave.status = "Load save file....";
			_loadSave.error = false;
		}
		_loadSave.totalRecords = 0;
		_loadSave.currentRecord = 0;
		_loadSave.bytes = 0;
		_loadSave.loaded = false;

		_lresolve->SetFinalSave(ignorepriorsaves);
		std::shared_ptr<IFunction> callback;

		std::ifstream fsave;
		Streambuf* sbuf = nullptr;
		try {
			fsave = std::ifstream(path, std::ios_base::in | std::ios_base::binary);
			if (fsave.is_open() && fsave.good()) {
				loginfo("opened save file: {}", path.filename().string());

				size_t filelength = std::filesystem::file_size(path);
				size_t filepos = 0;

				uint32_t sversion = 0;

				CompressionAlgorithm compressionalgoritm = CompressionAlgorithm::None;
				int32_t compressionLevel = -1;

				Buffer::ArrayBuffer buffer(4);
				READ_FILE(fsave, buffer.GetBuffer().first, 4, "Could not read: save version");
				sversion = buffer.Read<uint32_t>();

				switch (sversion) {
				case 0x1:
					{
						buffer = Buffer::ArrayBuffer(40);
						READ_FILE(fsave, buffer.GetBuffer().first, 40, "Could not read: major information");
						_nextFormID = buffer.Read<uint64_t>();                                // 8
						_runtime = buffer.Read<std::chrono::nanoseconds>();                   // 8
						compressionalgoritm = (CompressionAlgorithm)buffer.Read<uint32_t>();  // 4
						compressionLevel = buffer.Read<int32_t>();                            // 4
						_loadSave.totalRecords = buffer.Read<uint64_t>();                     // 8
						size_t priorsavenum = buffer.Read<size_t>();

						std::vector<int32_t> priorsaves;
						if (priorsavenum > 1000000)
							throw std::runtime_error("Implausible number of prior saves");
						if (priorsavenum != 0) {
							buffer = Buffer::ArrayBuffer(priorsavenum * 4);
							READ_FILE(fsave, buffer.GetBuffer().first, priorsavenum * 4, "Could not read: prior saves");

							for (size_t i = 0; i < priorsavenum; i++) {
								priorsaves.push_back(buffer.Read<int32_t>());
							}
						}

						if (ignorepriorsaves == false && priorsavenum > 0) {
							// the prior saves overwrite these with their (older) values, the newest save is authoritative
							FormID t_nextFormID = _nextFormID;
							auto t_runtime = _runtime;
							auto t_totalrecords = _loadSave.totalRecords;

							_priorSaves = priorsaves;

							bool abort = false;
							// check whether all prior saves exist
							for (int64_t i = 0; i < priorsavenum; i++) {
								if (_availableSaves.contains(priorsaves[i]) == false) {
									abort = true;
									logcritical("Dependent save file {} cannot be found", priorsaves[i]);
									_loadSave.error = true;
									break;
								}
							}
							if (!abort) {
								for (int64_t i = 0; i < priorsavenum; i++) {
									_loadSave.status = "Load save file " + std::to_string(i) + "/" + std::to_string(priorsavenum);
									LoadIntern(_availableSaves[priorsaves[i]], true);
									if (_loadSave.error)
										break;
								}
							}
							if (abort || _loadSave.error)
								throw std::runtime_error("Could not load the save files this save depends on");

							_nextFormID = t_nextFormID;
							_runtime = t_runtime;
							_loadSave.totalRecords = t_totalrecords;
							_loadSave.currentRecord = 0;
							_loadSave.bytes = 0;
							_lresolve->SetFinalSave(ignorepriorsaves);
						}

						// load callback
						buffer = Buffer::ArrayBuffer(1);
						READ_FILE(fsave, buffer.GetBuffer().first, 1, "Could not read: callback exists?");
						if (buffer.Read<bool>()) {
							buffer = Buffer::ArrayBuffer(8);
							READ_FILE(fsave, buffer.GetBuffer().first, 8, "Could not read: callback length");
							size_t sz = buffer.Read<size_t>();
							if (sz > filelength)
								throw std::runtime_error("Implausible callback length");
							if (sz > 0) {
								buffer = Buffer::ArrayBuffer(sz);
								READ_FILE(fsave, buffer.GetBuffer().first, sz, "Could not read: callback");
								callback = CreateFunction(buffer);
								if (!callback) {
									logcritical("Cannot read after save callback");
								}
							}
						}

						// version of the record stream (written in plain text right before the records)
						uint32_t streamVersion = 0;
						READ_FILE(fsave, &streamVersion, 4, "Could not read: stream version");

						// establish compression and encryption
						switch (compressionalgoritm) {
						case CompressionAlgorithm::LZMA:
							{
								auto* lz = new LZMAStreambuf(&fsave);
								sbuf = lz;
								if (lz->GetVersion() != streamVersion)
									throw std::runtime_error("Unsupported compressed stream version");
							}
							break;
						case CompressionAlgorithm::None:
						default:
							if (streamVersion != 0)
								throw std::runtime_error("Unsupported stream version");
							sbuf = new Streambuf(&fsave);
						}

						std::istream save(sbuf);

						// begin reading the save file content

						Buffer::ArrayBuffer lbuffer(8);

						while (true) {
							// read record length (includes the 8 bytes of the length itself)
							lbuffer.ResetPos();
							save.read((char*)lbuffer.GetBuffer().first, 8);
							if (save.bad()) {
								_loadSave.error = true;
								throw std::runtime_error("Could not read record length: stream has gone bad");
							}
							if (save.gcount() == 0 && save.eof())
								break;  // clean end of the save
							if (save.gcount() != 8) {
								_loadSave.error = true;
								throw std::runtime_error("Save file is truncated: incomplete record length");
							}

							const size_t recordlength = lbuffer.Read<size_t>();
							if (recordlength <= 8 || recordlength > ((size_t)1 << 30)) {
								_loadSave.error = true;
								throw std::runtime_error("Save file is corrupt: implausible record length");
							}
							// read the record body
							Buffer::ArrayBuffer record(&save, (int64_t)(recordlength - 8));
							if ((size_t)record.Size() != recordlength - 8) {
								_loadSave.error = true;
								throw std::runtime_error("Save file is truncated: incomplete record");
							}
							auto form = ReadFormAndRegister(record);
							if (!form) {
								_loadSave.error = true;
								throw std::runtime_error("Could not read a record (unknown form type or corrupt data)");
							}

							if (form->IsDeleted()) {
								std::unique_lock<std::shared_mutex> guard(_hashmapLock);
								_hashmap.erase(form->GetFormID());
							} else {
								// store important forms
								if (form->GetType() == FormType::ExecutionHandler)
									_executionHandler = form->As<ExecutionHandler>();
								else if (form->GetType() == FormType::TaskController)
									_taskController = form->As<TaskController>();
							}
							_loadSave.currentRecord++;
							_loadSave.bytes += recordlength;
						}

						if (!ignorepriorsaves)
							_loadSave.loaded = true;
					}
					break;
				default:
					logcritical("Save file has wrong version");
					_loadSave.status = "Save file has wrong version identifier";
					_loadSave.error = true;
					break;
				}

			} else {
				logcritical("Could not read savefile");
				_loadSave.status = "Cannot load save file";
				_loadSave.error = true;
			}

			// close file
			if (sbuf != nullptr)
				delete sbuf;
			fsave.close();

			if (_loadSave.loaded && !ignorepriorsaves) {
				// perform post load operations

				_loadSave.status = "Initializing Records Early...";
				_loadSave.currentRecord = 0;
				_loadSave.totalRecords = _hashmap.size();
				loginfo("Initilizing records early");

				std::deque<FormID> eraselist;

				for (auto& [id, form] : _hashmap) {
					if (form)
						form->InitializeEarly(_lresolve);
					else
						eraselist.push_back(id);
				}
				for (auto x : eraselist)
					_hashmap.erase(x);

				_loadSave.status = "Resolving Records...";

				loginfo("Resolving records...");
				_loadSave.totalRecords = _lresolve->TaskCountEarly();
				_loadSave.currentRecord = 0;
				_lresolve->ResolveEarly(_loadSave.currentRecord);

				loginfo("Resolved records.");
				loginfo("Initializing records late...");

				// lua / script registrations for the thread

				_loadSave.status = "Initializing Records Late...";
				_loadSave.totalRecords = _hashmap.size();
				_loadSave.currentRecord = 0;
				for (auto& [id, form] : _hashmap) {
					if (form)
						form->InitializeLate(_lresolve);
					_loadSave.currentRecord++;
				}

				loginfo("Resolving records late...");
				_loadSave.status = "Resolving Records Late...";
				_loadSave.totalRecords = _lresolve->TaskCountLate();
				_loadSave.currentRecord = 0;
				_lresolve->ResolveLate(_loadSave.currentRecord);

				// unregister lua / script

				if (callback && _settings->ResetTasks() == false) {
					_taskController->AddTask(callback);
				}

				if (_settings->ResetTasks()) {
					_taskController->ClearTasks();
					_executionHandler->ClearExecutions();
				}
			}
		} catch (std::exception& e) {
			if (sbuf != nullptr)
				delete sbuf;
			fsave.close();

			logcritical("Could not read save file due to error: {}", e.what());
			_loadSave.status = "Cannot load save file due to error";
			_loadSave.error = true;
		}
	}

	Data::Data()
	{
		_lresolve = new LoadResolver(this);
	}

	Data::~Data()
	{
		delete _lresolve;
	}

	void Data::Init()
	{
	}

	void Data::Dispose()
	{
		// delete all forms

		// freeze handlers
		if (_taskController) {
			_taskController->RequestFreeze();
		}
		if (_executionHandler) {
			_executionHandler->Freeze(false);
		}
		if (_taskController) {
			_taskController->Freeze();
		}

		std::unique_lock<std::shared_mutex> guard(_hashmapLock);
		// clear forms
		for (auto& [id, form] : _hashmap) {
			form->Delete();
		}
		_hashmap.clear();
	}

	std::shared_ptr<IData> Data::GetShared()
	{
		return dynamic_pointer_cast<IData>(shared_from_this());
	}

	uint32_t Data::SetFormCreateCallback(FormCreateCallback callback)
	{
		if (callback != nullptr) {
			Spinlock guard(_callbackCreateLock);
			int id = _nextCallbackID++;
			_formCreateCallback.insert_or_assign(id, std::move(callback));
			return id;
		}
	}

	void Data::UnsetFormCreateCallback(uint32_t id)
	{
		Spinlock guard(_callbackCreateLock);
		_formCreateCallback.erase(id);
	}

	uint32_t Data::SetFormDeleteCallback(FormDeleteCallback callback)
	{
		if (callback != nullptr) {
			Spinlock guard(_callbackDeleteLock);
			int id = _nextCallbackID++;
			_formDeleteCallback.insert_or_assign(id, std::move(callback));
			return id;
		}
	}

	void Data::UnsetFormDeleteCallback(uint32_t id)
	{
		Spinlock guard(_callbackDeleteLock);
		_formDeleteCallback.erase(id);
	}

	Data* Data::GetSingleton()
	{
		static Data data;
		return std::addressof(data);
	}

	Ref<ISerializable> Data::CreateFormRaw(uint64_t type)
	{
		auto form = MakeForm(type);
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
		if (_formCreateCallback.size()> 0)
			for (auto& [id, callback] : _formCreateCallback)
				callback(form, form->GetType());
		return form;
	}

	Ref<ISerializable> Data::CreateForm(Buffer::ArrayBuffer& buffer)
	{
		try {
			uint64_t type = ISerializable::ReadType(buffer);

			auto form = MakeForm(type);

			if (!form) {
				logwarn("could not create form of type {}", type);
				return nullptr;
			}
			try {
				form->ReadData(buffer, _lresolve);
			}
			catch (std::exception& e) {
				logwarn("An error occurred while reading a form of type: {}, error: {}", type, e.what());
				return nullptr;
			}
			return form;
		}
		catch (std::exception& e)
		{
			logwarn("An error occurred while reading a form: {}", e.what());
			return nullptr;
		}
	}

	Ref<ISerializable> Data::CreateFormOnTheFly(Buffer::ArrayBuffer& buffer)
	{
		try {
			uint64_t type = ISerializable::ReadType(buffer);

			auto form = MakeForm(type);
			LoadResolver resolve(this);

			if (!form) {
				logwarn("could not create form of type {}", type);
				return nullptr;
			}
			try {
				if (!form->ReadData(buffer, &resolve))
					return nullptr;
			} catch (std::exception& e) {
				logwarn("An error occurred while reading a form of type: {}, error: {}", type, e.what());
				return nullptr;
			}
			// resolve init stuff
			uint64_t progress;
			form->InitializeEarly(&resolve);
			resolve.ResolveEarly(progress);
			form->InitializeLate(&resolve);
			resolve.ResolveLate(progress);
			return form;
		} catch (std::exception& e) {
			logwarn("An error occurred while reading a form: {}", e.what());
			return nullptr;
		}
	}

	bool Data::RegisterFormRaw(Ref<ISerializable> form, bool needsFormID)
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

	bool Data::DeleteFormRaw(Ref<ISerializable> form, bool queueDeletion)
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

				} else {
					form->SetFlag(ISerializable::SerializableFlags::Deleted);
				}
				if (_formDeleteCallback.size() > 0)
					for (auto& [id, callback] : _formDeleteCallback)
						callback(form->GetFormID(), form->GetType());
				return true;
			} else {
				// save that the form should be deleted
				if (queueDeletion)
					_deletequeue.push_back(form);
				return true;
			}
		} else {
			return false;
		}
	}

	bool Data::DeleteFormRaw(FormID formid, bool queueDeletion)
	{
		Ref<ISerializable> form = nullptr;
		{
			std::shared_lock<std::shared_mutex> guard(_hashmapLock);
			if (auto itr = _hashmap.find(formid); itr != _hashmap.end()) {
				form = itr->second;
			} else {
				return false;
			}
		}
		return DeleteFormRaw(form);
	}

	void Data::DeleteQueuedForms()
	{
		// tries to delete all forms in the delete queue
		for (auto itr = _deletequeue.begin_locked(); itr != _deletequeue.end_locked();) {
			if ((*itr)->CanDelete()) {
				// if the form is in an earlier save file we cannot delete it right now but instead need to save that the form was deleted. We can delete it after the next save
				if ((*itr)->WasSaved() == false) {
					{
						std::unique_lock<std::shared_mutex> guard(_hashmapLock);

						(*itr)->SetFlag(ISerializable::SerializableFlags::Deleted);

						(*itr)->Clear();
						_hashmap.erase((*itr)->GetFormID());
					}
				} else {
					(*itr)->SetFlag(ISerializable::SerializableFlags::Deleted);
				}
				if (_formDeleteCallback.size())
					for (auto& [id, callback] : _formDeleteCallback)
						callback((*itr)->GetFormID(), (*itr)->GetType());
				itr = _deletequeue.erase(itr);
			} else
				++itr;
		}
	}

	Ref<ISerializable> Data::ResolveFormIDRaw(FormID formid)
	{
		std::shared_lock<std::shared_mutex> guard(_hashmapLock);
		if (auto itr = _hashmap.find(formid); itr != _hashmap.end()) {
			return itr->second;
		}
		return nullptr;
	}

	std::deque<Ref<ISerializable>> Data::GetFormsOfTypeRaw(uint64_t type)
	{
		std::deque<Ref<ISerializable>> vec;
		std::shared_lock<std::shared_mutex> guard(_hashmapLock);
		for (auto& [_, form] : _hashmap) {
			if (form && form->GetType() == type) {
				vec.push_back(form);
			}
		}
		return vec;
	}

	std::shared_ptr<IFunction> Data::CreateFunction(uint64_t functionType)
	{
		if (_functionFactories.contains(functionType)) {
			return _functionFactories.at(functionType)->CreateFunction(this);
		}
		return nullptr;
	}

	std::shared_ptr<IFunction> Data::CreateFunction(Buffer::ArrayBuffer& buffer)
	{
		uint64_t type = buffer.Read<uint64_t>();
		auto ptr = CreateFunction(type);
		if (!ptr) {
			logwarn("Function factory missing for type: {}", type);
			return nullptr;
		}
		ptr->ReadData(buffer, _lresolve);
		return ptr;
	}

	bool Data::Load(std::shared_ptr<ISettings> settings)
	{
		StartProfiling;
		_settings = settings;

		// LoadIntern (and the recursive loads of prior saves) rely on the caller holding the save lock
		std::unique_lock<std::mutex> saveGuard(_loadSave._savelock, std::try_to_lock);
		if (!saveGuard.owns_lock()) {
			logwarn("Cannot acquire save lock");
			_loadSave.error = true;
			return false;
		}

		_loadSave.status = "Finding save files...";
		_loadSave.active = true;
		_loadSave.totalRecords = 0;
		_loadSave.currentRecord = 0;

		// find the appropiate save file to load
		if (!std::filesystem::exists(_settings->GetDataSettings()._savePath))
			std::filesystem::create_directories(_settings->GetDataSettings()._savePath);

		std::vector<std::filesystem::path> files;
		for (const auto& entry : std::filesystem::directory_iterator(_settings->GetDataSettings()._savePath)) {
			if (entry.exists() && !entry.path().empty() && entry.path().extension() == _settings->GetDataSettings()._saveExtension.string().c_str()) {
				if (auto path = entry.path().string(); path.rfind(_settings->GetDataSettings()._saveFileName.string()) != std::string::npos) {
					files.push_back(entry.path());
				}
			}
		}

		if (files.empty()) {
			logwarn("No save files were found with the unique name {}", _settings->GetDataSettings()._saveFileName.string());
			_loadSave.active = false;
			return false;
		}

		// scan existing save files
		bool found = false;
		int32_t highest = 0;
		std::filesystem::path fullname = "";
		for (int32_t i = 0; i < (int32_t)files.size(); i++) {
			auto rec = Utility::SplitString(files[i].filename().string(), '_', false);
			if (rec.size() == 2) {
				// rec[0] == name
				int32_t tmpnum = 0;
				try {
					tmpnum = std::stoi(rec[1]);
				} catch (std::exception) {}
				if (tmpnum != 0) {
					_availableSaves.insert_or_assign(tmpnum, files[i]);
				}
			}
		}

		// get savefile to load
		if (_settings->GetDataSettings()._saveToLoad >= 0) {
			int32_t number = _settings->GetDataSettings()._saveToLoad;
			for (auto& [num, path] : _availableSaves) {
				if (num == number) {
					number = num;
					fullname = path;
					found = true;
				}
				if (num > highest)
					highest = num;
			}
			_loadedSaveNumber = number;
		} else {
			// with highest number is last in map
			if (_availableSaves.empty()) {
				logwarn("No usable save files were found");
				_loadSave.active = false;
				return false;
			}
			auto itr = _availableSaves.rbegin();
			found = true;
			highest = itr->first;
			_loadedSaveNumber = highest;
			fullname = itr->second;
		}

		logprofile(TimeProfiling, "PreLoad");

		if (found) {
			_saveNumber = highest + 1;
			LoadIntern(fullname);
			_loadSave.active = false;
			// a failed load must not look like success: the caller would skip creating a fresh session
			return !_loadSave.error && _loadSave.loaded;
		} else {
			logwarn("Could not find save file with the given number / Could not find any save files");
			_loadSave.active = false;
			return false;
		}
	}

	void Data::Save(std::shared_ptr<IFunction> callback)
	{
		SaveIntern(callback, false);
	}

	bool Data::CreateBackup()
	{
		return SaveIntern(nullptr, true);
	}

	std::map<int32_t, std::filesystem::path> Data::FindSaveFiles(const std::filesystem::path& directory, const DataSettings& settings)
	{
		std::map<int32_t, std::filesystem::path> found;
		std::error_code ec;
		if (!std::filesystem::is_directory(directory, ec))
			return found;
		const std::string prefix = settings._saveFileName.string() + "_";
		for (const auto& entry : std::filesystem::directory_iterator(directory, ec)) {
			if (!entry.is_regular_file(ec) || entry.path().extension() != settings._saveExtension)
				continue;
			const std::string stem = entry.path().stem().string();
			if (stem.size() <= prefix.size() || stem.compare(0, prefix.size(), prefix) != 0)
				continue;
			const std::string number = stem.substr(prefix.size());
			if (number.find_first_not_of("0123456789") != std::string::npos || number.size() > 9)
				continue;
			int32_t n = std::stoi(number);
			if (n > 0)
				found.insert_or_assign(n, entry.path());
		}
		return found;
	}

	bool Data::RestoreBackup(std::shared_ptr<ISettings> settings, int32_t number)
	{
		auto& ds = settings->GetDataSettings();
		auto backups = FindSaveFiles(ds._backupPath, ds);
		if (backups.empty()) {
			logcritical("Cannot restore from backup: there are no backups in {}", ds._backupPath.string());
			return false;
		}
		auto itr = number == 0 ? std::prev(backups.end()) : backups.find(number);
		if (itr == backups.end()) {
			std::string available;
			for (auto& [n, path] : backups)
				available += (available.empty() ? "" : ", ") + std::to_string(n);
			logcritical("Cannot restore from backup: backup {} does not exist in {}, available: {}", number, ds._backupPath.string(), available);
			return false;
		}
		try {
			std::filesystem::create_directories(ds._savePath);
			auto saves = FindSaveFiles(ds._savePath, ds);
			const int32_t next = saves.empty() ? 1 : saves.rbegin()->first + 1;
			const auto target = ds._savePath / (ds._saveFileName.string() + "_" + std::to_string(next) + ds._saveExtension.string());
			auto temp = target;
			temp += ".tmp";
			std::filesystem::copy_file(itr->second, temp, std::filesystem::copy_options::overwrite_existing);
			std::filesystem::rename(temp, target);
			// the restored save has to be the one that is loaded
			if (ds._saveToLoad >= 0)
				ds._saveToLoad = next;
			loginfo("Restored backup {} ({}) as save {}", itr->first, itr->second.string(), next);
			return true;
		} catch (const std::exception& e) {
			logcritical("Cannot restore from backup {}: {}", itr->first, e.what());
			return false;
		}
	}

	bool Data::SaveIntern(std::shared_ptr<IFunction> callback, bool backup)
	{
		bool ok = false;
		if (_loadSave._savelock.try_lock()) {
			// update runtime
			_runtime += std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - _sessionBegin);
			_sessionBegin = std::chrono::steady_clock::now();

			_loadSave.active = true;
			_loadSave.totalRecords = 0;
			_loadSave.currentRecord = 0;
			_loadSave.bytes = 0;

			_loadSave.status = "Beginning save...";
			StartProfiling;

			// a backup is always a complete save that does not depend on earlier saves
			bool incrementalSave = !backup && _settings->GetDataSettings()._incrementalSaveFiles && (_settings->GetDataSettings()._createFullSaveEvery == 0 || _saveNumber % _settings->GetDataSettings()._createFullSaveEvery != 0);

			// state that has to be cleaned up if the save fails half way
			Streambuf* sbuf = nullptr;
			bool frozen = false;
			std::filesystem::path savefile;
			std::filesystem::path backupfile;

			try {
				// create a new file. A backup is written next to the other backups, under a temporary name until it is complete,
				// and does not touch the numbering of the regular saves.
				std::string name;
				if (backup) {
					const auto& ds = _settings->GetDataSettings();
					std::filesystem::create_directories(ds._backupPath);
					auto existing = FindSaveFiles(ds._backupPath, ds);
					const int32_t number = existing.empty() ? 1 : existing.rbegin()->first + 1;
					name = ds._saveFileName.string() + "_" + std::to_string(number) + ds._saveExtension.string();
					backupfile = ds._backupPath / name;
					savefile = backupfile;
					savefile += ".tmp";
				} else {
					name = GetSaveName();
					savefile = _settings->GetDataSettings()._savePath / name;
					if (!std::filesystem::exists(_settings->GetDataSettings()._savePath))
						std::filesystem::create_directories(_settings->GetDataSettings()._savePath);
				}
				std::ofstream fsave = std::ofstream(savefile, std::ios_base::out | std::ios_base::binary | std::ios_base::trunc);

				if (fsave.is_open() && fsave.good()) {
					_loadSave.status = "Freezing controllers...";
					// request freeze first so we dont deadlpck on exec handler freeze
					_taskController->RequestFreeze();
					_executionHandler->Freeze(false);
					_taskController->Freeze();
					frozen = true;

					// encryption???

					// write main savefile information
					// version
					// nextformid
					// runtime
					// compression ?
					// which compression algorithm
					// compression level
					// number of records
					
					Buffer::ArrayBuffer buffer(1024);
					SAVE_WRITE(buffer, uint32_t, saveversion); // 4
					SAVE_WRITE(buffer, uint64_t, _nextFormID); // 8
					SAVE_WRITE(buffer, std::chrono::nanoseconds, _runtime); // 8
					SAVE_WRITE(buffer, uint32_t, (uint32_t)_settings->GetDataSettings()._compressionAlgorithm); // 4
					SAVE_WRITE(buffer, int32_t, _settings->GetDataSettings()._compressionLevel); // 4
					SAVE_WRITE(buffer, size_t, _hashmap.size()); // 8

					fsave.write((char*)buffer.GetBuffer().first, buffer.SizeWritten());
					_loadSave.bytes += buffer.SizeWritten();

					// information about prior saves this one depends on

					if (incrementalSave) {
						buffer = Buffer::ArrayBuffer(8 + _priorSaves.size() * 4);

						SAVE_WRITE(buffer, size_t, _priorSaves.size()); // 8

						for (int i : _priorSaves)
							SAVE_WRITE(buffer, int32_t, i);

						fsave.write((char*)buffer.GetBuffer().first, buffer.SizeWritten());
					} else {
						buffer = Buffer::ArrayBuffer(8);
						SAVE_WRITE(buffer, uint64_t, 0); // 8
						fsave.write((char*)buffer.GetBuffer().first, buffer.SizeWritten());
					}
					_loadSave.bytes += buffer.SizeWritten();
					loginfo("Wrote general save information");

					// save the callback called after the save is completed / loaded
					if (callback)
					{

						buffer = Buffer::ArrayBuffer(1 + 8 + callback->GetLength());
						SAVE_WRITE(buffer, bool, true); // 1
						SAVE_WRITE(buffer, size_t, callback->GetLength());
						size_t sz = 0;
						auto buf = callback->GetData(sz);
						memcpy_s(buffer.GetBuffer().first + buffer.SizeWritten(), buffer.Free(), buf, sz);
						fsave.write((char*)buffer.GetBuffer().first, buffer.Size());
					} else {
						// no callback to write
						buffer = Buffer::ArrayBuffer(1);
						SAVE_WRITE(buffer, bool, false); // 1
						fsave.write((char*)buffer.GetBuffer().first, buffer.SizeWritten());
					}
					_loadSave.bytes += buffer.SizeWritten();
					loginfo("Wrote save callback");

					// write actual saves
					_loadSave.status = "Saving records...";

					// get lock
					std::unique_lock<std::shared_mutex> guard(_hashmapLock);
					_loadSave.totalRecords = _hashmap.size();
					_loadSave.currentRecord = 0;

					uint32_t streamVersion = 0;
					switch (_settings->GetDataSettings()._compressionAlgorithm) {
					case CompressionAlgorithm::LZMA:
						{
							auto buf = new LZMAStreambuf(&fsave, _settings->GetDataSettings()._compressionLevel, false, _settings->GetTaskControllerSettings().numAllThreads > 0 ? _settings->GetTaskControllerSettings().numAllThreads : _settings->GetTaskControllerSettings().numLightThreads + _settings->GetTaskControllerSettings().numMediumThreads + _settings->GetTaskControllerSettings().numHeavyThreads);
							streamVersion = buf->GetVersion();
							sbuf = buf;
							loginfo("set up compressed filestream");
						}
						break;
						
					case CompressionAlgorithm::None:
					default:
						{
							sbuf = new Streambuf(&fsave);
							streamVersion = 0;
							loginfo("set up uncompressed filestream");
						}
						break;
					}
					// write stream version to plain save file
					{
						unsigned char* tbuf = new unsigned char[4];
						size_t offset = 0;
						Buffer::Write(streamVersion, tbuf, offset);
						fsave.write((char*)tbuf, 4);
						delete[] tbuf;
					}

					// handle encryption


					// set up save file
					std::ostream save(sbuf);

					loginfo("starting to write records");

					for (auto& [formID, form] : _hashmap)
					{
						_loadSave.currentRecord++;
						// skip form if it has not changed
						if (incrementalSave && form->HasChanged() == false) {
							continue;
						}

						uint64_t type = form->GetType();

						size_t sz = 8  // size
						            + form->GetDataSize();
						buffer = Buffer::ArrayBuffer(sz);
						buffer.Write<size_t>(sz);
						form->WriteData(buffer);
						save.write((char*)buffer.GetBuffer().first, buffer.Size());

						_loadSave.bytes += buffer.SizeWritten();
					}

					// finish save file
					save.flush();
					sbuf->flush();
					delete sbuf;
					sbuf = nullptr;
					fsave.flush();
					if (!fsave.good())
						throw std::runtime_error("Could not write the save file completely");
					fsave.close();
					// the file was successfully written, so now clean up and prepare for continuation
					if (backup) {
						// the backup only counts once it is complete; the regular save state stays as it is
						std::filesystem::rename(savefile, backupfile);
						savefile.clear();
					} else {
						// clear prior saves
						if (!incrementalSave) {
							_priorSaves.clear();
						}
						// flag all forms as not changed
						for (auto& [formID, form] : _hashmap) {
							form->ClearChanged();
						}
					}
					// unlock task controller and execution handler
					_taskController->Thaw();
					_executionHandler->Thaw();
					frozen = false;

					_loadSave.status = backup ? "Created backup." : "Saved session.";
					if (backup) {
						loginfo("Created backup {}", backupfile.string());
					} else {
						loginfo("Saved session.");
					}
					ok = true;

				} else {
					_loadSave.status = "Failed to save session.";
					logcritical("Could not create savefile {}", name);
				}

			} catch (std::exception& e) {
				_loadSave.status = "Failed to save session.";
				logcritical("A critical error occured while saving: {}", e.what());
				// a half written save must not be picked up by the next load, and the handlers must run again
				if (sbuf) {
					delete sbuf;
					sbuf = nullptr;
				}
				std::error_code ec;
				if (!savefile.empty())
					std::filesystem::remove(savefile, ec);
				if (frozen) {
					_taskController->Thaw();
					_executionHandler->Thaw();
					frozen = false;
				}
			}

			if (callback) {
				_taskController->AddTask(callback);
			}

			_loadSave.active = false;
			_loadSave._savelock.unlock();

			logprofile(TimeProfiling, "Save");
		}
		if (ok && backup)
			PruneBackups();
		return ok;
	}

	void Data::PruneBackups()
	{
		const auto& ds = _settings->GetDataSettings();
		if (ds._backupsToKeep <= 0)
			return;
		auto backups = FindSaveFiles(ds._backupPath, ds);
		while ((int32_t)backups.size() > ds._backupsToKeep) {
			std::error_code ec;
			std::filesystem::remove(backups.begin()->second, ec);
			if (ec)
				logwarn("Cannot delete the old backup {}: {}", backups.begin()->second.string(), ec.message());
			backups.erase(backups.begin());
		}
	}

	void Data::Run()
	{
		_taskController->Start(_settings);
		_executionHandler->Init(_settings, _taskController, shared_from_this());
		_executionHandler->StartHandler();
	}

	void Data::Stop(bool stopHandlers)
	{
		if (stopHandlers) {
			if (_executionHandler) {
				_executionHandler->StopHandler();
				loginfo("Stopped ExecHandler.");
			}
			// stop controller
			if (_taskController) {
				_taskController->Stop(false);
				loginfo("Stopped Controller.");
			}
		} else {
			if (_taskController) {
				_taskController->Freeze();
				loginfo("Frozen controller.");
			}
			if (_executionHandler) {
				_executionHandler->Freeze(false);
				_executionHandler->ClearExecutions();
				_executionHandler->Thaw();
				loginfo("Cleared ExecHandler.");
			}
			if (_taskController) {
				_taskController->ClearTasks();
				_taskController->Thaw();
				loginfo("Cleared and thawed Controller.");
			}
		}
	}

	Ref<TaskController> Data::GetTaskController()
	{
		return _taskController;
	}

	Ref<ExecutionHandler> Data::GetExecutionHandler()
	{
		return _executionHandler;
	}

	std::shared_ptr<ISettings> Data::GetSettings()
	{
		return _settings;
	}

	size_t Data::GetHashmapSize()
	{
		return _hashmap.size();
	}

	void Data::CreateSession(std::shared_ptr<ISettings> settings)
	{
		_settings = settings;
		
		_taskController = IData::CreateForm<TaskController>();
		_executionHandler = IData::CreateForm<ExecutionHandler>();


	}

	void Data::Visit(std::function<Data::VisitAction(Ref<ISerializable>)> visitor)
	{
		bool writelock = false;
		_hashmapLock.lock_shared();

		for (auto itr = _hashmap.begin(); itr != _hashmap.end();) {
			auto& [id, form] = *itr;
			switch (visitor(form)) {
			case VisitAction::None:
				break;
			case VisitAction::DeleteForm:
				if (!writelock) {
					_hashmapLock.unlock_shared();
					_hashmapLock.lock();
					writelock = true;
				}
				itr = _hashmap.erase(itr);
				form->Delete();
				continue;
			}
			itr++;
		}
		if (writelock)
			_hashmapLock.unlock();
		else
			_hashmapLock.unlock_shared();
	}
}
