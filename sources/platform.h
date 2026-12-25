/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Platform adapters: portable filesystem and operating-system helpers for
 * Windows and Linux builds.
 */

#ifndef OTX_PLATFORM_H
#define OTX_PLATFORM_H

#include <string>
#include <vector>
#include <cerrno>

#ifdef _WIN32
#include <windows.h>
#else
#include <dirent.h>
#include <sys/stat.h>
#endif

namespace otx
{
namespace platform
{

struct DirectoryEntry
{
	std::string name;
	std::string path;
	bool directory;
};

#ifdef _WIN32
inline std::string joinPath(const std::string& base, const std::string& name)
{
	if (base.empty())
		return name;

	const char last = base[base.size() - 1];
	return base + ((last == '\\' || last == '/') ? "" : "\\") + name;
}
#else
inline std::string joinPath(const std::string& base, const std::string& name)
{
	if (base.empty())
		return name;

	return base + (base[base.size() - 1] == '/' ? "" : "/") + name;
}
#endif

inline bool pathExists(const std::string& path)
{
#ifdef _WIN32
	return GetFileAttributesA(path.c_str()) != INVALID_FILE_ATTRIBUTES;
#else
	struct stat info;
	return stat(path.c_str(), &info) == 0;
#endif
}

inline bool isDirectory(const std::string& path)
{
#ifdef _WIN32
	const DWORD attributes = GetFileAttributesA(path.c_str());
	return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
#else
	struct stat info;
	return stat(path.c_str(), &info) == 0 && S_ISDIR(info.st_mode);
#endif
}

inline bool listDirectory(const std::string& path, std::vector<DirectoryEntry>& entries)
{
	entries.clear();
#ifdef _WIN32
	WIN32_FIND_DATAA data;
	const std::string pattern = joinPath(path, "*");
	HANDLE handle = FindFirstFileA(pattern.c_str(), &data);
	if (handle == INVALID_HANDLE_VALUE)
		return false;

	do
	{
		const std::string name = data.cFileName;
		if (name == "." || name == "..")
			continue;

		entries.push_back({name, joinPath(path, name), (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0});
	} while (FindNextFileA(handle, &data) != 0);

	FindClose(handle);
	return true;
#else
	DIR* directory = opendir(path.c_str());
	if (!directory)
		return false;

	while (dirent* entry = readdir(directory))
	{
		const std::string name = entry->d_name;
		if (name == "." || name == "..")
			continue;

		const std::string fullPath = joinPath(path, name);
		entries.push_back({name, fullPath, isDirectory(fullPath)});
	}

	closedir(directory);
	return true;
#endif
}

}
}

#endif // OTX_PLATFORM_H
