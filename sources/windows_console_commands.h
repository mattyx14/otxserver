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

#ifndef OTX_WINDOWS_CONSOLE_COMMANDS_H
#define OTX_WINDOWS_CONSOLE_COMMANDS_H

#include <cstdint>
#include <limits>
#include <sstream>
#include <string>

enum class ConsoleCommandKind { Empty, Help, Worlds, Start, Shutdown, Invalid };

struct ConsoleCommand
{
	ConsoleCommandKind kind = ConsoleCommandKind::Invalid;
	uint32_t worldId = 0;
};

inline ConsoleCommand parseConsoleCommand(const std::string& line)
{
	std::istringstream input(line);
	std::string command, argument, extra;
	if (!(input >> command))
		return {ConsoleCommandKind::Empty, 0};
	if (command == "start")
	{
		if (!(input >> argument) || (input >> extra))
			return {ConsoleCommandKind::Invalid, 0};
		uint32_t id = 0;
		for (const char digit : argument)
		{
			if (digit < '0' || digit > '9')
				return {ConsoleCommandKind::Invalid, 0};
			const uint32_t value = static_cast<uint32_t>(digit - '0');
			if (id > ((std::numeric_limits<uint32_t>::max)() - value) / 10)
				return {ConsoleCommandKind::Invalid, 0};
			id = id * 10 + value;
		}
		return {ConsoleCommandKind::Start, id};
	}
	if (input >> extra)
		return {ConsoleCommandKind::Invalid, 0};
	if (command == "help") return {ConsoleCommandKind::Help, 0};
	if (command == "worlds") return {ConsoleCommandKind::Worlds, 0};
	if (command == "shutdown") return {ConsoleCommandKind::Shutdown, 0};
	return {ConsoleCommandKind::Invalid, 0};
}

#endif // OTX_WINDOWS_CONSOLE_COMMANDS_H
