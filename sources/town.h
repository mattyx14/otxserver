/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Town: Represents a city with name, ID and temple position.
 * Towns: Global registry for all towns in the game world.
 */

#ifndef OTX_TOWN_H
#define OTX_TOWN_H

#include "otsystem.h"
#include "position.h"

#include <map>
#include <string>

class Town
{
	public:
		explicit Town(uint32_t townId) : id(townId) {}

		virtual ~Town() = default;

		Position getPosition() const { return position; }

		const std::string& getName() const { return name; }

		void setPosition(const Position& pos) { position = pos; }

		void setName(const std::string& townName) { name = townName; }

		uint32_t getID() const { return id; }

	private:
		uint32_t id;
		std::string name;
		Position position;
};

using TownMap = std::map<uint32_t, Town*>;

class Towns
{
	public:
		static Towns* getInstance()
		{
			static Towns instance;
			return &instance;
		}

		bool addTown(uint32_t townId, Town* town)
		{
			if (townMap.find(townId) != townMap.end())
				return false;

			townMap.emplace(townId, town);
			return true;
		}

		Town* getTown(const std::string& townName)
		{
			for (const auto& it : townMap)
			{
				if (iequals(it.second->getName(), townName))
					return it.second;
			}

			return nullptr;
		}

		Town* getTown(uint32_t townId)
		{
			auto it = townMap.find(townId);
			return (it != townMap.end() ? it->second : nullptr);
		}

		TownMap::const_iterator getFirstTown() const { return townMap.begin(); }

		TownMap::const_iterator getLastTown() const { return townMap.end(); }

	private:
		Towns() = default;
		~Towns() = default;

		Towns(const Towns&) = delete;
		Towns& operator=(const Towns&) = delete;

		TownMap townMap;
};

#endif // OTX_TOWN_H
