#include "Supervisor.h"

#include <fstream>
#include <string>
#include <thread>

#include "Communication.h"
#include "PersistFlag.h"
#include "ServerControl.h"
#include "ServerController.h"
#include "CommonLib/Json.h"

namespace ServerN
{
	using clk = std::chrono::steady_clock;

	Supervisor::Supervisor(std::shared_ptr<CommonLib::Data> session, std::shared_ptr<Settings> settings, std::filesystem::path settingsPath) :
		_session(std::move(session)), _settings(std::move(settings)), _settingsPath(std::move(settingsPath))
	{
		const auto now = clk::now();
		_lastSave = now;

		// the settings file as it is now (the server has just written it itself at the start): only later changes count
		std::error_code ec;
		if (!_settingsPath.empty()) {
			_settingsTime = std::filesystem::last_write_time(_settingsPath, ec);
			if (ec)
				_settingsPath.clear();
		}

		// the last backup may be older than this run: take its age, so a server that is restarted often still gets its backups
		auto& ds = _settings->GetDataSettings();
		auto backups = CommonLib::Data::FindSaveFiles(ds._backupPath, ds);
		_lastBackup = now - ds._backupFrequency;  // none yet: due at the first check
		if (!backups.empty()) {
			auto time = std::filesystem::last_write_time(backups.rbegin()->second, ec);
			if (!ec) {
				auto age = std::filesystem::file_time_type::clock::now() - time;
				if (age.count() >= 0)
					_lastBackup = now - std::chrono::duration_cast<clk::duration>(age);
			}
		}
	}

	void Supervisor::Run()
	{
		ServerControl::GetSingleton()->SetWake([this] { Poke(); });
		auto last = clk::now();
		while (true) {
			bool poked = false;
			{
				std::unique_lock<std::mutex> guard(_mutex);
				if (_wake.wait_for(guard, std::chrono::seconds(1), [this] { return _stop || _poke; }) && _stop)
					break;
				poked = _poke;
				_poke = false;
			}
			try {
				HandleRequests();
			} catch (const std::exception& e) {
				logwarn("Handling a server management request failed: {}", e.what());
			}
			if (poked)
				continue;  // the regular checks are due once a second, not on every request
			auto now = clk::now();
			try {
				Tick(now, now - last);
			} catch (const std::exception& e) {
				logwarn("The supervision check failed: {}", e.what());
			}
			last = now;
		}
		ServerControl::GetSingleton()->SetWake(nullptr);
	}

	void Supervisor::Poke()
	{
		{
			std::unique_lock<std::mutex> guard(_mutex);
			_poke = true;
		}
		_wake.notify_all();
	}

	void Supervisor::HandleRequests()
	{
		auto* control = ServerControl::GetSingleton();
		if (control->TakeSave()) {
			loginfo("Saving on request");
			_session->Save(nullptr);
			_lastSave = clk::now();
		}
		if (control->TakeBackup()) {
			loginfo("Creating a backup on request");
			if (!_session->CreateBackup())
				logwarn("The requested backup could not be created");
			_lastBackup = clk::now();
		}
		if (control->PendingExit() != ServerControl::Exit::None && !_stopRequested) {
			_stopRequested = true;
			loginfo("The server is stopping on request");
			// the answer to the request has been queued: let it leave before the connections are closed
			std::this_thread::sleep_for(std::chrono::milliseconds(500));
			ServerController::GetSingleton()->RequestStop();
		}
	}

	void Supervisor::Stop()
	{
		{
			std::unique_lock<std::mutex> guard(_mutex);
			_stop = true;
		}
		_wake.notify_all();
	}

	void Supervisor::SaveIfRequested(CommonLib::Data& session)
	{
		if (PersistFlag::GetSingleton()->Take())
			session.Save(nullptr);
	}

	void Supervisor::Tick(clk::time_point now, std::chrono::nanoseconds elapsed)
	{
		Communication::GetSingleton()->Update(elapsed);

		CheckConfiguration();

		const auto& ds = _settings->GetDataSettings();
		const bool requested = PersistFlag::GetSingleton()->Take();
		if (requested || (ds._saveFrequency.count() > 0 && now - _lastSave >= ds._saveFrequency)) {
			_session->Save(nullptr);
			_lastSave = clk::now();
		}

		if (ds._backupFrequency.count() > 0 && now - _lastBackup >= ds._backupFrequency) {
			// whatever happens, the next try is one interval away
			_lastBackup = clk::now();
			if (!_session->CreateBackup())
				logwarn("The backup could not be created, the next try is in {} seconds", ds._backupFrequency.count());
		}
	}

	void Supervisor::CheckConfiguration()
	{
		if (_settingsPath.empty())
			return;
		std::error_code ec;
		auto time = std::filesystem::last_write_time(_settingsPath, ec);
		if (ec || time == _settingsTime)
			return;
		_settingsTime = time;

		// a file that does not parse is not applied: the running settings stay
		try {
			std::ifstream in(_settingsPath);
			auto parsed = nlohmann::json::parse(in, nullptr, true, true);
			if (!parsed.is_object())
				throw std::runtime_error("the top level is not an object");
		} catch (const std::exception& e) {
			logwarn("The settings file {} cannot be read, the running settings stay: {}", _settingsPath.string(), e.what());
			return;
		}

		Settings fresh;
		fresh.LoadSettings(_settingsPath);

		// values that are only read by this loop and by Data can change while running
		auto& live = _settings->GetDataSettings();
		auto& next = fresh.GetDataSettings();
		auto apply = [](const char* name, auto& target, const auto& value, auto text) {
			if (target == value)
				return;
			target = value;
			loginfo("Setting Data/{} changed to {} (applied)", name, text(value));
		};
		auto seconds = [](std::chrono::seconds v) { return std::to_string(v.count()) + " s"; };
		auto path = [](const std::filesystem::path& v) { return v.string(); };
		auto number = [](auto v) { return std::to_string(v); };
		auto flag = [](bool v) { return std::string(v ? "true" : "false"); };
		apply("_backupFrequency", live._backupFrequency, next._backupFrequency, seconds);
		apply("_saveFrequency", live._saveFrequency, next._saveFrequency, seconds);
		apply("_backupPath", live._backupPath, next._backupPath, path);
		apply("_backupsToKeep", live._backupsToKeep, next._backupsToKeep, number);
		apply("_createFullSaveEvery", live._createFullSaveEvery, next._createFullSaveEvery, number);
		apply("_incrementalSaveFiles", live._incrementalSaveFiles, next._incrementalSaveFiles, flag);

		// everything else needs a restart
		auto current = _settings->ToJson().flatten();
		auto wanted = fresh.ToJson().flatten();
		for (auto& [key, value] : wanted.items()) {
			if (!current.contains(key) || current[key] != value)
				logwarn("Setting {} changed to {} in the settings file, it takes effect after a restart", key, value.dump());
		}
	}
}
