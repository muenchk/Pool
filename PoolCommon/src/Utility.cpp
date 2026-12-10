/*
* Copyright		@Kai Münch		2026
* This is a preexisting file.
*/

#include "CommonLib/Utility.h"
#include "CommonLib/Logging.h"
#include "CommonLib/BufferOperations.h"

#include <set>
#include <random>

#include <cstdint>
#include <string>
#include <algorithm>

#ifdef _WIN32
#	include <windows.h>
#else
#	include <fstream>
#	include <sys/sysinfo.h>
#	include <unistd.h>
#endif

// Optional NVIDIA GPU support:
// Compile with -DUSE_NVML and link against nvidia-ml.
#ifdef USE_NVML
#	include <nvml.h>
#endif


namespace CommonLib
{
	//-------------------Random-------------------------

	/// <summary>
	/// random number generator for processing probabilities
	/// </summary>
	/// <param name=""></param>
	/// <returns></returns>
	static std::mt19937 rand((unsigned int)(std::chrono::system_clock::now().time_since_epoch().count()));

	static std::uniform_int_distribution<signed> rand100(1, 100);

	int Utility::RandomInt(int min, int max)
	{
		return std::uniform_int_distribution<signed>(min, max)(rand);
	}

	float Utility::RandomFloat(float min, float max)
	{
		return std::uniform_real_distribution<float>(min, max)(rand);
	}

	bool Utility::RandomBool()
	{
		return std::uniform_int_distribution<int>(0, 1)(rand);
	}

	float Utility::ConvertUnitsToFeet(float units)
	{
		return (float)((double)units / 21.3333333333333333333333333);
	}
	float Utility::ConvertUnitsToMeter(float units)
	{
		return (float)((double)units / 69.99125119);
	}

	bool Compare(std::string& lhs, std::string& rhs)
	{
		return lhs.find(rhs) != std::string::npos && lhs.length() == rhs.length();
	}

	bool Compare(std::string& lhs, std::string rhs)
	{
		return lhs.find(rhs) != std::string::npos && lhs.length() == rhs.length();
	}

	struct window
	{
		std::string sliding;

		int32_t size = 0;
		int32_t maxsize = 0;

		char AddChar(char c)
		{
			char ret = 0;
			if (size == maxsize) {
				ret = sliding[0];
				sliding = sliding.substr(1, sliding.length() - 1);
				sliding += c;
			} else {
				sliding += c;
				size++;
			}
			return ret;
		}
		void Reset()
		{
			sliding = "";
			size = 0;
		}
		std::string GetWindow()
		{
			return sliding;
		}
		int32_t Compare(std::string& other)
		{
			return sliding.compare(other);
		}
	};

	std::vector<std::string> Utility::SplitString(std::string str, char delimiter, bool removeEmpty, bool escape, char escapesymbol, bool allowdisableescape, char disablechar)
	{
		std::vector<std::string> splits;
		if (escape) {
			std::string tmp;
			bool escaped = false;
			char last = 0;
			for (char c : str) {
				if (escaped == false) {
					if (c == delimiter) {
						splits.push_back(tmp);
						tmp = "";
					} else if (c == escapesymbol && (allowdisableescape == false || allowdisableescape && last != disablechar)) {
						escaped = !escaped;
						tmp += c;
					} else
						tmp += c;
				} else {
					if (c == escapesymbol && (allowdisableescape == false || allowdisableescape && last != disablechar)) {
						escaped = !escaped;
						tmp += c;
					} else
						tmp += c;
				}
				last = c;
			}
			if (tmp.empty() == false || last == delimiter && escaped == false)
				splits.push_back(tmp);
		} else {
			size_t pos = str.find(delimiter);
			while (pos != std::string::npos) {
				splits.push_back(str.substr(0, pos));
				str.erase(0, pos + 1);
				pos = str.find(delimiter);
			}
			splits.push_back(str);
		}
		if (removeEmpty) {
			auto itr = splits.begin();
			while (itr != splits.end()) {
				if (*itr == "") {
					itr = splits.erase(itr);
					continue;
				}
				itr++;
			}
		}
		return splits;
	}

	std::vector<std::string> Utility::SplitString(std::string str, std::string delimiter, bool removeEmpty, bool escape, char escapesymbol)
	{
		std::vector<std::string> splits;
		if (escape) {
			bool escaped = false;
			std::string tmp;
			window slide;
			slide.maxsize = (int)delimiter.size();
			for (char c : str) {
				//logdebug("Char: {}\t Window: {}\t Wsize: {}\t Wmaxsize: {}\t tmp: {}", c, slide.GetWindow(), slide.size, slide.maxsize, tmp);
				if (escape == true && escaped == true) {
					// escaped sequence.
					// just add char to string since we don't use window during escaped sequences
					tmp += c;
					if (c == escapesymbol) {
						escaped = !escaped;
					}
				} else {
					char x = slide.AddChar(c);
					if (x != 0)
						tmp += x;
					if (escape == true && c == escapesymbol) {
						// we are at the beginning of an escaped sequence
						escaped = !escaped;
						// add window to string since we don't use window during escaped sequence
						tmp += slide.GetWindow();
						slide.Reset();
					} else {
						if (slide.Compare(delimiter) == 0) {
							// delimiter matches sliding window
							splits.push_back(tmp);
							tmp = "";
							slide.Reset();
						}
					}
				}
			}
			// assemble last complete string part
			tmp += slide.GetWindow();
			// add as last split
			splits.push_back(tmp);
		} else {
			size_t pos = str.find(delimiter);
			while (pos != std::string::npos) {
				splits.push_back(str.substr(0, pos));
				str.erase(0, pos + delimiter.length());
				pos = str.find(delimiter);
			}
			splits.push_back(str);
		}
		if (removeEmpty) {
			auto itr = splits.begin();
			while (itr != splits.end()) {
				if (*itr == "") {
					itr = splits.erase(itr);
					continue;
				}
				itr++;
			}
		}
		return splits;
	}

	std::string& Utility::RemoveWhiteSpaces(std::string& str, char escape, bool removetab, bool allowdisableescape, char disablechar)
	{
		bool escaped = false;
		auto itr = str.begin();
		char last = 0;
		while (itr != str.end()) {
			if (*itr == escape && (allowdisableescape == false || allowdisableescape && last != disablechar))
				escaped = !escaped;
			last = *itr;
			if (!escaped) {
				//char c = *_itr;
				if (*itr == ' ' || (removetab && *itr == '\t')) {
					itr = str.erase(itr);
					continue;
				}
			}
			itr++;
		}
		return str;
	}

	std::string& Utility::RemoveSymbols(std::string& str, char symbol, bool enableescape, char escape)
	{
		bool escaped = false;
		auto itr = str.begin();
		while (itr != str.end()) {
			if (enableescape && *itr == escape)
				escaped = !escaped;
			if (!escaped) {
				char c = *itr;
				if (*itr == symbol) {
					itr = str.erase(itr);
					continue;
				}
			}
			itr++;
		}
		return str;
	}

	std::string& Utility::RemoveSymbols(std::string& str, char symbol, char disablechar)
	{
		auto itr = str.begin();
		char last = 0;
		while (itr != str.end()) {
			if (*itr == symbol && last != disablechar) {
				itr = str.erase(itr);
				continue;
			}
			last = *itr;
			itr++;
		}
		return str;
	}

	std::vector<std::pair<char, int32_t>> Utility::GetSymbols(std::string str)
	{
		std::vector<std::pair<char, int32_t>> result;
		for (char c : str) {
			for (size_t i = 0; i < result.size(); i++) {
				if (result[i].first == c) {
					result[i] = { c, result[i].second + 1 };
					continue;
				}
			}
			result.push_back({ c, 1 });
		}
		return result;
	}

	std::vector<int> Utility::ParseIntArray(std::string line)
	{
		std::vector<int> ret;
		size_t pos = line.find(';');
		while (pos != std::string::npos) {
			try {
				ret.push_back(std::stoi(line.substr(0, pos)));
			} catch (std::out_of_range&) {
				return std::vector<int>();
			} catch (std::invalid_argument&) {
				return std::vector<int>();
			}
			line.erase(0, pos + 1);
			pos = line.find(';');
		}
		if (line.length() != 0) {
			try {
				ret.push_back(std::stoi(line));
			} catch (std::out_of_range&) {
				return std::vector<int>();
			} catch (std::invalid_argument&) {
				return std::vector<int>();
			}
		}
		return ret;
	}

	bool Utility::GetSystemLimits(SystemLimits& stats)
	{
		stats.osname = GetOSString();
		stats.systemName = GetHostName();

#ifdef _WIN32

		MEMORYSTATUSEX mem{};
		mem.dwLength = sizeof(mem);

		if (!GlobalMemoryStatusEx(&mem))
			return false;

		SYSTEM_INFO info{};
		GetSystemInfo(&info);

		stats.totalPhysicalMemory = mem.ullTotalPhys;
		stats.totalVirtualMemory = mem.ullTotalPageFile;
		stats.logicalCores = info.dwNumberOfProcessors;
		stats.pageSize = info.dwPageSize;

#else

		struct sysinfo info{};

		if (sysinfo(&info) != 0)
			return false;

		uint64_t unit = info.mem_unit;

		stats.totalPhysicalMemory =
			static_cast<uint64_t>(info.totalram) * unit;

		stats.totalVirtualMemory =
			stats.totalPhysicalMemory +
			static_cast<uint64_t>(info.totalswap) * unit;

		long cores = sysconf(_SC_NPROCESSORS_ONLN);
		long page = sysconf(_SC_PAGESIZE);

		stats.logicalCores = cores > 0 ? cores : 0;
		stats.pageSize = page > 0 ? page : 0;

#endif

#ifdef USE_NVML

		if (nvmlInit_v2() == NVML_SUCCESS) {
			nvmlDevice_t device;

			if (nvmlDeviceGetHandleByIndex_v2(0, &device) == NVML_SUCCESS) {
				char name[NVML_DEVICE_NAME_BUFFER_SIZE]{};
				nvmlMemory_t memory{};

				if (nvmlDeviceGetName(device, name, sizeof(name)) == NVML_SUCCESS)
					stats.gpuName = name;

				if (nvmlDeviceGetMemoryInfo(device, &memory) == NVML_SUCCESS)
					stats.totalGpuMemory = memory.total;

				stats.gpuAvailable = !stats.gpuName.empty();
			}
		}

#endif

		return true;
	}

	bool Utility::GetSystemUsage(SystemUsage& stats)
	{
		static uint64_t previousTotal = 0;
		static uint64_t previousIdle = 0;

		uint64_t total = 0;
		uint64_t idle = 0;

#if defined(_WIN32) || defined(_WIN64) || defined(__CYGWIN__)

		MEMORYSTATUSEX mem{};
		mem.dwLength = sizeof(mem);

		if (!GlobalMemoryStatusEx(&mem))
			return false;

		stats.usedPhysicalMemory =
			mem.ullTotalPhys - mem.ullAvailPhys;

		stats.availablePhysicalMemory = mem.ullAvailPhys;

		stats.usedVirtualMemory =
			mem.ullTotalPageFile - mem.ullAvailPageFile;

		stats.availableVirtualMemory = mem.ullAvailPageFile;

		FILETIME idleTime{}, kernelTime{}, userTime{};

		if (GetSystemTimes(&idleTime, &kernelTime, &userTime)) {
			auto toUint64 = [](FILETIME t) -> uint64_t {
				return (static_cast<uint64_t>(t.dwHighDateTime) << 32) | t.dwLowDateTime;
			};

			idle = toUint64(idleTime);
			total = toUint64(kernelTime) + toUint64(userTime);
		}

#	elif defined(PLATFORM_POSIX) || defined(__linux__) || defined(unix) || defined(__unix__) || defined(__unix)

		struct sysinfo mem{};

		if (sysinfo(&mem) != 0)
			return false;

		uint64_t unit = mem.mem_unit;

		uint64_t totalRAM =
			static_cast<uint64_t>(mem.totalram) * unit;

		uint64_t availableRAM =
			static_cast<uint64_t>(mem.freeram) * unit;

		// Linux available memory
		std::ifstream meminfo("/proc/meminfo");
		std::string key, suffix;
		uint64_t value;

		while (meminfo >> key >> value >> suffix) {
			if (key == "MemAvailable:") {
				availableRAM = value * 1024;
				break;
			}
		}

		stats.usedPhysicalMemory = totalRAM - availableRAM;
		stats.availablePhysicalMemory = availableRAM;

		uint64_t totalSwap =
			static_cast<uint64_t>(mem.totalswap) * unit;

		uint64_t availableSwap =
			static_cast<uint64_t>(mem.freeswap) * unit;

		stats.usedVirtualMemory =
			stats.usedPhysicalMemory + (totalSwap - availableSwap);

		stats.availableVirtualMemory =
			availableRAM + availableSwap;

		// Read aggregate CPU counters
		std::ifstream cpu("/proc/stat");

		std::string cpuLabel;
		uint64_t user, nice, system, idleTime;
		uint64_t iowait, irq, softirq, steal;

		if (cpu >> cpuLabel >> user >> nice >> system >> idleTime >> iowait >> irq >> softirq >> steal) {
			total = user + nice + system + idleTime +
			        iowait + irq + softirq + steal;

			idle = idleTime + iowait;
		}

#endif

		// Calculate CPU load using the difference between samples.
		if (total > previousTotal && idle >= previousIdle) {
			uint64_t totalDelta = total - previousTotal;
			uint64_t idleDelta = idle - previousIdle;

			stats.cpuLoad = 100.0 *
			                (1.0 - static_cast<double>(idleDelta) / totalDelta);

			stats.cpuLoad = std::clamp(stats.cpuLoad, 0.0, 100.0);
		} else {
			stats.cpuLoad = -1.0;
		}

		previousTotal = total;
		previousIdle = idle;

		// GPU information (optional NVIDIA NVML support)
		stats.gpuLoad = -1.0;
		stats.gpuMemoryLoad = -1.0;

#ifdef USE_NVML

		static bool nvmlInitialized = false;

		if (!nvmlInitialized)
			nvmlInitialized = nvmlInit_v2() == NVML_SUCCESS;

		if (nvmlInitialized) {
			nvmlDevice_t device;

			if (nvmlDeviceGetHandleByIndex_v2(0, &device) == NVML_SUCCESS) {
				nvmlUtilization_t utilization{};
				nvmlMemory_t memory{};

				if (nvmlDeviceGetUtilizationRates(
						device, &utilization) == NVML_SUCCESS) {
					stats.gpuLoad = utilization.gpu;
				}

				if (nvmlDeviceGetMemoryInfo(
						device, &memory) == NVML_SUCCESS) {
					if (memory.total > 0) {
						stats.gpuMemoryLoad =
							100.0 * static_cast<double>(memory.used) /
							static_cast<double>(memory.total);
					}
				}
			}
		}

#endif

		return true;
	}

size_t Utility::SystemLimits::GetDataSize()
	{
	return 2                              // version
		   + Buffer::_sizeof(osname)      // osname
		   + Buffer::_sizeof(systemName)  // systemName
		   + 8                            // totalPhysicalMemory
		   + 8                            // totalPhysicalMemory
		   + 8                            // totalVirtualMemory
		   + 4                            // logicalCores
		   + 8                            // pageSize
		   + 8                            // totalGpuMemory
		   + Buffer::_sizeof(gpuName)     // gpuName
		   + 1                            // gpuAvailable
		;
	}

	bool Utility::SystemLimits::ReadData(Buffer::ArrayBuffer& buffer)
	{
		uint16_t vers = buffer.Read<uint16_t>();
		switch (vers) {
		case 0x1:
			osname = buffer.Read<std::string>();
			systemName = buffer.Read<std::string>();
			totalPhysicalMemory = buffer.Read<uint64_t>();
			totalVirtualMemory = buffer.Read<uint64_t>();
			logicalCores = buffer.Read<uint32_t>();
			pageSize = buffer.Read<uint64_t>();
			totalGpuMemory = buffer.Read<uint64_t>();
			gpuName = buffer.Read<std::string>();
			gpuAvailable = buffer.Read<bool>();
			return true;
		default:
			return false;
		}
	}

	bool Utility::SystemLimits::WriteData(Buffer::ArrayBuffer& buffer)
	{
		SAVE_WRITE(buffer, uint16_t, version);
		SAVE_WRITE(buffer, std::string, osname);
		SAVE_WRITE(buffer, std::string, systemName);
		SAVE_WRITE(buffer, uint64_t, totalPhysicalMemory);
		SAVE_WRITE(buffer, uint64_t, totalVirtualMemory);
		SAVE_WRITE(buffer, uint32_t, logicalCores);
		SAVE_WRITE(buffer, uint64_t, pageSize);
		SAVE_WRITE(buffer, uint64_t, totalGpuMemory);
		SAVE_WRITE(buffer, std::string, gpuName);
		SAVE_WRITE(buffer, bool, gpuAvailable);

		return true;
	}

}
