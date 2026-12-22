#include "ServerControl.h"

#include <cstdlib>
#include <set>
#include <system_error>

#include "CommonLib/Logging.h"

namespace ServerN
{
	namespace fs = std::filesystem;

	namespace
	{
		// the archive path ends up in a command line: allow only characters that mean nothing to a shell
		bool SafePath(const std::string& path)
		{
			if (path.empty() || path.size() > 500)
				return false;
			for (unsigned char c : path) {
				if (std::isalnum(c) || c == ' ' || c == '.' || c == '_' || c == '-' || c == '/' || c == '\\' || c == ':' || c == '(' || c == ')')
					continue;
				return false;
			}
			return true;
		}
	}

	ServerControl* ServerControl::GetSingleton()
	{
		static ServerControl control;
		return std::addressof(control);
	}
	void ServerControl::SetExecutable(fs::path executable)
	{
		std::error_code ec;
		auto absolute = fs::absolute(executable, ec);
		_executable = ec ? executable : absolute;
	}
	void ServerControl::SetWake(std::function<void()> wake)
	{
		std::lock_guard<std::mutex> lock(_mutex);
		_wake = std::move(wake);
	}
	void ServerControl::Wake()
	{
		std::function<void()> wake;
		{
			std::lock_guard<std::mutex> lock(_mutex);
			wake = _wake;
		}
		if (wake)
			wake();
	}
	void ServerControl::RequestExit(Exit exit)
	{
		_exit = exit;
		Wake();
	}
	ServerControl::Exit ServerControl::PendingExit()
	{
		return _exit.load();
	}
	void ServerControl::RequestSave()
	{
		_save = true;
		Wake();
	}
	void ServerControl::RequestBackup()
	{
		_backup = true;
		Wake();
	}
	bool ServerControl::TakeSave()
	{
		return _save.exchange(false);
	}
	bool ServerControl::TakeBackup()
	{
		return _backup.exchange(false);
	}

	bool ServerControl::HasStagedUpdate()
	{
		std::lock_guard<std::mutex> lock(_mutex);
		return !_stagedRoot.empty();
	}

	bool ServerControl::StageUpdate(const std::string& archive, std::string& error)
	{
		if (_executable.empty()) {
			error = "the location of the server executable is unknown";
			return false;
		}
		if (!SafePath(archive)) {
			error = "the archive path contains characters that are not allowed";
			return false;
		}
		std::error_code ec;
		const fs::path archivePath = fs::absolute(fs::path(archive), ec);
		if (ec || !fs::is_regular_file(archivePath, ec)) {
			error = "the archive does not exist on the server: " + archive;
			return false;
		}
		const fs::path staging = _executable.parent_path() / "update_staging";
		fs::remove_all(staging, ec);
		fs::create_directories(staging, ec);
		if (ec) {
			error = "cannot create " + staging.string() + ": " + ec.message();
			return false;
		}

		// tar (bsdtar on Windows 10+, GNU tar on Linux) refuses entries outside the target folder
#if defined(_WIN32)
		// the tar that ships with Windows (not whatever else is first in PATH, e.g. a GNU tar that reads "D:" as a host name)
		const char* sysroot = std::getenv("SystemRoot");
		const std::string tar = "\"" + std::string(sysroot ? sysroot : "C:\\Windows") + "\\System32\\tar.exe\"";
#else
		const std::string tar = "tar";
#endif
		std::string command = tar + " -xf \"" + archivePath.string() + "\" -C \"" + staging.string() + "\"";
#if defined(_WIN32)
		command = "\"" + command + "\"";  // cmd /c strips one pair of quotes
#endif
		loginfo("Unpacking update: {}", command);
		if (std::system(command.c_str()) != 0) {
			error = "the archive could not be unpacked (tar failed)";
			fs::remove_all(staging, ec);
			return false;
		}

		// a link inside the staged files could make the copy read or write somewhere else
		for (auto& entry : fs::recursive_directory_iterator(staging, ec)) {
			if (entry.is_symlink()) {
				error = "the archive contains a link: " + entry.path().filename().string();
				fs::remove_all(staging, ec);
				return false;
			}
		}

		// the files are either directly in the archive or in a single folder
		const std::string exeName = _executable.filename().string();
		fs::path root = staging;
		if (!fs::exists(root / exeName, ec)) {
			std::vector<fs::path> entries;
			for (auto& entry : fs::directory_iterator(staging, ec))
				entries.push_back(entry.path());
			if (entries.size() == 1 && fs::is_directory(entries[0], ec) && fs::exists(entries[0] / exeName, ec))
				root = entries[0];
		}
		if (!fs::is_regular_file(root / exeName, ec)) {
			error = "the archive does not contain " + exeName;
			fs::remove_all(staging, ec);
			return false;
		}
		std::lock_guard<std::mutex> lock(_mutex);
		_stagedRoot = root;
		return true;
	}

	bool ServerControl::ApplyStagedUpdate()
	{
		fs::path root;
		{
			std::lock_guard<std::mutex> lock(_mutex);
			root = _stagedRoot;
		}
		if (root.empty())
			return false;

		const fs::path dir = _executable.parent_path();
		const fs::path old = fs::path(_executable).concat(".old");
		const std::set<std::string> keep = { "data", "backups", "saves", "config.json", "update_staging" };
		std::error_code ec;
		bool renamed = false;
		try {
			fs::remove(old, ec);
			// a running executable cannot be overwritten on Windows, but it can be renamed
			fs::rename(_executable, old);
			renamed = true;
			for (auto& entry : fs::directory_iterator(root)) {
				const std::string name = entry.path().filename().string();
				if (keep.contains(name))
					continue;
				fs::copy(entry.path(), dir / name, fs::copy_options::overwrite_existing | fs::copy_options::recursive);
			}
			if (!fs::is_regular_file(_executable))
				throw std::runtime_error("the new executable is missing after the copy");
		} catch (const std::exception& e) {
			logcritical("The update failed, putting the previous version back: {}", e.what());
			if (renamed) {
				fs::remove(_executable, ec);
				fs::rename(old, _executable, ec);
			}
			return false;
		}
		fs::remove_all(dir / "update_staging", ec);
		loginfo("Update applied to {}", dir.string());
		return true;
	}

	void ServerControl::CleanupOldExecutable()
	{
		if (_executable.empty())
			return;
		std::error_code ec;
		fs::remove(fs::path(_executable).concat(".old"), ec);
		fs::remove_all(_executable.parent_path() / "update_staging", ec);
	}
}
