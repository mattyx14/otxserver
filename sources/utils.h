/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Utils: Provides safe parsing, global RNG utilities, and secures.
 */

#ifndef OTX_UTILS_H
#define OTX_UTILS_H

#include <random>
#include <cstdlib>
#include <cerrno>
#include <string>
#include <iostream>
#include <typeinfo>
#include <limits>
#include <algorithm>
#include <cctype>

#include "compatibility.h"

inline int safeParseInt(const std::string& s, int defaultValue = 0)
{
	if (s.empty())
		return defaultValue;

	errno = 0;

	char* endptr = nullptr;
	long val = std::strtol(s.c_str(), &endptr, 10);

	if (endptr == s.c_str() || *endptr != '\0' || errno == ERANGE)
	{
		return defaultValue;
	}

	if (val < std::numeric_limits<int>::min() || val > std::numeric_limits<int>::max())
	{
		return defaultValue;
	}

	return static_cast<int>(val);
}

inline std::mt19937& global_rng()
{
	static thread_local std::mt19937 rng(std::random_device{}());
	return rng;
}

inline void logAnyTypeError(const std::string& expected, const std::string& got)
{
	std::cerr << "[safe_any_cast] Type mismatch: expected " << expected << ", got " << got << std::endl;
}

template <typename T> inline T safe_any_cast(const otx::any& value, const T& defaultValue = T())
{
	if (value.type() == typeid(T))
		return otx::any_cast<T>(value);

	logAnyTypeError(typeid(T).name(), value.type().name());
	return defaultValue;
}

inline bool iequals(const std::string& a, const std::string& b)
{
	if (a.size() != b.size())
		return false;

	for (size_t i = 0; i < a.size(); ++i)
	{
		if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i])))
		{
			return false;
		}
	}

	return true;
}

#endif // OTX_UTILS_H
