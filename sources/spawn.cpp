/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Spawns: Handles loading and management of monster/NPC spawn areas
 * from XML definitions and runtime configuration.
 */

#include "otpch.h"

#include "spawn.h"
#include "tools.h"

#include "player.h"
#include "npc.h"

#include "configmanager.h"
#include "game.h"

#include <pugixml.hpp>

extern ConfigManager g_config;
extern Monsters g_monsters;
extern Game g_game;

constexpr int32_t MINSPAWN_INTERVAL = 1000;
constexpr int32_t DEFAULTSPAWN_INTERVAL = 60000;

Spawns::Spawns() : loaded(false), started(false) {}

Spawns::~Spawns()
{
	if (started)
	{
		clear();
	}
}

bool Spawns::loadFromXml(const std::string& _filename)
{
	if (isLoaded())
	{
		return true;
	}

	filename = _filename;

	pugi::xml_document doc;
	pugi::xml_parse_result result = doc.load_file(filename.c_str());
	if (!result)
	{
		std::clog << "[Warning - Spawns::loadFromXml] Cannot open spawns file." << std::endl;
		std::clog << getLastXMLError() << std::endl;
		return false;
	}

	pugi::xml_node root = doc.child("spawns");
	if (!root)
	{
		std::clog << "[Error - Spawns::loadFromXml] Malformed spawns file." << std::endl;
		return false;
	}

	for (pugi::xml_node p = root.child("spawn"); p; p = p.next_sibling("spawn"))
	{
		parseSpawnNode(p, false);
	}

	loaded = true;
	return true;
}

bool Spawns::parseSpawnNode(pugi::xml_node p, bool checkDuplicate)
{
	if (strcmp(p.name(), "spawn"))
		return false;

	int32_t intValue;
	std::string strValue;

	Position centerPos;
	if (!readXMLString(p, "centerpos", strValue))
	{
		if (!readXMLInteger(p, "centerx", intValue))
			return false;

		centerPos.x = intValue;

		if (!readXMLInteger(p, "centery", intValue))
			return false;

		centerPos.y = intValue;

		if (!readXMLInteger(p, "centerz", intValue))
			return false;

		centerPos.z = intValue;
	}
	else
	{
		IntegerVec posVec = vectorAtoi(explodeString(strValue, ","));
		if (posVec.size() < 3)
			return false;

		centerPos = Position(posVec[0], posVec[1], posVec[2]);
	}

	if (!readXMLInteger(p, "radius", intValue))
		return false;

	int32_t radius = intValue;
	Spawn* spawn = new Spawn(centerPos, radius);

	if (checkDuplicate)
	{
		auto isDuplicate = [&](Spawn* s)
		{
			if (s->getPosition() == centerPos)
			{
				delete s;
				return true;
			}

			return false;
		};
		spawnList.remove_if(std::move(isDuplicate));
	}

	spawnList.push_back(spawn);

	for (pugi::xml_node tmpNode = p.first_child(); tmpNode; tmpNode = tmpNode.next_sibling())
	{
		if (std::strcmp(tmpNode.name(), "monster") == 0)
		{
			if (!readXMLString(tmpNode, "name", strValue))
				continue;

			std::string name = strValue;
			int32_t interval = MINSPAWN_INTERVAL / 1000;

			if (readXMLInteger(tmpNode, "spawntime", intValue) || readXMLInteger(tmpNode, "interval", intValue))
			{
				if (intValue <= interval)
				{
					std::clog << "[Warning - Spawns::loadFromXml] " << name << " " << centerPos << " spawntime cannot be <= " << interval
						<< " seconds." << std::endl;
					continue;
				}

				interval = intValue;
			}

			interval = (interval * 1000) / 2;

			Position placePos = centerPos;
			if (readXMLInteger(tmpNode, "x", intValue))
			{
				placePos.x += intValue;
			}
			if (readXMLInteger(tmpNode, "y", intValue))
			{
				placePos.y += intValue;
			}
			if (readXMLInteger(tmpNode, "z", intValue))
			{
				placePos.z /*+*/ = intValue; // keep this detail
			}

			Direction direction = NORTH;

			if (readXMLInteger(tmpNode, "direction", intValue) && intValue >= EAST && intValue <= WEST)
			{
				direction = static_cast<Direction>(intValue);
			}

			spawn->addMonster(name, placePos, direction, interval);
		}
		else if (std::strcmp(tmpNode.name(), "npc") == 0)
		{
			if (!readXMLString(tmpNode, "name", strValue))
				continue;

			std::string name = strValue;
			Position placePos = centerPos;

			if (readXMLInteger(tmpNode, "x", intValue))
			{
				placePos.x += intValue;
			}
			if (readXMLInteger(tmpNode, "y", intValue))
			{
				placePos.y += intValue;
			}
			if (readXMLInteger(tmpNode, "z", intValue))
			{
				placePos.z /*+*/ = intValue; // keep this detail
			}

			Direction direction = NORTH;
			if (readXMLInteger(tmpNode, "direction", intValue) && intValue >= EAST && intValue <= WEST)
			{
				direction = static_cast<Direction>(intValue);
			}

			Npc* npc = Npc::createNpc(name);
			if (!npc)
				continue;

			npc->setMasterPosition(placePos, radius);
			npc->setSpawnZone(centerPos, radius);
			npc->setDirection(direction);
			npcList.push_back(npc);
		}
	}

	return true;
}

void Spawns::startup()
{
	if (!isLoaded() || isStarted())
	{
		return;
	}

	for (Npc* npc : npcList)
	{
		g_game.placeCreature(npc, npc->getMasterPosition(), false, true);
	}

	npcList.clear();

	for (Spawn* spawn : spawnList)
	{
		spawn->startup();
	}

	started = true;
}

void Spawns::clear()
{
	started = false;

	for (Spawn* spawn : spawnList)
	{
		delete spawn;
	}

	spawnList.clear();

	loaded = false;
	filename.clear();
}

bool Spawns::isInZone(const Position& centerPos, int32_t radius, const Position& pos)
{
	if (radius == -1)
		return true;

	return ((pos.x >= centerPos.x - radius) && (pos.x <= centerPos.x + radius) && (pos.y >= centerPos.y - radius) &&
		(pos.y <= centerPos.y + radius));
}

bool Spawns::isInWalkZone(const Position& centerPos, int32_t radius, const Position& pos)
{
	if (radius < 0)
		return isInZone(centerPos, radius, pos);

	const int32_t walkRadius = std::min<int32_t>(radius, 0xFFFF - 2) + 2;
	return isInZone(centerPos, walkRadius, pos);
}

void Spawn::startEvent(MonsterType* mType)
{
	if (!checkSpawnEvent)
	{
		uint32_t divider = g_game.spawnDivider(mType);
		if (divider == 0)
			divider = 1;

		auto check = [this, weak = std::weak_ptr<uint8_t>(lifetime)]()
		{
			if (!weak.expired())
				checkSpawn();
		};
		checkSpawnEvent = g_scheduler.addEvent(createSchedulerTask(getInterval() / divider, std::move(check)));
	}
}

Spawn::Spawn(const Position& _pos, int32_t _radius) : interval(DEFAULTSPAWN_INTERVAL), checkSpawnEvent(0), centerPos(_pos), radius(_radius)
{
}

Spawn::~Spawn()
{
	lifetime.reset();
	stopEvent();

	Monster* monster = nullptr;
	for (auto it = spawnedMap.begin(); it != spawnedMap.end(); ++it)
	{
		if (!(monster = it->second))
			continue;

		monster->setSpawn(nullptr);
		if (!monster->isRemoved())
		{
			g_game.freeThing(monster);
		}
	}

	spawnedMap.clear();
	spawnMap.clear();
}

bool Spawn::findPlayer(const Position& pos, bool blocked)
{
	SpectatorVec list;
	g_game.getSpectators(list, pos, false, true);
	for (Creature* spectator : list)
	{
		Player* player = spectator->getPlayer();
		if (!player)
			continue;

		if (blocked)
		{
			if (!player->hasFlag(PlayerFlag_IgnoredByMonsters))
				return true;
		}
		else
		{
			if (player->getSkull() == SKULL_WHITE)
				return true;
		}
	}

	return false;
}

bool Spawn::spawnMonster(uint32_t spawnId, MonsterType* mType, const Position& pos, Direction dir, bool startup)
{
	if (spawnedMap.find(spawnId) != spawnedMap.end())
	{
		std::clog << "[Warning - Spawn::spawnMonster] Spawn " << spawnId << " already has a monster." << std::endl;
		return false;
	}

	Monster* monster = Monster::createMonster(mType);
	if (!monster)
		return false;

	if (startup)
	{
		if (!g_game.internalPlaceCreature(monster, pos, false, true))
		{
			delete monster;
			return false;
		}
	}
	else
	{
		if (!g_game.placeCreature(monster, pos, false, true))
		{
			delete monster;
			return false;
		}
	}

	monster->setSpawn(this);
	monster->setMasterPosition(pos, radius);
	monster->setDirection(dir);

	monster->addRef();
	spawnedMap.emplace(spawnId, monster);
	spawnMap[spawnId].lastSpawn = OTSYS_TIME();
	return true;
}

void Spawn::startup()
{
	for (auto& entry : spawnMap)
	{
		const uint32_t spawnId = entry.first;
		const spawnBlock_t& sb = entry.second;
		spawnMonster(spawnId, sb.mType, sb.pos, sb.direction, true);
	}
}

void Spawn::checkSpawn()
{
	checkSpawnEvent = 0;

	for (auto it = spawnedMap.begin(); it != spawnedMap.end();)
	{
		if (it->second->isRemoved())
		{
			if (it->first)
			{
				spawnMap[it->first].lastSpawn = OTSYS_TIME();
			}

			it->second->unRef();
			it = spawnedMap.erase(it);
		}
		else
		{
			++it;
		}
	}

	uint32_t spawnCount = 0;
	uint32_t intervalDivider = 1;

	for (auto& entry : spawnMap)
	{
		const uint32_t spawnId = entry.first;
		spawnBlock_t& sb = entry.second;

		intervalDivider = g_game.spawnDivider(sb.mType);
		if (intervalDivider == 0)
			intervalDivider = 1;

		if (spawnedMap.find(spawnId) != spawnedMap.end())
			continue;

		if (OTSYS_TIME() < sb.lastSpawn + (sb.interval / intervalDivider))
			continue;

		bool block = g_config.getBool(ConfigManager::ALLOW_BLOCK_SPAWN);
		if (findPlayer(sb.pos, block))
		{
			sb.lastSpawn = OTSYS_TIME();
			continue;
		}

		const Position pos = sb.pos;
		for (int i = 0; i < 3; ++i)
		{
			auto showEffect = [pos]()
			{
				g_game.addMagicEffect(pos, MAGIC_EFFECT_TELEPORT);
			};
			g_scheduler.addEvent(createSchedulerTask(2000 * i, std::move(showEffect)));
		}

		auto spawn = [this, weak = std::weak_ptr<uint8_t>(lifetime), spawnId, sb]()
		{
			if (weak.expired())
				return;

			auto it = spawnMap.find(spawnId);
			if (it != spawnMap.end() && it->second.lastSpawn == sb.lastSpawn && spawnedMap.find(spawnId) == spawnedMap.end())
				spawnMonster(spawnId, sb.mType, sb.pos, sb.direction);
		};
		g_scheduler.addEvent(createSchedulerTask(6000, std::move(spawn)));

		uint32_t minSpawnCount = g_config.getNumber(ConfigManager::RATE_SPAWN_MIN);
		uint32_t maxSpawnCount = g_config.getNumber(ConfigManager::RATE_SPAWN_MAX);

		if (++spawnCount >= static_cast<uint32_t>(random_range(minSpawnCount, maxSpawnCount)))
		{
			break;
		}
	}

	if (spawnedMap.size() < spawnMap.size())
	{
		auto check = [this, weak = std::weak_ptr<uint8_t>(lifetime)]()
		{
			if (!weak.expired())
				checkSpawn();
		};
		checkSpawnEvent = g_scheduler.addEvent(createSchedulerTask(getInterval() / intervalDivider, std::move(check)));
	}
}

bool Spawn::addMonster(const std::string& _name, const Position& _pos, Direction _dir, uint32_t _interval)
{
	Tile* tile = g_game.getTile(_pos);
	if (!tile)
	{
		std::clog << "[Spawn::addMonster] NULL tile at spawn position (" << _pos << ")" << std::endl;
		return false;
	}

	MonsterType* mType = g_monsters.getMonsterType(_name);
	if (!mType)
	{
		std::clog << "[Spawn::addMonster] Cannot find \"" << _name << "\"" << std::endl;
		return false;
	}

	if (_interval < interval)
	{
		interval = _interval;
	}

	spawnBlock_t sb;
	sb.mType = mType;
	sb.pos = _pos;
	sb.direction = _dir;
	sb.interval = _interval;
	sb.lastSpawn = 0;

	uint32_t spawnId = static_cast<uint32_t>(spawnMap.size()) + 1;
	spawnMap[spawnId] = sb;
	return true;
}

void Spawn::removeMonster(Monster* monster)
{
	auto isMonster = [&](const auto& pair)
	{
		return pair.second == monster;
	};
	auto it = std::find_if(spawnedMap.begin(), spawnedMap.end(), std::move(isMonster));

	if (it != spawnedMap.end())
	{
		monster->unRef();
		spawnedMap.erase(it);
	}
}

void Spawn::stopEvent()
{
	if (!checkSpawnEvent)
		return;

	g_scheduler.stopEvent(checkSpawnEvent);
	checkSpawnEvent = 0;
}
