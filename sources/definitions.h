/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Definitions: global constants, macros, and platform adjustments.
 */

#ifndef OTX_DEFINITIONS_H
#define OTX_DEFINITIONS_H

#include <cstdint>
#include <cstring>
#include <cstdlib>

#define CLIENT_VERSION_MIN 860
#define CLIENT_VERSION_MAX 860
#define CLIENT_VERSION_ITEMS 20
#define CLIENT_VERSION_STRING "8.60"

#define TRACK_MESSAGE(x) \
	do \
	{ \
	} while (false)

#define SOFTWARE_NAME "OTX Server"
#define SOFTWARE_VERSION "2"
#define MINOR_VERSION "20.0"
#define SOFTWARE_CODENAME "ZNX Eclipsium"
#define SOFTWARE_DEVELOPERS "Matt Gomez and OTX Contributors"
#define GIT_REPO "https://github.com/mattyx14/otxserver/tree/otxserv2/"

#ifndef CLIENT_VERSION_DAT
#define CLIENT_VERSION_DAT 0
#endif
#ifndef CLIENT_VERSION_SPR
#define CLIENT_VERSION_SPR 0
#endif
#ifndef CLIENT_VERSION_PIC
#define CLIENT_VERSION_PIC 0
#endif

#ifndef VERSION_DATABASE
#define VERSION_DATABASE 0
#endif

#ifndef MAX_RAND_RANGE
#define MAX_RAND_RANGE 10000000u
#endif

#ifndef __FUNCTION__
#define __FUNCTION__ __func__
#endif

#ifdef _MSC_VER
#ifndef __PRETTY_FUNCTION__
#define __PRETTY_FUNCTION__ __FUNCSIG__
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#pragma warning(disable : 4250)
#pragma warning(disable : 4244)
#pragma warning(disable : 4267)
#pragma warning(disable : 4018)
#pragma warning(disable : 4309)
#pragma warning(disable : 4996)
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#endif

#endif // OTX_DEFINITIONS_H
