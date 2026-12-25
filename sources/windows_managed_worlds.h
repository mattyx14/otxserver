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

#ifndef OTX_WINDOWS_MANAGED_WORLDS_H
#define OTX_WINDOWS_MANAGED_WORLDS_H

#include <windows.h>
#include <cstdint>
#include <map>

enum class ManagedWorldState { NotRunning, Running, WaitFailed };

class WindowsManagedWorlds final
{
	public:
		WindowsManagedWorlds() = default;
		WindowsManagedWorlds(const WindowsManagedWorlds&) = delete;
		WindowsManagedWorlds& operator=(const WindowsManagedWorlds&) = delete;

		~WindowsManagedWorlds()
		{
			for (const auto& world : processes)
				CloseHandle(world.second);
		}

		bool add(uint32_t worldId, HANDLE process)
		{
			return processes.emplace(worldId, process).second;
		}

		ManagedWorldState state(uint32_t worldId, DWORD& error)
		{
			error = ERROR_SUCCESS;
			auto it = processes.find(worldId);
			if (it == processes.end())
				return ManagedWorldState::NotRunning;

			const DWORD result = WaitForSingleObject(it->second, 0);
			if (result == WAIT_TIMEOUT)
				return ManagedWorldState::Running;
			if (result == WAIT_OBJECT_0)
			{
				CloseHandle(it->second);
				processes.erase(it);
				return ManagedWorldState::NotRunning;
			}
			error = result == WAIT_FAILED ? GetLastError() : ERROR_INVALID_FUNCTION;
			return ManagedWorldState::WaitFailed;
		}

		bool anyRemaining(DWORD& error)
		{
			error = ERROR_SUCCESS;
			for (auto it = processes.begin(); it != processes.end();)
			{
				const DWORD result = WaitForSingleObject(it->second, 0);
				if (result == WAIT_OBJECT_0)
				{
					CloseHandle(it->second);
					it = processes.erase(it);
				}
				else
				{
					if (result != WAIT_TIMEOUT)
						error = result == WAIT_FAILED ? GetLastError() : ERROR_INVALID_FUNCTION;
					++it;
				}
			}
			return !processes.empty();
		}

	private:
		std::map<uint32_t, HANDLE> processes;
};

#endif // OTX_WINDOWS_MANAGED_WORLDS_H
