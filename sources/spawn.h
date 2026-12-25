/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Spawns: Handles loading and management of monster/NPC spawn areas
 * from XML definitions and runtime configuration.
 */

#ifndef OTX_SPAWN_H
#define OTX_SPAWN_H

#include "otsystem.h"

#include <list>
#include <map>
#include <memory>
#include <string>

#include "templates.h"
#include "position.h"
#include "tile.h"
#include "monster.h"
#include "npc.h"

class Spawn;

using SpawnList = std::list<Spawn*>;
using NpcList = std::list<Npc*>;

class Spawns
{
	public:
		virtual ~Spawns();

		static Spawns* getInstance()
		{
			static Spawns instance;
			return &instance;
		}

		bool isInZone(const Position& centerPos, int32_t radius, const Position& pos);
		bool isInWalkZone(const Position& centerPos, int32_t radius, const Position& pos);

		bool loadFromXml(const std::string& _filename);
		bool parseSpawnNode(pugi::xml_node p, bool checkDuplicate);

		void startup();
		void clear();

		bool isLoaded() const { return loaded; }
		bool isStarted() const { return started; }

	private:
		Spawns();

		SpawnList spawnList;
		NpcList npcList;

		bool loaded;
		bool started;
		std::string filename;
};

struct spawnBlock_t
{
	MonsterType* mType;
	Position pos;
	Direction direction;

	uint32_t interval;
	int64_t lastSpawn;
};

class Spawn
{
	public:
		Spawn(const Position& _pos, int32_t _radius);
		virtual ~Spawn();

		bool addMonster(const std::string& _name, const Position& _pos, Direction _dir, uint32_t _interval);
		void removeMonster(Monster* monster);

		Position getPosition() const { return centerPos; }
		uint32_t getInterval() const { return interval; }

		void startEvent(MonsterType* mType);
		void stopEvent();

		void startup();
		bool isInSpawnZone(const Position& pos) { return Spawns::getInstance()->isInZone(centerPos, radius, pos); }
		bool isInSpawnWalkZone(const Position& pos) { return Spawns::getInstance()->isInWalkZone(centerPos, radius, pos); }

	private:
		uint32_t interval;
		uint32_t checkSpawnEvent;
		std::shared_ptr<uint8_t> lifetime = std::make_shared<uint8_t>(0);

		Position centerPos;
		int32_t radius;
		int32_t despawnRange;
		int32_t despawnRadius;

		void checkSpawn();
		bool spawnMonster(uint32_t spawnId, MonsterType* mType, const Position& pos, Direction dir, bool startup = false);

		bool findPlayer(const Position& pos, bool blocked);

		using SpawnMap = std::map<uint32_t, spawnBlock_t>;
		using SpawnedMap = std::multimap<uint32_t, Monster*, std::less<uint32_t>>;
		using SpawnedPair = SpawnedMap::value_type;

		SpawnMap spawnMap;
		SpawnedMap spawnedMap;
};
#endif // OTX_SPAWN_H
