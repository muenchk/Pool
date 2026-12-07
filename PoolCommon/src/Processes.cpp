#include "CommonLib/Processes.h"
#include "CommonLib/Executable.h"
#include "CommonLib/CommandLineArgs.h"
#include "CommonLib/ExecutionHandler.h"
#include "CommonLib/Utility.h"
#include <optional>
#include <string_view>
#include "CommonLib/Logging.h"
#include "CommonLib/Settings.h"



#if defined(unix) || defined(__unix__) || defined(__unix)
#	include <cstring>
#	include <cstdlib>
#	include <signal.h>
#	include <errno.h>
#	include <spawn.h>
#	ifdef INCLLIBEXPLAIN
#		include <libexplain/execvp.h>	
#	endif
#endif

namespace CommonLib
{
	namespace Processes
	{

#if defined(unix) || defined(__unix__) || defined(__unix)

		void execvp_cpp(std::string app, std::vector<std::string> args)
		{
			std::vector<const char*> pargs;
			pargs.reserve(args.size() + 1);
			pargs.push_back(app.c_str());
			for (auto const& a : args) {
				pargs.push_back(a.c_str() + '\0');
			}
			pargs.push_back(NULL);

			// Signature: int32_t execvp(const char *file, char *const argv[]);

			// execvp(app.c_str(), execvp(app.c_str(), (char* const *) pargs.data() )
			int32_t _status = execvp(app.c_str(), (char* const*)pargs.data());

			if (_status == -1) {
#	ifdef INCLLIBEXPLAIN
				logcritical("Cannot start process: Error: {}, EXPL: {}", errno, std::string(explain_errno_execvp(errno, app.c_str(), (char* const*)pargs.data())));
#	else
				logcritical("Cannot start process: Error: {}, EXPL: {}", errno, std::string(app.c_str()));
#	endif
				throw std::runtime_error("Error: failed to launch process");
			}
		}
		std::pair<bool, int> fork_exec(std::string app, std::vector<std::string> args,
			int32_t timelimitsec, std::string outfile)
		{
			StartProfilingDebug;
			std::printf(" [TRACE] <BEFORE FORK> PID of parent process = %d \n", getpid());

			// PID of child process (copy of this process)
			pid_t pid = fork();

			if (pid == -1) {
				std::fprintf(stderr, "Error: unable to launch process\n");
				throw std::runtime_error("Error: unable to launch process");
			}
			if (pid == 0) {
				//std::printf(" [TRACE] Running on child process => PID_CHILD = %d \n", getpid());

				/*
		// Close file descriptors, in order to disconnect the process from the terminal.
		// This procedure allows the process to be launched as a daemon (aka service).
		close(STDOUT_FILENO);
		close(STDERR_FILENO);
		close(STDIN_FILENO);
		*/

				if (outfile != "") {
					// redirect stdout to file
					auto fd = fopen(outfile.c_str(), "w");
					//auto fd = open(outfile.c_str(), O_CREAT | O_TRUNC, "w");
					dup2(fileno(fd), fileno(stdout));
					dup2(fileno(fd), fileno(stderr));
					//auto fd = open(outfile.c_str(), O_CREAT | O_TRUNC, "w");
					//dup2(fd, STDOUT_FILENO);
					//dup2(fd, STDERR_FILENO);
				}
				// Execvp system call, replace the image of this process with a new one
				// from an executable.
				execvp_cpp(app, args);
				return { false, -1 };
			}

			std::printf(" [TRACE] <AFTER FORK> PID of parent process = %d \n", getpid());

			// pid_t waitpid(pid_t pid, int32_t *wstatus, int32_t options);
			int32_t _status;

			std::printf(" [TRACE] Waiting for child process to finish.\n");

			std::chrono::system_clock::time_point start = std::chrono::system_clock::now();  // = std::chrono::system_clock::now();
			bool finished = false;

			// wait until timelimit runs out and check whether the child finished
			while (timelimitsec == 0 || std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now() - start).count() < timelimitsec * 1000) {
				// Wait for child process termination.
				// From header: #include <sys/wait.h>
				int32_t ret = waitpid(pid, &_status, WNOHANG);
				if (ret == -1) {
					//logger::error("Processes", "Fork_exec", "Error: cannot wait for child process");
					throw std::runtime_error("Error: cannot wait for child process");
				} else if (ret == pid) {
					finished = true;
					break;
				} else {
					if ((std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now() - start).count()) % 60 == 0)
						//logger::info("Processes", "Fork_exec", "Still waiting for child to finish. Running for: " + std::to_string(std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now() - start).count()) + "s");
						std::this_thread::sleep_for(1s);
				}
			}
			int32_t exitcode = 1;
			if (finished && WIFEXITED(_status)) {
				exitcode = WEXITSTATUS(_status);
			} else {
				// kill child since it exceeded its time limit
				kill(pid, SIGTERM);
			}

			//logger::info("Processes", "Fork_exec", "Child has finished after: " + std::to_string(std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now() - start).count()) + " seconds");

			std::printf(" [TRACE] Child process has been terminated with exitcode: %d\n", exitcode);
			// -------- Parent process ----------------//
			profileDebug(TimeProfilingDebug, "");
			return { finished, exitcode };
		}

		std::vector<std::string> SplitArguments(std::string par)
		{
			std::vector<std::string> argus;
			size_t pos = std::string::npos;
			std::string arg = "";
			while ((pos = par.find(' ')) != std::string::npos) {
				// we have found a blank. If the first sign is a quotation mark, extract the parameter and add it
				if (par[0] == '\"') {
					pos = par.substr(1, par.length() - 1).find('\"');
					if (pos != std::string::npos) {
						// found second quotation mark
						arg = par.substr(1, pos);  // pos is 1-based
						par.erase(0, pos + 2);
						argus.push_back(arg);
						arg = "";
					} else {
						return std::vector<std::string>{};
					}
				} else if (par[0] == '\'') {
					pos = par.substr(1, par.length() - 1).find('\'');
					if (pos != std::string::npos) {
						// found second quotation mark
						arg = par.substr(1, pos);  // pos is 1-based
						par.erase(0, pos + 2);
						argus.push_back(arg);
						arg = "";
					} else {
						return std::vector<std::string>{};
					}
				} else if (par.length() > 0) {
					argus.push_back(par.substr(0, pos));
					par.erase(0, pos + 1);
				}
			}
			// handle last argument if existing
			if (par != "") {
				if (par[0] == '\"') {
					if (par[par.length() - 1] == '\"')
						argus.push_back(par.substr(1, par.length() - 2));
					else
						return std::vector<std::string>{};
				} else if (par[0] == '\'') {
					if (par[par.length() - 1] == '\'')
						argus.push_back(par.substr(1, par.length() - 2));
					else
						return std::vector<std::string>{};
				} else
					argus.push_back(par);
			}
			// delete possible empty arguments
			auto _itr = argus.begin();
			while (_itr != argus.end()) {
				if (*_itr == "") {
					argus.erase(_itr);
					continue;
				}
				_itr++;
			}
			return argus;
		}

		bool StartPUTProcess(Execution* exec)
		{
			std::string app = exec && exec->_executable ? exec->_executable->GetPath() : "";
			if (app == "")
				return false;

			if (CmdArgs::_fork == false) {
				StartProfilingDebug;

				// split the arguments
				std::vector<std::string> command = SplitArguments(exec->_cmdArgs.GetLinuxArgs());

				posix_spawn_file_actions_t action;

				posix_spawn_file_actions_init(&action);
				posix_spawn_file_actions_adddup2(&action, test->red_input[0], STDIN_FILENO);
				posix_spawn_file_actions_adddup2(&action, test->red_output[1], STDOUT_FILENO);
				posix_spawn_file_actions_adddup2(&action, test->red_output[1], STDERR_FILENO);

				std::vector<const char*> pargs;
				pargs.reserve(command.size() + 1);
				pargs.push_back(app.c_str());
				for (auto const& a : command) {
					pargs.push_back(a.c_str() + '\0');
				}
				pargs.push_back(NULL);

				if (Logging::EnableDebug) {
					logtest("{}: {}", Utility::PrintForm(test), Utility::AccString(pargs));
				}
				pid_t pid;
				int32_t _status = posix_spawnp(&pid, app.c_str(), &action, NULL, (char* const*)pargs.data(), NULL);
				if (_status != 0) {
#	ifdef INCLLIBEXPLAIN
					logcritical("Cannot start process: Error: {}, EXPL: {}", errno, std::string(explain_errno_execvp(errno, app.c_str(), (char* const*)pargs.data())));
#	else
					logcritical("Cannot start process: Error: {}, EXPL: {}", errno, std::string(app.c_str()));
#	endif
					throw std::runtime_error("Error: failed to launch process");
				}

				test->processid = pid;

				profileDebug(TimeProfilingDebug, "");
				return true;
			} else {
				StartProfilingDebug;
				pid_t pid = fork();
				if (pid == -1) {
					return false;
				}
				if (pid == 0) {
					// running on child process

					// redirect _input and _output
					//close(test->red_input[1]);
					//close(test->red_output[0]);

					dup2(test->red_input[0], STDIN_FILENO);
					dup2(test->red_output[1], STDOUT_FILENO);
					dup2(test->red_output[1], STDERR_FILENO);

					// split the arguments
					std::vector<std::string> command = SplitArguments(args);

					// change program
					Processes::execvp_cpp(app, command);
					return false;
				}

				test->processid = pid;
				//close(test->red_output[1]);

				profileDebug(TimeProfilingDebug, "");
				return true;
			}
		}

#	pragma region externalcodde
		// from user Lanzelot / Peter Mortensen in https://stackoverflow.com/questions/63166/how-to-determine-cpu-and-memory-consumption-from-inside-a-process

		int64_t parseLine(char* line)
		{
			// This assumes that a digit will be found and the line ends in " Kb".
			int64_t i = strlen(line);
			const char* p = line;
			while (*p < '0' || *p > '9') p++;
			line[i - 3] = '\0';
			i = atol(p);
			return i;
		}

		uint64_t GetProcessMemory(pid_t pid)
		{
			StartProfilingDebug;
			char buf[32] = "/proc/";
			strcat(buf, std::to_string(pid).c_str());
			strcat(buf, "/status");
			FILE* file = fopen(buf, "r");
			if (file == nullptr)
				return 0;
			uint64_t result = 0;
			char line[128];

			while (fgets(line, 128, file) != NULL) {
				if (strncmp(line, "VmRSS:", 6) == 0) {
					result = parseLine(line);
					break;
				}
			}
			fclose(file);
			profileDebug(TimeProfilingDebug, "");
			// stuff is in KB but we want to have it in byte
			return result * 1024;
		}

#	pragma endregion

		bool KillProcess(pid_t pid)
		{
			int32_t res = 0;
			if (pid > 0) {
				res = kill(pid, SIGTERM);
				//pid_t res = waitpid(pid, NULL, 0);
			} else  // do not kill everything because there was a stupid error
				return false;
			if (res == 0)
				return true;
			else {
				logwarn("Cannot kill process: {}, due to error: {}", pid, res);
				return false;
			}
		}

		bool WaitProcess(pid_t pid, bool wait)
		{
			if (!wait) {
				pid_t ret = waitpid(pid, NULL, WNOHANG);
				if (ret == pid) {
					//logmessage("Child successfully waited on");
					return true;
				} else if (ret == 0) {
					//logmessage("Child not yet exited");
					return false;
				} else {
					//logmessage("Child not found");
					return true;
				}
			} else {
				pid_t res = waitpid(pid, NULL, 0);
			}
		}

		bool GetProcessRunning(pid_t pid, int32_t* exitcode)
		{
			StartProfilingDebug;
			// using waitpid in no hang mode to check whether child has exited
			// as we are creating all processses to be waited upon, we do not have to handle
			// pid recycling, as the children will remain in zombie-mode until we actively wait
			// on them
			bool result = false;
			int32_t _status = 0;
			pid_t res = waitpid(pid, &_status, WNOHANG);
			if (res == 0)  // has not exited so far (no state changes)
				result = true;
			else if (res == pid)  // child has exited
			{
				// find out exitcode
				if (WIFEXITED(_status) == true)  // normal exit -> retrieve exit code
				{
					*exitcode = WEXITSTATUS(_status);
				} else if (*exitcode == -1)  // set exitcode as -1
					*exitcode = 256;
				result = false;
			} else {
				logcritical("Could not retrieve process information: {}", pid);
				result = false;
			}

			profileDebug(TimeProfilingDebug, "");
			return result;
		}

		int32_t GetExitCode(pid_t)
		{
			throw std::runtime_error("use GetProcessRunning to get exitcode");
		}

#elif defined(_WIN32) || defined(_WIN64) || defined(__CYGWIN__)

#	include <Windows.h>
#	include <Psapi.h>
#	include <cstdlib>
#	include <tchar.h>

		bool StartPUTProcess(Execution* exec)
		{
			StartProfiling;

			std::string app = exec && exec->_executable ? exec->_executable->GetPath().string() : "";

			if (app == "")
				return false;

			BOOL success = false;

			// process info
			ZeroMemory(&(exec->pi), sizeof(PROCESS_INFORMATION));

			// start info
			ZeroMemory(&(exec->si), sizeof(STARTUPINFO));
			exec->si.cb = sizeof(STARTUPINFO);
			exec->si.hStdError = exec->red_output[1];   // set to write end
			exec->si.hStdOutput = exec->red_output[1];  // set to wrte end
			exec->si.hStdInput = exec->red_input[0];    // set to read end
			exec->si.dwFlags |= STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
			exec->si.wShowWindow = SW_SHOWNOACTIVATE;

			auto wstr = Utility::ConvertToWideString(std::string_view{ app });
			std::wstring _app;
			if (wstr.has_value())
				_app = wstr.value();

			wstr = Utility::ConvertToWideString(std::string_view{ exec->_cmdArgs.GetWindowsArgs() });
			std::wstring _args;
			if (wstr.has_value())
				_args = wstr.value();

			std::wstring input = _app + L" " + _args;
			wchar_t* w_args = const_cast<wchar_t*>(input.c_str());
			const wchar_t* w_app = _app.c_str();

			success = CreateProcessW(
				w_app,
				w_args,
				NULL,
				NULL,
				TRUE,
				0,
				NULL,
				NULL,
				&(exec->si),
				&(exec->pi));

			PROF_2(TimeProfiling, "");
			// close _input pipe of redirected _output
			CloseHandle(exec->red_output[1]);
			exec->red_output[1] = 0;
			if (!success) {
				return false;
			} else {
				// don't close _input pipe handle, as we will be using that
				return true;
			}
		}

		uint64_t GetProcessMemory(HANDLE pid)
		{
			BOOL success;
			PROCESS_MEMORY_COUNTERS mc;
			success = GetProcessMemoryInfo(
				pid,
				&mc,
				sizeof(_PROCESS_MEMORY_COUNTERS));
			if (success)
				return mc.PagefileUsage;
			else
				return 0;
		}

		bool KillProcess(HANDLE pid)
		{
			return TerminateProcess(pid, EXIT_FAILURE) > 0;
		}

		bool GetProcessRunning(HANDLE pid)
		{
			DWORD exitcode;
			BOOL success = GetExitCodeProcess(
				pid,
				&exitcode);
			if (success) {
				return exitcode == STILL_ACTIVE;
			} else
				return false;  // probs don't have permissions to retrieve exit code
		}

		int32_t GetExitCode(HANDLE pid)
		{
			DWORD exitcode;
			BOOL success = GetExitCodeProcess(
				pid,
				&exitcode);
			if (success) {
				return exitcode;
			} else {
				logcritical("Cannot get exitcode: {}", GetLastError());
				return -1;
			}
		}

#endif
	}
}
