#include "Data.h"
#include "Utility.h"
#include "LZMAStreamBuf.h"
#include "LoadResolver.h"
#include "TaskController.h"
#include "ExecutionHandler.h"


#include <filesystem>
#include <fstream>

namespace CommonLib
{
	Ref<ISerializable> Data::ReadFormAndRegister(Buffer::ArrayBuffer& buffer)
	{
		auto form = CreateForm(buffer);
		if (form) {
			RegisterForm(form);
			return form;
		}
		return nullptr;
	}

	Buffer::ArrayBuffer& Data::CreateRecord(Ref<ISerializable> form)
	{
		size_t sz = 8  // size
		            + form->GetDataSize();
		Buffer::ArrayBuffer buffer(sz);
		buffer.Write<size_t>(sz);
		form->WriteData(buffer);

		return buffer;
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

	void Data::LoadIntern(std::filesystem::path path, bool ignorepriorsaves)
	{
		
	}

	Data::Data()
	{
		lresolve = new LoadResolver(this);
	}

	Data::~Data()
	{
		delete lresolve;
	}

	void Data::Init()
	{
	}

	Data* Data::GetSingleton()
	{
		static Data data;
		return std::addressof(data);
	}

	void Data::RegisterFormFactory(uint64_t formType, ISerializableFactory* factory)
	{
		loginfo("Registered form factory: {}", Utility::GetHex(formType));
		_formFactories.insert_or_assign(formType, factory);
	}

	void Data::RegisterFunctionFactory(uint64_t functionType, IFunctionFactory* factory)
	{
		loginfo("Registered callback factory: {}", Utility::GetHex(functionType));
		_functionFactories.insert_or_assign(functionType, factory);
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
				form->ReadData(buffer, lresolve);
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
		ptr->ReadData(buffer, lresolve);
		return ptr;
	}

	bool Data::Load(std::shared_ptr<Settings> settings)
	{
		StartProfiling;
		_settings = settings;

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
			return;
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
			return true;
		} else {
			logwarn("Could not find save file with the given number / Could not find any save files");
			return false;
		}
	}

	void Data::Save(std::shared_ptr<IFunction> callback)
	{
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

			bool incrementalSave = _settings->GetDataSettings()._incrementalSaveFiles && (_settings->GetDataSettings()._createFullSaveEvery == 0 || _saveNumber % _settings->GetDataSettings()._createFullSaveEvery != 0);

			try {
				// create a new file
				std::string name = GetSaveName();
				if (!std::filesystem::exists(_settings->GetDataSettings()._savePath))
					std::filesystem::create_directories(_settings->GetDataSettings()._savePath);
				std::ofstream fsave = std::ofstream(_settings->GetDataSettings()._savePath / name, std::ios_base::out | std::ios_base::binary | std::ios_base::trunc);

				if (fsave.is_open() && fsave.good()) {
					_loadSave.status = "Freezing controllers...";
					// request freeze first so we dont deadlpck on exec handler freeze
					_taskController->RequestFreeze();
					_executionHandler->Freeze(false);
					_taskController->Freeze();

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
					SAVE_WRITE(buffer, uint32_t, saveversion);
					SAVE_WRITE(buffer, uint64_t, _nextFormID);
					SAVE_WRITE(buffer, std::chrono::nanoseconds, _runtime);
					SAVE_WRITE(buffer, uint32_t, (uint32_t)_settings->GetDataSettings()._compressionAlgorithm);
					SAVE_WRITE(buffer, int32_t, _settings->GetDataSettings()._compressionLevel);
					SAVE_WRITE(buffer, size_t, _hashmap.size());

					fsave.write((char*)buffer.GetBuffer().first, buffer.SizeWritten());
					_loadSave.bytes += buffer.SizeWritten();

					// information about prior saves this one depends on

					if (incrementalSave) {
						buffer = Buffer::ArrayBuffer(8 + _priorSaves.size() * 4);

						SAVE_WRITE(buffer, size_t, _priorSaves.size());

						for (int i : _priorSaves)
							SAVE_WRITE(buffer, int32_t, i);

						fsave.write((char*)buffer.GetBuffer().first, buffer.SizeWritten());
					} else {
						buffer = Buffer::ArrayBuffer(8);
						SAVE_WRITE(buffer, uint64_t, 0);
						fsave.write((char*)buffer.GetBuffer().first, buffer.SizeWritten());
					}
					_loadSave.bytes += buffer.SizeWritten();
					loginfo("Wrote general save information");

					// save the callback called after the save is completed / loaded
					if (callback)
					{

						buffer = Buffer::ArrayBuffer(1 + 8 + callback->GetLength());
						SAVE_WRITE(buffer, bool, true);
						SAVE_WRITE(buffer, size_t, callback->GetLength());
						auto buf = callback->GetData();
						memcpy_s(buffer.GetBuffer().first + buffer.SizeWritten(), buffer.Free(), buf, callback->GetLength());
					} else {
						// no callback to write
						buffer = Buffer::ArrayBuffer(1);
						SAVE_WRITE(buffer, bool, false);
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

					Streambuf* sbuf = nullptr;
					uint32_t streamVersion = 0;
					switch (_settings->GetDataSettings()._compressionAlgorithm) {
					case CompressionAlgorithm::LZMA:
						auto buf = new LZMAStreambuf(&fsave, _settings->GetDataSettings()._compressionLevel, false, _settings->GetTaskControllerSettings().numAllThreads > 0 ? _settings->GetTaskControllerSettings().numAllThreads : _settings->GetTaskControllerSettings().numLightThreads + _settings->GetTaskControllerSettings().numMediumThreads + _settings->GetTaskControllerSettings().numHeavyThreads);
						streamVersion = buf->GetVersion();
						sbuf = buf;
						loginfo("set up compressed filestream");
						break;
						
					case CompressionAlgorithm::None:
					default:
						sbuf = new Streambuf(&fsave);
						streamVersion = 0;
						loginfo("set up uncompressed filestream");
						break;
					}
					// write stream version to plain save file
					{
						unsigned char* tbuf = new unsigned char[4];
						size_t offset = 0;
						Buffer::Write(streamVersion, tbuf, offset);
						delete tbuf;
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

						size_t size = form->GetDataSize();
						buffer = Buffer::ArrayBuffer(8 + size);
						form->WriteData(buffer);
					}



					// the file was successfully written, so now clean up and prepare for continuation

					// clear prior saves
					if (!incrementalSave) {
						_priorSaves.clear();
					}

				} else {
					logcritical("Could not create savefile {}", name);
				}

			} catch (std::exception& e) {
				logcritical("A critical error occured while saving: {}", e.what());
			}

			_loadSave.active = false;
			_loadSave._savelock.unlock();

			logprofile(TimeProfiling, "Save");
		}
	}

	void Data::CreateSession(std::shared_ptr<Settings> settings)
	{
		_settings = settings;
		
		_taskController = CreateForm<TaskController>();
		_executionHandler = CreateForm<ExecutionHandler>();


	}
}
