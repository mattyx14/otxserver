/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Windows GUI: Native Windows administration interface.
 * Provides server controls, module reloads, player management,
 * real-time server logging, log selection and clipboard support,
 * shutdown confirmation and GUI help/about utilities.
 */

#ifndef OTX_WINDOWS_CONSOLE_STREAMS_H
#define OTX_WINDOWS_CONSOLE_STREAMS_H

#include <windows.h>
#include <io.h>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <iostream>

namespace windows_console
{
inline void ignoreInvalidDescriptor(const wchar_t*, const wchar_t*, const wchar_t*, unsigned int, uintptr_t)
{
}

inline bool usableStandardStream(FILE* stream)
{
	const int fd = _fileno(stream);
	if (fd < 0)
		return false;
	const _invalid_parameter_handler previous = _set_thread_local_invalid_parameter_handler(ignoreInvalidDescriptor);
	const intptr_t handle = _get_osfhandle(fd);
	_set_thread_local_invalid_parameter_handler(previous);
	return handle != -1 && handle != -2 && GetFileType(reinterpret_cast<HANDLE>(handle)) != FILE_TYPE_UNKNOWN;
}

inline bool standardStreamsReady()
{
	return usableStandardStream(stdin) && usableStandardStream(stdout) && usableStandardStream(stderr);
}

inline bool interactiveConsoleStreams()
{
	if (!standardStreamsReady())
		return false;
	DWORD mode = 0;
	if (!GetConsoleMode(reinterpret_cast<HANDLE>(_get_osfhandle(_fileno(stdin))), &mode))
		return false;
	const auto isConsoleOutput = [](FILE* stream)
	{
		const HANDLE handle = reinterpret_cast<HANDLE>(_get_osfhandle(_fileno(stream)));
		if (GetFileType(handle) != FILE_TYPE_CHAR)
			return false;
		DWORD outputMode = 0;
		return GetConsoleMode(handle, &outputMode) || GetLastError() == ERROR_ACCESS_DENIED;
	};
	return isConsoleOutput(stdout) && isConsoleOutput(stderr);
}

inline bool prepareConsoleStreams()
{
	const bool input = usableStandardStream(stdin);
	const bool output = usableStandardStream(stdout);
	const bool error = usableStandardStream(stderr);
	if ((!input || !output || !error) && GetConsoleCP() == 0)
	{
		const HANDLE oldInput = GetStdHandle(STD_INPUT_HANDLE);
		const HANDLE oldOutput = GetStdHandle(STD_OUTPUT_HANDLE);
		const HANDLE oldError = GetStdHandle(STD_ERROR_HANDLE);
		if (AllocConsole())
		{
			if (input) SetStdHandle(STD_INPUT_HANDLE, oldInput);
			if (output) SetStdHandle(STD_OUTPUT_HANDLE, oldOutput);
			if (error) SetStdHandle(STD_ERROR_HANDLE, oldError);
		}
	}
	if (GetConsoleCP() != 0)
	{
		FILE* reopened = nullptr;
		if (!input) freopen_s(&reopened, "CONIN$", "r", stdin);
		if (!output) freopen_s(&reopened, "CONOUT$", "w", stdout);
		if (!error) freopen_s(&reopened, "CONOUT$", "w", stderr);
		std::cin.clear();
		std::cout.clear();
		std::cerr.clear();
		std::clog.clear();
	}
	if (!input)
	{
		USEROBJECTFLAGS flags = {};
		DWORD length = 0;
		if (!GetUserObjectInformationA(GetProcessWindowStation(), UOI_FLAGS, &flags, sizeof(flags), &length) ||
			!(flags.dwFlags & WSF_VISIBLE) || !GetConsoleWindow())
			return false;
	}
	return standardStreamsReady();
}
}

#endif // OTX_WINDOWS_WINDOW_FOCUS_H
