/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Provides a unified inclusion point for core engine headers,
 * third-party libraries, and global definitions shared across
 * all subsystems.
 */

#ifndef OTX_OTPCH_H
#define OTX_OTPCH_H

// Shared precompiled header for all OTX Server 2 subsystems

#ifdef _MSC_VER
#define strncasecmp _strnicmp
#define strcasecmp _stricmp
#endif

#if defined WINDOWS
#include <winerror.h>
#endif

// Standard library (engine-wide)
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <deque>
#include <exception>
#include <fstream>
#include <string>
#include <iostream>
#include <list>
#include <limits>
#include <vector>
#include <map>
#include <memory>
#include <functional>
#include <algorithm>
#include <mutex>
#include <queue>
#include <random>
#include <set>
#include <sstream>
#include <stdexcept>
#include <thread>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <cstdint>
#include <cstddef>
#include <cassert>
#include <cctype>
#include <cerrno>
#include <iomanip>

// pugixml
#include <pugixml.hpp>

// OTX / engine core
#include "const.h"
#include "enums.h"
#include "position.h"
#include "configmanager.h"
#include "thing.h"

#endif // OTX_OTPCH_H
