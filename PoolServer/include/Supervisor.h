#pragma once

#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <memory>
#include <mutex>

#include "CommonLib/Data.h"
#include "Settings.h"

namespace ServerN
{
	/// <summary>
	/// The loop that main() runs while the server is up. Once a second it
	///  - lets the communication expire the handles of disconnected clients,
	///  - saves if UnitManager / UserManager asked for it (PersistFlag), and at least every DataSettings::_saveFrequency,
	///  - looks whether the settings file has changed,
	///  - creates a full backup every DataSettings::_backupFrequency.
	/// All of this runs on the thread that calls Run(), not on the TaskController: a save freezes the controller.
	/// </summary>
	class Supervisor
	{
	public:
		Supervisor(std::shared_ptr<CommonLib::Data> session, std::shared_ptr<Settings> settings, std::filesystem::path settingsPath);

		/// <summary>
		/// Runs the loop until Stop() is called
		/// </summary>
		void Run();
		/// <summary>
		/// Ends Run() (any thread); a call before Run() makes it return at once
		/// </summary>
		void Stop();
		/// <summary>
		/// Wakes the loop up now (a request from ServerControl is waiting)
		/// </summary>
		void Poke();

		/// <summary>
		/// Saves now if somebody asked for it. For code that runs before or after the loop.
		/// </summary>
		static void SaveIfRequested(CommonLib::Data& session);

	private:
		void HandleRequests();
		void Tick(std::chrono::steady_clock::time_point now, std::chrono::nanoseconds elapsed);
		void CheckConfiguration();

		std::shared_ptr<CommonLib::Data> _session;
		std::shared_ptr<Settings> _settings;
		std::filesystem::path _settingsPath;
		std::filesystem::file_time_type _settingsTime;

		std::chrono::steady_clock::time_point _lastSave;
		std::chrono::steady_clock::time_point _lastBackup;

		std::mutex _mutex;
		std::condition_variable _wake;
		bool _stop = false;
		bool _poke = false;
		bool _stopRequested = false;
	};
}
