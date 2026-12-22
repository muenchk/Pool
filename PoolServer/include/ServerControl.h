#pragma once

#include <atomic>
#include <filesystem>
#include <functional>
#include <mutex>
#include <string>

namespace ServerN
{
	/// <summary>
	/// Exit codes of the server application, for the service that supervises it: a shutdown leaves it down, everything else
	/// (a restart, an update, a crash) is started again by the service.
	/// </summary>
	constexpr int kExitShutdown = 0;
	constexpr int kExitRestart = 10;
	constexpr int kExitFailure = 1;

	/// <summary>
	/// What the administrator asked the server to do with itself (shutdown, restart, update, save now, backup now). The message
	/// handlers only record the request here; the Supervisor loop in main carries it out.
	/// </summary>
	class ServerControl
	{
	public:
		enum class Exit
		{
			None,
			Shutdown,
			Restart,
			Update,  // like Restart, after the staged files were copied over the installation
		};

		static ServerControl* GetSingleton();

		/// <summary>
		/// The path of the running server executable (for the update).
		/// </summary>
		void SetExecutable(std::filesystem::path executable);
		/// <summary>
		/// The supervision loop registers how to wake it up.
		/// </summary>
		void SetWake(std::function<void()> wake);

		void RequestExit(Exit exit);
		Exit PendingExit();
		void RequestSave();
		void RequestBackup();
		bool TakeSave();
		bool TakeBackup();

		/// <summary>
		/// Unpacks the archive (a file on this machine) into a staging folder next to the executable and checks that it contains the
		/// server executable. On success the update is applied by ApplyStagedUpdate() once the server has stopped. On failure [error] says why.
		/// </summary>
		bool StageUpdate(const std::string& archive, std::string& error);
		bool HasStagedUpdate();
		/// <summary>
		/// Copies the staged files over the installation (data, backups, saves and config.json are never touched). The running executable is
		/// renamed to "<name>.old" first and put back if anything fails. Call after the data is saved and the server stopped.
		/// </summary>
		bool ApplyStagedUpdate();
		/// <summary>
		/// Removes the "<name>.old" a previous update left behind (call at start).
		/// </summary>
		void CleanupOldExecutable();

	private:
		void Wake();

		std::filesystem::path _executable;
		std::filesystem::path _stagedRoot;
		std::mutex _mutex;
		std::function<void()> _wake;
		std::atomic<Exit> _exit{ Exit::None };
		std::atomic<bool> _save{ false };
		std::atomic<bool> _backup{ false };
	};
}
