/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Core system utilities, platform abstractions, and foundational definitions
 * used throughout the OTX Server 2 engine.
 *
 * This header provides low-level helpers, cross-platform compatibility layers,
 * timing utilities, and common macros required by multiple engine subsystems.
 *
 * It is intentionally lightweight and header-only, designed to be included
 * widely without introducing runtime dependencies or altering engine behavior.
 */

#ifndef OTX_OTSYSTEM_H
#define OTX_OTSYSTEM_H

#include "definitions.h"

#ifndef ASIO_STANDALONE
#define ASIO_STANDALONE
#endif
#include <asio.hpp>

#include <string>
#include <algorithm>
#include <bitset>
#include <queue>
#include <set>
#include <vector>
#include <list>
#include <map>
#include <limits>
#include <chrono>
#include <thread>
#include <cstdint>
#include <ctime>
#include <cassert>
#include <cstddef>
#include <cstdlib>

#ifndef OTX_COMPILER_INFO
#if defined(_MSC_VER)
#define OTX_COMPILER_INFO "Microsoft Visual C++"
#elif defined(__clang__)
#define OTX_COMPILER_INFO "Clang"
#elif defined(__GNUC__)
#define OTX_COMPILER_INFO "GCC"
#else
#define OTX_COMPILER_INFO "Unknown compiler"
#endif
#endif

#ifndef OTX_PLATFORM_INFO
#if defined(_WIN32)
#define OTX_PLATFORM_INFO "Windows"
#else
#define OTX_PLATFORM_INFO "POSIX"
#endif
#endif

#include <memory>
// The project supports x86-64 only.
#if !defined(_M_X64) && !defined(__x86_64__) && !defined(__amd64__)
#error "The OTX server requires an x86-64 build."
#endif

// Windows-specific compatibility
#if defined(_MSC_VER) || defined(_WIN32) || defined(_WIN64) || defined(WIN32) || defined(WIN64)
#include <windows.h>
#include <sys/timeb.h>

#ifndef access
#define access _access
#endif

#ifndef EWOULDBLOCK
#define EWOULDBLOCK WSAEWOULDBLOCK
#endif

#ifndef errno
#define errno WSAGetLastError()
#endif
#endif

/**
 * Cross-platform sleep helper (milliseconds).
 */
inline void OTSYS_SLEEP(int32_t n) noexcept
{
#if defined(_WIN32)
	Sleep(static_cast<DWORD>(n));
#else
	std::this_thread::sleep_for(std::chrono::milliseconds(n));
#endif
}

/**
 * Returns current system time in milliseconds since epoch.
 */
inline int64_t OTSYS_TIME() noexcept
{
	using namespace std::chrono;
	return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

/**
 * Byte-swap helper for 32-bit unsigned integers.
 */
inline uint32_t swap_uint32(uint32_t val) noexcept
{
	val = ((val << 8) & 0xFF00FF00) | ((val >> 8) & 0xFF00FF);
	return (val << 16) | (val >> 16);
}

#endif // OTX_OTSYSTEM_H
