/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Runtime paths: Centralized locations for heartbeats, cast catalogs,
 * GUI state, shutdown coordination, and crash diagnostics.
 */

#ifndef OTX_RUNTIME_PATHS_H
#define OTX_RUNTIME_PATHS_H

#include <string>
#include <cerrno>

#if defined(_WIN32)
#include <windows.h>
#else
#include <sys/stat.h>
#include <sys/types.h>
#endif

namespace RuntimePaths {
	static const char* const Root = "server-runtime";
	static const char* const Heartbeats = "server-runtime/heartbeats";
	static const char* const Casts = "server-runtime/casts";
	static const char* const Logs = "server-runtime/logs";
	static const char* const Crash = "server-runtime/crash";
	static const char* const Gui = "server-runtime/gui";

	inline bool createDirectory(const char* path)
	{
	#if defined(_WIN32)
		return CreateDirectoryA(path, nullptr) || GetLastError() == ERROR_ALREADY_EXISTS;
	#else
		return mkdir(path, 0755) == 0 || errno == EEXIST;
	#endif
	}

	inline bool isDirectory(const std::string& path)
	{
	#if defined(_WIN32)
		const DWORD attributes = GetFileAttributesA(path.c_str());
		return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
	#else
		struct stat info;
		return stat(path.c_str(), &info) == 0 && S_ISDIR(info.st_mode);
	#endif
	}

	inline bool ensureDirectoryTree(const std::string& path)
	{
		if (path.empty())
			return false;

		if (isDirectory(path))
			return true;

	#if defined(_WIN32)
		const std::string::size_type separator = path.find_last_of("/\\");
	#else
		const std::string::size_type separator = path.find_last_of('/');
	#endif
		if (separator != std::string::npos && separator > 0)
		{
			std::string parent = path.substr(0, separator);
	#if defined(_WIN32)
			if (parent.size() == 2 && parent[1] == ':')
				parent += path[separator];
	#endif
			if (!ensureDirectoryTree(parent))
				return false;
		}

		return createDirectory(path.c_str()) && isDirectory(path);
	}

	inline bool ensureDirectories()
	{
		return createDirectory(Root) && createDirectory(Heartbeats) && createDirectory(Casts) && createDirectory(Logs) &&
			createDirectory(Crash) && createDirectory(Gui);
	}

	inline std::string heartbeat(const std::string& fileName)
	{
		return std::string(Heartbeats) + "/" + fileName;
	}

	inline std::string cast(const std::string& fileName)
	{
		return std::string(Casts) + "/" + fileName;
	}
}

#endif // OTX_RUNTIME_PATHS_H
