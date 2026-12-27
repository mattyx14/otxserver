/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Lua script system: Core integration between C++ and Lua 5.1.5.
 * Provides initialization of the Lua state, registration of server functions,
 * and binding of gameplay logic (players, creatures, items, spells, actions).
 * Ensures safe stack handling, error propagation, and compatibility with legacy scripts.
 */

#include "otpch.h"
#include "luascript.h"
#include "scriptmanager.h"

#include <iostream>
#include <iomanip>
#include <limits>
#include <memory>
#include <mutex>
#include <asio.hpp>
#include <gmp.h>
#include <pugixml.hpp>
#ifdef _WIN32
#include <zlib.h>
#endif
#ifdef OTX_ENABLE_WINDOWS_GUI
#include <imgui.h>
#endif

#include "utils.h"
#include "platform.h"

#include "player.h"
#include "item.h"
#include "teleport.h"
#include "beds.h"

#include "town.h"
#include "house.h"
#include "housetile.h"

#include "database.h"
#include "databasemanager.h"
#include "networkmessage.h"
#include "dispatcher.h"
#include "iologindata.h"
#include "ioban.h"
#include "iomap.h"
#include "iomapserialize.h"

#include "monsters.h"
#include "movement.h"
#include "spells.h"
#include "talkaction.h"
#include "creatureevent.h"

#include "combat.h"
#include "condition.h"

#include "baseevents.h"
#include "raids.h"

#include "configmanager.h"
#include "vocation.h"
#include "gameservers.h"
#include "outfit.h"
#include "status.h"
#include "game.h"
#include "chat.h"
#include "tools.h"
#ifdef __ENABLE_SERVER_DIAGNOSTIC__
#include "connection.h"
#include "protocolgame.h"
#include "protocollogin.h"
#endif

#include <cerrno>
#include <climits>
#include <cmath>
#include <limits>

extern ConfigManager g_config;
extern Game g_game;
extern Chat g_chat;
extern Monsters g_monsters;
extern MoveEvents* g_moveEvents;
extern Spells* g_spells;
extern TalkActions* g_talkActions;
extern CreatureEvents* g_creatureEvents;

static bool luaTruncatedNumberInRange(lua_State* L, int index, double minimum, double maximum)
{
	if (!lua_isboolean(L, index) && !lua_isnumber(L, index))
		return false;
	const double value = lua_isboolean(L, index) ? lua_toboolean(L, index) : lua_tonumber(L, index);
	const double truncated = std::trunc(value);
	return std::isfinite(value) && truncated >= minimum && truncated <= maximum;
}

static bool luaIntegerInRange(lua_State* L, int index, double minimum, double maximum)
{
	if (lua_type(L, index) != LUA_TNUMBER)
		return false;

	const double value = lua_tonumber(L, index);
	return std::isfinite(value) && value >= minimum && value <= maximum && std::floor(value) == value;
}

static bool luaValidThingUid(lua_State* L, int index)
{
	return luaIntegerInRange(L, index, 0, std::numeric_limits<uint32_t>::max());
}

static bool luaNonNegativeInt64(lua_State* L, int index)
{
	if (lua_isinteger(L, index))
		return lua_tointeger(L, index) >= 0;
	if (lua_isboolean(L, index))
		return true;
	if (!lua_isnumber(L, index))
		return false;
	const double value = lua_tonumber(L, index);
	return std::isfinite(value) && value >= 0 && value < std::ldexp(1.0, 63);
}

static bool luaInt32Adjustment(lua_State* L, int index, int32_t minimum)
{
	if (lua_isboolean(L, index))
		return true;
	if (!lua_isnumber(L, index))
		return false;
	const double value = lua_tonumber(L, index);
	if (!std::isfinite(value))
		return false;
	const double truncated = std::trunc(value);
	return truncated >= minimum && truncated <= std::numeric_limits<int32_t>::max();
}

enum
{
	EVENT_ID_LOADING = 1,
	EVENT_ID_USER = 1000,
};

enum STR2INT_ERROR
{
	SUCCESS,
	OVERFLOWS,
	UNDERFLOWS,
	INCONVERTIBLE
};

static STR2INT_ERROR str2int64(int64_t& i, const char* s, int32_t base = 0) noexcept
{
	if (!s || *s == '\0')
		return INCONVERTIBLE;

	char* end = nullptr;
	errno = 0;
	const long long l = strtoll(s, &end, base);
	if ((errno == ERANGE && l == LLONG_MAX) || l > std::numeric_limits<int64_t>::max())
	{
		return OVERFLOWS;
	}

	if ((errno == ERANGE && l == LLONG_MIN) || l < std::numeric_limits<int64_t>::min())
	{
		return UNDERFLOWS;
	}

	if (end && *end != '\0')
	{
		return INCONVERTIBLE;
	}

	i = static_cast<int64_t>(l);
	return SUCCESS;
}

ScriptEnviroment::AreaMap ScriptEnviroment::m_areaMap;
uint32_t ScriptEnviroment::m_lastAreaId = 0;
ScriptEnviroment::CombatMap ScriptEnviroment::m_combatMap;
uint32_t ScriptEnviroment::m_lastCombatId = 0;
ScriptEnviroment::ConditionMap ScriptEnviroment::m_conditionMap;
uint32_t ScriptEnviroment::m_lastConditionId = 0;
ScriptEnviroment::ConditionMap ScriptEnviroment::m_tempConditionMap;
uint32_t ScriptEnviroment::m_lastTempConditionId = 0;

ScriptEnviroment::ThingMap ScriptEnviroment::m_globalMap;
ScriptEnviroment::TempItemListMap ScriptEnviroment::m_tempItems;
StorageMap ScriptEnviroment::m_storageMap;

ScriptEnviroment::ScriptEnviroment()
{
	m_lastUID = 70000;
	m_loaded = true;
	reset();
}

ScriptEnviroment::~ScriptEnviroment()
{
	// delete and clear combat objects
	for (auto& kv : m_combatMap)
	{
		delete kv.second;
	}

	m_combatMap.clear();
	CombatMap().swap(m_combatMap);

	// delete and clear area objects
	for (auto& kv : m_areaMap)
	{
		delete kv.second;
	}

	m_areaMap.clear();
	AreaMap().swap(m_areaMap);

	// delete and clear condition objects
	for (auto& kv : m_conditionMap)
	{
		delete kv.second;
	}

	m_conditionMap.clear();
	ConditionMap().swap(m_conditionMap);

	// delete and clear temp conditions
	for (auto& kv : m_tempConditionMap)
	{
		delete kv.second;
	}

	m_tempConditionMap.clear();
	ConditionMap().swap(m_tempConditionMap);

	// free temporary items (if any remain) and force release
	for (auto& kv : m_tempItems)
	{
		for (auto* it : kv.second)
		{
			if (it && it->getParent() == VirtualCylinder::virtualCylinder)
			{
				g_game.freeThing(it);
			}
		}
	}

	m_tempItems.clear();
	TempItemListMap().swap(m_tempItems);

	// free temp results (DBResultMap) and force release
	for (auto& kv : m_tempResults)
	{
		if (kv.second)
		{
			kv.second->free();
		}
	}

	m_tempResults.clear();
	DBResultMap().swap(m_tempResults);

	// clear global maps and storage
	m_globalMap.clear();
	ThingMap().swap(m_globalMap);

	m_storageMap.clear();
	StorageMap().swap(m_storageMap);

	// clear local caches
	m_localMap.clear();
	ThingMap().swap(m_localMap);

	// final reset to ensure consistent state
	reset();
}

void ScriptEnviroment::reset()
{
	m_scriptId = 0;
	m_callbackId = 0;
	m_event.clear();
	m_realPos = Position{};
	m_timerEvent = false;

	m_interface = nullptr;
	m_curNpc = nullptr;

	auto tempItems = m_tempItems.find(this);
	if (tempItems != m_tempItems.end())
	{
		for (auto* it : tempItems->second)
		{
			if (it && it->getParent() == VirtualCylinder::virtualCylinder)
			{
				g_game.freeThing(it);
			}
		}
		m_tempItems.erase(tempItems);
	}

	// free temp results and release memory
	for (auto& kv : m_tempResults)
	{
		if (kv.second)
		{
			kv.second->free();
		}
	}

	DBResultMap().swap(m_tempResults);

	for (uint32_t id : m_tempConditionIds)
	{
		auto it = m_tempConditionMap.find(id);
		if (it != m_tempConditionMap.end())
		{
			delete it->second;
			m_tempConditionMap.erase(it);
		}
	}
	m_tempConditionIds.clear();

	// clear local cache
	m_localMap.clear();
}

bool ScriptEnviroment::saveGameState()
{
	if (!g_config.getBool(ConfigManager::SAVE_GLOBAL_STORAGE))
	{
		return true;
	}

	Database* db = Database::getInstance();
	std::lock_guard<Database> lock(*db);
	if (db->isTransactionActive())
	{
		std::clog << "[Error - ScriptEnviroment::saveGameState] Cannot save global storage inside another transaction." << std::endl;
		return false;
	}
	DBTransaction transaction(db);
	if (!transaction.begin())
	{
		std::clog << "[Error - ScriptEnviroment::saveGameState] Cannot begin global storage transaction." << std::endl;
		return false;
	}
	std::ostringstream query;

	query << "DELETE FROM `global_storage` WHERE `world_id` = " << g_config.getNumber(ConfigManager::WORLD_ID) << ";";
	if (!db->query(query.str()))
	{
		return false;
	}

	DBInsert stmt(db);
	stmt.setQuery("INSERT INTO `global_storage` (`key`, `world_id`, `value`) VALUES ");
	for (const auto& kv : m_storageMap)
	{
		query.str("");
		// Pass escaped values without adding extra quotes.
		// DBInsert::addRow will format the row correctly.
		query << db->escapeString(kv.first) << "," << g_config.getNumber(ConfigManager::WORLD_ID) << "," << db->escapeString(kv.second);
		if (!stmt.addRow(query))
		{
			return false;
		}
	}

	if (!stmt.execute())
		return false;

	bool rolledBack = false;
	if (!transaction.commit(&rolledBack))
	{
		std::clog << "[Error - ScriptEnviroment::saveGameState] Commit outcome uncertain; rollback "
			<< (rolledBack ? "succeeded." : "failed.") << std::endl;
		return false;
	}
	return true;
}

bool ScriptEnviroment::loadGameState()
{
	Database* db = Database::getInstance();
	DBResult* result = nullptr;

	std::ostringstream query;
	query << "SELECT `key`, `value` FROM `global_storage` WHERE `world_id` = " << g_config.getNumber(ConfigManager::WORLD_ID) << ";";
	if ((result = db->storeQuery(query.str())))
	{
		do
		{
			m_storageMap[result->getDataString("key")] = result->getDataString("value");
		} while (result->next());

		result->free();
	}

	query.str("");
	return true;
}

bool ScriptEnviroment::setCallbackId(int32_t callbackId, LuaInterface* interface)
{
	if (!m_callbackId)
	{
		m_callbackId = callbackId;
		m_interface = interface;
		return true;
	}

	// nested callbacks are not allowed
	if (m_interface)
	{
		m_interface->errorEx("Nested callbacks!");
	}

	return false;
}

void ScriptEnviroment::getInfo(int32_t& scriptId, std::string& desc, LuaInterface*& interface, int32_t& callbackId, bool& timerEvent)
{
	scriptId = m_scriptId;
	desc = m_event;
	interface = m_interface;
	callbackId = m_callbackId;
	timerEvent = m_timerEvent;
}

void ScriptEnviroment::addUniqueThing(Thing* thing)
{
	if (!thing)
	{
		return;
	}

	Item* item = thing->getItem();
	if (!item || !item->getUniqueId())
	{
		return;
	}

	auto it = m_globalMap.find(item->getUniqueId());
	if (it != m_globalMap.end())
	{
		// existing entry found
		if (it->second != thing && item->getActionId() != 2000)
		{ // scripted quest system
			std::clog << "Duplicate uniqueId " << item->getUniqueId() << std::endl;
		}
	}
	else
	{
		m_globalMap[item->getUniqueId()] = thing;
	}
}

void ScriptEnviroment::removeUniqueThing(Thing* thing)
{
	if (!thing)
	{
		return;
	}

	Item* item = thing->getItem();
	if (!item || !item->getUniqueId())
	{
		return;
	}

	auto it = m_globalMap.find(item->getUniqueId());
	if (it != m_globalMap.end() && it->second == thing)
	{
		m_globalMap.erase(it);
	}
}

uint32_t ScriptEnviroment::addThing(Thing* thing)
{
	if (!thing || thing->isRemoved())
	{
		return 0;
	}

	// Fast-paths first: creature id or item unique id
	if (Creature* creature = thing->getCreature())
	{
		const uint32_t id = creature->getID();
		m_localMap[id] = thing;
		return id;
	}

	if (Item* item = thing->getItem())
	{
		const uint32_t tmp = item->getUniqueId();
		if (tmp)
		{
			m_localMap[tmp] = thing;
			return tmp;
		}
	}

	// Rare case: object without creature id or unique item id.
	// Try to find an existing mapping to avoid duplicates (linear scan only when necessary).
	for (const auto& kv : m_localMap)
	{
		if (kv.second == thing)
		{
			return kv.first;
		}
	}

	// allocate next uid (monotonic)
	while (m_localMap.find(m_lastUID) != m_localMap.end())
	{
		++m_lastUID;
	}

	m_localMap[m_lastUID] = thing;
	return m_lastUID;
}

void ScriptEnviroment::insertThing(uint32_t uid, Thing* thing)
{
	if (!thing)
		return;

	auto it = m_localMap.find(uid);
	if (it != m_localMap.end())
	{
		std::clog << "[Error - ScriptEnviroment::insertThing] Thing uid already taken" << std::endl;
	}
	else
	{
		m_localMap.emplace(uid, thing);
	}
}

Thing* ScriptEnviroment::getThingByUID(uint32_t uid)
{
	// check local map without creating entries
	auto itLocal = m_localMap.find(uid);
	if (itLocal != m_localMap.end())
	{
		Thing* tmp = itLocal->second;
		if (tmp && !tmp->isRemoved())
			return tmp;

		// stale entry: erase it
		m_localMap.erase(itLocal);
	}

	// check global map (unique items)
	auto itGlobal = m_globalMap.find(uid);
	if (itGlobal != m_globalMap.end())
	{
		Thing* tmp = itGlobal->second;
		if (tmp && !tmp->isRemoved())
			return tmp;

		// stale global entry: erase
		m_globalMap.erase(itGlobal);
	}

	// invalid range for creatures/players
	if (uid < PLAYER_ID_RANGE)
	{
		return nullptr;
	}

	// fallback to game lookup
	Thing* tmp = g_game.getCreatureByID(uid);
	if (!tmp || tmp->isRemoved())
	{
		return nullptr;
	}

	// cache locally for faster future lookups
	m_localMap[uid] = tmp;
	return tmp;
}

Item* ScriptEnviroment::getItemByUID(uint32_t uid)
{
	if (Thing* tmp = getThingByUID(uid))
	{
		if (Item* item = tmp->getItem())
		{
			return item;
		}
	}

	return nullptr;
}

Container* ScriptEnviroment::getContainerByUID(uint32_t uid)
{
	if (Item* tmp = getItemByUID(uid))
	{
		if (Container* container = tmp->getContainer())
		{
			return container;
		}
	}

	return nullptr;
}

Creature* ScriptEnviroment::getCreatureByUID(uint32_t uid)
{
	if (Thing* tmp = getThingByUID(uid))
	{
		if (Creature* creature = tmp->getCreature())
		{
			return creature;
		}
	}

	return nullptr;
}

Player* ScriptEnviroment::getPlayerByUID(uint32_t uid)
{
	if (Thing* tmp = getThingByUID(uid))
	{
		if (Creature* creature = tmp->getCreature())
		{
			if (Player* player = creature->getPlayer())
			{
				return player;
			}
		}
	}

	return nullptr;
}

void ScriptEnviroment::removeThing(uint32_t uid)
{
	auto it = m_localMap.find(uid);
	if (it != m_localMap.end())
	{
		m_localMap.erase(it);
	}

	it = m_globalMap.find(uid);
	if (it != m_globalMap.end())
	{
		m_globalMap.erase(it);
	}
}

uint32_t ScriptEnviroment::addCombatArea(CombatArea* area)
{
	const uint32_t newAreaId = ++m_lastAreaId;
	m_areaMap[newAreaId] = area;
	return newAreaId;
}

CombatArea* ScriptEnviroment::getCombatArea(uint32_t areaId)
{
	auto it = m_areaMap.find(areaId);
	if (it != m_areaMap.end())
	{
		return it->second;
	}

	return nullptr;
}

uint32_t ScriptEnviroment::addCombatObject(Combat* combat)
{
	const uint32_t newCombatId = ++m_lastCombatId;
	m_combatMap[newCombatId] = combat;
	return newCombatId;
}

Combat* ScriptEnviroment::getCombatObject(uint32_t combatId)
{
	auto it = m_combatMap.find(combatId);
	if (it != m_combatMap.end())
	{
		return it->second;
	}

	return nullptr;
}

uint32_t ScriptEnviroment::addConditionObject(Condition* condition)
{
	m_conditionMap[++m_lastConditionId] = condition;
	return m_lastConditionId;
}

uint32_t ScriptEnviroment::addTempConditionObject(Condition* condition)
{
	const uint32_t id = ++m_lastTempConditionId;
	m_tempConditionMap[id] = condition;
	m_tempConditionIds.push_back(id);
	return id;
}

Condition* ScriptEnviroment::getConditionObject(uint32_t conditionId, bool loaded)
{
	if (loaded)
	{
		auto it = m_conditionMap.find(conditionId);
		if (it != m_conditionMap.end())
		{
			return it->second;
		}
	}
	else
	{
		auto it = m_tempConditionMap.find(conditionId);
		if (it != m_tempConditionMap.end())
		{
			return it->second;
		}
	}

	return nullptr;
}

void ScriptEnviroment::addTempItem(ScriptEnviroment* env, Item* item)
{
	if (!env || !item)
		return;

	m_tempItems[env].push_back(item);
}

void ScriptEnviroment::removeTempItem(ScriptEnviroment* env, Item* item)
{
	auto entry = m_tempItems.find(env);
	if (entry == m_tempItems.end())
		return;

	auto& list = entry->second;
	auto it = std::find(list.begin(), list.end(), item);
	if (it != list.end())
	{
		list.erase(it);
	}
}

void ScriptEnviroment::removeTempItem(Item* item)
{
	for (auto& kv : m_tempItems)
	{
		auto& list = kv.second;
		auto it = std::find(list.begin(), list.end(), item);
		if (it != list.end())
		{
			list.erase(it);
		}
	}
}

uint32_t ScriptEnviroment::addResult(DBResult* res)
{
	// start from size as heuristic to reduce iterations in common cases
	uint32_t lastId = static_cast<uint32_t>(m_tempResults.size());
	while (m_tempResults.find(lastId) != m_tempResults.end())
	{
		++lastId;
	}

	m_tempResults[lastId] = res;
	return lastId;
}

bool ScriptEnviroment::removeResult(uint32_t id)
{
	auto it = m_tempResults.find(id);
	if (it == m_tempResults.end())
	{
		return false;
	}

	if (it->second)
	{
		it->second->free();
	}

	m_tempResults.erase(it);
	return true;
}

// Helper: escape string for safe Lua literal (keeps code local to this cpp)
static std::string escapeLuaString(const std::string& s)
{
	std::string out;
	out.reserve(s.size() + 8);
	for (char c : s)
	{
		switch (c)
		{
		case '\\':
			out += "\\\\";
			break;
		case '\"':
			out += "\\\"";
			break;
		case '\n':
			out += "\\n";
			break;
		case '\r':
			out += "\\r";
			break;
		case '\t':
			out += "\\t";
			break;
		default:
			out += c;
			break;
		}
	}

	return out;
}

DBResult* ScriptEnviroment::getResultByID(uint32_t id)
{
	auto it = m_tempResults.find(id);
	if (it != m_tempResults.end())
	{
		return it->second;
	}

	return nullptr;
}

bool ScriptEnviroment::getStorage(const std::string& key, std::string& value) const
{
	auto it = m_storageMap.find(key);
	if (it != m_storageMap.end())
	{
		value = it->second;
		return true;
	}

	value = "-1";
	return false;
}

void ScriptEnviroment::streamVariant(std::ostringstream& stream, const std::string& local, const LuaVariant& var)
{
	if (!local.empty())
	{
		stream << "local " << local << " = {" << std::endl;
	}

	stream << "type = " << var.type;
	switch (var.type)
	{
		case VARIANT_NUMBER:
			stream << "," << std::endl << "number = " << var.number;
			break;
		case VARIANT_STRING:
		{
			const std::string esc = escapeLuaString(var.text);
			stream << "," << std::endl << "string = \"" << esc << "\"";
			break;
		}
		case VARIANT_TARGETPOSITION:
		case VARIANT_POSITION:
			stream << "," << std::endl;
			streamPosition(stream, "pos", var.pos);
			break;
		case VARIANT_NONE:
		default:
			break;
	}

	if (!local.empty())
	{
		stream << std::endl << "}" << std::endl;
	}
}

void ScriptEnviroment::streamThing(std::ostringstream& stream, const std::string& local, Thing* thing, uint32_t id /* = 0 */)
{
	if (!local.empty())
	{
		stream << "local " << local << " = {" << std::endl;
	}

	if (thing && thing->getItem())
	{
		const Item* item = thing->getItem();
		if (!id)
		{
			id = addThing(thing);
		}

		stream << "uniqueid = " << id << "," << std::endl;
		stream << "uid = " << id << "," << std::endl;
		stream << "itemid = " << item->getID() << "," << std::endl;
		stream << "id = " << item->getID() << "," << std::endl;
		stream << "type = " << (item->hasSubType() ? item->getSubType() : 0) << "," << std::endl;
		stream << "actionid = " << item->getActionId() << "," << std::endl;
		stream << "aid = " << item->getActionId() << std::endl;
	}
	else if (thing && thing->getCreature())
	{
		const Creature* creature = thing->getCreature();
		if (!id)
		{
			id = creature->getID();
		}

		stream << "uniqueid = " << id << "," << std::endl;
		stream << "uid = " << id << "," << std::endl;
		stream << "itemid = 1," << std::endl;
		stream << "id = 1," << std::endl;

		if (creature->getPlayer())
		{
			stream << "type = 1," << std::endl;
		}
		else if (creature->getMonster())
		{
			stream << "type = 2," << std::endl;
		}
		else
		{
			stream << "type = 3," << std::endl;
		}

		if (const Player* player = creature->getPlayer())
		{
			stream << "actionid = " << player->getGUID() << "," << std::endl;
			stream << "aid = " << player->getGUID() << std::endl;
		}
		else
		{
			stream << "actionid = 0," << std::endl;
			stream << "aid = 0" << std::endl;
		}
	}
	else
	{
		stream << "uniqueid = 0," << std::endl;
		stream << "uid = 0," << std::endl;
		stream << "itemid = 0," << std::endl;
		stream << "id = 0," << std::endl;
		stream << "type = 0," << std::endl;
		stream << "aid = 0," << std::endl;
		stream << "actionid = 0" << std::endl;
	}

	if (!local.empty())
	{
		stream << "}" << std::endl;
	}
}

void ScriptEnviroment::streamPosition(std::ostringstream& stream, const std::string& local, const Position& position, uint32_t stackpos)
{
	if (!local.empty())
	{
		stream << "local " << local << " = {" << std::endl;
	}

	stream << "x = " << position.x << "," << std::endl;
	stream << "y = " << position.y << "," << std::endl;
	stream << "z = " << position.z << "," << std::endl;
	stream << "stackpos = " << stackpos << std::endl;

	if (!local.empty())
	{
		stream << "}" << std::endl;
	}
}

void ScriptEnviroment::streamOutfit(std::ostringstream& stream, const std::string& local, const Outfit_t& outfit)
{
	if (!local.empty())
	{
		stream << "local " << local << " = {" << std::endl;
	}

	stream << "lookType = " << outfit.lookType << "," << std::endl;
	stream << "lookTypeEx = " << outfit.lookTypeEx << "," << std::endl;
	stream << "lookHead = " << outfit.lookHead << "," << std::endl;
	stream << "lookBody = " << outfit.lookBody << "," << std::endl;
	stream << "lookLegs = " << outfit.lookLegs << "," << std::endl;
	stream << "lookFeet = " << outfit.lookFeet << "," << std::endl;
	stream << "lookAddons = " << outfit.lookAddons << std::endl;

	if (!local.empty())
	{
		stream << "}" << std::endl;
	}
}

static uint32_t clampItemCharges(const ItemType& itemType, uint32_t amount)
{
	if (itemType.charges && !itemType.stackable)
	{
		return std::min(amount, std::min(itemType.charges, 65535u));
	}

	return amount;
}

static bool luaItemCreationCountValid(lua_State* L, int index)
{
	if (lua_isboolean(L, index))
		return true;
	if (!lua_isnumber(L, index))
		return false;
	const double value = lua_tonumber(L, index);
	return std::isfinite(value) && value >= 0 && value <= std::numeric_limits<int32_t>::max();
}

std::string LuaInterface::getError(ErrorCode_t code)
{
	switch (code)
	{
		case LUA_ERROR_PLAYER_NOT_FOUND:
			return "Player not found";
		case LUA_ERROR_MONSTER_NOT_FOUND:
			return "Monster not found";
		case LUA_ERROR_NPC_NOT_FOUND:
			return "NPC not found";
		case LUA_ERROR_CREATURE_NOT_FOUND:
			return "Creature not found";
		case LUA_ERROR_ITEM_NOT_FOUND:
			return "Item not found";
		case LUA_ERROR_THING_NOT_FOUND:
			return "Thing not found";
		case LUA_ERROR_TILE_NOT_FOUND:
			return "Tile not found";
		case LUA_ERROR_HOUSE_NOT_FOUND:
			return "House not found";
		case LUA_ERROR_COMBAT_NOT_FOUND:
			return "Combat not found";
		case LUA_ERROR_CONDITION_NOT_FOUND:
			return "Condition not found";
		case LUA_ERROR_AREA_NOT_FOUND:
			return "Area not found";
		case LUA_ERROR_CONTAINER_NOT_FOUND:
			return "Container not found";
		case LUA_ERROR_VARIANT_NOT_FOUND:
			return "Variant not found";
		case LUA_ERROR_VARIANT_UNKNOWN:
			return "Unknown variant type";
		case LUA_ERROR_SPELL_NOT_FOUND:
			return "Spell not found";
		default:
			return "Invalid error code!";
	}
}

ScriptEnviroment LuaInterface::m_scriptEnv[21];
int32_t LuaInterface::m_scriptEnvIndex = -1;

LuaInterface::LuaInterface(const std::string& interfaceName)
	: m_luaState(nullptr), m_errors(true), m_lastTimer(1000), m_interfaceName(interfaceName)
{
}

LuaInterface::~LuaInterface()
{
	closeState();
}

bool LuaInterface::reInitState()
{
	closeState();
	return initState();
}

bool LuaInterface::loadBuffer(const std::string& text, Npc* npc /* = nullptr */)
{
	// loads buffer as a chunk at stack top
	const int32_t ret = luaL_loadbuffer(m_luaState, text.c_str(), text.length(), "LuaInterface::loadBuffer");
	if (ret)
	{
		m_lastError = popString(m_luaState);
		std::clog << "[Error - LuaInterface::loadBuffer] " << m_lastError << std::endl;
		return false;
	}

	// check that it is loaded as a function
	if (!lua_isfunction(m_luaState, -1))
	{
		lua_pop(m_luaState, 1);
		return false;
	}

	m_loadingFile = text;
	if (!reserveEnv())
	{
		lua_pop(m_luaState, 1);
		m_lastError = "Call stack overflow.";
		std::clog << "[Error - LuaInterface::loadBuffer] " << m_lastError << std::endl;
		return false;
	}

	ScriptEnviroment* env = getEnv();
	env->setScriptId(EVENT_ID_LOADING, this);
	env->setNpc(npc);

	// execute it
	const int32_t callRet = lua_pcall(m_luaState, 0, 0, 0);
	if (callRet)
	{
		error(nullptr, popString(m_luaState));
		releaseEnv();
		return false;
	}

	releaseEnv();
	return true;
}

bool LuaInterface::loadFile(const std::string& file, Npc* npc /* = nullptr */)
{
	// loads file as a chunk at stack top
	const int32_t ret = luaL_loadfile(m_luaState, file.c_str());
	if (ret)
	{
		m_lastError = popString(m_luaState);
		std::clog << "[Error - LuaInterface::loadFile] " << m_lastError << std::endl;
		return false;
	}

	// check that it is loaded as a function
	if (!lua_isfunction(m_luaState, -1))
	{
		lua_pop(m_luaState, 1);
		return false;
	}

	m_loadingFile = file;
	if (!reserveEnv())
	{
		lua_pop(m_luaState, 1);
		m_lastError = "Call stack overflow.";
		std::clog << "[Error - LuaInterface::loadFile] " << m_lastError << std::endl;
		return false;
	}

	ScriptEnviroment* env = getEnv();
	env->setScriptId(EVENT_ID_LOADING, this);
	env->setNpc(npc);

	// execute it
	const int32_t callRet = lua_pcall(m_luaState, 0, 0, 0);
	if (callRet)
	{
		error(nullptr, popString(m_luaState));
		releaseEnv();
		return false;
	}

	releaseEnv();
	return true;
}

bool LuaInterface::loadDirectory(std::string dir, bool recursively, bool loadSystems, Npc* npc /* = nullptr */)
{
	if (dir.empty())
	{
		return true;
	}

	// Ensure trailing slash
	if (dir.back() != '/')
	{
		dir += '/';
	}

	StringVec files;
	files.reserve(64);

	try
	{
		std::vector<otx::platform::DirectoryEntry> entries;
		if (!otx::platform::listDirectory(dir, entries))
		{
			return false;
		}

		for (const auto& entry : entries)
		{
			const std::string& filename = entry.name;

			// Skip system files (starting with "_") unless allowed
			if (!loadSystems && !filename.empty() && filename[0] == '_')
			{
				continue;
			}

			// Directory recurse if allowed
			if (entry.directory)
			{
				if (recursively)
				{
					if (!loadDirectory(dir + filename, recursively, loadSystems, npc))
					{
						return false;
					}
				}

				continue;
			}

			// Only accept .lua files
			if (filename.size() > 4 && filename.compare(filename.size() - 4, 4, ".lua") == 0)
			{
				files.push_back(filename);
			}
		}
	}
	catch (const std::exception& e)
	{
		std::clog << "[Error - LuaInterface::loadDirectory] " << e.what() << std::endl;
		return false;
	}

	// Sort alphabetically for deterministic load order
	std::sort(files.begin(), files.end());

	// Load each Lua file
	for (const auto& f : files)
	{
		if (!loadFile(dir + f, npc))
		{
			return false;
		}
	}

	return true;
}

int32_t LuaInterface::getEvent(const std::string& eventName)
{
	// get our events table
	lua_getfield(m_luaState, LUA_REGISTRYINDEX, "EVENTS");
	if (!lua_istable(m_luaState, -1))
	{
		lua_pop(m_luaState, 1);
		return -1;
	}

	// get current event function pointer (global)
	lua_getglobal(m_luaState, eventName.c_str());
	if (!lua_isfunction(m_luaState, -1))
	{
		lua_pop(m_luaState, 2); // pop function (or nil) and EVENTS table
		return -1;
	}

	// save in our events table
	lua_pushinteger(m_luaState, m_runningEvent);
	lua_pushvalue(m_luaState, -2); // copy function
	lua_rawset(m_luaState, -4);

	// pop the function and EVENTS table
	lua_pop(m_luaState, 2);

	// reset global value of this event
	lua_pushnil(m_luaState);
	lua_setglobal(m_luaState, eventName.c_str());

	m_cacheFiles[m_runningEvent] = m_loadingFile + ":" + eventName;
	++m_runningEvent;
	return m_runningEvent - 1;
}

std::string LuaInterface::getScript(int32_t scriptId)
{
	if (scriptId == EVENT_ID_LOADING)
	{
		return m_loadingFile;
	}

	auto it = m_cacheFiles.find(scriptId);
	if (it != m_cacheFiles.end())
	{
		return it->second;
	}

	return "(Unknown script file)";
}

void LuaInterface::error(const char* function, const std::string& desc)
{
	if (g_config.getBool(ConfigManager::SILENT_LUA))
	{
		return;
	}

	int32_t script, callback;
	bool timer;
	std::string event;

	LuaInterface* interface;
	getEnv()->getInfo(script, event, interface, callback, timer);
	if (interface)
	{
		if (!interface->m_errors)
		{
			return;
		}

		std::clog << std::endl << "[Error - " << interface->getName() << "] " << std::endl;
		if (callback)
		{
			std::clog << "In a callback: " << interface->getScript(callback) << std::endl;
		}

		if (timer)
		{
			std::clog << (callback ? "from" : "In") << " a timer event called from: " << std::endl;
		}

		std::clog << interface->getScript(script) << std::endl << "Description: ";
	}
	else
	{
		std::clog << std::endl << "[Lua Error] ";
	}

	std::clog << event << std::endl;
	if (function)
	{
		std::clog << "(" << function << ") ";
	}

	std::clog << desc << std::endl;
}

bool LuaInterface::pushFunction(int32_t function)
{
	lua_getfield(m_luaState, LUA_REGISTRYINDEX, "EVENTS");
	if (!lua_istable(m_luaState, -1))
	{
		lua_pop(m_luaState, 1);
		return false;
	}

	lua_pushinteger(m_luaState, function);
	lua_rawget(m_luaState, -2);

	// remove EVENTS table, leaving the function (or nil) on top
	lua_remove(m_luaState, -2);
	if (!lua_isfunction(m_luaState, -1))
	{
		lua_pop(m_luaState, 1);
		return false;
	}

	return true;
}

namespace
{
	void removeField(lua_State* L, const char* library, const char* name)
	{
		lua_getglobal(L, library);
		if (lua_istable(L, -1))
		{
			lua_pushnil(L);
			lua_setfield(L, -2, name);
		}

		lua_pop(L, 1);
	}
}

void LuaInterface::closeShellAccess(lua_State* L)
{
	removeField(L, "os", "execute");
	removeField(L, "os", "exit");
	removeField(L, "io", "popen");
	removeField(L, "package", "loadlib");

	lua_getglobal(L, "package");
	if (lua_istable(L, -1))
	{
		lua_pushliteral(L, "");
		lua_setfield(L, -2, "cpath");
		// Scripts could set cpath again, so drop the C and all-in-one searchers (entries 3 and 4,
		// package.searchers in Lua 5.2+, package.loaders in 5.1/LuaJIT); preload and Lua files stay.
		for (const char* searchers : {"searchers", "loaders"})
		{
			lua_getfield(L, -1, searchers);
			if (lua_istable(L, -1))
			{
				lua_rawgeti(L, -1, 4);
				const bool hasNativeSearchers = !lua_isnil(L, -1);
				lua_pop(L, 1);
				if (hasNativeSearchers)
				{
					lua_pushnil(L);
					lua_rawseti(L, -2, 4);
					lua_pushnil(L);
					lua_rawseti(L, -2, 3);
				}
			}

			lua_pop(L, 1);
		}
		// LuaJIT registers ffi in package.preload; ffi.C would reach every C function.
		for (const char* registry : {"preload", "loaded"})
		{
			lua_getfield(L, -1, registry);
			if (lua_istable(L, -1))
			{
				lua_pushnil(L);
				lua_setfield(L, -2, "ffi");
			}

			lua_pop(L, 1);
		}
	}

	lua_pop(L, 1);
}

bool LuaInterface::initState()
{
	m_luaState = luaL_newstate();
	if (!m_luaState)
	{
		return false;
	}

	m_stateLifetime = std::make_shared<bool>(true);
	luaL_openlibs(m_luaState);
	if (!g_config.getBool(ConfigManager::ALLOW_LUA_SHELL_ACCESS))
		closeShellAccess(m_luaState);
	else
	{
		static bool warned = false;
		if (!warned)
		{
			warned = true;
			std::clog << "[Warning - LuaInterface::initState] Lua scripts can start programs and load native code; set allowLuaShellAccess = false in config.lua to stop that" << std::endl;
		}
	}

	registerFunctions();
	const std::string path = getFilePath(FILE_TYPE_OTHER, "lib/");
	if (!fileExists(path) || !loadDirectory(path, false, true))
	{
		std::clog << "[Warning - LuaInterface::initState] Cannot load " << path << std::endl;
	}

	// create EVENTS table in registry
	lua_newtable(m_luaState);
	lua_setfield(m_luaState, LUA_REGISTRYINDEX, "EVENTS");
	m_runningEvent = EVENT_ID_USER;
	return true;
}

bool LuaInterface::closeState()
{
	if (m_stateLifetime)
		*m_stateLifetime = false;
	m_stateLifetime.reset();
	m_timerLifetime.reset();
	if (!m_luaState)
	{
		return false;
	}

	m_cacheFiles.clear();

	// Unref timer event functions and parameters safely
	for (auto& kv : m_timerEvents)
	{
		g_scheduler.stopEvent(kv.second.eventId);
		// parameters
		for (auto lt : kv.second.parameters)
		{
			if (lt != LUA_NOREF)
				luaL_unref(m_luaState, LUA_REGISTRYINDEX, lt);
		}

		kv.second.parameters.clear();

		// function
		if (kv.second.function != LUA_NOREF)
			luaL_unref(m_luaState, LUA_REGISTRYINDEX, kv.second.function);
	}

	m_timerEvents.clear();

	// Close Lua state
	lua_close(m_luaState);
	m_luaState = nullptr;
	return true;
}

void LuaInterface::executeTimer(uint32_t eventIndex)
{
	if (!m_luaState)
		return;

	auto it = m_timerEvents.find(eventIndex);
	if (it == m_timerEvents.end())
	{
		return;
	}

	if (it->second.npc && it->second.npcLifetime.expired())
	{
		std::clog << "[Warning - LuaInterface::executeTimer] NPC for timer " << eventIndex << " no longer exists." << std::endl;
		for (auto parameter : it->second.parameters)
		{
			if (parameter != LUA_NOREF)
				luaL_unref(m_luaState, LUA_REGISTRYINDEX, parameter);
		}

		if (it->second.function != LUA_NOREF)
			luaL_unref(m_luaState, LUA_REGISTRYINDEX, it->second.function);

		m_timerEvents.erase(it);
		return;
	}

	// push function
	if (it->second.function == LUA_NOREF)
	{
		for (auto parameter : it->second.parameters)
		{
			if (parameter != LUA_NOREF)
				luaL_unref(m_luaState, LUA_REGISTRYINDEX, parameter);
		}

		m_timerEvents.erase(it);
		return;
	}

	const std::weak_ptr<uint8_t> timerLifetime = m_timerLifetime;
	lua_rawgeti(m_luaState, LUA_REGISTRYINDEX, it->second.function);

	// push parameters (reverse order)
	for (auto rt = it->second.parameters.rbegin(); rt != it->second.parameters.rend(); ++rt)
	{
		if (*rt != LUA_NOREF)
			lua_rawgeti(m_luaState, LUA_REGISTRYINDEX, *rt);
		else
			lua_pushnil(m_luaState);
	}

	// call the function
	if (reserveEnv())
	{
		ScriptEnviroment* env = getEnv();
		env->setTimerEvent();
		env->setScriptId(it->second.scriptId, this);
		env->setNpc(it->second.npc);

		callFunction(static_cast<uint32_t>(it->second.parameters.size()));
		releaseEnv();
	}
	else
	{
		std::clog << "[Error - LuaInterface::executeTimer] Call stack overflow." << std::endl;
		lua_pop(m_luaState, static_cast<int>(it->second.parameters.size()) + 1);
	}

	if (timerLifetime.expired())
		return;

	it = m_timerEvents.find(eventIndex);
	if (it == m_timerEvents.end())
		return;

	// free resources (unref parameters and function)
	for (auto lt : it->second.parameters)
	{
		if (lt != LUA_NOREF)
			luaL_unref(m_luaState, LUA_REGISTRYINDEX, lt);
	}

	it->second.parameters.clear();

	if (it->second.function != LUA_NOREF)
		luaL_unref(m_luaState, LUA_REGISTRYINDEX, it->second.function);

	// erase timer entry
	m_timerEvents.erase(it);
}

int32_t LuaInterface::handleFunction(lua_State* L)
{
	lua_getglobal(L, "debug");
	if (!lua_istable(L, -1))
	{
		lua_pop(L, 1);
		return 1;
	}

	lua_getfield(L, -1, "traceback");
	if (!lua_isfunction(L, -1))
	{
		lua_pop(L, 2);
		return 1;
	}

	lua_pushvalue(L, 1);
	lua_pushinteger(L, 2);

	lua_call(L, 2, 1);
	return 1;
}

bool LuaInterface::callFunction(uint32_t params)
{
	int32_t scriptId, callback;
	bool timer;
	std::string event;
	LuaInterface* interface;
	const auto time_point = std::chrono::high_resolution_clock::now();
	getEnv()->getInfo(scriptId, event, interface, callback, timer);

	const int32_t size = lua_gettop(m_luaState);
	const int32_t handler = size - static_cast<int32_t>(params);
	// push error handler
	lua_pushcfunction(m_luaState, handleFunction);

	bool result = false;
	// move error handler to correct position
	lua_insert(m_luaState, handler);
	if (lua_pcall(m_luaState, params, 1, handler))
	{
		const std::string errorMessage = LuaInterface::popString(m_luaState);
		LuaInterface::error(nullptr, errorMessage);
	}
	else
	{
		result = static_cast<int32_t>(LuaInterface::popBoolean(m_luaState));
	}

	// remove error handler
	lua_remove(m_luaState, handler);
	// verify stack integrity
	if ((lua_gettop(m_luaState) + static_cast<int32_t>(params) + 1) != size)
	{
		LuaInterface::error(nullptr, "Stack size changed!");
	}

	const uint64_t ns =
		std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::high_resolution_clock::now() - time_point).count();
	auto it = m_cacheFiles.find(scriptId);
	if (it != m_cacheFiles.end())
	{
		g_stats.addLuaStats(new Stat(ns, it->second, ""));
	}
	else
	{
		g_stats.addLuaStats(new Stat(ns, "Unknown", ""));
	}

	return result;
}

void LuaInterface::dumpStack(lua_State* L /* = nullptr */)
{
	if (!L)
	{
		L = m_luaState;
	}

	const int32_t stack = lua_gettop(L);
	if (!stack)
	{
		return;
	}

	std::clog << "Stack size: " << stack << std::endl;
	for (int32_t i = 1; i <= stack; ++i)
	{
		std::clog << lua_typename(L, lua_type(L, -i)) << " " << lua_topointer(L, -i) << std::endl;
	}
}

void LuaInterface::pushVariant(lua_State* L, const LuaVariant& var)
{
	lua_newtable(L);
	setField(L, "type", var.type);
	switch (var.type)
	{
		case VARIANT_NUMBER:
			setField(L, "number", var.number);
			break;
		case VARIANT_STRING:
			setField(L, "string", var.text);
			break;
		case VARIANT_TARGETPOSITION:
		case VARIANT_POSITION:
			lua_pushstring(L, "pos");
			pushPosition(L, var.pos);
			pushTable(L);
			break;
		case VARIANT_NONE:
		default:
			break;
	}
}

void LuaInterface::pushThing(lua_State* L, Thing* thing, uint32_t id /* = 0 */, Recursive_t recursive /* = RECURSE_FIRST */)
{
	lua_newtable(L);
	ScriptEnviroment* env = getEnv();

	if (thing && thing->getItem())
	{
		const Item* item = thing->getItem();
		if (!id)
		{
			id = env->addThing(thing);
		}

		setField(L, "uniqueid", id);
		setField(L, "uid", id);
		setField(L, "itemid", item->getID());
		setField(L, "id", item->getID());
		setField(L, "type", item->hasSubType() ? item->getSubType() : 0);
		setField(L, "actionid", item->getActionId());
		setField(L, "aid", item->getActionId());

		if (recursive != RECURSE_NONE)
		{
			if (const Container* container = item->getContainer())
			{
				if (recursive == RECURSE_FIRST)
				{
					recursive = RECURSE_NONE;
				}

				auto it = container->getItems();
				createTable(L, "items");
				for (int32_t i = 1; it != container->getEnd(); ++it, ++i)
				{
					lua_pushinteger(L, i);
					pushThing(L, *it, env->addThing(*it), recursive);
					pushTable(L);
				}

				pushTable(L);
			}
		}
	}
	else if (thing && thing->getCreature())
	{
		const Creature* creature = thing->getCreature();
		if (!id)
		{
			id = creature->getID();
		}

		setField(L, "uniqueid", id);
		setField(L, "uid", id);
		setField(L, "itemid", 1);
		setField(L, "id", 1);

		if (creature->getPlayer())
		{
			setField(L, "type", 1);
		}
		else if (creature->getMonster())
		{
			setField(L, "type", 2);
		}
		else
		{
			setField(L, "type", 3);
		}

		if (const Player* player = creature->getPlayer())
		{
			setField(L, "actionid", player->getGUID());
			setField(L, "aid", player->getGUID());
		}
		else
		{
			setField(L, "actionid", 0);
			setField(L, "aid", 0);
		}
	}
	else
	{
		setField(L, "uid", 0);
		setField(L, "uniqueid", 0);
		setField(L, "itemid", 0);
		setField(L, "id", 0);
		setField(L, "type", 0);
		setField(L, "actionid", 0);
		setField(L, "aid", 0);
	}
}

void LuaInterface::pushPosition(lua_State* L, const Position& position, uint32_t stackpos)
{
	lua_newtable(L);
	setField(L, "x", static_cast<int32_t>(position.x));
	setField(L, "y", static_cast<int32_t>(position.y));
	setField(L, "z", static_cast<int32_t>(position.z));
	setField(L, "stackpos", static_cast<int32_t>(stackpos));
}

void LuaInterface::pushOutfit(lua_State* L, const Outfit_t& outfit)
{
	lua_newtable(L);
	setField(L, "lookType", static_cast<int32_t>(outfit.lookType));
	setField(L, "lookTypeEx", static_cast<int32_t>(outfit.lookTypeEx));
	setField(L, "lookHead", static_cast<int32_t>(outfit.lookHead));
	setField(L, "lookBody", static_cast<int32_t>(outfit.lookBody));
	setField(L, "lookLegs", static_cast<int32_t>(outfit.lookLegs));
	setField(L, "lookFeet", static_cast<int32_t>(outfit.lookFeet));
	setField(L, "lookAddons", static_cast<int32_t>(outfit.lookAddons));
}

void LuaInterface::pushCallback(lua_State* L, int32_t callback)
{
	if (callback == LUA_NOREF)
	{
		lua_pushnil(L);
	}
	else
	{
		lua_rawgeti(L, LUA_REGISTRYINDEX, callback);
	}
}

LuaVariant LuaInterface::popVariant(lua_State* L)
{
	LuaVariant var;
	var.type = VARIANT_NONE;

	if (!lua_istable(L, -1))
	{
		lua_pop(L, 1);
		return var;
	}

	var.type = static_cast<LuaVariantType_t>(getField(L, "type"));
	switch (var.type)
	{
		case VARIANT_NUMBER:
			var.number = static_cast<int32_t>(getFieldUnsigned(L, "number"));
			break;
		case VARIANT_STRING:
			var.text = getFieldString(L, "string");
			break;
		case VARIANT_POSITION:
		case VARIANT_TARGETPOSITION:
		{
			lua_pushstring(L, "pos");
			lua_gettable(L, -2);
			popPosition(L, var.pos);
			break;
		}
		default:
			var.type = VARIANT_NONE;
			break;
	}

	lua_pop(L, 1); // pop variant table
	return var;
}

void LuaInterface::popPosition(lua_State* L, PositionEx& position)
{
	if (!lua_istable(L, -1))
	{
		position = PositionEx{};
		lua_pop(L, 1);
		return;
	}

	position.x = static_cast<int>(getField(L, "x"));
	position.y = static_cast<int>(getField(L, "y"));
	position.z = static_cast<int>(getField(L, "z"));
	position.stackpos = static_cast<int>(getField(L, "stackpos"));

	lua_pop(L, 1); // table
}

void LuaInterface::popPosition(lua_State* L, Position& position, uint32_t& stackpos)
{
	if (!lua_istable(L, -1))
	{
		position = Position{};
		stackpos = 0;
		lua_pop(L, 1);
		return;
	}

	position.x = static_cast<int>(getField(L, "x"));
	position.y = static_cast<int>(getField(L, "y"));
	position.z = static_cast<int>(getField(L, "z"));
	stackpos = static_cast<uint32_t>(getField(L, "stackpos"));

	lua_pop(L, 1); // table
}

// Helpers: use top of stack (-1) consistently and validate types
bool LuaInterface::popBoolean(lua_State* L)
{
	const bool v = (lua_isboolean(L, -1) ? lua_toboolean(L, -1) != 0 : (lua_isnumber(L, -1) ? lua_tointeger(L, -1) != 0 : false));
	lua_pop(L, 1);
	return v;
}

int64_t LuaInterface::popNumber(lua_State* L)
{
	int64_t result = 0;
	if (lua_isboolean(L, -1))
	{
		result = static_cast<int64_t>(lua_toboolean(L, -1));
	}
	else if (lua_isinteger(L, -1))
	{
		result = static_cast<int64_t>(lua_tointeger(L, -1));
	}
	else if (lua_isnumber(L, -1))
	{
		result = static_cast<int64_t>(lua_tonumber(L, -1));
	}

	lua_pop(L, 1);
	return result;
}

double LuaInterface::popFloatNumber(lua_State* L)
{
	double v = 0.0;
	if (lua_isnumber(L, -1))
	{
		v = lua_tonumber(L, -1);
	}
	else if (lua_isboolean(L, -1))
	{
		v = lua_toboolean(L, -1) ? 1.0 : 0.0;
	}

	lua_pop(L, 1);
	return v;
}

std::string LuaInterface::popString(lua_State* L)
{
	std::string out;
	if (lua_isstring(L, -1) || lua_isnumber(L, -1))
	{
		const char* str = lua_tostring(L, -1);
		if (str && *str != '\0')
		{
			out = str;
		}
	}

	lua_pop(L, 1);
	return out;
}

int32_t LuaInterface::popCallback(lua_State* L)
{
	// Assumes the value to reference is on top of the stack.
	if (lua_isnil(L, -1))
	{
		lua_pop(L, 1);
		return LUA_NOREF;
	}

	return luaL_ref(L, LUA_REGISTRYINDEX);
}

Outfit_t LuaInterface::popOutfit(lua_State* L)
{
	Outfit_t outfit{};
	if (!lua_istable(L, -1))
	{
		lua_pop(L, 1);
		return outfit;
	}

	outfit.lookAddons = static_cast<int16_t>(getField(L, "lookAddons"));
	outfit.lookFeet = static_cast<int16_t>(getField(L, "lookFeet"));
	outfit.lookLegs = static_cast<int16_t>(getField(L, "lookLegs"));
	outfit.lookBody = static_cast<int16_t>(getField(L, "lookBody"));
	outfit.lookHead = static_cast<int16_t>(getField(L, "lookHead"));
	outfit.lookTypeEx = static_cast<int16_t>(getField(L, "lookTypeEx"));
	outfit.lookType = static_cast<int16_t>(getField(L, "lookType"));

	lua_pop(L, 1); // table
	return outfit;
}

void LuaInterface::setField(lua_State* L, const char* index, int32_t val)
{
	lua_pushstring(L, index);
	lua_pushinteger(L, val);
	pushTable(L);
}

void LuaInterface::setField(lua_State* L, const char* index, const std::string& val)
{
	lua_pushstring(L, index);
	lua_pushstring(L, val.c_str());
	pushTable(L);
}

void LuaInterface::setFieldBool(lua_State* L, const char* index, bool val)
{
	lua_pushstring(L, index);
	lua_pushboolean(L, val);
	pushTable(L);
}

void LuaInterface::setFieldFloat(lua_State* L, const char* index, double val)
{
	lua_pushstring(L, index);
	lua_pushnumber(L, val);
	pushTable(L);
}

void LuaInterface::createTable(lua_State* L, const char* index)
{
	lua_pushstring(L, index);
	lua_newtable(L);
}

void LuaInterface::createTable(lua_State* L, const char* index, int32_t narr, int32_t nrec)
{
	lua_pushstring(L, index);
	lua_createtable(L, narr, nrec);
}

void LuaInterface::createTable(lua_State* L, int32_t index)
{
	lua_pushinteger(L, index);
	lua_newtable(L);
}

void LuaInterface::createTable(lua_State* L, int32_t index, int32_t narr, int32_t nrec)
{
	lua_pushinteger(L, index);
	lua_createtable(L, narr, nrec);
}

void LuaInterface::pushTable(lua_State* L)
{
	// assumes key is below the new value and table is below the key
	lua_settable(L, -3);
}

int64_t LuaInterface::getField(lua_State* L, const char* key)
{
	if (!lua_istable(L, -1))
		return 0;

	lua_pushstring(L, key);
	lua_gettable(L, -2); // get table[key]

	int64_t result = 0;
	if (lua_isinteger(L, -1))
		result = static_cast<int64_t>(lua_tointeger(L, -1));
	else if (lua_isnumber(L, -1))
		result = static_cast<int64_t>(lua_tonumber(L, -1));
	else if (lua_isboolean(L, -1))
		result = lua_toboolean(L, -1) ? 1 : 0;

	lua_pop(L, 1); // remove value
	return result;
}

uint64_t LuaInterface::getFieldUnsigned(lua_State* L, const char* key)
{
	if (!lua_istable(L, -1))
		return 0;

	lua_pushstring(L, key);
	lua_gettable(L, -2); // get table[key]

	uint64_t result = 0;
	if (lua_isinteger(L, -1))
		result = static_cast<uint64_t>(lua_tointeger(L, -1));
	else if (lua_isnumber(L, -1))
		result = static_cast<uint64_t>(lua_tonumber(L, -1));
	else if (lua_isboolean(L, -1))
		result = lua_toboolean(L, -1) ? 1 : 0;

	lua_pop(L, 1); // remove value
	return result;
}

bool LuaInterface::getFieldBool(lua_State* L, const char* key)
{
	if (!lua_istable(L, -1))
		return false;

	lua_pushstring(L, key);
	lua_gettable(L, -2); // get table[key]

	bool result = (lua_toboolean(L, -1) != 0);
	lua_pop(L, 1); // remove value
	return result;
}

std::string LuaInterface::getFieldString(lua_State* L, const char* key)
{
	if (!lua_istable(L, -1))
		return std::string();

	lua_pushstring(L, key);
	lua_gettable(L, -2); // get table[key]

	const char* str = lua_tostring(L, -1);
	std::string result = str ? str : std::string();
	lua_pop(L, 1); // remove value
	return result;
}

std::string LuaInterface::getGlobalString(lua_State* L, const std::string& identifier, const std::string& def /* = "" */)
{
	lua_getglobal(L, identifier.c_str());
	// accept both string and number (numbers can be converted to string)
	if (!lua_isstring(L, -1) && !lua_isnumber(L, -1))
	{
		lua_pop(L, 1);
		return def;
	}

	size_t len = 0;
	const char* str = lua_tolstring(L, -1, &len);
	std::string ret;
	if (str && len > 0)
	{
		ret.assign(str, len);
	}

	lua_pop(L, 1);
	return ret;
}

bool LuaInterface::getGlobalBool(lua_State* L, const std::string& identifier, bool def /* = false */)
{
	lua_getglobal(L, identifier.c_str());
	// If it's a boolean, return it directly
	if (lua_isboolean(L, -1))
	{
		const bool val = (lua_toboolean(L, -1) != 0);
		lua_pop(L, 1);
		return val;
	}

	// Not a boolean: pop and fallback to string-based parsing (keeps legacy behavior)
	lua_pop(L, 1);
	return booleanString(LuaInterface::getGlobalString(L, identifier, def ? "yes" : "no"));
}

int64_t LuaInterface::getGlobalNumber(lua_State* L, const std::string& identifier, const int64_t def /* = 0 */)
{
	const double value = LuaInterface::getGlobalDouble(L, identifier, static_cast<double>(def));
	if (!std::isfinite(value) || value < -9223372036854775808.0 || value >= 9223372036854775808.0)
		return def;

	return static_cast<int64_t>(value);
}

double LuaInterface::getGlobalDouble(lua_State* L, const std::string& identifier, const double def /* = 0 */)
{
	lua_getglobal(L, identifier.c_str());
	if (!lua_isnumber(L, -1))
	{
		lua_pop(L, 1);
		return def;
	}

	const double val = lua_tonumber(L, -1);
	lua_pop(L, 1);
	return std::isfinite(val) ? val : def;
}

void LuaInterface::getValue(const std::string& key, lua_State* L, lua_State* _L)
{
	lua_getglobal(L, key.c_str());
	moveValue(L, _L);
}

void LuaInterface::moveValue(lua_State* from, lua_State* to)
{
	// Ensure there's a value on top of 'from'
	const int type = lua_type(from, -1);
	switch (type)
	{
		case LUA_TNIL:
			lua_pushnil(to);
			break;
		case LUA_TBOOLEAN:
			lua_pushboolean(to, lua_toboolean(from, -1));
			break;
		case LUA_TNUMBER:
			if (lua_isinteger(from, -1))
				lua_pushinteger(to, lua_tointeger(from, -1));
			else
				lua_pushnumber(to, lua_tonumber(from, -1));
			break;
		case LUA_TSTRING:
		{
			size_t len;
			const char* str = lua_tolstring(from, -1, &len);
			lua_pushlstring(to, str ? str : "", str ? len : 0);
			break;
		}
		case LUA_TTABLE:
		{
			// Create a new table in the destination
			lua_newtable(to);

			// Use absolute index for the source table to avoid stack confusion
			const int tableIndex = lua_gettop(from);

			// iterate source table
			lua_pushnil(from); // first key
			while (lua_next(from, tableIndex) != 0)
			{
				// stack on 'from': ... table key value

				// Move value to 'to' (this pops the value from 'from')
				moveValue(from, to); // now 'from' has ... table key

				// Copy key on 'from' and move it to 'to'
				lua_pushvalue(from, -1); // copy key
				moveValue(from, to);     // pops the copied key

				// Now on 'to' we have: ... table key value (value is below key)
				// We need key above value for pushTable (which does lua_settable(L, -3))
				lua_insert(to, -2); // swap so key is above value

				// set table[key] = value
				pushTable(to);
				// after pushTable, the key and value are popped and table remains
			}
			// when lua_next returns 0, the last key is popped, leaving the table at tableIndex
			break;
		}
		default:
			// unsupported types (function, userdata, thread) - push nil to keep behavior safe
			lua_pushnil(to);
			break;
	}

	// pop the original value from 'from' stack
	lua_pop(from, 1);
}

void LuaInterface::registerFunctions()
{
	lua_newtable(m_luaState);
	lua_pushstring(m_luaState, STORAGE_SPELL_DISPLAY);
	lua_setfield(m_luaState, -2, "SPELL_DISPLAY");
	lua_pushstring(m_luaState, STORAGE_HELP_MUTE);
	lua_setfield(m_luaState, -2, "HELP_MUTE");
	lua_pushstring(m_luaState, STORAGE_MAGIC_WALL_DISPLAY);
	lua_setfield(m_luaState, -2, "MAGIC_WALL_DISPLAY");
	lua_pushstring(m_luaState, STORAGE_DODGE);
	lua_setfield(m_luaState, -2, "DODGE");
	lua_pushstring(m_luaState, STORAGE_HEALTH_DISPLAY);
	lua_setfield(m_luaState, -2, "HEALTH_DISPLAY");
	lua_setglobal(m_luaState, "SERVER_SYSTEM_STORAGE_KEYS");

	// example(...)
	// lua_register(L, "name", C_function);

	// getCreatureHealth(cid)
	lua_register(m_luaState, "getCreatureHealth", LuaInterface::luaGetCreatureHealth);

	// getCreatureMaxHealth(cid[, ignoreModifiers = false])
	lua_register(m_luaState, "getCreatureMaxHealth", LuaInterface::luaGetCreatureMaxHealth);

	// existMonsterByName(name)
	lua_register(m_luaState, "existMonsterByName", LuaInterface::luaExistMonsterByName);

	// getCreatureMana(cid)
	lua_register(m_luaState, "getCreatureMana", LuaInterface::luaGetCreatureMana);

	// getCreatureMaxMana(cid[, ignoreModifiers = false])
	lua_register(m_luaState, "getCreatureMaxMana", LuaInterface::luaGetCreatureMaxMana);

	// getCreatureHideHealth(cid)
	lua_register(m_luaState, "getCreatureHideHealth", LuaInterface::luaGetCreatureHideHealth);

	// doCreatureSetHideHealth(cid, hide)
	lua_register(m_luaState, "doCreatureSetHideHealth", LuaInterface::luaDoCreatureSetHideHealth);

	// getCreatureSpeakType(cid)
	lua_register(m_luaState, "getCreatureSpeakType", LuaInterface::luaGetCreatureSpeakType);

	// doCreatureSetSpeakType(cid, type)
	lua_register(m_luaState, "doCreatureSetSpeakType", LuaInterface::luaDoCreatureSetSpeakType);
	lua_register(m_luaState, "doCreatureSetSpeakTypeRaw", LuaInterface::luaDoCreatureSetSpeakTypeRaw);

	// getCreatureLookDirection(cid)
	lua_register(m_luaState, "getCreatureLookDirection", LuaInterface::luaGetCreatureLookDirection);

	// getPlayerLevel(cid)
	lua_register(m_luaState, "getPlayerLevel", LuaInterface::luaGetPlayerLevel);

	// getPlayerExperience(cid)
	lua_register(m_luaState, "getPlayerExperience", LuaInterface::luaGetPlayerExperience);

	// getPlayerMagLevel(cid[, ignoreModifiers = false])
	lua_register(m_luaState, "getPlayerMagLevel", LuaInterface::luaGetPlayerMagLevel);

	// getPlayerSpentMana(cid)
	lua_register(m_luaState, "getPlayerSpentMana", LuaInterface::luaGetPlayerSpentMana);

	// getPlayerFood(cid)
	lua_register(m_luaState, "getPlayerFood", LuaInterface::luaGetPlayerFood);

	// getPlayerAccess(cid)
	lua_register(m_luaState, "getPlayerAccess", LuaInterface::luaGetPlayerAccess);

	// getPlayerGhostAccess(cid)
	lua_register(m_luaState, "getPlayerGhostAccess", LuaInterface::luaGetPlayerGhostAccess);

	// getPlayerSkillLevel(cid, skill[, ignoreModifiers = false])
	lua_register(m_luaState, "getPlayerSkillLevel", LuaInterface::luaGetPlayerSkillLevel);

	// getPlayerSkillTries(cid, skill)
	lua_register(m_luaState, "getPlayerSkillTries", LuaInterface::luaGetPlayerSkillTries);

	// doPlayerSetOfflineTrainingSkill(cid, skill)
	lua_register(m_luaState, "doPlayerSetOfflineTrainingSkill", LuaInterface::luaDoPlayerSetOfflineTrainingSkill);

	// getPlayerTown(cid)
	lua_register(m_luaState, "getPlayerTown", LuaInterface::luaGetPlayerTown);

	// getPlayerVocation(cid)
	lua_register(m_luaState, "getPlayerVocation", LuaInterface::luaGetPlayerVocation);

	// getPlayerIp(cid)
	lua_register(m_luaState, "getPlayerIp", LuaInterface::luaGetPlayerIp);

	// getPlayerRequiredMana(cid, magicLevel)
	lua_register(m_luaState, "getPlayerRequiredMana", LuaInterface::luaGetPlayerRequiredMana);

	// getPlayerRequiredSkillTries(cid, skillId, skillLevel)
	lua_register(m_luaState, "getPlayerRequiredSkillTries", LuaInterface::luaGetPlayerRequiredSkillTries);

	// getPlayerItemCount(cid, itemid[, subType = -1])
	lua_register(m_luaState, "getPlayerItemCount", LuaInterface::luaGetPlayerItemCount);

	// getPlayerMoney(cid)
	lua_register(m_luaState, "getPlayerMoney", LuaInterface::luaGetPlayerMoney);

	// getPlayerSoul(cid[, ignoreModifiers = false])
	lua_register(m_luaState, "getPlayerSoul", LuaInterface::luaGetPlayerSoul);

	// getPlayerFreeCap(cid)
	lua_register(m_luaState, "getPlayerFreeCap", LuaInterface::luaGetPlayerFreeCap);

	// getPlayerLight(cid)
	lua_register(m_luaState, "getPlayerLight", LuaInterface::luaGetPlayerLight);

	// getPlayerSlotItem(cid, slot)
	lua_register(m_luaState, "getPlayerSlotItem", LuaInterface::luaGetPlayerSlotItem);

	// getPlayerWeapon(cid[, ignoreAmmo = false])
	lua_register(m_luaState, "getPlayerWeapon", LuaInterface::luaGetPlayerWeapon);

	// getPlayerItemById(cid, deepSearch, itemId[, subType = -1])
	lua_register(m_luaState, "getPlayerItemById", LuaInterface::luaGetPlayerItemById);

	// getPlayerDepotItems(cid, depotid)
	lua_register(m_luaState, "getPlayerDepotItems", LuaInterface::luaGetPlayerDepotItems);

	// getPlayerDepotSummary(cid)
	lua_register(m_luaState, "getPlayerDepotSummary", LuaInterface::luaGetPlayerDepotSummary);
	lua_register(m_luaState, "getFacingVisibleItem", LuaInterface::luaGetFacingVisibleItem);
	lua_register(m_luaState, "getFacingVisibleCreature", LuaInterface::luaGetFacingVisibleCreature);
	lua_register(m_luaState, "getFacingVisibleThing", LuaInterface::luaGetFacingVisibleThing);
	lua_register(m_luaState, "refreshTile", LuaInterface::luaRefreshTile);
	lua_register(m_luaState, "getPlayerAutoLootState", LuaInterface::luaGetPlayerAutoLootState);
	lua_register(m_luaState, "configurePlayerAutoLoot", LuaInterface::luaConfigurePlayerAutoLoot);
	lua_register(m_luaState, "changePlayerAutoLootItem", LuaInterface::luaChangePlayerAutoLootItem);

	// getPlayerGuildId(cid)
	lua_register(m_luaState, "getPlayerGuildId", LuaInterface::luaGetPlayerGuildId);

	// getPlayerGuildName(cid)
	lua_register(m_luaState, "getPlayerGuildName", LuaInterface::luaGetPlayerGuildName);

	// getPlayerGuildRankId(cid)
	lua_register(m_luaState, "getPlayerGuildRankId", LuaInterface::luaGetPlayerGuildRankId);

	// getPlayerGuildRank(cid)
	lua_register(m_luaState, "getPlayerGuildRank", LuaInterface::luaGetPlayerGuildRank);

	// getPlayerGuildNick(cid)
	lua_register(m_luaState, "getPlayerGuildNick", LuaInterface::luaGetPlayerGuildNick);

	// getPlayerGuildLevel(cid)
	lua_register(m_luaState, "getPlayerGuildLevel", LuaInterface::luaGetPlayerGuildLevel);

	// getPlayerGUID(cid)
	lua_register(m_luaState, "getPlayerGUID", LuaInterface::luaGetPlayerGUID);

	// getPlayerNameDescription(cid)
	lua_register(m_luaState, "getPlayerNameDescription", LuaInterface::luaGetPlayerNameDescription);

	// doPlayerSetNameDescription(cid, desc)
	lua_register(m_luaState, "doPlayerSetNameDescription", LuaInterface::luaDoPlayerSetNameDescription);

	// getPlayerSpecialDescription(cid)
	lua_register(m_luaState, "getPlayerSpecialDescription", LuaInterface::luaGetPlayerSpecialDescription);

	// doPlayerSetSpecialDescription(cid, desc)
	lua_register(m_luaState, "doPlayerSetSpecialDescription", LuaInterface::luaDoPlayerSetSpecialDescription);

	// getPlayerAccountId(cid)
	lua_register(m_luaState, "getPlayerAccountId", LuaInterface::luaGetPlayerAccountId);

	// getPlayerAccount(cid)
	lua_register(m_luaState, "getPlayerAccount", LuaInterface::luaGetPlayerAccount);

	// getPlayerFlagValue(cid, flag)
	lua_register(m_luaState, "getPlayerFlagValue", LuaInterface::luaGetPlayerFlagValue);

	// getPlayerCustomFlagValue(cid, flag)
	lua_register(m_luaState, "getPlayerCustomFlagValue", LuaInterface::luaGetPlayerCustomFlagValue);

	// getPlayerPromotionLevel(cid)
	lua_register(m_luaState, "getPlayerPromotionLevel", LuaInterface::luaGetPlayerPromotionLevel);

	// doPlayerSetPromotionLevel(cid, level)
	lua_register(m_luaState, "doPlayerSetPromotionLevel", LuaInterface::luaDoPlayerSetPromotionLevel);

	// getPlayerGroupId(cid)
	lua_register(m_luaState, "getPlayerGroupId", LuaInterface::luaGetPlayerGroupId);

	// doPlayerSetGroupId(cid, newGroupId)
	lua_register(m_luaState, "doPlayerSetGroupId", LuaInterface::luaDoPlayerSetGroupId);
	lua_register(m_luaState, "doPlayerSetGroupIdRaw", LuaInterface::luaDoPlayerSetGroupIdRaw);

	// doPlayerSendOutfitWindow(cid)
	lua_register(m_luaState, "doPlayerSendOutfitWindow", LuaInterface::luaDoPlayerSendOutfitWindow);

	// doPlayerLearnInstantSpell(cid, name)
	lua_register(m_luaState, "doPlayerLearnInstantSpell", LuaInterface::luaDoPlayerLearnInstantSpell);

	// doPlayerUnlearnInstantSpell(cid, name)
	lua_register(m_luaState, "doPlayerUnlearnInstantSpell", LuaInterface::luaDoPlayerUnlearnInstantSpell);

	// getPlayerLearnedInstantSpell(cid, name)
	lua_register(m_luaState, "getPlayerLearnedInstantSpell", LuaInterface::luaGetPlayerLearnedInstantSpell);

	// getPlayerInstantSpellCount(cid)
	lua_register(m_luaState, "getPlayerInstantSpellCount", LuaInterface::luaGetPlayerInstantSpellCount);

	// getPlayerInstantSpellInfo(cid, index)
	lua_register(m_luaState, "getPlayerInstantSpellInfo", LuaInterface::luaGetPlayerInstantSpellInfo);

	// getPlayerVocationSpells(cid)
	lua_register(m_luaState, "getPlayerVocationSpells", LuaInterface::luaGetPlayerVocationSpells);

	// getInstantSpellInfo(cid, name)
	lua_register(m_luaState, "getInstantSpellInfo", LuaInterface::luaGetInstantSpellInfo);

	// doCreatureCastSpell(uid, spell)
	lua_register(m_luaState, "doCreatureCastSpell", LuaInterface::luaDoCreatureCastSpell);

	// getCreatureStorageList(cid)
	lua_register(m_luaState, "getCreatureStorageList", LuaInterface::luaGetCreatureStorageList);

	// getCreatureStorage(uid, key)
	lua_register(m_luaState, "getCreatureStorage", LuaInterface::luaGetCreatureStorage);

	// doCreatureSetStorage(uid, key, value)
	lua_register(m_luaState, "doCreatureSetStorage", LuaInterface::luaDoCreatureSetStorage);
	lua_register(m_luaState, "doCreatureSetStorageText", LuaInterface::luaDoCreatureSetStorageText);

	// getPlayerSpectators(cid)
	lua_register(m_luaState, "getPlayerSpectators", LuaInterface::luaGetPlayerSpectators);

	// doPlayerSetSpectators(cid, data)
	lua_register(m_luaState, "doPlayerSetSpectators", LuaInterface::luaDoPlayerSetSpectators);

	// getStorageList()
	lua_register(m_luaState, "getStorageList", LuaInterface::luaGetStorageList);

	// getStorage(key)
	lua_register(m_luaState, "getStorage", LuaInterface::luaGetStorage);

	// doSetStorage(key, value)
	lua_register(m_luaState, "doSetStorage", LuaInterface::luaDoSetStorage);

	// getChannelUsers(channelId)
	lua_register(m_luaState, "getChannelUsers", LuaInterface::luaGetChannelUsers);

	// getPlayersOnline()
	lua_register(m_luaState, "getPlayersOnline", LuaInterface::luaGetPlayersOnline);

	// getTileInfo(pos)
	lua_register(m_luaState, "getTileInfo", LuaInterface::luaGetTileInfo);

	// getThingFromPosition(pos)
	lua_register(m_luaState, "getThingFromPosition", LuaInterface::luaGetThingFromPosition);

	// getThing(uid[, recursive = RECURSE_FIRST])
	lua_register(m_luaState, "getThing", LuaInterface::luaGetThing);

	// doTileQueryAdd(uid, pos[, flags[, displayError = true]])
	lua_register(m_luaState, "doTileQueryAdd", LuaInterface::luaDoTileQueryAdd);

	// doItemRaidUnref(uid)
	lua_register(m_luaState, "doItemRaidUnref", LuaInterface::luaDoItemRaidUnref);

	// getThingPosition(uid)
	lua_register(m_luaState, "getThingPosition", LuaInterface::luaGetThingPosition);

	// getTileItemById(pos, itemId[, subType = -1])
	lua_register(m_luaState, "getTileItemById", LuaInterface::luaGetTileItemById);

	// getTileItemByType(pos, type)
	lua_register(m_luaState, "getTileItemByType", LuaInterface::luaGetTileItemByType);

	// getTileThingByPos(pos)
	lua_register(m_luaState, "getTileThingByPos", LuaInterface::luaGetTileThingByPos);

	// getTopCreature(pos)
	lua_register(m_luaState, "getTopCreature", LuaInterface::luaGetTopCreature);

	// getBottomCreature(pos)
	lua_register(m_luaState, "getBottomCreature", LuaInterface::luaGetBottomCreature);

	// doRemoveItem(uid[, count = -1])
	lua_register(m_luaState, "doRemoveItem", LuaInterface::luaDoRemoveItem);

	// doPlayerFeed(cid, food)
	lua_register(m_luaState, "doPlayerFeed", LuaInterface::luaDoPlayerFeed);

	// doPlayerSendCancel(cid, text)
	lua_register(m_luaState, "doPlayerSendCancel", LuaInterface::luaDoPlayerSendCancel);

	// doPlayerSendCastList(cid)
	lua_register(m_luaState, "doPlayerSendCastList", LuaInterface::luaDoPlayerSendCastList);

	// doPlayerSendDefaultCancel(cid, ReturnValue)
	lua_register(m_luaState, "doPlayerSendDefaultCancel", LuaInterface::luaDoSendDefaultCancel);

	// getSearchString(fromPosition, toPosition[, fromIsCreature = false[, toIsCreature = false]])
	lua_register(m_luaState, "getSearchString", LuaInterface::luaGetSearchString);

	// getClosestFreeTile(cid, targetpos[, extended = false[, ignoreHouse = true]])
	lua_register(m_luaState, "getClosestFreeTile", LuaInterface::luaGetClosestFreeTile);

	// doTeleportThing(cid, destination[, pushmove = true[, fullTeleport = true]])
	lua_register(m_luaState, "doTeleportThing", LuaInterface::luaDoTeleportThing);

	// doItemSetDestination(uid, destination)
	lua_register(m_luaState, "doItemSetDestination", LuaInterface::luaDoItemSetDestination);

	// doTransformItem(uid, newId[, count/subType])
	lua_register(m_luaState, "doTransformItem", LuaInterface::luaDoTransformItem);

	// doCreatureSay(uid, text[, type = SPEAK_SAY[, ghost = false[, cid = 0[, pos]]]])
	lua_register(m_luaState, "doCreatureSay", LuaInterface::luaDoCreatureSay);
	lua_register(m_luaState, "doAccountManagerSay", LuaInterface::luaDoAccountManagerSay);
	lua_register(m_luaState, "accountManagerGetOutfits", LuaInterface::luaAccountManagerGetOutfits);
	lua_register(m_luaState, "doAccountManagerSetOutfit", LuaInterface::luaDoAccountManagerSetOutfit);
	lua_register(m_luaState, "accountManagerGetContext", LuaInterface::luaAccountManagerGetContext);
	lua_register(m_luaState, "accountManagerValidateName", LuaInterface::luaAccountManagerValidateName);
	lua_register(m_luaState, "accountManagerCheckPassword", LuaInterface::luaAccountManagerCheckPassword);
	lua_register(m_luaState, "accountManagerCheckAccountName", LuaInterface::luaAccountManagerCheckAccountName);
	lua_register(m_luaState, "accountManagerCreateAccount", LuaInterface::luaAccountManagerCreateAccount);
	lua_register(m_luaState, "accountManagerCreateCharacter", LuaInterface::luaAccountManagerCreateCharacter);
	lua_register(m_luaState, "accountManagerDeleteCharacter", LuaInterface::luaAccountManagerDeleteCharacter);
	lua_register(m_luaState, "accountManagerSetPassword", LuaInterface::luaAccountManagerSetPassword);
	lua_register(m_luaState, "accountManagerSetEmail", LuaInterface::luaAccountManagerSetEmail);
	lua_register(m_luaState, "accountManagerGenerateRecoveryKey", LuaInterface::luaAccountManagerGenerateRecoveryKey);
	lua_register(m_luaState, "accountManagerAccountExists", LuaInterface::luaAccountManagerAccountExists);
	lua_register(m_luaState, "accountManagerRecover", LuaInterface::luaAccountManagerRecover);
	lua_register(m_luaState, "accountManagerRenameCharacter", LuaInterface::luaAccountManagerRenameCharacter);

	// doSendCreatureSquare(cid, color[, player])
	lua_register(m_luaState, "doSendCreatureSquare", LuaInterface::luaDoSendCreatureSquare);

	// doSendMagicEffect(pos, type[, player])
	lua_register(m_luaState, "doSendMagicEffect", LuaInterface::luaDoSendMagicEffect);

	// doSendDistanceShoot(fromPos, toPos, type[, player])
	lua_register(m_luaState, "doSendDistanceShoot", LuaInterface::luaDoSendDistanceShoot);

	// doSendAnimatedText(pos, text, color[, player])
	lua_register(m_luaState, "doSendAnimatedText", LuaInterface::luaDoSendAnimatedText);

	// doPlayerAddSkillTry(cid, skillid, n[, useMultiplier = true])
	lua_register(m_luaState, "doPlayerAddSkillTry", LuaInterface::luaDoPlayerAddSkillTry);
	lua_register(m_luaState, "doPlayerAdvanceOneSkill", LuaInterface::luaDoPlayerAdvanceOneSkill);
	lua_register(m_luaState, "doPlayerValidateLevelChange", LuaInterface::luaDoPlayerValidateLevelChange);

	// doCreatureAddHealth(cid, health[, hitEffect[, hitColor[, force]]])
	lua_register(m_luaState, "doCreatureAddHealth", LuaInterface::luaDoCreatureAddHealth);
	lua_register(m_luaState, "doCreatureChangeHealth", LuaInterface::luaDoCreatureChangeHealth);
	lua_register(m_luaState, "doCreatureSetBaseSpeed", LuaInterface::luaDoCreatureSetBaseSpeed);

	// doCreatureAddMana(cid, mana)
	lua_register(m_luaState, "doCreatureAddMana", LuaInterface::luaDoCreatureAddMana);

	// setCreatureMaxHealth(cid, health)
	lua_register(m_luaState, "setCreatureMaxHealth", LuaInterface::luaSetCreatureMaxHealth);

	// setCreatureMaxMana(cid, mana)
	lua_register(m_luaState, "setCreatureMaxMana", LuaInterface::luaSetCreatureMaxMana);

	// doPlayerSetMaxCapacity(cid, cap)
	lua_register(m_luaState, "doPlayerSetMaxCapacity", LuaInterface::luaDoPlayerSetMaxCapacity);

	// doPlayerAddSpentMana(cid, amount[, useMultiplier = true])
	lua_register(m_luaState, "doPlayerAddSpentMana", LuaInterface::luaDoPlayerAddSpentMana);

	// doPlayerAddSoul(cid, amount)
	lua_register(m_luaState, "doPlayerAddSoul", LuaInterface::luaDoPlayerAddSoul);

	// doPlayerSetExtraAttackSpeed(cid, speed)
	lua_register(m_luaState, "doPlayerSetExtraAttackSpeed", LuaInterface::luaDoPlayerSetExtraAttackSpeed);

	// doPlayerAddItem(cid, itemid[, count/subtype = 1[, canDropOnMap = true[, slot = 0]]])
	// doPlayerAddItem(cid, itemid[, count = 1[, canDropOnMap = true[, subtype = 1[, slot = 0]]]])
	// Returns uid of the created item
	lua_register(m_luaState, "doPlayerAddItem", LuaInterface::luaDoPlayerAddItem);

	// doPlayerAddItemEx(cid, uid[, canDropOnMap = false[, slot = 0]])
	lua_register(m_luaState, "doPlayerAddItemEx", LuaInterface::luaDoPlayerAddItemEx);

	// doPlayerSendTextMessage(cid, MessageClasses, message[, value[, color[, position]]])
	lua_register(m_luaState, "doPlayerSendTextMessage", LuaInterface::luaDoPlayerSendTextMessage);

	// doPlayerSendChannelMessage(cid, author, message, MessageClasses, channel)
	lua_register(m_luaState, "doPlayerSendChannelMessage", LuaInterface::luaDoPlayerSendChannelMessage);

	// doCreatureChannelSay(cid, targetId, MessageClasses, message, channel[, time])
	lua_register(m_luaState, "doCreatureChannelSay", LuaInterface::luaDoCreatureChannelSay);

	// doPlayerOpenChannel(cid, channelId)
	lua_register(m_luaState, "doPlayerOpenChannel", LuaInterface::luaDoPlayerOpenChannel);

	// doPlayerOpenPrivateChannel(cid)
	lua_register(m_luaState, "doPlayerOpenPrivateChannel", LuaInterface::luaDoPlayerOpenPrivateChannel);

	// doPlayerSendChannels(cid[, list])
	lua_register(m_luaState, "doPlayerSendChannels", LuaInterface::luaDoPlayerSendChannels);

	// doPlayerAddMoney(cid, money)
	lua_register(m_luaState, "doPlayerAddMoney", LuaInterface::luaDoPlayerAddMoney);

	// doPlayerRemoveMoney(cid, money [, canDrop = true [, balanceFirst = false]])
	lua_register(m_luaState, "doPlayerRemoveMoney", LuaInterface::luaDoPlayerRemoveMoney);

	// doPlayerTransferMoneyTo(cid, target, money)
	lua_register(m_luaState, "doPlayerTransferMoneyTo", LuaInterface::luaDoPlayerTransferMoneyTo);

	// doShowTextDialog(cid, itemid[, (text/canWrite)[, (canWrite/length)[, length]]])
	lua_register(m_luaState, "doShowTextDialog", LuaInterface::luaDoShowTextDialog);

	// doDecayItem(uid)
	lua_register(m_luaState, "doDecayItem", LuaInterface::luaDoDecayItem);

	// doCreateItem(itemid[, type/count], pos)
	// Returns uid of the created item, only works on tiles.
	lua_register(m_luaState, "doCreateItem", LuaInterface::luaDoCreateItem);

	// doCreateItemEx(itemid[, count/subType = -1])
	lua_register(m_luaState, "doCreateItemEx", LuaInterface::luaDoCreateItemEx);

	// doTileAddItemEx(pos, uid)
	lua_register(m_luaState, "doTileAddItemEx", LuaInterface::luaDoTileAddItemEx);

	// doAddContainerItemEx(uid, virtuid)
	lua_register(m_luaState, "doAddContainerItemEx", LuaInterface::luaDoAddContainerItemEx);

	// doAddItemToParentEx(itemuid, virtuid)
	lua_register(m_luaState, "doAddItemToParentEx", LuaInterface::luaDoAddItemToParentEx);

	// doMoveItemToContainer(itemuid, containeruid)
	lua_register(m_luaState, "doMoveItemToContainer", LuaInterface::luaDoMoveItemToContainer);

	// doCreateNestedBackpack(containeruid, itemuid, backpackid)
	lua_register(m_luaState, "doCreateNestedBackpack", LuaInterface::luaDoCreateNestedBackpack);

	// doRelocate(pos, posTo[, creatures = true[, unmovable = true]])
	// Moves all movable objects from pos to posTo
	lua_register(m_luaState, "doRelocate", LuaInterface::luaDoRelocate);

	// doCleanTile(pos[, forceMapLoaded = false])
	lua_register(m_luaState, "doCleanTile", LuaInterface::luaDoCleanTile);

	// doCreateTeleport(itemId, destination, position)
	lua_register(m_luaState, "doCreateTeleport", LuaInterface::luaDoCreateTeleport);

	// doCreateMonster(name, pos[, extend = false[, force = false]])
	lua_register(m_luaState, "doCreateMonster", LuaInterface::luaDoCreateMonster);

	// doCreateNpc(name, pos[, extend = false[, force = false]])
	lua_register(m_luaState, "doCreateNpc", LuaInterface::luaDoCreateNpc);

	// doSummonMonster(cid, name)
	lua_register(m_luaState, "doSummonMonster", LuaInterface::luaDoSummonMonster);

	// doConvinceCreature(cid, target)
	lua_register(m_luaState, "doConvinceCreature", LuaInterface::luaDoConvinceCreature);

	// getMonsterTargetList(cid)
	lua_register(m_luaState, "getMonsterTargetList", LuaInterface::luaGetMonsterTargetList);

	// getMonsterFriendList(cid)
	lua_register(m_luaState, "getMonsterFriendList", LuaInterface::luaGetMonsterFriendList);

	// doMonsterSetTarget(cid, target)
	lua_register(m_luaState, "doMonsterSetTarget", LuaInterface::luaDoMonsterSetTarget);

	// doMonsterChangeTarget(cid)
	lua_register(m_luaState, "doMonsterChangeTarget", LuaInterface::luaDoMonsterChangeTarget);

	// getMonsterInfo(name)
	lua_register(m_luaState, "getMonsterInfo", LuaInterface::luaGetMonsterInfo);

	// getMonsterList()
	lua_register(m_luaState, "getMonsterList", LuaInterface::luaGetMonsterList);

	// doAddCondition(cid, condition)
	lua_register(m_luaState, "doAddCondition", LuaInterface::luaDoAddCondition);

	// doRemoveCondition(cid, type[, subId = 0])
	lua_register(m_luaState, "doRemoveCondition", LuaInterface::luaDoRemoveCondition);

	// doRemoveConditions(cid[, onlyPersistent])
	lua_register(m_luaState, "doRemoveConditions", LuaInterface::luaDoRemoveConditions);

	// doRemoveCreature(cid[, forceLogout = true])
	lua_register(m_luaState, "doRemoveCreature", LuaInterface::luaDoRemoveCreature);

	// doMoveCreature(cid, direction[, flag = FLAG_NOLIMIT])
	lua_register(m_luaState, "doMoveCreature", LuaInterface::luaDoMoveCreature);

	// doSteerCreature(cid, position[, maxNodes])
	lua_register(m_luaState, "doSteerCreature", LuaInterface::luaDoSteerCreature);

	// doPlayerSetPzLocked(cid, locked)
	lua_register(m_luaState, "doPlayerSetPzLocked", LuaInterface::luaDoPlayerSetPzLocked);

	// doPlayerSetTown(cid, townid)
	lua_register(m_luaState, "doPlayerSetTown", LuaInterface::luaDoPlayerSetTown);

	// doPlayerSetVocation(cid,voc)
	lua_register(m_luaState, "doPlayerSetVocation", LuaInterface::luaDoPlayerSetVocation);

	// doPlayerRemoveItem(cid, itemid[, count[, subType = -1[, ignoreEquipped = false]]])
	lua_register(m_luaState, "doPlayerRemoveItem", LuaInterface::luaDoPlayerRemoveItem);

	// doPlayerAddExperience(cid, amount)
	lua_register(m_luaState, "doPlayerAddExperience", LuaInterface::luaDoPlayerAddExperience);

	// Guild operations
	lua_register(m_luaState, "doPlayerCreateGuild", LuaInterface::luaDoPlayerCreateGuild);
	lua_register(m_luaState, "getGuildHouse", LuaInterface::luaGetGuildHouse);
	lua_register(m_luaState, "doPlayerAddGuildInvitation", LuaInterface::luaDoPlayerAddGuildInvitation);
	lua_register(m_luaState, "doPlayerRemoveGuildInvitation", LuaInterface::luaDoPlayerRemoveGuildInvitation);
	lua_register(m_luaState, "doPlayerDeleteGuildChannel", LuaInterface::luaDoPlayerDeleteGuildChannel);
	lua_register(m_luaState, "doScheduleGameState", LuaInterface::luaDoScheduleGameState);
	lua_register(m_luaState, "isPlayerGuildInvited", LuaInterface::luaIsPlayerGuildInvited);
	lua_register(m_luaState, "isPlayerInGuildWar", LuaInterface::luaIsPlayerInGuildWar);
	lua_register(m_luaState, "doGuildChannelMessage", LuaInterface::luaDoGuildChannelMessage);

	// doPlayerSetGuildId(cid, id)
	lua_register(m_luaState, "doPlayerSetGuildId", LuaInterface::luaDoPlayerSetGuildId);
	lua_register(m_luaState, "doPlayerSetGuildRankId", LuaInterface::luaDoPlayerSetGuildRankId);

	// doPlayerSetGuildLevel(cid, level[, rank])
	lua_register(m_luaState, "doPlayerSetGuildLevel", LuaInterface::luaDoPlayerSetGuildLevel);

	// doPlayerSetGuildNick(cid, nick)
	lua_register(m_luaState, "doPlayerSetGuildNick", LuaInterface::luaDoPlayerSetGuildNick);

	// doPlayerSetGhostMode(cid, enabled)
	lua_register(m_luaState, "doPlayerSetGhostMode", LuaInterface::luaDoPlayerSetGhostMode);

	// doPlayerAddOutfit(cid, looktype, addon)
	lua_register(m_luaState, "doPlayerAddOutfit", LuaInterface::luaDoPlayerAddOutfit);

	// registerOutfitAddonAttributes(looktype, addonMask, vocationId, attributes)
	lua_register(m_luaState, "registerOutfitAddonAttributes", LuaInterface::luaRegisterOutfitAddonAttributes);

	// getOutfitIdByLooktype(looktype)
	lua_register(m_luaState, "getOutfitIdByLooktype", LuaInterface::luaGetOutfitIdByLooktype);

	// getOutfitNameByLooktype(looktype)
	lua_register(m_luaState, "getOutfitNameByLooktype", LuaInterface::luaGetOutfitNameByLooktype);

	// hasOutfitAddonAttributes(looktype, addonMask[, vocationId = 0])
	lua_register(m_luaState, "hasOutfitAddonAttributes", LuaInterface::luaHasOutfitAddonAttributes);

	// doPlayerRemoveOutfit(cid, looktype[, addon = 0])
	lua_register(m_luaState, "doPlayerRemoveOutfit", LuaInterface::luaDoPlayerRemoveOutfit);

	// doPlayerAddOutfitId(cid, outfitId, addon)
	lua_register(m_luaState, "doPlayerAddOutfitId", LuaInterface::luaDoPlayerAddOutfitId);

	// doPlayerRemoveOutfitId(cid, outfitId[, addon = 0])
	lua_register(m_luaState, "doPlayerRemoveOutfitId", LuaInterface::luaDoPlayerRemoveOutfitId);

	// canPlayerWearOutfit(cid, looktype[, addon = 0])
	lua_register(m_luaState, "canPlayerWearOutfit", LuaInterface::luaCanPlayerWearOutfit);

	// canPlayerWearOutfitId(cid, outfitId[, addon = 0])
	lua_register(m_luaState, "canPlayerWearOutfitId", LuaInterface::luaCanPlayerWearOutfitId);

	// hasCreatureCondition(cid, condition[, subId = 0[, conditionId = (both)]])
	lua_register(m_luaState, "hasCreatureCondition", LuaInterface::luaHasCreatureCondition);

	// getCreatureConditionInfo(cid, condition[, subId = 0[, conditionId = CONDITIONID_COMBAT]])
	lua_register(m_luaState, "getCreatureConditionInfo", LuaInterface::luaGetCreatureConditionInfo);

	// doCreatureSetDropLoot(cid, doDrop)
	lua_register(m_luaState, "doCreatureSetDropLoot", LuaInterface::luaDoCreatureSetDropLoot);
	lua_register(m_luaState, "doCreatureSetLootMode", LuaInterface::luaDoCreatureSetLootMode);
	lua_register(m_luaState, "doCreatureSetLossSkill", LuaInterface::luaDoCreatureSetLossSkill);

	// getPlayerLossPercent(cid, lossType)
	lua_register(m_luaState, "getPlayerLossPercent", LuaInterface::luaGetPlayerLossPercent);

	// doPlayerSetLossPercent(cid, lossType, newPercent)
	lua_register(m_luaState, "doPlayerSetLossPercent", LuaInterface::luaDoPlayerSetLossPercent);

	// doPlayerSetLossSkill(cid, doLose)
	lua_register(m_luaState, "doPlayerSetLossSkill", LuaInterface::luaDoPlayerSetLossSkill);

	// getPlayerLossSkill(cid)
	lua_register(m_luaState, "getPlayerLossSkill", LuaInterface::luaGetPlayerLossSkill);

	// doPlayerSwitchSaving(cid)
	lua_register(m_luaState, "doPlayerSwitchSaving", LuaInterface::luaDoPlayerSwitchSaving);

	// doPlayerSave(cid[, shallow = false])
	lua_register(m_luaState, "doPlayerSave", LuaInterface::luaDoPlayerSave);

	// doPlayerSaveItems(cid)
	lua_register(m_luaState, "doPlayerSaveItems", LuaInterface::luaDoPlayerSaveItems);

	// isPlayerPzLocked(cid)
	lua_register(m_luaState, "isPlayerPzLocked", LuaInterface::luaIsPlayerPzLocked);

	// isPlayerSaving(cid)
	lua_register(m_luaState, "isPlayerSaving", LuaInterface::luaIsPlayerSaving);

	// isPlayerProtected(cid)
	lua_register(m_luaState, "isPlayerProtected", LuaInterface::luaIsPlayerProtected);

	// isCreature(cid)
	lua_register(m_luaState, "isCreature", LuaInterface::luaIsCreature);

	// isMovable(uid)
	lua_register(m_luaState, "isMovable", LuaInterface::luaIsMovable);

	// getCreatureByName(name)
	lua_register(m_luaState, "getCreatureByName", LuaInterface::luaGetCreatureByName);

	// getPlayerByName(name)
	lua_register(m_luaState, "getPlayerByName", LuaInterface::luaGetPlayerByName);

	// getPlayerByGUID(guid)
	lua_register(m_luaState, "getPlayerByGUID", LuaInterface::luaGetPlayerByGUID);

	// getPlayerByNameWildcard(name~[, ret = false])
	lua_register(m_luaState, "getPlayerByNameWildcard", LuaInterface::luaGetPlayerByNameWildcard);

	// getPlayerGUIDByName(name[, multiworld = false])
	lua_register(m_luaState, "getPlayerGUIDByName", LuaInterface::luaGetPlayerGUIDByName);

	// getPlayerNameByGUID(guid[, multiworld = false])
	lua_register(m_luaState, "getPlayerNameByGUID", LuaInterface::luaGetPlayerNameByGUID);

	// doPlayerChangeName(guid, oldName, newName)
	lua_register(m_luaState, "doPlayerChangeName", LuaInterface::luaDoPlayerChangeName);

	// registerCreatureEvent(uid, name)
	lua_register(m_luaState, "registerCreatureEvent", LuaInterface::luaRegisterCreatureEvent);

	// unregisterCreatureEvent(uid, name)
	lua_register(m_luaState, "unregisterCreatureEvent", LuaInterface::luaUnregisterCreatureEvent);

	// unregisterCreatureEventType(uid, type)
	lua_register(m_luaState, "unregisterCreatureEventType", LuaInterface::luaUnregisterCreatureEventType);

	// getContainerSize(uid)
	lua_register(m_luaState, "getContainerSize", LuaInterface::luaGetContainerSize);

	// getContainerCap(uid)
	lua_register(m_luaState, "getContainerCap", LuaInterface::luaGetContainerCap);

	// getContainerItem(uid, slot)
	lua_register(m_luaState, "getContainerItem", LuaInterface::luaGetContainerItem);

	// doAddContainerItem(uid, itemid[, count/subType = 1])
	lua_register(m_luaState, "doAddContainerItem", LuaInterface::luaDoAddContainerItem);

	// getHouseInfo(houseId[, full = true])
	lua_register(m_luaState, "getHouseInfo", LuaInterface::luaGetHouseInfo);
	lua_register(m_luaState, "getHouseSaleInfo", LuaInterface::luaGetHouseSaleInfo);
	lua_register(m_luaState, "doHouseSaleOffer", LuaInterface::luaDoHouseSaleOffer);
	lua_register(m_luaState, "doHouseSaleAccept", LuaInterface::luaDoHouseSaleAccept);
	lua_register(m_luaState, "doHouseSaleCancel", LuaInterface::luaDoHouseSaleCancel);

	// getHousePurchaseInfo(cid, position)
	lua_register(m_luaState, "getHousePurchaseInfo", LuaInterface::luaGetHousePurchaseInfo);

	// doHouseReservePurchase(cid, houseId)
	lua_register(m_luaState, "doHouseReservePurchase", LuaInterface::luaDoHouseReservePurchase);
	lua_register(m_luaState, "doHouseCancelPurchase", LuaInterface::luaDoHouseCancelPurchase);

	// getHouseDoorId(houseId, position)
	lua_register(m_luaState, "getHouseDoorId", LuaInterface::luaGetHouseDoorId);

	// doPlayerOpenHouseWindow(cid, listId)
	lua_register(m_luaState, "doPlayerOpenHouseWindow", LuaInterface::luaDoPlayerOpenHouseWindow);

	// doHouseKickPlayer(cid, target)
	lua_register(m_luaState, "doHouseKickPlayer", LuaInterface::luaDoHouseKickPlayer);

	// setHouseProtection(houseid, protected)
	lua_register(m_luaState, "setHouseProtection", LuaInterface::luaSetHouseProtection);

	// isHouseProtected(houseid)
	lua_register(m_luaState, "isHouseProtected", LuaInterface::luaIsHouseProtected);

	// getHouseAccessList(houseid, listId)
	lua_register(m_luaState, "getHouseAccessList", LuaInterface::luaGetHouseAccessList);

	// getHouseByPlayerGUID(playerGUID)
	lua_register(m_luaState, "getHouseByPlayerGUID", LuaInterface::luaGetHouseByPlayerGUID);

	// getHouseFromPosition(pos)
	lua_register(m_luaState, "getHouseFromPosition", LuaInterface::luaGetHouseFromPosition);

	// setHouseAccessList(houseid, listid, listtext)
	lua_register(m_luaState, "setHouseAccessList", LuaInterface::luaSetHouseAccessList);

	// setHouseOwner(houseId, owner[, clean = true])
	lua_register(m_luaState, "setHouseOwner", LuaInterface::luaSetHouseOwner);

	// getWorldType()
	lua_register(m_luaState, "getWorldType", LuaInterface::luaGetWorldType);

	// getWorldId()
	lua_register(m_luaState, "getWorldId", LuaInterface::luaGetWorldId);

	// setWorldType(type)
	lua_register(m_luaState, "setWorldType", LuaInterface::luaSetWorldType);

	// getWorldTime()
	lua_register(m_luaState, "getWorldTime", LuaInterface::luaGetWorldTime);

	// getWorldLight()
	lua_register(m_luaState, "getWorldLight", LuaInterface::luaGetWorldLight);

	// getWorldCreatures(type)
	// 0 players, 1 monsters, 2 npcs, 3 all
	lua_register(m_luaState, "getWorldCreatures", LuaInterface::luaGetWorldCreatures);

	// getWorldUpTime()
	lua_register(m_luaState, "getWorldUpTime", LuaInterface::luaGetWorldUpTime);

	// getGuildId(guildName)
	lua_register(m_luaState, "getGuildId", LuaInterface::luaGetGuildId);

	// getGuildMotd(guildId)
	lua_register(m_luaState, "getGuildMotd", LuaInterface::luaGetGuildMotd);

	// getPlayerSex(cid[, full = false])
	lua_register(m_luaState, "getPlayerSex", LuaInterface::luaGetPlayerSex);

	// doPlayerSetSex(cid, newSex)
	lua_register(m_luaState, "doPlayerSetSex", LuaInterface::luaDoPlayerSetSex);

	// createCombatArea({area}[, {extArea}])
	lua_register(m_luaState, "createCombatArea", LuaInterface::luaCreateCombatArea);

	// createConditionObject(type[, ticks = 0[, buff = false[, subId = 0[, conditionId = CONDITIONID_COMBAT]]]])
	lua_register(m_luaState, "createConditionObject", LuaInterface::luaCreateConditionObject);

	// setCombatArea(combat, area)
	lua_register(m_luaState, "setCombatArea", LuaInterface::luaSetCombatArea);

	// setCombatCondition(combat, condition)
	lua_register(m_luaState, "setCombatCondition", LuaInterface::luaSetCombatCondition);

	// setCombatParam(combat, key, value)
	lua_register(m_luaState, "setCombatParam", LuaInterface::luaSetCombatParam);

	// setConditionParam(condition, key, value)
	lua_register(m_luaState, "setConditionParam", LuaInterface::luaSetConditionParam);

	// addDamageCondition(condition, rounds, time, value)
	lua_register(m_luaState, "addDamageCondition", LuaInterface::luaAddDamageCondition);

	// addOutfitCondition(condition, outfit)
	lua_register(m_luaState, "addOutfitCondition", LuaInterface::luaAddOutfitCondition);

	// setCombatCallBack(combat, key, function_name)
	lua_register(m_luaState, "setCombatCallback", LuaInterface::luaSetCombatCallBack);

	// setCombatFormula(combat, type, mina, minb, maxa, maxb[, minl, maxl[, minm, maxm[, minc[, maxc]]]])
	lua_register(m_luaState, "setCombatFormula", LuaInterface::luaSetCombatFormula);

	// setConditionFormula(combat, mina, minb, maxa, maxb)
	lua_register(m_luaState, "setConditionFormula", LuaInterface::luaSetConditionFormula);

	// doCombat(cid, combat, param)
	lua_register(m_luaState, "doCombat", LuaInterface::luaDoCombat);

	// createCombatObject()
	lua_register(m_luaState, "createCombatObject", LuaInterface::luaCreateCombatObject);

	// doCombatAreaHealth(cid, type, pos, area, min, max, effect)
	lua_register(m_luaState, "doCombatAreaHealth", LuaInterface::luaDoCombatAreaHealth);

	// doTargetCombatHealth(cid, target, type, min, max, effect)
	lua_register(m_luaState, "doTargetCombatHealth", LuaInterface::luaDoTargetCombatHealth);

	// doCombatAreaMana(cid, pos, area, min, max, effect)
	lua_register(m_luaState, "doCombatAreaMana", LuaInterface::luaDoCombatAreaMana);

	// doTargetCombatMana(cid, target, min, max, effect)
	lua_register(m_luaState, "doTargetCombatMana", LuaInterface::luaDoTargetCombatMana);

	// doCombatAreaCondition(cid, pos, area, condition, effect)
	lua_register(m_luaState, "doCombatAreaCondition", LuaInterface::luaDoCombatAreaCondition);

	// doTargetCombatCondition(cid, target, condition, effect)
	lua_register(m_luaState, "doTargetCombatCondition", LuaInterface::luaDoTargetCombatCondition);

	// doCombatAreaDispel(cid, pos, area, type, effect)
	lua_register(m_luaState, "doCombatAreaDispel", LuaInterface::luaDoCombatAreaDispel);

	// doTargetCombatDispel(cid, target, type, effect)
	lua_register(m_luaState, "doTargetCombatDispel", LuaInterface::luaDoTargetCombatDispel);

	// doChallengeCreature(cid, target)
	lua_register(m_luaState, "doChallengeCreature", LuaInterface::luaDoChallengeCreature);

	// numberToVariant(number)
	lua_register(m_luaState, "numberToVariant", LuaInterface::luaNumberToVariant);

	// stringToVariant(string)
	lua_register(m_luaState, "stringToVariant", LuaInterface::luaStringToVariant);

	// positionToVariant(pos)
	lua_register(m_luaState, "positionToVariant", LuaInterface::luaPositionToVariant);

	// targetPositionToVariant(pos)
	lua_register(m_luaState, "targetPositionToVariant", LuaInterface::luaTargetPositionToVariant);

	// variantToNumber(var)
	lua_register(m_luaState, "variantToNumber", LuaInterface::luaVariantToNumber);

	// variantToString(var)
	lua_register(m_luaState, "variantToString", LuaInterface::luaVariantToString);

	// variantToPosition(var)
	lua_register(m_luaState, "variantToPosition", LuaInterface::luaVariantToPosition);

	// doChangeSpeed(cid, delta)
	lua_register(m_luaState, "doChangeSpeed", LuaInterface::luaDoChangeSpeed);

	// doCreatureChangeOutfit(cid, outfit)
	lua_register(m_luaState, "doCreatureChangeOutfit", LuaInterface::luaDoCreatureChangeOutfit);

	// doSetMonsterOutfit(cid, name[, time = -1])
	lua_register(m_luaState, "doSetMonsterOutfit", LuaInterface::luaSetMonsterOutfit);

	// doSetItemOutfit(cid, item[, time = -1])
	lua_register(m_luaState, "doSetItemOutfit", LuaInterface::luaSetItemOutfit);

	// doSetCreatureOutfit(cid, outfit[, time = -1])
	lua_register(m_luaState, "doSetCreatureOutfit", LuaInterface::luaSetCreatureOutfit);

	// getCreatureOutfit(cid)
	lua_register(m_luaState, "getCreatureOutfit", LuaInterface::luaGetCreatureOutfit);

	// getCreatureLastPosition(cid)
	lua_register(m_luaState, "getCreatureLastPosition", LuaInterface::luaGetCreatureLastPosition);

	// getCreatureName(cid)
	lua_register(m_luaState, "getCreatureName", LuaInterface::luaGetCreatureName);

	// getCreatureSpeed(cid)
	lua_register(m_luaState, "getCreatureSpeed", LuaInterface::luaGetCreatureSpeed);

	// setCreatureSpeed(cid)
	lua_register(m_luaState, "setCreatureSpeed", LuaInterface::luaSetCreatureSpeed);

	// sendPlayerProgressBar(cid, duration, leftToRight)
	lua_register(m_luaState, "sendPlayerProgressBar", LuaInterface::luaSendProgressbar);

	// getCreatureBaseSpeed(cid)
	lua_register(m_luaState, "getCreatureBaseSpeed", LuaInterface::luaGetCreatureBaseSpeed);

	// getCreatureTarget(cid)
	lua_register(m_luaState, "getCreatureTarget", LuaInterface::luaGetCreatureTarget);

	// isSightClear(fromPos, toPos, floorCheck)
	lua_register(m_luaState, "isSightClear", LuaInterface::luaIsSightClear);

	// addEvent(callback, delay, ...)
	lua_register(m_luaState, "addEvent", LuaInterface::luaAddEvent);

	// stopEvent(eventid)
	lua_register(m_luaState, "stopEvent", LuaInterface::luaStopEvent);

	// getPlayersByAccountId(accId)
	lua_register(m_luaState, "getPlayersByAccountId", LuaInterface::luaGetPlayersByAccountId);

	// getAccountIdByName(name)
	lua_register(m_luaState, "getAccountIdByName", LuaInterface::luaGetAccountIdByName);

	// getAccountByName(name)
	lua_register(m_luaState, "getAccountByName", LuaInterface::luaGetAccountByName);

	// getAccountIdByAccount(accName)
	lua_register(m_luaState, "getAccountIdByAccount", LuaInterface::luaGetAccountIdByAccount);

	// getAccountByAccountId(accId)
	lua_register(m_luaState, "getAccountByAccountId", LuaInterface::luaGetAccountByAccountId);

	// getAccountFlagValue(name/id)
	lua_register(m_luaState, "getAccountFlagValue", LuaInterface::luaGetAccountFlagValue);

	// getAccountCustomFlagValue(name/id)
	lua_register(m_luaState, "getAccountCustomFlagValue", LuaInterface::luaGetAccountCustomFlagValue);

	// getIpByName(name)
	lua_register(m_luaState, "getIpByName", LuaInterface::luaGetIpByName);

	// getPlayersByIp(ip[, mask = 0xFFFFFFFF])
	lua_register(m_luaState, "getPlayersByIp", LuaInterface::luaGetPlayersByIp);

	// doPlayerPopupFYI(cid, message)
	lua_register(m_luaState, "doPlayerPopupFYI", LuaInterface::luaDoPlayerPopupFYI);

	// doPlayerSendTutorial(cid, id)
	lua_register(m_luaState, "doPlayerSendTutorial", LuaInterface::luaDoPlayerSendTutorial);

	// doPlayerSendMailByName(name, item[, actor])
	lua_register(m_luaState, "doPlayerSendMailByName", LuaInterface::luaDoPlayerSendMailByName);

	// doPlayerAddMapMark(cid, pos, type[, description])
	lua_register(m_luaState, "doPlayerAddMapMark", LuaInterface::luaDoPlayerAddMapMark);

	// doPlayerAddPremiumDays(cid, days)
	lua_register(m_luaState, "doPlayerAddPremiumDays", LuaInterface::luaDoPlayerAddPremiumDays);

	// getPlayerPremiumDays(cid)
	lua_register(m_luaState, "getPlayerPremiumDays", LuaInterface::luaGetPlayerPremiumDays);

	// doCreatureSetLookDirection(cid, dir)
	lua_register(m_luaState, "doCreatureSetLookDirection", LuaInterface::luaDoCreatureSetLookDir);

	// getCreatureGuildEmblem(cid[, target])
	lua_register(m_luaState, "getCreatureGuildEmblem", LuaInterface::luaGetCreatureGuildEmblem);

	// doCreatureSetGuildEmblem(cid, emblem)
	lua_register(m_luaState, "doCreatureSetGuildEmblem", LuaInterface::luaDoCreatureSetGuildEmblem);

	// getCreaturePartyShield(cid[, target])
	lua_register(m_luaState, "getCreaturePartyShield", LuaInterface::luaGetCreaturePartyShield);

	// doCreatureSetPartyShield(cid, shield)
	lua_register(m_luaState, "doCreatureSetPartyShield", LuaInterface::luaDoCreatureSetPartyShield);

	// getCreatureSkullType(cid[, target])
	lua_register(m_luaState, "getCreatureSkullType", LuaInterface::luaGetCreatureSkullType);

	// doCreatureSetSkullType(cid, skull)
	lua_register(m_luaState, "doCreatureSetSkullType", LuaInterface::luaDoCreatureSetSkullType);

	// getPlayerSkullEnd(cid)
	lua_register(m_luaState, "getPlayerSkullEnd", LuaInterface::luaGetPlayerSkullEnd);

	// doPlayerSetSkullEnd(cid, time, type)
	lua_register(m_luaState, "doPlayerSetSkullEnd", LuaInterface::luaDoPlayerSetSkullEnd);

	// getPlayerBlessing(cid, blessing)
	lua_register(m_luaState, "getPlayerBlessing", LuaInterface::luaGetPlayerBlessing);

	// doPlayerAddBlessing(cid, blessing)
	lua_register(m_luaState, "doPlayerAddBlessing", LuaInterface::luaDoPlayerAddBlessing);

	// getPlayerPVPBlessing(cid)
	lua_register(m_luaState, "getPlayerPVPBlessing", LuaInterface::luaGetPlayerPVPBlessing);

	// doPlayerSetPVPBlessing(cid[, value])
	lua_register(m_luaState, "doPlayerSetPVPBlessing", LuaInterface::luaDoPlayerSetPVPBlessing);

	// getPlayerStamina(cid)
	lua_register(m_luaState, "getPlayerStamina", LuaInterface::luaGetPlayerStamina);

	// doPlayerSetStamina(cid, minutes)
	lua_register(m_luaState, "doPlayerSetStamina", LuaInterface::luaDoPlayerSetStamina);

	// getPlayerBalance(cid)
	lua_register(m_luaState, "getPlayerBalance", LuaInterface::luaGetPlayerBalance);

	// doPlayerSetBalance(cid, balance)
	lua_register(m_luaState, "doPlayerSetBalance", LuaInterface::luaDoPlayerSetBalance);

	// getCreatureNoMove(cid)
	lua_register(m_luaState, "getCreatureNoMove", LuaInterface::luaGetCreatureNoMove);

	// doUpdatePlayerStats(cid)
	lua_register(m_luaState, "doUpdatePlayerStats", LuaInterface::luaUpdatePlayerStats);

	// reset system
	lua_register(m_luaState, "getPlayerResets", LuaInterface::luaGetPlayerResets);
	lua_register(m_luaState, "setPlayerResets", LuaInterface::luaSetPlayerResets);
	lua_register(m_luaState, "getPlayerDamageMultiplier", LuaInterface::luaGetPlayerDamageMultiplier);
	lua_register(m_luaState, "setPlayerDamageMultiplier", LuaInterface::luaSetPlayerDamageMultiplier);

	// doCreatureSetNoMove(cid, block)
	lua_register(m_luaState, "doCreatureSetNoMove", LuaInterface::luaDoCreatureSetNoMove);

	// getPlayerIdleTime(cid)
	lua_register(m_luaState, "getPlayerIdleTime", LuaInterface::luaGetPlayerIdleTime);

	// doPlayerSetIdleTime(cid, amount)
	lua_register(m_luaState, "doPlayerSetIdleTime", LuaInterface::luaDoPlayerSetIdleTime);

	// getPlayerLastLoad(cid)
	lua_register(m_luaState, "getPlayerLastLoad", LuaInterface::luaGetPlayerLastLoad);

	// getPlayerLastLogin(cid)
	lua_register(m_luaState, "getPlayerLastLogin", LuaInterface::luaGetPlayerLastLogin);

	// getPlayerAccountManager(cid)
	lua_register(m_luaState, "getPlayerAccountManager", LuaInterface::luaGetPlayerAccountManager);

	// getPlayerTradeState(cid)
	lua_register(m_luaState, "getPlayerTradeState", LuaInterface::luaGetPlayerTradeState);

	// getPlayerOperatingSystem(cid)
	lua_register(m_luaState, "getPlayerOperatingSystem", LuaInterface::luaGetPlayerOperatingSystem);

	// getPlayerClientVersion(cid)
	lua_register(m_luaState, "getPlayerClientVersion", LuaInterface::luaGetPlayerClientVersion);

	// getPlayerModes(cid)
	lua_register(m_luaState, "getPlayerModes", LuaInterface::luaGetPlayerModes);

	// getPlayerRates(cid)
	lua_register(m_luaState, "getPlayerRates", LuaInterface::luaGetPlayerRates);

	// doPlayerSetRate(cid, type, value)
	lua_register(m_luaState, "doPlayerSetRate", LuaInterface::luaDoPlayerSetRate);

	// getPlayerPartner(cid)
	lua_register(m_luaState, "getPlayerPartner", LuaInterface::luaGetPlayerPartner);

	// doPlayerSetPartner(cid, guid)
	lua_register(m_luaState, "doPlayerSetPartner", LuaInterface::luaDoPlayerSetPartner);

	// doPlayerFollowCreature(cid, target)
	lua_register(m_luaState, "doPlayerFollowCreature", LuaInterface::luaDoPlayerFollowCreature);

	// getPlayerParty(cid)
	lua_register(m_luaState, "getPlayerParty", LuaInterface::luaGetPlayerParty);

	// doPlayerJoinParty(cid, lid)
	lua_register(m_luaState, "doPlayerJoinParty", LuaInterface::luaDoPlayerJoinParty);

	// doPlayerLeaveParty(cid[, forced = false])
	lua_register(m_luaState, "doPlayerLeaveParty", LuaInterface::luaDoPlayerLeaveParty);

	// getPartyMembers(lid)
	lua_register(m_luaState, "getPartyMembers", LuaInterface::luaGetPartyMembers);

	// getCreatureMaster(cid)
	lua_register(m_luaState, "getCreatureMaster", LuaInterface::luaGetCreatureMaster);

	// getCreatureSummons(cid)
	lua_register(m_luaState, "getCreatureSummons", LuaInterface::luaGetCreatureSummons);

	// getTownId(townName)
	lua_register(m_luaState, "getTownId", LuaInterface::luaGetTownId);

	// getTownName(townId)
	lua_register(m_luaState, "getTownName", LuaInterface::luaGetTownName);

	// getTownTemplePosition(townId)
	lua_register(m_luaState, "getTownTemplePosition", LuaInterface::luaGetTownTemplePosition);

	// getTownHouses(townId)
	lua_register(m_luaState, "getTownHouses", LuaInterface::luaGetTownHouses);

	// getSpectators(centerPos, rangex, rangey[, multifloor = false])
	lua_register(m_luaState, "getSpectators", LuaInterface::luaGetSpectators);

	// getVocationInfo(id)
	lua_register(m_luaState, "getVocationInfo", LuaInterface::luaGetVocationInfo);

	// getGroupInfo(id[, premium = false])
	lua_register(m_luaState, "getGroupInfo", LuaInterface::luaGetGroupInfo);

	// getVocationList()
	lua_register(m_luaState, "getVocationList", LuaInterface::luaGetVocationList);

	// getGroupList()
	lua_register(m_luaState, "getGroupList", LuaInterface::luaGetGroupList);

	// getChannelList()
	lua_register(m_luaState, "getChannelList", LuaInterface::luaGetChannelList);

	// getTownList()
	lua_register(m_luaState, "getTownList", LuaInterface::luaGetTownList);

	// getWaypointList()
	lua_register(m_luaState, "getWaypointList", LuaInterface::luaGetWaypointList);

	// getTalkActionList()
	lua_register(m_luaState, "getTalkActionList", LuaInterface::luaGetTalkActionList);

	// getExperienceStageList()
	lua_register(m_luaState, "getExperienceStageList", LuaInterface::luaGetExperienceStageList);

	// getItemIdByName(name)
	lua_register(m_luaState, "getItemIdByName", LuaInterface::luaGetItemIdByName);

	// getItemInfo(itemid)
	lua_register(m_luaState, "getItemInfo", LuaInterface::luaGetItemInfo);

	// isItemDoor(itemid)
	lua_register(m_luaState, "isItemDoor", LuaInterface::luaIsItemDoor);

	// getItemAttribute(uid, key)
	lua_register(m_luaState, "getItemAttribute", LuaInterface::luaGetItemAttribute);

	// doItemSetAttribute(uid, key, value)
	lua_register(m_luaState, "doItemSetAttribute", LuaInterface::luaDoItemSetAttribute);
	lua_register(m_luaState, "doItemSetTypedAttribute", LuaInterface::luaDoItemSetTypedAttribute);

	// doItemEraseAttribute(uid, key)
	lua_register(m_luaState, "doItemEraseAttribute", LuaInterface::luaDoItemEraseAttribute);
	lua_register(m_luaState, "doItemEraseRawAttribute", LuaInterface::luaDoItemEraseRawAttribute);

	// doItemSetDuration(uid, duration)
	lua_register(m_luaState, "doItemSetDuration", LuaInterface::luaDoItemSetDuration);

	// getItemDurationTime(uid)
	lua_register(m_luaState, "getItemDurationTime", LuaInterface::luaGetItemDurationTime);

	// getItemWeight(uid[, precise = true])
	lua_register(m_luaState, "getItemWeight", LuaInterface::luaGetItemWeight);

	// getItemParent(uid)
	lua_register(m_luaState, "getItemParent", LuaInterface::luaGetItemParent);

	// hasItemProperty(uid, prop)
	lua_register(m_luaState, "hasItemProperty", LuaInterface::luaHasItemProperty);

	// hasPlayerClient(cid)
	lua_register(m_luaState, "hasPlayerClient", LuaInterface::luaHasPlayerClient);

	// hasMonsterRaid(cid)
	lua_register(m_luaState, "hasMonsterRaid", LuaInterface::luaHasMonsterRaid);

	// isIpBanished(ip[, mask])
	lua_register(m_luaState, "isIpBanished", LuaInterface::luaIsIpBanished);

	// isPlayerBanished(name/guid, type)
	lua_register(m_luaState, "isPlayerBanished", LuaInterface::luaIsPlayerBanished);

	// isAccountBanished(accountId[, playerId])
	lua_register(m_luaState, "isAccountBanished", LuaInterface::luaIsAccountBanished);

	// doAddIpBanishment(...)
	lua_register(m_luaState, "doAddIpBanishment", LuaInterface::luaDoAddIpBanishment);

	// doAddPlayerBanishment(...)
	lua_register(m_luaState, "doAddPlayerBanishment", LuaInterface::luaDoAddPlayerBanishment);

	// doAddAccountBanishment(...)
	lua_register(m_luaState, "doAddAccountBanishment", LuaInterface::luaDoAddAccountBanishment);

	// doAddAccountWarnings(...)
	lua_register(m_luaState, "doAddAccountWarnings", LuaInterface::luaDoAddAccountWarnings);

	// getAccountWarnings(accountId)
	lua_register(m_luaState, "getAccountWarnings", LuaInterface::luaGetAccountWarnings);

	// doAddNotation(...)
	lua_register(m_luaState, "doAddNotation", LuaInterface::luaDoAddNotation);

	// doAddStatement(...)
	lua_register(m_luaState, "doAddStatement", LuaInterface::luaDoAddStatement);

	// doRemoveIpBanishment(ip[, mask])
	lua_register(m_luaState, "doRemoveIpBanishment", LuaInterface::luaDoRemoveIpBanishment);

	// doRemovePlayerBanishment(name/guid, type)
	lua_register(m_luaState, "doRemovePlayerBanishment", LuaInterface::luaDoRemovePlayerBanishment);

	// doRemoveAccountBanishment(accountId[, playerId])
	lua_register(m_luaState, "doRemoveAccountBanishment", LuaInterface::luaDoRemoveAccountBanishment);

	// doRemoveNotations(accountId[, playerId])
	lua_register(m_luaState, "doRemoveNotations", LuaInterface::luaDoRemoveNotations);

	// getNotationsCount(accountId[, playerId])
	lua_register(m_luaState, "getNotationsCount", LuaInterface::luaGetNotationsCount);

	// getBanData(value[, type[, param]])
	lua_register(m_luaState, "getBanData", LuaInterface::luaGetBanData);

	// getBanList(type[, value[, param]])
	lua_register(m_luaState, "getBanList", LuaInterface::luaGetBanList);

	// getExperienceStage(level)
	lua_register(m_luaState, "getExperienceStage", LuaInterface::luaGetExperienceStage);

	// getDataDir()
	lua_register(m_luaState, "getDataDir", LuaInterface::luaGetDataDir);

	// getLogsDir()
	lua_register(m_luaState, "getLogsDir", LuaInterface::luaGetLogsDir);

	// getConfigFile()
	lua_register(m_luaState, "getConfigFile", LuaInterface::luaGetConfigFile);

	// isPlayerUsingOtclient(cid)
	lua_register(m_luaState, "isPlayerUsingOtclient", LuaInterface::luaIsPlayerUsingOtclient);

	// doSendPlayerExtendedOpcode(cid, opcode, buffer)
	lua_register(m_luaState, "doSendPlayerExtendedOpcode", LuaInterface::luaDoSendPlayerExtendedOpcode);

	// getConfigValue(key)
	lua_register(m_luaState, "getConfigValue", LuaInterface::luaGetConfigValue);

	// getModList()
	lua_register(m_luaState, "getModList", LuaInterface::luaGetModList);

	// getHighscoreString(skillId)
	lua_register(m_luaState, "getHighscoreString", LuaInterface::luaGetHighscoreString);

	// getWaypointPosition(name)
	lua_register(m_luaState, "getWaypointPosition", LuaInterface::luaGetWaypointPosition);

	// doWaypointAddTemporial(name, pos)
	lua_register(m_luaState, "doWaypointAddTemporial", LuaInterface::luaDoWaypointAddTemporial);

	// getGameState()
	lua_register(m_luaState, "getGameState", LuaInterface::luaGetGameState);

	// doSetGameState(id)
	lua_register(m_luaState, "doSetGameState", LuaInterface::luaDoSetGameState);

	// doExecuteRaid(name)
	lua_register(m_luaState, "doExecuteRaid", LuaInterface::luaDoExecuteRaid);

	// doCreatureExecuteTalkAction(cid, text[, ignoreAccess = false[, channelId = CHANNEL_DEFAULT]])
	lua_register(m_luaState, "doCreatureExecuteTalkAction", LuaInterface::luaDoCreatureExecuteTalkAction);

	// doReloadInfo(id[, cid])
	lua_register(m_luaState, "doReloadInfo", LuaInterface::luaDoReloadInfo);

	// doSaveServer([flags = 13])
	lua_register(m_luaState, "doSaveServer", LuaInterface::luaDoSaveServer);
	lua_register(m_luaState, "doGlobalSave", LuaInterface::luaDoGlobalSave);

	// doSaveHouse({list})
	lua_register(m_luaState, "doSaveHouse", LuaInterface::luaDoSaveHouse);

	// doCleanHouse(houseId)
	lua_register(m_luaState, "doCleanHouse", LuaInterface::luaDoCleanHouse);

	// doCleanMap()
	lua_register(m_luaState, "doCleanMap", LuaInterface::luaDoCleanMap);

	// doRefreshMap()
	lua_register(m_luaState, "doRefreshMap", LuaInterface::luaDoRefreshMap);

	// doPlayerSetWalkthrough(cid, uid, walkthrough)
	lua_register(m_luaState, "doPlayerSetWalkthrough", LuaInterface::luaDoPlayerSetWalkthrough);

	// doGuildAddEnemy(guild, enemy, war, type)
	lua_register(m_luaState, "doGuildAddEnemy", LuaInterface::luaDoGuildAddEnemy);

	// doGuildRemoveEnemy(guild, enemy)
	lua_register(m_luaState, "doGuildRemoveEnemy", LuaInterface::luaDoGuildRemoveEnemy);

	// doNpcSellItemDrop(cid, itemid, subtype, amount)
	lua_register(m_luaState, "doNpcSellItemDrop", LuaInterface::luaDoNpcSellItemDrop);

	// Software
	lua_register(m_luaState, "getNetworkVersion", LuaInterface::luaGetNetworkVersion);
	lua_register(m_luaState, "getPlatform", LuaInterface::luaGetPlatform);
	lua_register(m_luaState, "getCompiler", LuaInterface::luaGetCompiler);
	lua_register(m_luaState, "getXMLVersion", LuaInterface::luaGetXMLVersion);
	lua_register(m_luaState, "getLuaVersion", LuaInterface::luaGetLuaVersion);
	lua_register(m_luaState, "getAdditionalLibraryVersions", LuaInterface::luaGetAdditionalLibraryVersions);
	lua_register(m_luaState, "getServerName", LuaInterface::luaGetServerName);
	lua_register(m_luaState, "getServerVersion", LuaInterface::luaGetServerVersion);
	lua_register(m_luaState, "getServerCodename", LuaInterface::luaGetServerCodename);
	lua_register(m_luaState, "getServerDevelopers", LuaInterface::luaGetServerDevelopers);
	lua_register(m_luaState, "getServerArchitecture", LuaInterface::luaGetServerArchitecture);
	lua_register(m_luaState, "getServerOS", LuaInterface::luaGetServerOS);
	lua_register(m_luaState, "getServerBuildDate", LuaInterface::luaGetServerBuildDate);
	lua_register(m_luaState, "getServerBuildMode", LuaInterface::luaGetServerBuildMode);
	lua_register(m_luaState, "getServerDiagnostics", LuaInterface::luaGetServerDiagnostics);

	// doUpdateHouseAuctions()
	lua_register(m_luaState, "doUpdateHouseAuctions", LuaInterface::luaDoUpdateHouseAuctions);

	// loadmodlib(lib)
	lua_register(m_luaState, "loadmodlib", LuaInterface::luaL_loadmodlib);

	// domodlib(lib)
	lua_register(m_luaState, "domodlib", LuaInterface::luaL_domodlib);

	// dodirectory(dir[, recursively = false])
	lua_register(m_luaState, "dodirectory", LuaInterface::luaL_dodirectory);

	// errors(var)
	lua_register(m_luaState, "errors", LuaInterface::luaL_errors);

	// os table: extend Lua's standard library without replacing os.time/os.clock.
	lua_getglobal(m_luaState, "os");
	if (lua_istable(m_luaState, -1))
		luaL_setfuncs(m_luaState, LuaInterface::luaSystemTable, 0);

	lua_pop(m_luaState, 1);

	// db table
	lua_newtable(m_luaState);
	luaL_setfuncs(m_luaState, LuaInterface::luaDatabaseTable, 0);
	lua_setglobal(m_luaState, "db");

	// result table
	lua_newtable(m_luaState);
	luaL_setfuncs(m_luaState, LuaInterface::luaResultTable, 0);
	lua_setglobal(m_luaState, "result");

	// bit table
	lua_newtable(m_luaState);
	luaL_setfuncs(m_luaState, LuaInterface::luaBitTable, 0);
	lua_setglobal(m_luaState, "bit");

	// std table
	lua_newtable(m_luaState);
	luaL_setfuncs(m_luaState, LuaInterface::luaStdTable, 0);
	lua_setglobal(m_luaState, "std");
}

int32_t LuaInterface::luaDoAddItemToParentEx(lua_State* L)
{
	// doAddItemToParentEx(itemuid, virtuid)
	const uint32_t virtuid = static_cast<uint32_t>(popNumber(L));
	const uint32_t itemuid = static_cast<uint32_t>(popNumber(L));

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoAddItemToParentEx: script environment not available");
		lua_pushinteger(L, RET_NOTPOSSIBLE);
		return 1;
	}

	Item* source = env->getItemByUID(itemuid);
	Item* item = env->getItemByUID(virtuid);
	if (!source || !item || !source->getParent() || item->getParent() != VirtualCylinder::virtualCylinder)
	{
		lua_pushinteger(L, RET_NOTPOSSIBLE);
		return 1;
	}

	const ReturnValue ret = g_game.internalAddItem(nullptr, source->getParent(), item);
	if (ret == RET_NOERROR)
	{
		env->removeTempItem(env, item);
	}

	lua_pushinteger(L, ret);
	return 1;
}

int32_t LuaInterface::luaRegisterOutfitAddonAttributes(lua_State* L)
{
	// registerOutfitAddonAttributes(looktype, addonMask, vocationId, skills)
	if (lua_gettop(L) != 4 || !lua_istable(L, 4))
	{
		lua_pushboolean(L, false);
		return 1;
	}

	const uint32_t vocationId = static_cast<uint32_t>(lua_tointeger(L, 3));
	const uint16_t addonMask = static_cast<uint16_t>(lua_tointeger(L, 2));
	const uint32_t lookType = static_cast<uint32_t>(lua_tointeger(L, 1));
	Outfits::LuaAddonAttributes attributes;

	const char* skillNames[] = {"fist", "club", "sword", "axe", "distance", "shield", "fishing"};
	for (uint32_t skill = SKILL_FIRST; skill <= SKILL_LAST; ++skill)
	{
		lua_getfield(L, 4, skillNames[skill]);
		if (!lua_isnil(L, -1) && !lua_isnumber(L, -1))
		{
			lua_pop(L, 1);
			lua_pushboolean(L, false);
			return 1;
		}

		if (lua_isnumber(L, -1))
			attributes.skills[skill] = static_cast<int32_t>(lua_tointeger(L, -1));

		lua_pop(L, 1);
	}

	const char* percentNames[] = {
		"percentFist", "percentClub", "percentSword", "percentAxe",
		"percentDistance", "percentShield", "percentFishing"
	};
	for (uint32_t skill = SKILL_FIRST; skill <= SKILL_LAST; ++skill)
	{
		lua_getfield(L, 4, percentNames[skill]);
		if (!lua_isnil(L, -1) && !lua_isnumber(L, -1))
		{
			lua_pop(L, 1);
			lua_pushboolean(L, false);
			return 1;
		}

		if (lua_isnumber(L, -1))
			attributes.skillsPercent[skill] = static_cast<int32_t>(lua_tointeger(L, -1));

		lua_pop(L, 1);
	}

	const char* numericNames[] = {"speed", "attackSpeed", "healthGain", "healthTicks", "manaGain", "manaTicks", "conditionSuppressions"};
	int32_t* numericValues[] = {
		&attributes.speed, &attributes.attackSpeed, &attributes.healthGain, &attributes.healthTicks,
		&attributes.manaGain, &attributes.manaTicks, &attributes.conditionSuppressions
	};
	for (uint32_t i = 0; i < sizeof(numericNames) / sizeof(numericNames[0]); ++i)
	{
		lua_getfield(L, 4, numericNames[i]);
		if (!lua_isnil(L, -1) && !lua_isnumber(L, -1))
		{
			lua_pop(L, 1);
			lua_pushboolean(L, false);
			return 1;
		}

		if (lua_isnumber(L, -1))
			*numericValues[i] = static_cast<int32_t>(lua_tointeger(L, -1));

		lua_pop(L, 1);
	}

	const char* booleanNames[] = {"suppressFire"};
	bool* booleanValues[] = {nullptr};
	for (uint32_t i = 0; i < sizeof(booleanNames) / sizeof(booleanNames[0]); ++i)
	{
		lua_getfield(L, 4, booleanNames[i]);
		if (!lua_isnil(L, -1) && !lua_isboolean(L, -1))
		{
			lua_pop(L, 1);
			lua_pushboolean(L, false);
			return 1;
		}

		if (lua_isboolean(L, -1))
		{
			const bool value = lua_toboolean(L, -1) != 0;
			if (booleanValues[i])
				*booleanValues[i] = value;
			else if (value)
				attributes.conditionSuppressions |= CONDITION_FIRE;
		}

		lua_pop(L, 1);
	}

	for (uint32_t bit = 0; bit < 32; ++bit)
	{
		if (static_cast<uint32_t>(attributes.conditionSuppressions) & (uint32_t(1) << bit))
			attributes.conditionSuppressionChance[bit] = 100;
	}

	lua_getfield(L, 4, "suppress");
	if (!lua_isnil(L, -1) && !lua_istable(L, -1))
	{
		lua_pop(L, 1);
		lua_pushboolean(L, false);
		return 1;
	}

	if (lua_istable(L, -1))
	{
		const char* conditionNames[] = {
			"poison", "fire", "energy", "bleeding", "paralyze", "drunk",
			"drown", "freeze", "freezing", "dazzled", "cursed", "regeneration"
		};
		const ConditionType_t conditionTypes[] = {
			CONDITION_POISON, CONDITION_FIRE, CONDITION_ENERGY, CONDITION_BLEEDING,
			CONDITION_PARALYZE, CONDITION_DRUNK, CONDITION_DROWN, CONDITION_FREEZE,
			CONDITION_FREEZING, CONDITION_DAZZLED, CONDITION_CURSED, CONDITION_REGENERATION
		};
		for (uint32_t i = 0; i < sizeof(conditionNames) / sizeof(conditionNames[0]); ++i)
		{
			lua_getfield(L, -1, conditionNames[i]);
			if (!lua_isnil(L, -1) && !lua_isboolean(L, -1) && !lua_istable(L, -1))
			{
				lua_pop(L, 2);
				lua_pushboolean(L, false);
				return 1;
			}

			if (lua_isboolean(L, -1) && lua_toboolean(L, -1))
			{
				attributes.conditionSuppressions |= conditionTypes[i];
				uint32_t bit = 0;
				uint32_t value = static_cast<uint32_t>(conditionTypes[i]);
				while (value > 1)
				{
					value >>= 1;
					++bit;
				}

				attributes.conditionSuppressionChance[bit] = 100;
			}
			else if (lua_istable(L, -1))
			{
				lua_getfield(L, -1, "chance");
				if (!lua_isnumber(L, -1))
				{
					lua_pop(L, 3);
					lua_pushboolean(L, false);
					return 1;
				}

				attributes.conditionSuppressions |= conditionTypes[i];
				uint32_t bit = 0;
				uint32_t value = static_cast<uint32_t>(conditionTypes[i]);
				while (value > 1)
				{
					value >>= 1;
					++bit;
				}

				attributes.conditionSuppressionChance[bit] = static_cast<int16_t>(lua_tointeger(L, -1));
				lua_pop(L, 1);
			}

			lua_pop(L, 1);
		}
	}

	lua_pop(L, 1);

	const char* combatNames[] = {
		"physical", "energy", "earth", "fire", "undefined", "lifedrain",
		"manadrain", "healing", "drown", "ice", "holy", "death"
	};
	const CombatType_t combatTypes[] = {
		COMBAT_PHYSICALDAMAGE, COMBAT_ENERGYDAMAGE, COMBAT_EARTHDAMAGE, COMBAT_FIREDAMAGE,
		COMBAT_UNDEFINEDDAMAGE, COMBAT_LIFEDRAIN, COMBAT_MANADRAIN, COMBAT_HEALING,
		COMBAT_DROWNDAMAGE, COMBAT_ICEDAMAGE, COMBAT_HOLYDAMAGE, COMBAT_DEATHDAMAGE
	};

	lua_getfield(L, 4, "reflect");
	if (!lua_isnil(L, -1) && !lua_istable(L, -1))
	{
		lua_pop(L, 1);
		lua_pushboolean(L, false);
		return 1;
	}

	if (lua_istable(L, -1))
	{
		for (uint32_t i = 0; i < sizeof(combatNames) / sizeof(combatNames[0]); ++i)
		{
			lua_getfield(L, -1, combatNames[i]);
			if (!lua_isnil(L, -1) && !lua_istable(L, -1))
			{
				lua_pop(L, 2);
				lua_pushboolean(L, false);
				return 1;
			}

			if (lua_istable(L, -1))
			{
				lua_getfield(L, -1, "percent");
				if (!lua_isnil(L, -1) && !lua_isnumber(L, -1))
				{
					lua_pop(L, 3);
					lua_pushboolean(L, false);
					return 1;
				}

				if (lua_isnumber(L, -1))
					attributes.reflect[REFLECT_PERCENT][combatTypes[i]] = static_cast<int16_t>(lua_tointeger(L, -1));

				lua_pop(L, 1);

				lua_getfield(L, -1, "chance");
				if (!lua_isnil(L, -1) && !lua_isnumber(L, -1))
				{
					lua_pop(L, 3);
					lua_pushboolean(L, false);
					return 1;
				}

				if (lua_isnil(L, -1))
					attributes.reflect[REFLECT_CHANCE][combatTypes[i]] = 100;
				else if (lua_isnumber(L, -1))
					attributes.reflect[REFLECT_CHANCE][combatTypes[i]] = static_cast<int16_t>(lua_tointeger(L, -1));

				lua_pop(L, 1);
			}

			lua_pop(L, 1);
		}
	}

	lua_pop(L, 1);

	lua_getfield(L, 4, "absorb");
	if (!lua_isnil(L, -1) && !lua_istable(L, -1))
	{
		lua_pop(L, 1);
		lua_pushboolean(L, false);
		return 1;
	}

	if (lua_istable(L, -1))
	{
		for (uint32_t i = 0; i < sizeof(combatNames) / sizeof(combatNames[0]); ++i)
		{
			lua_getfield(L, -1, combatNames[i]);
			if (!lua_isnil(L, -1) && !lua_isnumber(L, -1) && !lua_istable(L, -1))
			{
				lua_pop(L, 2);
				lua_pushboolean(L, false);
				return 1;
			}

			if (lua_isnumber(L, -1))
			{
				attributes.absorb[combatTypes[i]] = static_cast<int16_t>(lua_tointeger(L, -1));
				attributes.absorbChance[combatTypes[i]] = 100;
			}
			else if (lua_istable(L, -1))
			{
				lua_getfield(L, -1, "percent");
				if (!lua_isnumber(L, -1))
				{
					lua_pop(L, 3);
					lua_pushboolean(L, false);
					return 1;
				}

				attributes.absorb[combatTypes[i]] = static_cast<int16_t>(lua_tointeger(L, -1));
				lua_pop(L, 1);

				lua_getfield(L, -1, "chance");
				if (lua_isnil(L, -1))
					attributes.absorbChance[combatTypes[i]] = 100;
				else if (lua_isnumber(L, -1))
					attributes.absorbChance[combatTypes[i]] = static_cast<int16_t>(lua_tointeger(L, -1));
				else
				{
					lua_pop(L, 3);
					lua_pushboolean(L, false);
					return 1;
				}

				lua_pop(L, 1);
			}

			lua_pop(L, 1);
		}
	}

	lua_pop(L, 1);

	lua_pushboolean(L, Outfits::registerLuaAddonAttributes(lookType, addonMask, vocationId, attributes));
	return 1;
}

const luaL_Reg LuaInterface::luaSystemTable[] = {
	// os.mtime()
	{"mtime", LuaInterface::luaSystemTime},

	{nullptr, nullptr}
};

const luaL_Reg LuaInterface::luaDatabaseTable[] = {
	// db.query(query)
	{"query", LuaInterface::luaDatabaseExecute},

	// db.storeQuery(query)
	{"storeQuery", LuaInterface::luaDatabaseStoreQuery},

	// db.escapeString(str)
	{"escapeString", LuaInterface::luaDatabaseEscapeString},

	// db.escapeBlob(s, length)
	{"escapeBlob", LuaInterface::luaDatabaseEscapeBlob},

	// db.lastInsertId()
	{"lastInsertId", LuaInterface::luaDatabaseLastInsertId},

	// db.stringComparer()
	{"stringComparer", LuaInterface::luaDatabaseStringComparer},

	// db.updateLimiter()
	{"updateLimiter", LuaInterface::luaDatabaseUpdateLimiter},

	// db.connected()
	{"connected", LuaInterface::luaDatabaseConnected},

	// db.tableExists(name)
	{"tableExists", LuaInterface::luaDatabaseTableExists},

	// db.transBegin()
	{"transBegin", LuaInterface::luaDatabaseTransBegin},

	// db.transRollback()
	{"transRollback", LuaInterface::luaDatabaseTransRollback},

	// db.transCommit()
	{"transCommit", LuaInterface::luaDatabaseTransCommit},

	// db.atomic(callback)
	{"atomic", LuaInterface::luaDatabaseAtomic},

	{nullptr, nullptr}
};

const luaL_Reg LuaInterface::luaResultTable[] = {
	// result.getDataInt(resId, s)
	{"getDataInt", LuaInterface::luaResultGetDataInt},

	// result.getDataLong(resId, s)
	{"getDataLong", LuaInterface::luaResultGetDataLong},

	// result.getDataString(resId, s)
	{"getDataString", LuaInterface::luaResultGetDataString},

	// result.getDataStream(resId, s, length)
	{"getDataStream", LuaInterface::luaResultGetDataStream},

	// result.next(resId)
	{"next", LuaInterface::luaResultNext},

	// result.free(resId)
	{"free", LuaInterface::luaResultFree},

	{nullptr, nullptr}
};

constexpr luaL_Reg LuaInterface::luaBitTable[] = {
	// {"cast", LuaInterface::luaBitCast},
	{"bnot", LuaInterface::luaBitNot},
	{"band", LuaInterface::luaBitAnd},
	{"bor", LuaInterface::luaBitOr},
	{"bxor", LuaInterface::luaBitXor},
	{"lshift", LuaInterface::luaBitLeftShift},
	{"rshift", LuaInterface::luaBitRightShift},
	// {"arshift", LuaInterface::luaBitArithmeticalRightShift},

	// {"ucast", LuaInterface::luaBitUCast},
	{"ubnot", LuaInterface::luaBitUNot},
	{"uband", LuaInterface::luaBitUAnd},
	{"ubor", LuaInterface::luaBitUOr},
	{"ubxor", LuaInterface::luaBitUXor},
	{"ulshift", LuaInterface::luaBitULeftShift},
	{"urshift", LuaInterface::luaBitURightShift},
	// {"uarshift", LuaInterface::luaBitUArithmeticalRightShift},

	{nullptr, nullptr}
};

constexpr luaL_Reg LuaInterface::luaStdTable[] = {
	{"cout", LuaInterface::luaStdCout},
	{"clog", LuaInterface::luaStdClog},
	{"cerr", LuaInterface::luaStdCerr},
	{"sha1", LuaInterface::luaStdSHA1},
	{"checkName", LuaInterface::luaStdCheckName},
	{nullptr, nullptr}
};

int32_t LuaInterface::internalGetPlayerInfo(lua_State* L, PlayerInfo_t info)
{
	if (lua_gettop(L) < 1 || !luaTruncatedNumberInRange(L, -1, 0, std::numeric_limits<uint32_t>::max()))
	{
		errorEx("internalGetPlayerInfo: invalid player uid");
		lua_pushboolean(L, false);
		return 1;
	}
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("internalGetPlayerInfo: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	const uint32_t uid = static_cast<uint32_t>(popNumber(L));
	const Player* player = env->getPlayerByUID(uid);
	if (!player)
	{
		std::ostringstream s;
		s << getError(LUA_ERROR_PLAYER_NOT_FOUND) << " when requesting player info #" << static_cast<int>(info);
		errorEx(s.str());

		lua_pushboolean(L, false);
		return 1;
	}

	int64_t value = 0;
	switch (info)
	{
		// string results (push and return immediately)
		case PlayerInfoNameDescription:
		{
			const std::string& v = player->getNameDescription();
			lua_pushlstring(L, v.c_str(), static_cast<size_t>(v.size()));
			return 1;
		}
		case PlayerInfoSpecialDescription:
		{
			const std::string& v = player->getSpecialDescription();
			lua_pushlstring(L, v.c_str(), static_cast<size_t>(v.size()));
			return 1;
		}
		case PlayerInfoAccount:
		{
			const std::string& v = player->getAccountName();
			lua_pushlstring(L, v.c_str(), static_cast<size_t>(v.size()));
			return 1;
		}
		case PlayerInfoGuildName:
		{
			const std::string& v = player->getGuildName();
			lua_pushlstring(L, v.c_str(), static_cast<size_t>(v.size()));
			return 1;
		}
		case PlayerInfoGuildRank:
		{
			const std::string& v = player->getRankName();
			lua_pushlstring(L, v.c_str(), static_cast<size_t>(v.size()));
			return 1;
		}
		case PlayerInfoGuildNick:
		{
			const std::string& v = player->getGuildNick();
			lua_pushlstring(L, v.c_str(), static_cast<size_t>(v.size()));
			return 1;
		}
		// boolean results (push and return immediately)
		case PlayerInfoLossSkill:
			lua_pushboolean(L, player->getLossSkill());
			return 1;
		case PlayerInfoPzLock:
			lua_pushboolean(L, player->isPzLocked());
			return 1;
		case PlayerInfoSaving:
			lua_pushboolean(L, player->isSaving());
			return 1;
		case PlayerInfoProtected:
			lua_pushboolean(L, player->isProtected());
			return 1;
		case PlayerInfoOutfitWindow:
			player->sendOutfitWindow();
			lua_pushboolean(L, true);
			return 1;
		case PlayerInfoClient:
			lua_pushboolean(L, player->hasClient());
			return 1;
		case PlayerInfoBalance:
			lua_pushinteger(L, g_config.getBool(ConfigManager::BANK_SYSTEM) ? static_cast<lua_Integer>(player->balance) : 0);
			return 1;

		// numeric results (set value and break to push at end)
		case PlayerInfoAccess:
			value = player->getAccess();
			break;
		case PlayerInfoGhostAccess:
			value = player->getGhostAccess();
			break;
		case PlayerInfoLevel:
			value = player->getLevel();
			break;
		case PlayerInfoExperience:
			value = player->getExperience();
			break;
		case PlayerInfoManaSpent:
			value = player->getSpentMana();
			break;
		case PlayerInfoTown:
			value = player->getTown();
			break;
		case PlayerInfoPromotionLevel:
			value = player->getPromotionLevel();
			break;
		case PlayerInfoGUID:
			value = static_cast<int64_t>(player->getGUID());
			break;
		case PlayerInfoAccountId:
			value = static_cast<int64_t>(player->getAccount());
			break;
		case PlayerInfoPremiumDays:
			value = player->getPremiumDays();
			break;
		case PlayerInfoFood:
		{
			if (const Condition* condition = player->getCondition(CONDITION_REGENERATION, CONDITIONID_DEFAULT))
			{
				value = static_cast<int64_t>(condition->getTicks() / 1000);
			}
			else
			{
				value = 0;
			}
			break;
		}
		case PlayerInfoVocation:
			value = player->getVocationId();
			break;
		case PlayerInfoMoney:
			value = static_cast<int64_t>(g_game.getMoney(player));
			break;
		case PlayerInfoFreeCap:
			value = static_cast<int64_t>(player->getFreeCapacity());
			break;
		case PlayerInfoGuildId:
			value = player->getGuildId();
			break;
		case PlayerInfoGuildRankId:
			value = player->getRankId();
			break;
		case PlayerInfoGuildLevel:
			value = player->getGuildLevel();
			break;
		case PlayerInfoGroupId:
			value = player->getGroupId();
			break;
		case PlayerInfoStamina:
			value = player->getStaminaMinutes();
			break;
		case PlayerInfoMarriage:
			value = static_cast<int64_t>(player->marriage);
			break;
		case PlayerInfoIp:
			value = static_cast<int64_t>(player->getIP());
			break;
		case PlayerInfoSkullEnd:
			value = static_cast<int64_t>(player->getSkullEnd());
			break;
		case PlayerInfoIdleTime:
			value = static_cast<int64_t>(player->getIdleTime());
			break;
		case PlayerInfoLastLoad:
			value = static_cast<int64_t>(player->getLastLoad());
			break;
		case PlayerInfoLastLogin:
			value = static_cast<int64_t>(player->getLastLogin());
			break;
		case PlayerInfoAccountManager:
			value = static_cast<int64_t>(player->accountManager);
			break;
		case PlayerInfoTradeState:
			value = static_cast<int64_t>(player->tradeState);
			break;
		case PlayerInfoOperatingSystem:
			// operating system may be represented as an integer code
			value = static_cast<int64_t>(player->getOperatingSystem());
			break;
		case PlayerInfoClientVersion:
			value = static_cast<int64_t>(player->getClientVersion());
			break;
		default:
			errorEx("Unknown player info #" + std::to_string(static_cast<int>(info)));
			value = 0;
			break;
	}

	// push numeric result
	lua_pushinteger(L, static_cast<lua_Integer>(value));
	return 1;
}

// getPlayer[Info](uid)
int32_t LuaInterface::luaGetPlayerNameDescription(lua_State* L)
{
	return internalGetPlayerInfo(L, PlayerInfoNameDescription);
}

int32_t LuaInterface::luaGetPlayerSpecialDescription(lua_State* L)
{
	return internalGetPlayerInfo(L, PlayerInfoSpecialDescription);
}

int32_t LuaInterface::luaGetPlayerFood(lua_State* L)
{
	return internalGetPlayerInfo(L, PlayerInfoFood);
}

int32_t LuaInterface::luaGetPlayerAccess(lua_State* L)
{
	return internalGetPlayerInfo(L, PlayerInfoAccess);
}

int32_t LuaInterface::luaGetPlayerGhostAccess(lua_State* L)
{
	return internalGetPlayerInfo(L, PlayerInfoGhostAccess);
}

int32_t LuaInterface::luaGetPlayerLevel(lua_State* L)
{
	return internalGetPlayerInfo(L, PlayerInfoLevel);
}

int32_t LuaInterface::luaGetPlayerExperience(lua_State* L)
{
	return internalGetPlayerInfo(L, PlayerInfoExperience);
}

int32_t LuaInterface::luaGetPlayerSpentMana(lua_State* L)
{
	return internalGetPlayerInfo(L, PlayerInfoManaSpent);
}

int32_t LuaInterface::luaGetPlayerVocation(lua_State* L)
{
	return internalGetPlayerInfo(L, PlayerInfoVocation);
}

int32_t LuaInterface::luaGetPlayerMoney(lua_State* L)
{
	return internalGetPlayerInfo(L, PlayerInfoMoney);
}

int32_t LuaInterface::luaGetPlayerFreeCap(lua_State* L)
{
	return internalGetPlayerInfo(L, PlayerInfoFreeCap);
}

int32_t LuaInterface::luaGetPlayerGuildId(lua_State* L)
{
	return internalGetPlayerInfo(L, PlayerInfoGuildId);
}

int32_t LuaInterface::luaGetPlayerGuildName(lua_State* L)
{
	return internalGetPlayerInfo(L, PlayerInfoGuildName);
}

int32_t LuaInterface::luaGetPlayerGuildRankId(lua_State* L)
{
	return internalGetPlayerInfo(L, PlayerInfoGuildRankId);
}

int32_t LuaInterface::luaGetPlayerGuildRank(lua_State* L)
{
	return internalGetPlayerInfo(L, PlayerInfoGuildRank);
}

int32_t LuaInterface::luaGetPlayerGuildLevel(lua_State* L)
{
	return internalGetPlayerInfo(L, PlayerInfoGuildLevel);
}

int32_t LuaInterface::luaGetPlayerGuildNick(lua_State* L)
{
	return internalGetPlayerInfo(L, PlayerInfoGuildNick);
}

int32_t LuaInterface::luaGetPlayerTown(lua_State* L)
{
	return internalGetPlayerInfo(L, PlayerInfoTown);
}

int32_t LuaInterface::luaGetPlayerPromotionLevel(lua_State* L)
{
	return internalGetPlayerInfo(L, PlayerInfoPromotionLevel);
}

int32_t LuaInterface::luaGetPlayerGroupId(lua_State* L)
{
	return internalGetPlayerInfo(L, PlayerInfoGroupId);
}

int32_t LuaInterface::luaGetPlayerGUID(lua_State* L)
{
	return internalGetPlayerInfo(L, PlayerInfoGUID);
}

int32_t LuaInterface::luaGetPlayerAccountId(lua_State* L)
{
	return internalGetPlayerInfo(L, PlayerInfoAccountId);
}

int32_t LuaInterface::luaGetPlayerAccount(lua_State* L)
{
	return internalGetPlayerInfo(L, PlayerInfoAccount);
}

int32_t LuaInterface::luaGetPlayerPremiumDays(lua_State* L)
{
	return internalGetPlayerInfo(L, PlayerInfoPremiumDays);
}

int32_t LuaInterface::luaGetPlayerBalance(lua_State* L)
{
	return internalGetPlayerInfo(L, PlayerInfoBalance);
}

int32_t LuaInterface::luaGetPlayerStamina(lua_State* L)
{
	return internalGetPlayerInfo(L, PlayerInfoStamina);
}

int32_t LuaInterface::luaGetPlayerLossSkill(lua_State* L)
{
	return internalGetPlayerInfo(L, PlayerInfoLossSkill);
}

int32_t LuaInterface::luaGetPlayerPartner(lua_State* L)
{
	return internalGetPlayerInfo(L, PlayerInfoMarriage);
}

int32_t LuaInterface::luaIsPlayerPzLocked(lua_State* L)
{
	return internalGetPlayerInfo(L, PlayerInfoPzLock);
}

int32_t LuaInterface::luaIsPlayerSaving(lua_State* L)
{
	return internalGetPlayerInfo(L, PlayerInfoSaving);
}

int32_t LuaInterface::luaIsPlayerProtected(lua_State* L)
{
	return internalGetPlayerInfo(L, PlayerInfoProtected);
}

int32_t LuaInterface::luaGetPlayerIp(lua_State* L)
{
	return internalGetPlayerInfo(L, PlayerInfoIp);
}

int32_t LuaInterface::luaGetPlayerSkullEnd(lua_State* L)
{
	return internalGetPlayerInfo(L, PlayerInfoSkullEnd);
}

int32_t LuaInterface::luaDoPlayerSendOutfitWindow(lua_State* L)
{
	return internalGetPlayerInfo(L, PlayerInfoOutfitWindow);
}

int32_t LuaInterface::luaGetPlayerIdleTime(lua_State* L)
{
	return internalGetPlayerInfo(L, PlayerInfoIdleTime);
}

int32_t LuaInterface::luaHasPlayerClient(lua_State* L)
{
	return internalGetPlayerInfo(L, PlayerInfoClient);
}

int32_t LuaInterface::luaGetPlayerLastLoad(lua_State* L)
{
	return internalGetPlayerInfo(L, PlayerInfoLastLoad);
}

int32_t LuaInterface::luaGetPlayerLastLogin(lua_State* L)
{
	return internalGetPlayerInfo(L, PlayerInfoLastLogin);
}

int32_t LuaInterface::luaGetPlayerAccountManager(lua_State* L)
{
	return internalGetPlayerInfo(L, PlayerInfoAccountManager);
}

int32_t LuaInterface::luaGetPlayerTradeState(lua_State* L)
{
	return internalGetPlayerInfo(L, PlayerInfoTradeState);
}

int32_t LuaInterface::luaGetPlayerOperatingSystem(lua_State* L)
{
	return internalGetPlayerInfo(L, PlayerInfoOperatingSystem);
}

int32_t LuaInterface::luaGetPlayerClientVersion(lua_State* L)
{
	return internalGetPlayerInfo(L, PlayerInfoClientVersion);
}

int32_t LuaInterface::luaGetPlayerSex(lua_State* L)
{
	// getPlayerSex(cid[, full = false])
	bool full = false;
	if (lua_gettop(L) > 1)
	{
		full = popBoolean(L);
	}

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetPlayerSex: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	const uint32_t uid = static_cast<uint32_t>(popNumber(L));
	Player* player = env->getPlayerByUID(uid);
	if (!player)
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	else
	{
		lua_pushinteger(L, static_cast<lua_Integer>(player->getSex(full)));
	}
	return 1;
}

int32_t LuaInterface::luaDoPlayerSetNameDescription(lua_State* L)
{
	// doPlayerSetNameDescription(cid, description)
	std::string description = popString(L);

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoPlayerSetNameDescription: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	const uint32_t uid = static_cast<uint32_t>(popNumber(L));
	if (Player* player = env->getPlayerByUID(uid))
	{
		// append description safely
		if (!description.empty())
		{
			player->nameDescription += description;
		}

		lua_pushboolean(L, true);
	}
	else
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaDoPlayerSetSpecialDescription(lua_State* L)
{
	// doPlayerSetSpecialDescription(cid, description)
	std::string description = popString(L);

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoPlayerSetSpecialDescription: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	const uint32_t uid = static_cast<uint32_t>(popNumber(L));
	if (Player* player = env->getPlayerByUID(uid))
	{
		player->setSpecialDescription(description);
		lua_pushboolean(L, true);
	}
	else
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaGetPlayerMagLevel(lua_State* L)
{
	// getPlayerMagLevel(cid[, ignoreModifiers = false])
	bool ignoreModifiers = false;
	if (lua_gettop(L) > 1)
	{
		ignoreModifiers = popBoolean(L);
	}

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetPlayerMagLevel: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	const uint32_t uid = static_cast<uint32_t>(popNumber(L));
	const Player* player = env->getPlayerByUID(uid);
	if (player)
	{
		lua_pushinteger(L, static_cast<lua_Integer>(ignoreModifiers ? player->magLevel : player->getMagicLevel()));
	}
	else
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaGetPlayerRequiredMana(lua_State* L)
{
	// getPlayerRequiredMana(cid, magicLevel)
	if (!luaIntegerInRange(L, -1, 0, std::numeric_limits<uint32_t>::max()))
	{
		errorEx("getPlayerRequiredMana: invalid magic level");
		lua_pushboolean(L, false);
		return 1;
	}
	const uint32_t magLevel = static_cast<uint32_t>(popNumber(L));
	if (!luaTruncatedNumberInRange(L, -1, 0, std::numeric_limits<uint32_t>::max()))
	{
		errorEx("getPlayerRequiredMana: invalid player uid");
		lua_pushboolean(L, false);
		return 1;
	}

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetPlayerRequiredMana: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	const uint32_t uid = static_cast<uint32_t>(popNumber(L));
	Player* player = env->getPlayerByUID(uid);
	if (player && player->vocation)
	{
		uint64_t required;
		if (!player->vocation->tryGetReqMana(magLevel, required) ||
			required > static_cast<uint64_t>(std::numeric_limits<lua_Integer>::max()))
		{
			errorEx("getPlayerRequiredMana: requirement is not representable");
			lua_pushboolean(L, false);
		}
		else
			lua_pushinteger(L, static_cast<lua_Integer>(required));
	}
	else
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaGetPlayerRequiredSkillTries(lua_State* L)
{
	// getPlayerRequiredSkillTries(cid, skill, level)
	if (!luaIntegerInRange(L, -1, 0, std::numeric_limits<int32_t>::max()))
	{
		errorEx("getPlayerRequiredSkillTries: invalid level");
		lua_pushboolean(L, false);
		return 1;
	}
	const int32_t level = static_cast<int32_t>(popNumber(L));
	if (!luaIntegerInRange(L, -1, SKILL_FIRST, SKILL_LAST))
	{
		errorEx("getPlayerRequiredSkillTries: invalid skill");
		lua_pushboolean(L, false);
		return 1;
	}
	const int32_t skill = static_cast<int32_t>(popNumber(L));
	if (!luaTruncatedNumberInRange(L, -1, 0, std::numeric_limits<uint32_t>::max()))
	{
		errorEx("getPlayerRequiredSkillTries: invalid player uid");
		lua_pushboolean(L, false);
		return 1;
	}

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetPlayerRequiredSkillTries: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	const uint32_t uid = static_cast<uint32_t>(popNumber(L));
	Player* player = env->getPlayerByUID(uid);
	if (player && player->vocation)
	{
		uint64_t required;
		if (!player->vocation->tryGetReqSkillTries(skill, level, required) ||
			required > static_cast<uint64_t>(std::numeric_limits<lua_Integer>::max()))
		{
			errorEx("getPlayerRequiredSkillTries: requirement is not representable");
			lua_pushboolean(L, false);
		}
		else
			lua_pushinteger(L, static_cast<lua_Integer>(required));
	}
	else
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaGetPlayerFlagValue(lua_State* L)
{
	// getPlayerFlagValue(cid, flag)
	const uint32_t index = static_cast<uint32_t>(popNumber(L));

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetPlayerFlagValue: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	const uint32_t uid = static_cast<uint32_t>(popNumber(L));
	Player* player = env->getPlayerByUID(uid);
	if (player)
	{
		if (index < PlayerFlag_LastFlag)
		{
			lua_pushboolean(L, player->hasFlag(static_cast<PlayerFlags>(index)));
		}
		else
		{
			errorEx("No valid flag index - " + asString<uint32_t>(index));
			lua_pushboolean(L, false);
		}
	}
	else
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaGetPlayerCustomFlagValue(lua_State* L)
{
	// getPlayerCustomFlagValue(cid, flag)
	const uint32_t index = static_cast<uint32_t>(popNumber(L));

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetPlayerCustomFlagValue: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	const uint32_t uid = static_cast<uint32_t>(popNumber(L));
	Player* player = env->getPlayerByUID(uid);
	if (player)
	{
		if (index < PlayerCustomFlag_LastFlag)
		{
			lua_pushboolean(L, player->hasCustomFlag(static_cast<PlayerCustomFlags>(index)));
		}
		else
		{
			errorEx("No valid flag index - " + asString<uint32_t>(index));
			lua_pushboolean(L, false);
		}
	}
	else
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaDoPlayerLearnInstantSpell(lua_State* L)
{
	// doPlayerLearnInstantSpell(cid, name)
	if (lua_gettop(L) < 2 || !luaTruncatedNumberInRange(L, -2, 0, std::numeric_limits<uint32_t>::max()))
	{
		errorEx("doPlayerLearnInstantSpell: invalid player uid");
		lua_pushboolean(L, false);
		return 1;
	}
	std::string spellName = popString(L);

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoPlayerLearnInstantSpell: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	const uint32_t uid = static_cast<uint32_t>(popNumber(L));
	Player* player = env->getPlayerByUID(uid);
	if (!player)
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	if (spellName.empty())
	{
		lua_pushboolean(L, false);
		return 1;
	}

	InstantSpell* spell = g_spells->getInstantSpellByName(spellName);
	if (!spell)
	{
		lua_pushboolean(L, false);
		return 1;
	}

	player->learnInstantSpell(spell->getName());
	lua_pushboolean(L, true);
	return 1;
}

int32_t LuaInterface::luaDoPlayerUnlearnInstantSpell(lua_State* L)
{
	// doPlayerUnlearnInstantSpell(cid, name)
	if (lua_gettop(L) < 2 || !luaTruncatedNumberInRange(L, -2, 0, std::numeric_limits<uint32_t>::max()))
	{
		errorEx("doPlayerUnlearnInstantSpell: invalid player uid");
		lua_pushboolean(L, false);
		return 1;
	}
	std::string spellName = popString(L);

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoPlayerUnlearnInstantSpell: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	const uint32_t uid = static_cast<uint32_t>(popNumber(L));
	Player* player = env->getPlayerByUID(uid);
	if (!player)
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	if (spellName.empty())
	{
		lua_pushboolean(L, false);
		return 1;
	}

	InstantSpell* spell = g_spells->getInstantSpellByName(spellName);
	if (!spell)
	{
		lua_pushboolean(L, false);
		return 1;
	}

	player->unlearnInstantSpell(spell->getName());
	lua_pushboolean(L, true);
	return 1;
}

int32_t LuaInterface::luaGetPlayerLearnedInstantSpell(lua_State* L)
{
	// getPlayerLearnedInstantSpell(cid, name)
	std::string spellName = popString(L);

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetPlayerLearnedInstantSpell: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Player* player = env->getPlayerByUID(static_cast<uint32_t>(popNumber(L)));
	if (!player)
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	InstantSpell* spell = g_spells->getInstantSpellByName(spellName);
	if (!spell)
	{
		lua_pushboolean(L, false);
		return 1;
	}

	lua_pushboolean(L, player->hasLearnedInstantSpell(spellName));
	return 1;
}

int32_t LuaInterface::luaGetPlayerInstantSpellCount(lua_State* L)
{
	// getPlayerInstantSpellCount(cid)
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetPlayerInstantSpellCount: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Player* player = env->getPlayerByUID(static_cast<uint32_t>(popNumber(L)));
	if (!player)
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	lua_pushinteger(L, static_cast<lua_Integer>(g_spells->getInstantSpellCount(player)));
	return 1;
}

int32_t LuaInterface::luaGetPlayerInstantSpellInfo(lua_State* L)
{
	// getPlayerInstantSpellInfo(cid, index)
	const uint32_t index = static_cast<uint32_t>(popNumber(L));

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetPlayerInstantSpellInfo: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Player* player = env->getPlayerByUID(static_cast<uint32_t>(popNumber(L)));
	if (!player)
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	InstantSpell* spell = g_spells->getInstantSpellByIndex(player, index);
	if (!spell)
	{
		errorEx(getError(LUA_ERROR_SPELL_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	lua_newtable(L);
	setField(L, "name", spell->getName());
	setField(L, "words", spell->getWords());
	setField(L, "level", spell->getLevel());
	setField(L, "mlevel", spell->getMagicLevel());
	setField(L, "mana", spell->getManaCost(player));
	setField(L, "manapercent", spell->getManaPercent());
	return 1;
}

int32_t LuaInterface::luaGetPlayerVocationSpells(lua_State* L)
{
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetPlayerVocationSpells: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Player* player = env->getPlayerByUID(popNumber(L));
	if (!player)
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	lua_newtable(L);
	int32_t index = 1;
	for (const InstantSpell* spell : g_spells->getInstantSpellsForVocation(player->getVocationId()))
	{
		lua_newtable(L);
		setField(L, "name", spell->getName());
		setField(L, "words", spell->getWords());
		setField(L, "level", spell->getLevel());
		setFieldBool(L, "needLearn", spell->isLearnable());
		setFieldBool(L, "premium", spell->isPremium());
		lua_rawseti(L, -2, index++);
	}

	return 1;
}

int32_t LuaInterface::luaGetInstantSpellInfo(lua_State* L)
{
	// getInstantSpellInfo(name)
	const std::string name = popString(L);
	InstantSpell* spell = g_spells->getInstantSpellByName(name);
	if (!spell)
	{
		errorEx(getError(LUA_ERROR_SPELL_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	lua_newtable(L);
	setField(L, "name", spell->getName());
	setField(L, "words", spell->getWords());
	setField(L, "level", spell->getLevel());
	setField(L, "mlevel", spell->getMagicLevel());
	setField(L, "mana", spell->getManaCost(nullptr));
	setField(L, "manapercent", spell->getManaPercent());
	setFieldBool(L, "needLearn", spell->isLearnable());
	return 1;
}

int32_t LuaInterface::luaDoCreatureCastSpell(lua_State* L)
{
	// doCreatureCastSpell(uid, spell)
	std::string spellName = popString(L);

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoCreatureCastSpell: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Creature* creature = env->getCreatureByUID(popNumber(L));
	if (!creature)
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	InstantSpell* spell = g_spells->getInstantSpellByName(spellName);
	if (spell && spell->castSpell(creature))
	{
		lua_pushboolean(L, true);
		return 1;
	}

	errorEx(getError(LUA_ERROR_SPELL_NOT_FOUND));
	lua_pushboolean(L, false);
	return 1;
}

int32_t LuaInterface::luaDoRemoveItem(lua_State* L)
{
	// doRemoveItem(uid[, count = -1])
	int32_t count = -1;
	if (lua_gettop(L) > 1)
	{
		if (!luaTruncatedNumberInRange(L, -1, -1, std::numeric_limits<int32_t>::max()))
		{
			errorEx("doRemoveItem: invalid count");
			lua_pushboolean(L, false);
			return 1;
		}
		count = static_cast<int32_t>(popNumber(L));
	}

	if (!luaTruncatedNumberInRange(L, -1, 0, std::numeric_limits<uint32_t>::max()))
	{
		errorEx("doRemoveItem: invalid item uid");
		lua_pushboolean(L, false);
		return 1;
	}

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoRemoveItem: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Item* item = env->getItemByUID(static_cast<uint32_t>(popNumber(L)));
	if (!item)
	{
		errorEx(getError(LUA_ERROR_ITEM_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	if (g_game.internalRemoveItem(nullptr, item, count) != RET_NOERROR)
	{
		lua_pushboolean(L, false);
		return 1;
	}

	lua_pushboolean(L, true);
	return 1;
}

int32_t LuaInterface::luaDoPlayerRemoveItem(lua_State* L)
{
	// doPlayerRemoveItem(cid, itemid, count[, subType = -1[, ignoreEquipped = false]])
	const int32_t params = lua_gettop(L);
	int32_t subType = -1;
	bool ignoreEquipped = false;

	if (params > 4)
	{
		ignoreEquipped = popBoolean(L);
	}

	if (params > 3)
	{
		if (!luaTruncatedNumberInRange(L, -1, std::numeric_limits<int32_t>::min(), std::numeric_limits<int32_t>::max()))
		{
			errorEx("doPlayerRemoveItem: invalid subtype");
			lua_pushboolean(L, false);
			return 1;
		}
		subType = static_cast<int32_t>(popNumber(L));
	}

	if (!luaTruncatedNumberInRange(L, -1, 0, std::numeric_limits<int32_t>::max()))
	{
		errorEx("doPlayerRemoveItem: invalid count");
		lua_pushboolean(L, false);
		return 1;
	}
	const int32_t count = static_cast<int32_t>(popNumber(L));
	if (!luaTruncatedNumberInRange(L, -1, 1, std::numeric_limits<uint16_t>::max()))
	{
		errorEx("doPlayerRemoveItem: invalid item id");
		lua_pushboolean(L, false);
		return 1;
	}
	const uint16_t itemId = static_cast<uint16_t>(popNumber(L));
	if (!luaTruncatedNumberInRange(L, -1, 0, std::numeric_limits<uint32_t>::max()))
	{
		errorEx("doPlayerRemoveItem: invalid player uid");
		lua_pushboolean(L, false);
		return 1;
	}

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoPlayerRemoveItem: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Player* player = env->getPlayerByUID(static_cast<uint32_t>(popNumber(L)));
	if (player)
	{
		lua_pushboolean(L, g_game.removeItemOfType(player, itemId, count, subType, ignoreEquipped));
	}
	else
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaDoPlayerFeed(lua_State* L)
{
	// doPlayerFeed(cid, food)
	if (!luaTruncatedNumberInRange(L, -1, std::numeric_limits<int32_t>::min(), std::numeric_limits<int32_t>::max() / 3000))
	{
		errorEx("doPlayerFeed: invalid food amount");
		lua_pushboolean(L, false);
		return 1;
	}
	const int32_t food = static_cast<int32_t>(popNumber(L));

	if (!luaTruncatedNumberInRange(L, -1, 0, std::numeric_limits<uint32_t>::max()))
	{
		errorEx("doPlayerFeed: invalid player uid");
		lua_pushboolean(L, false);
		return 1;
	}

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoPlayerFeed: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Player* player = env->getPlayerByUID(static_cast<uint32_t>(popNumber(L)));
	if (player)
	{
		// clamp negative food values to zero
		const int32_t safeFood = std::max(0, food);
		const bool applied = player->addDefaultRegeneration(static_cast<uint32_t>(safeFood) * 3000u);
		if (!applied)
			errorEx("doPlayerFeed: could not apply regeneration");
		lua_pushboolean(L, applied);
	}
	else
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaDoPlayerSendCancel(lua_State* L)
{
	// doPlayerSendCancel(cid, text)
	if (lua_gettop(L) < 2)
	{
		errorEx("doPlayerSendCancel: expected a player uid and text");
		lua_pushboolean(L, false);
		return 1;
	}
	std::string text = popString(L);

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoPlayerSendCancel: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	const uint32_t uid = static_cast<uint32_t>(popNumber(L));
	if (const Player* player = env->getPlayerByUID(uid))
	{
		player->sendCancel(text);
		lua_pushboolean(L, true);
	}
	else
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaDoPlayerSendCastList(lua_State* L)
{
	// doPlayerSendCastList(cid)
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoPlayerSendCastList: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	const uint32_t uid = static_cast<uint32_t>(popNumber(L));
	Player* player = env->getPlayerByUID(uid);
	if (player)
	{
		player->sendCastList();
		lua_pushboolean(L, true);
	}
	else
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaDoSendDefaultCancel(lua_State* L)
{
	// doPlayerSendDefaultCancel(cid, ReturnValue)
	const ReturnValue ret = static_cast<ReturnValue>(popNumber(L));

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoSendDefaultCancel: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	const uint32_t uid = static_cast<uint32_t>(popNumber(L));
	if (const Player* player = env->getPlayerByUID(uid))
	{
		player->sendCancelMessage(ret);
		lua_pushboolean(L, true);
	}
	else
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaGetSearchString(lua_State* L)
{
	// getSearchString(fromPosition, toPosition[, fromIsCreature = false[, toIsCreature = false]])
	PositionEx toPos, fromPos;
	bool toIsCreature = false, fromIsCreature = false;

	const int32_t params = lua_gettop(L);
	if (params > 3)
	{
		toIsCreature = popBoolean(L);
	}

	if (params > 2)
	{
		fromIsCreature = popBoolean(L);
	}

	popPosition(L, toPos);
	popPosition(L, fromPos);

	if (!fromPos.x || !fromPos.y || !toPos.x || !toPos.y)
	{
		errorEx("Wrong position(s) specified");
		lua_pushboolean(L, false);
		return 1;
	}

	const std::string result = g_game.getSearchString(fromPos, toPos, fromIsCreature, toIsCreature);
	lua_pushlstring(L, result.c_str(), static_cast<size_t>(result.size()));
	return 1;
}

int32_t LuaInterface::luaGetClosestFreeTile(lua_State* L)
{
	// getClosestFreeTile(cid, targetPos[, extended = false[, ignoreHouse = true[, ignoreBlockItem = true]]])
	const int32_t params = lua_gettop(L);
	bool ignoreHouse = true;
	bool extended = false;
	bool ignoreBlockItem = true;
	if (params > 4)
	{
		ignoreBlockItem = popBoolean(L);
	}

	if (params > 3)
	{
		ignoreHouse = popBoolean(L);
	}

	if (params > 2)
	{
		extended = popBoolean(L);
	}

	PositionEx pos;
	popPosition(L, pos);

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetClosestFreeTile: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	const uint32_t uid = static_cast<uint32_t>(popNumber(L));
	Creature* creature = env->getCreatureByUID(uid);
	if (!creature)
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	Position newPos = g_game.getClosestFreeTile(creature, pos, extended, ignoreHouse, ignoreBlockItem);
	if (newPos.x != 0)
	{
		pushPosition(L, newPos, 0);
	}
	else
	{
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaDoTeleportThing(lua_State* L)
{
	// doTeleportThing(cid, destination[, pushMove = true[, fullTeleport = true]])
	bool fullTeleport = true;
	bool pushMove = true;
	const int32_t params = lua_gettop(L);
	if (params > 3)
	{
		fullTeleport = popBoolean(L);
	}

	if (params > 2)
	{
		pushMove = popBoolean(L);
	}

	PositionEx pos;
	popPosition(L, pos);

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoTeleportThing: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	const uint32_t uid = static_cast<uint32_t>(popNumber(L));
	Thing* tmp = env->getThingByUID(uid);
	if (tmp)
	{
		const bool ok = (g_game.internalTeleport(tmp, pos, !pushMove, FLAG_NOLIMIT, fullTeleport) == RET_NOERROR);
		lua_pushboolean(L, ok);
	}
	else
	{
		errorEx(getError(LUA_ERROR_THING_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaDoItemSetDestination(lua_State* L)
{
	// doItemSetDestination(uid, destination)
	PositionEx destination;
	popPosition(L, destination);

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoItemSetDestination: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	const uint32_t uid = static_cast<uint32_t>(popNumber(L));
	Item* item = env->getItemByUID(uid);
	if (!item)
	{
		errorEx(getError(LUA_ERROR_ITEM_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	if (Teleport* teleport = item->getTeleport())
	{
		teleport->setDestination(destination);
		lua_pushboolean(L, true);
		return 1;
	}

	errorEx("Target item is not a teleport.");
	lua_pushboolean(L, false);
	return 1;
}

int32_t LuaInterface::luaDoTransformItem(lua_State* L)
{
	// doTransformItem(uid, newId[, count/subType])
	int32_t count = -1;
	if (lua_gettop(L) > 2)
	{
		if (!luaTruncatedNumberInRange(L, -1, std::numeric_limits<int32_t>::min(), std::numeric_limits<int32_t>::max()))
		{
			errorEx("luaDoTransformItem: invalid count or subtype");
			lua_pushboolean(L, false);
			return 1;
		}
		count = static_cast<int32_t>(popNumber(L));
	}

	if (!luaTruncatedNumberInRange(L, -1, 1, std::numeric_limits<uint16_t>::max()))
	{
		errorEx("luaDoTransformItem: invalid item id");
		lua_pushboolean(L, false);
		return 1;
	}
	const uint32_t newId = static_cast<uint32_t>(popNumber(L));
	if (!luaTruncatedNumberInRange(L, -1, 0, std::numeric_limits<uint32_t>::max()))
	{
		errorEx("luaDoTransformItem: invalid uid");
		lua_pushboolean(L, false);
		return 1;
	}
	const uint32_t uid = static_cast<uint32_t>(popNumber(L));

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoTransformItem: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Item* item = env->getItemByUID(uid);
	if (!item)
	{
		errorEx(getError(LUA_ERROR_ITEM_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	const ItemType& it = Item::items[newId];
	if (!it.id)
	{
		errorEx("luaDoTransformItem: unknown item id");
		lua_pushboolean(L, false);
		return 1;
	}
	if (count > 0 && it.charges && !it.stackable)
	{
		count = static_cast<int32_t>(clampItemCharges(it, static_cast<uint32_t>(count)));
	}

	if (it.stackable && count > 100)
	{
		count = 100;
	}

	Item* newItem = g_game.transformItem(item, newId, count);
	if (newItem && newItem != item)
	{
		env->removeThing(uid);
		env->insertThing(uid, newItem);

		if (newItem->getUniqueId() != 0)
		{
			env->addUniqueThing(newItem);
		}
	}

	lua_pushboolean(L, true);
	return 1;
}

static std::string accountManagerNameStatus(std::string name)
{
	if (name.length() < 3)
		return "short";
	if (name.length() > 20)
		return "long";
	if (name.find_first_of("0123456789") != std::string::npos)
		return "digits";
	if (!isValidName(name))
		return "invalid";
	if (IOLoginData::getInstance()->playerExists(name, true))
		return "exists";

	const std::string loweredName = asLowerCaseString(name);
	if (loweredName.find("http://") != std::string::npos || loweredName.find("https://") != std::string::npos ||
		loweredName.find("www.") != std::string::npos || loweredName.find('.') != std::string::npos)
		return "forbidden";

	for (const std::string& forbiddenName : explodeString(g_config.getString(ConfigManager::FORBIDDEN_NAMES), ";"))
	{
		const std::string loweredForbiddenName = asLowerCaseString(forbiddenName);
		if (loweredForbiddenName.empty())
			continue;
		if (loweredForbiddenName[0] == '.')
		{
			if (loweredName.length() >= loweredForbiddenName.length() &&
				loweredName.compare(loweredName.length() - loweredForbiddenName.length(), loweredForbiddenName.length(), loweredForbiddenName) == 0)
				return "forbidden";
		}
		else if (loweredName == loweredForbiddenName || (loweredName.length() > loweredForbiddenName.length() &&
			loweredName.compare(0, loweredForbiddenName.length(), loweredForbiddenName) == 0 &&
			loweredName[loweredForbiddenName.length()] == ' '))
			return "forbidden";
	}

	const std::string normalizedName = g_game.removeNonAlphabetic(loweredName);
	for (const std::string& advertisingBlock : explodeString(g_config.getString(ConfigManager::ADVERTISING_BLOCK), ";"))
	{
		const std::string normalizedBlock = g_game.removeNonAlphabetic(asLowerCaseString(advertisingBlock));
		if (normalizedBlock.length() >= 4 && normalizedName.find(normalizedBlock) != std::string::npos)
			return "forbidden";
	}
	return "ok";
}

static std::string accountManagerAccountNameStatus(const std::string& name, const std::string& password)
{
	if (name.length() < 3)
		return "short";
	if (name.length() > 32)
		return "long";
	if (!isValidAccountName(name))
		return "invalid";
	if (asLowerCaseString(name) == asLowerCaseString(password))
		return "same";
	if (IOLoginData::getInstance()->accountNameExists(name))
		return "exists";
	return "ok";
}

Player* LuaInterface::getAccountManagerSession(lua_State* L)
{
	if (!luaValidThingUid(L, 1))
	{
		errorEx("Account Manager: invalid player id");
		return nullptr;
	}
	ScriptEnviroment* env = getEnv();
	Player* player = env ? env->getPlayerByUID(static_cast<uint32_t>(lua_tointeger(L, 1))) : nullptr;
	if (!player || player->isRemoved() || !player->isAccountManager())
	{
		errorEx("Account Manager: session not available");
		return nullptr;
	}
	return player;
}

static bool isAccountManagerPlayerOutfit(const Outfit& outfit)
{
	return outfit.enabled && outfit.accessLevel == 0 && outfit.groups.empty() && outfit.lookType > 0 &&
		outfit.lookType <= std::numeric_limits<uint16_t>::max();
}

int32_t LuaInterface::luaAccountManagerGetOutfits(lua_State* L)
{
	if (!getAccountManagerSession(L))
	{
		lua_pushboolean(L, false);
		return 1;
	}
	lua_newtable(L);
	std::set<uint32_t> added;
	uint32_t index = 1;
	for (uint16_t sex = PLAYERSEX_FEMALE; sex <= PLAYERSEX_MALE; ++sex)
	{
		for (const auto& entry : Outfits::getInstance()->getOutfits(sex))
		{
			const Outfit& outfit = entry.second;
			if (isAccountManagerPlayerOutfit(outfit) && added.insert(outfit.lookType).second)
			{
				lua_pushinteger(L, outfit.lookType);
				lua_rawseti(L, -2, index++);
			}
		}
	}
	return 1;
}

int32_t LuaInterface::luaDoAccountManagerSetOutfit(lua_State* L)
{
	Player* player = getAccountManagerSession(L);
	if (!player || lua_gettop(L) != 2 || !lua_istable(L, 2))
	{
		errorEx("Account Manager: invalid outfit session or value");
		lua_pushboolean(L, false);
		return 1;
	}
	const char* fields[] = {"lookType", "lookTypeEx", "lookHead", "lookBody", "lookLegs", "lookFeet", "lookAddons"};
	const uint32_t limits[] = {std::numeric_limits<uint16_t>::max(), 0, 132, 132, 132, 132, 0};
	uint32_t values[7] = {};
	for (size_t i = 0; i < 7; ++i)
	{
		lua_getfield(L, 2, fields[i]);
		const bool valid = luaIntegerInRange(L, -1, 0, limits[i]);
		if (valid)
			values[i] = static_cast<uint32_t>(lua_tointeger(L, -1));
		lua_pop(L, 1);
		if (!valid)
		{
			errorEx("Account Manager: invalid player outfit field");
			lua_pushboolean(L, false);
			return 1;
		}
	}
	Outfit_t outfit;
	outfit.lookType = static_cast<uint16_t>(values[0]);
	outfit.lookHead = static_cast<uint8_t>(values[2]);
	outfit.lookBody = static_cast<uint8_t>(values[3]);
	outfit.lookLegs = static_cast<uint8_t>(values[4]);
	outfit.lookFeet = static_cast<uint8_t>(values[5]);
	bool found = false;
	for (uint16_t sex = PLAYERSEX_FEMALE; sex <= PLAYERSEX_MALE && !found; ++sex)
	{
		for (const auto& entry : Outfits::getInstance()->getOutfits(sex))
		{
			if (entry.second.lookType == outfit.lookType && isAccountManagerPlayerOutfit(entry.second))
			{
				found = true;
				break;
			}
		}
	}
	if (!found)
	{
		errorEx("Account Manager: invalid player outfit");
		lua_pushboolean(L, false);
		return 1;
	}
	g_game.internalCreatureChangeOutfit(player, outfit, true);
	lua_pushboolean(L, true);
	return 1;
}

int32_t LuaInterface::luaAccountManagerGetContext(lua_State* L)
{
	Player* player = getAccountManagerSession(L);
	if (!player)
	{
		lua_pushboolean(L, false);
		return 1;
	}

	Account account;
	if (player->accountManager == MANAGER_ACCOUNT)
	{
		account = IOLoginData::getInstance()->loadAccount(static_cast<uint32_t>(player->managerNumber));
		if (!account.number)
		{
			errorEx("Account Manager: unable to load the session account");
			lua_pushboolean(L, false);
			return 1;
		}
	}

	lua_newtable(L);
	setField(L, "mode", player->accountManager);
	if (player->accountManager == MANAGER_NAMELOCK)
		setField(L, "lockedName", player->managerString2);
	setField(L, "characterCount", static_cast<uint32_t>(account.charList.size()));
	setFieldBool(L, "hasRecoveryKey", !account.recoveryKey.empty() && account.recoveryKey != "0");
	setFieldBool(L, "chooseVocation", g_config.getBool(ConfigManager::START_CHOOSEVOC));
	setFieldBool(L, "generateAccountNumber", g_config.getBool(ConfigManager::GENERATE_ACCOUNT_NUMBER));
	setFieldBool(L, "multiWorld", g_config.getBool(ConfigManager::LOGIN_ONLY_LOGINSERVER));
	setField(L, "worldId", g_config.getNumber(ConfigManager::WORLD_ID));
	setField(L, "worldName", g_config.getString(ConfigManager::SERVER_NAME));
	lua_newtable(L);
	uint32_t index = 1;
	for (auto it = GameServers::getInstance()->getFirstServer(); it != GameServers::getInstance()->getLastServer(); ++it)
	{
		lua_newtable(L);
		setField(L, "id", it->first);
		setField(L, "name", it->second->getName());
		lua_rawseti(L, -2, index++);
	}
	lua_setfield(L, -2, "worlds");
	lua_newtable(L);
	index = 1;
	for (auto it = Vocations::getInstance()->getFirstVocation(); it != Vocations::getInstance()->getLastVocation(); ++it)
	{
		if (it->first == 0 || it->first != it->second->getFromVocation())
			continue;
		lua_newtable(L);
		setField(L, "id", it->first);
		setField(L, "name", asLowerCaseString(it->second->getName()));
		setField(L, "description", it->second->getDescription());
		lua_rawseti(L, -2, index++);
	}
	lua_setfield(L, -2, "vocations");
	return 1;
}

int32_t LuaInterface::luaAccountManagerValidateName(lua_State* L)
{
	if (!getAccountManagerSession(L))
	{
		lua_pushboolean(L, false);
		return 1;
	}
	const std::string name = luaL_checkstring(L, 2);
	lua_pushstring(L, accountManagerNameStatus(name).c_str());
	return 1;
}

int32_t LuaInterface::luaAccountManagerCheckPassword(lua_State* L)
{
	if (!getAccountManagerSession(L))
	{
		lua_pushboolean(L, false);
		return 1;
	}
	const std::string password = luaL_checkstring(L, 2);
	lua_pushboolean(L, password.length() >= 6 && isValidPassword(password));
	return 1;
}

int32_t LuaInterface::luaAccountManagerCheckAccountName(lua_State* L)
{
	Player* player = getAccountManagerSession(L);
	if (!player || player->accountManager != MANAGER_NEW)
	{
		lua_pushboolean(L, false);
		return 1;
	}
	const std::string name = luaL_checkstring(L, 2);
	const std::string password = luaL_checkstring(L, 3);
	lua_pushstring(L, accountManagerAccountNameStatus(name, password).c_str());
	return 1;
}

int32_t LuaInterface::luaAccountManagerCreateAccount(lua_State* L)
{
	Player* player = getAccountManagerSession(L);
	if (!player || player->accountManager != MANAGER_NEW)
	{
		errorEx("Account Manager: account creation requires a new-account session");
		lua_pushboolean(L, false);
		return 1;
	}
	std::string name = luaL_checkstring(L, 2);
	const std::string password = luaL_checkstring(L, 3);
	if (password.length() < 6 || !isValidPassword(password))
	{
		lua_pushboolean(L, false);
		return 1;
	}
	if (g_config.getBool(ConfigManager::GENERATE_ACCOUNT_NUMBER))
	{
		if (!name.empty())
		{
			errorEx("Account Manager: a generated account must not specify a name");
			lua_pushboolean(L, false);
			return 1;
		}
		do
		{
			name.clear();
			for (int i = 0; i < 7; ++i)
				name += static_cast<char>('0' + random_range(2, 9));
		} while (IOLoginData::getInstance()->accountNameExists(name));
	}
	else if (accountManagerAccountNameStatus(name, password) != "ok")
	{
		lua_pushboolean(L, false);
		return 1;
	}

	const uint64_t id = IOLoginData::getInstance()->createAccount(name, password);
	if (!id || id > static_cast<uint64_t>(std::numeric_limits<uint32_t>::max()))
	{
		errorEx("Account Manager: unable to create or represent the new account");
		lua_pushboolean(L, false);
		return 1;
	}
	player->accountManager = MANAGER_ACCOUNT;
	player->managerNumber = static_cast<uint32_t>(id);
	lua_pushlstring(L, name.data(), name.size());
	return 1;
}

int32_t LuaInterface::luaAccountManagerCreateCharacter(lua_State* L)
{
	Player* player = getAccountManagerSession(L);
	if (!player || player->accountManager != MANAGER_ACCOUNT)
	{
		errorEx("Account Manager: character creation requires an authenticated account");
		lua_pushstring(L, "error");
		return 1;
	}
	const std::string name = luaL_checkstring(L, 2);
	if (!luaIntegerInRange(L, 3, 0, std::numeric_limits<int32_t>::max()) ||
		!luaIntegerInRange(L, 4, PLAYERSEX_FEMALE, PLAYERSEX_MALE) ||
		!luaIntegerInRange(L, 5, 0, std::numeric_limits<uint32_t>::max()))
	{
		errorEx("Account Manager: invalid character creation parameters");
		lua_pushstring(L, "invalid");
		return 1;
	}
	const int32_t vocationId = static_cast<int32_t>(lua_tointeger(L, 3));
	const uint16_t sex = static_cast<uint16_t>(lua_tointeger(L, 4));
	const uint32_t worldId = static_cast<uint32_t>(lua_tointeger(L, 5));
	Vocation* vocation = Vocations::getInstance()->getVocation(vocationId);
	const bool chooseVocation = g_config.getBool(ConfigManager::START_CHOOSEVOC);
	if (!vocation || !Vocations::getInstance()->getVocation(0) ||
		(chooseVocation ? (vocationId == 0 || vocation->getFromVocation() != static_cast<uint32_t>(vocationId)) : vocationId != 0) ||
		(g_config.getBool(ConfigManager::LOGIN_ONLY_LOGINSERVER) ? !GameServers::getInstance()->getServerById(worldId) :
			worldId != static_cast<uint32_t>(g_config.getNumber(ConfigManager::WORLD_ID))))
	{
		lua_pushstring(L, "invalid");
		return 1;
	}
	const std::string nameStatus = accountManagerNameStatus(name);
	if (nameStatus != "ok")
	{
		lua_pushstring(L, nameStatus == "exists" ? "exists" : "invalid");
		return 1;
	}
	const uint32_t accountId = static_cast<uint32_t>(player->managerNumber);
	const Account account = IOLoginData::getInstance()->loadAccount(accountId);
	if (!account.number)
	{
		errorEx("Account Manager: unable to load the session account");
		lua_pushstring(L, "error");
		return 1;
	}
	if (account.charList.size() >= 15)
	{
		lua_pushstring(L, "limit");
		return 1;
	}
	if (!IOLoginData::getInstance()->createCharacter(accountId, name, vocationId, sex, worldId))
	{
		errorEx("Account Manager: character creation failed");
		lua_pushstring(L, "error");
		return 1;
	}
	lua_pushstring(L, "success");
	return 1;
}

int32_t LuaInterface::luaAccountManagerDeleteCharacter(lua_State* L)
{
	Player* player = getAccountManagerSession(L);
	if (!player || player->accountManager != MANAGER_ACCOUNT)
	{
		errorEx("Account Manager: character deletion requires an authenticated account");
		lua_pushinteger(L, DELETE_INTERNAL);
		return 1;
	}
	const std::string name = luaL_checkstring(L, 2);
	lua_pushinteger(L, IOLoginData::getInstance()->deleteCharacter(static_cast<uint32_t>(player->managerNumber), name));
	return 1;
}

int32_t LuaInterface::luaAccountManagerSetPassword(lua_State* L)
{
	Player* player = getAccountManagerSession(L);
	if (!player || player->accountManager != MANAGER_ACCOUNT || player->managerNumber == 1)
	{
		errorEx("Account Manager: password change requires an authenticated non-manager account");
		lua_pushboolean(L, false);
		return 1;
	}
	const std::string password = luaL_checkstring(L, 2);
	const bool valid = password.length() >= 6 && isValidPassword(password);
	const bool result = valid && IOLoginData::getInstance()->setPassword(static_cast<uint32_t>(player->managerNumber), password);
	if (valid && !result)
		errorEx("Account Manager: password change failed");
	lua_pushboolean(L, result);
	return 1;
}

int32_t LuaInterface::luaAccountManagerSetEmail(lua_State* L)
{
	Player* player = getAccountManagerSession(L);
	if (!player || player->accountManager != MANAGER_ACCOUNT)
	{
		errorEx("Account Manager: email change requires an authenticated account");
		lua_pushboolean(L, false);
		return 1;
	}
	size_t length = 0;
	const char* value = luaL_checklstring(L, 2, &length);
	if (!length || length > 254)
	{
		errorEx("Account Manager: invalid email length");
		lua_pushboolean(L, false);
		return 1;
	}
	const std::string email(value, length);
	Database* db = Database::getInstance();
	const std::string accountId = std::to_string(player->managerNumber);
	if (!db->query("UPDATE `accounts` SET `email` = " + db->escapeString(email) + " WHERE `id` = " + accountId + db->getUpdateLimiter()))
	{
		errorEx("Account Manager: email update failed");
		lua_pushboolean(L, false);
		return 1;
	}
	DBResult* result = db->storeQuery("SELECT `email` FROM `accounts` WHERE `id` = " + accountId + " LIMIT 1");
	const bool saved = result && result->getDataString("email") == email;
	if (result)
		result->free();
	if (!saved)
		errorEx("Account Manager: unable to verify email update");
	lua_pushboolean(L, saved);
	return 1;
}

int32_t LuaInterface::luaAccountManagerGenerateRecoveryKey(lua_State* L)
{
	Player* player = getAccountManagerSession(L);
	if (!player || player->accountManager != MANAGER_ACCOUNT)
	{
		errorEx("Account Manager: recovery key generation requires an authenticated account");
		lua_pushboolean(L, false);
		return 1;
	}
	const uint32_t id = static_cast<uint32_t>(player->managerNumber);
	const Account account = IOLoginData::getInstance()->loadAccount(id, true);
	if (!account.number || (!account.recoveryKey.empty() && account.recoveryKey != "0"))
	{
		lua_pushboolean(L, false);
		return 1;
	}
	const std::string key = generateRecoveryKey(4, 4);
	if (!IOLoginData::getInstance()->setRecoveryKey(id, key))
	{
		errorEx("Account Manager: recovery key generation failed");
		lua_pushboolean(L, false);
		return 1;
	}
	lua_pushlstring(L, key.data(), key.size());
	return 1;
}

int32_t LuaInterface::luaAccountManagerAccountExists(lua_State* L)
{
	Player* player = getAccountManagerSession(L);
	if (!player || player->accountManager != MANAGER_NEW)
	{
		errorEx("Account Manager: account recovery requires a new-account session");
		lua_pushboolean(L, false);
		return 1;
	}
	lua_pushboolean(L, IOLoginData::getInstance()->accountNameExists(luaL_checkstring(L, 2)));
	return 1;
}

int32_t LuaInterface::luaAccountManagerRecover(lua_State* L)
{
	Player* player = getAccountManagerSession(L);
	if (!player || player->accountManager != MANAGER_NEW)
	{
		errorEx("Account Manager: account recovery requires a new-account session");
		lua_pushboolean(L, false);
		return 1;
	}
	const std::string name = luaL_checkstring(L, 2);
	const std::string key = luaL_checkstring(L, 3);
	uint32_t id = 0;
	if (key == "0" || key.empty() || !IOLoginData::getInstance()->getAccountId(name, id) || id == 1 ||
		!IOLoginData::getInstance()->validRecoveryKey(id, key))
	{
		lua_pushboolean(L, false);
		lua_pushstring(L, "invalid");
		return 2;
	}
	const std::string password = g_config.getString(ConfigManager::SERVER_NAME) + std::to_string(random_range(100, 999));
	if (!IOLoginData::getInstance()->setPassword(id, password))
	{
		errorEx("Account Manager: password recovery failed");
		lua_pushboolean(L, false);
		lua_pushstring(L, "write_error");
		return 2;
	}
	lua_pushlstring(L, password.data(), password.size());
	return 1;
}

int32_t LuaInterface::luaAccountManagerRenameCharacter(lua_State* L)
{
	Player* player = getAccountManagerSession(L);
	if (!player || player->accountManager != MANAGER_NAMELOCK)
	{
		errorEx("Account Manager: rename requires a namelock session");
		lua_pushstring(L, "error");
		return 1;
	}
	const std::string name = luaL_checkstring(L, 2);
	const std::string status = accountManagerNameStatus(name);
	if (status != "ok")
	{
		lua_pushstring(L, status == "exists" ? "exists" : "invalid");
		return 1;
	}
	uint32_t guid = 0;
	if (!IOLoginData::getInstance()->getGuidByName(guid, player->managerString2) ||
		!IOLoginData::getInstance()->changeName(guid, name, player->managerString2) ||
		!IOBan::getInstance()->removePlayerBanishment(guid, PLAYERBAN_LOCK))
	{
		errorEx("Account Manager: namelock rename failed");
		lua_pushstring(L, "error");
		return 1;
	}
	if (House* house = Houses::getInstance()->getHouseByPlayerId(guid))
		house->updateDoorDescription(name);
	lua_pushstring(L, "success");
	return 1;
}

int32_t LuaInterface::luaDoAccountManagerSay(lua_State* L)
{
	if (lua_gettop(L) != 2 || !luaValidThingUid(L, 1) || lua_type(L, 2) != LUA_TSTRING)
	{
		errorEx("doAccountManagerSay: expected a player id and a message");
		lua_pushboolean(L, false);
		return 1;
	}

	const std::string text = popString(L);
	const uint32_t uid = static_cast<uint32_t>(popNumber(L));
	ScriptEnviroment* env = getEnv();
	Player* player = env ? env->getPlayerByUID(uid) : nullptr;
	if (!player || player->isRemoved() || !player->isAccountManager())
	{
		errorEx("doAccountManagerSay: account manager session not available");
		lua_pushboolean(L, false);
		return 1;
	}

	player->sendCreatureSay(player, MSG_NPC_FROM, text);
	lua_pushboolean(L, true);
	return 1;
}

int32_t LuaInterface::luaDoCreatureSay(lua_State* L)
{
	// doCreatureSay(uid, text[, type = SPEAK_SAY[, ghost = false[, cid = 0[, pos]]]])
	const int32_t params = lua_gettop(L);
	if (params < 2)
	{
		errorEx("doCreatureSay: expected a creature uid and text");
		lua_pushboolean(L, false);
		return 1;
	}
	uint32_t cid = 0;
	uint32_t uid = 0;
	PositionEx pos;

	if (params > 5)
	{
		popPosition(L, pos);
	}

	if (params > 4)
	{
		cid = static_cast<uint32_t>(popNumber(L));
	}

	bool ghost = false;
	if (params > 3)
	{
		ghost = popBoolean(L);
	}

	MessageClasses type = MSG_SPEAK_SAY;
	if (params > 2)
	{
		type = static_cast<MessageClasses>(popNumber(L));
	}

	std::string text = popString(L);
	uid = static_cast<uint32_t>(popNumber(L));

	if (params > 5 && (!pos.x || !pos.y))
	{
		errorEx("Invalid position specified");
		lua_pushboolean(L, false);
		return 1;
	}

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoCreatureSay: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Creature* creature = env->getCreatureByUID(uid);
	if (!creature)
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	SpectatorVec list;
	if (cid)
	{
		Creature* target = env->getCreatureByUID(cid);
		if (!target)
		{
			errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
			lua_pushboolean(L, false);
			return 1;
		}

		list.insert(target);
	}

	bool ok;
	if (params > 5)
	{
		ok = g_game.internalCreatureSay(creature, type, text, ghost, &list, &pos);
	}
	else
	{
		ok = g_game.internalCreatureSay(creature, type, text, ghost, &list);
	}

	lua_pushboolean(L, ok);
	return 1;
}

int32_t LuaInterface::luaDoCreatureChannelSay(lua_State* L)
{
	// doCreatureChannelSay(cid, targetId, MessageClasses, message, channel)
	if (lua_gettop(L) < 5)
	{
		errorEx("doCreatureChannelSay: expected a player uid, target uid, message class, text and channel");
		lua_pushboolean(L, false);
		return 1;
	}
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoCreatureChannelSay: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	const uint16_t channelId = static_cast<uint16_t>(popNumber(L));
	const std::string text = popString(L);
	const uint32_t speakClass = static_cast<uint32_t>(popNumber(L));
	const uint32_t targetId = static_cast<uint32_t>(popNumber(L));
	const uint32_t playerUid = static_cast<uint32_t>(popNumber(L));

	Player* player = env->getPlayerByUID(playerUid);
	if (!player)
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	Creature* creature = env->getCreatureByUID(targetId);
	if (!creature)
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	player->sendCreatureChannelSay(creature, static_cast<MessageClasses>(speakClass), text, channelId);
	lua_pushboolean(L, true);
	return 1;
}

int32_t LuaInterface::luaDoSendMagicEffect(lua_State* L)
{
	// doSendMagicEffect(pos, type[, player])
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoSendMagicEffect: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	SpectatorVec list;
	if (lua_gettop(L) > 2)
	{
		const uint32_t playerUid = static_cast<uint32_t>(popNumber(L));
		if (Creature* creature = env->getCreatureByUID(playerUid))
		{
			if (creature->isRemoved())
			{
				errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
				lua_pushboolean(L, false);
				return 1;
			}
			list.insert(creature);
		}
		else if (playerUid != 0)
		{
			errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
			lua_pushboolean(L, false);
			return 1;
		}
	}

	const uint32_t type = static_cast<uint32_t>(popNumber(L));
	PositionEx pos;
	popPosition(L, pos);

	if (pos.x == 0xFFFF)
	{
		pos = env->getRealPos();
	}

	if (!list.empty())
	{
		g_game.addMagicEffect(list, pos, type);
	}
	else
	{
		g_game.addMagicEffect(pos, type);
	}

	lua_pushboolean(L, true);
	return 1;
}

int32_t LuaInterface::luaDoSendDistanceShoot(lua_State* L)
{
	// doSendDistanceShoot(fromPos, toPos, type[, player])
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoSendDistanceShoot: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	SpectatorVec list;
	if (lua_gettop(L) > 3)
	{
		const uint32_t playerUid = static_cast<uint32_t>(popNumber(L));
		if (Creature* creature = env->getCreatureByUID(playerUid))
		{
			if (creature->isRemoved())
			{
				errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
				lua_pushboolean(L, false);
				return 1;
			}
			list.insert(creature);
		}
		else if (playerUid != 0)
		{
			errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
			lua_pushboolean(L, false);
			return 1;
		}
	}

	const uint32_t type = static_cast<uint32_t>(popNumber(L));
	PositionEx toPos, fromPos;
	popPosition(L, toPos);
	popPosition(L, fromPos);

	if (fromPos.x == 0xFFFF)
	{
		fromPos = env->getRealPos();
	}

	if (toPos.x == 0xFFFF)
	{
		toPos = env->getRealPos();
	}

	if (!list.empty())
	{
		g_game.addDistanceEffect(list, fromPos, toPos, type);
	}
	else
	{
		g_game.addDistanceEffect(fromPos, toPos, type);
	}

	lua_pushboolean(L, true);
	return 1;
}

int32_t LuaInterface::luaDoPlayerAddSkillTry(lua_State* L)
{
	// doPlayerAddSkillTry(uid, skillid, n[, useMultiplier = true])
	bool multiplier = true;
	if (lua_gettop(L) > 3)
	{
		multiplier = popBoolean(L);
	}

	if (!luaNonNegativeInt64(L, -1))
	{
		errorEx("doPlayerAddSkillTry: invalid number of tries");
		lua_pushboolean(L, false);
		return 1;
	}
	const uint64_t n = static_cast<uint64_t>(popNumber(L));
	if (!luaIntegerInRange(L, -1, SKILL_FIRST, SKILL_LAST))
	{
		errorEx("doPlayerAddSkillTry: invalid skill");
		lua_pushboolean(L, false);
		return 1;
	}
	const uint16_t skillid = static_cast<uint16_t>(popNumber(L));
	if (!luaTruncatedNumberInRange(L, -1, 0, std::numeric_limits<uint32_t>::max()))
	{
		errorEx("doPlayerAddSkillTry: invalid player uid");
		lua_pushboolean(L, false);
		return 1;
	}
	const uint32_t uid = static_cast<uint32_t>(popNumber(L));

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoPlayerAddSkillTry: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	if (Player* player = env->getPlayerByUID(uid))
	{
		lua_pushboolean(L, player->addSkillAdvance(static_cast<skills_t>(skillid), n, multiplier));
	}
	else
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaGetCreatureSpeakType(lua_State* L)
{
	// getCreatureSpeakType(uid)
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetCreatureSpeakType: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	const uint32_t uid = static_cast<uint32_t>(popNumber(L));
	if (const Creature* creature = env->getCreatureByUID(uid))
	{
		lua_pushinteger(L, static_cast<lua_Integer>(creature->getSpeakType()));
	}
	else
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaDoCreatureSetSpeakType(lua_State* L)
{
	// doCreatureSetSpeakType(uid, type)
	const MessageClasses type = static_cast<MessageClasses>(popNumber(L));
	const uint32_t uid = static_cast<uint32_t>(popNumber(L));

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoCreatureSetSpeakType: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	if (Creature* creature = env->getCreatureByUID(uid))
	{
		if (!((type >= MSG_SPEAK_FIRST && type <= MSG_SPEAK_LAST) || (type >= MSG_SPEAK_MONSTER_FIRST && type <= MSG_SPEAK_MONSTER_LAST)))
		{
			errorEx("Invalid speak type");
			lua_pushboolean(L, false);
			return 1;
		}

		creature->setSpeakType(type);
		lua_pushboolean(L, true);
	}
	else
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaGetCreatureHideHealth(lua_State* L)
{
	// getCreatureHideHealth(cid)
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetCreatureHideHealth: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	const uint32_t uid = static_cast<uint32_t>(popNumber(L));
	if (Creature* creature = env->getCreatureByUID(uid))
	{
		lua_pushboolean(L, creature->getHideHealth());
	}
	else
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaDoCreatureSetHideHealth(lua_State* L)
{
	// doCreatureSetHideHealth(cid, hide)
	const bool hide = popBoolean(L);
	const uint32_t uid = static_cast<uint32_t>(popNumber(L));

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoCreatureSetHideHealth: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	if (Creature* creature = env->getCreatureByUID(uid))
	{
		creature->setHideHealth(hide);
		g_game.addCreatureHealth(creature);
		lua_pushboolean(L, true);
	}
	else
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaDoCreatureAddHealth(lua_State* L)
{
	// doCreatureAddHealth(uid, health[, hitEffect[, hitColor[, force]]])
	const int32_t params = lua_gettop(L);
	bool force = false;
	if (params > 4)
	{
		force = popBoolean(L);
	}

	Color_t hitColor = COLOR_UNKNOWN;
	if (params > 3)
	{
		hitColor = static_cast<Color_t>(popNumber(L));
	}

	MagicEffect_t hitEffect = MAGIC_EFFECT_UNKNOWN;
	if (params > 2)
	{
		hitEffect = static_cast<MagicEffect_t>(popNumber(L));
	}

	if (!luaInt32Adjustment(L, -1, std::numeric_limits<int32_t>::min() + 1))
	{
		errorEx("doCreatureAddHealth: invalid health adjustment");
		lua_pushboolean(L, false);
		return 1;
	}
	const int32_t healthChange = static_cast<int32_t>(popNumber(L));
	if (!luaTruncatedNumberInRange(L, -1, 0, std::numeric_limits<uint32_t>::max()))
	{
		errorEx("doCreatureAddHealth: invalid creature uid");
		lua_pushboolean(L, false);
		return 1;
	}
	const uint32_t uid = static_cast<uint32_t>(popNumber(L));

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoCreatureAddHealth: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	if (Creature* creature = env->getCreatureByUID(uid))
	{
		if (healthChange)
		{ // do not post with 0 value
			lua_pushboolean(L, g_game.combatChangeHealth(
				healthChange < 1 ? COMBAT_UNDEFINEDDAMAGE : COMBAT_HEALING, nullptr, creature, healthChange, hitEffect, hitColor, force));
		}
		else
		{
			lua_pushboolean(L, true);
		}
	}
	else
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaDoCreatureChangeHealth(lua_State* L)
{
	if (lua_gettop(L) != 2 || !lua_isinteger(L, -1) || lua_tointeger(L, -1) < INT32_MIN || lua_tointeger(L, -1) > INT32_MAX)
	{
		errorEx("luaDoCreatureChangeHealth: expected an integer health adjustment");
		lua_pushboolean(L, false);
		return 1;
	}

	const int32_t change = static_cast<int32_t>(popNumber(L));
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoCreatureChangeHealth: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	if (Creature* creature = env->getCreatureByUID(static_cast<uint32_t>(popNumber(L))))
	{
		creature->changeHealth(change);
		lua_pushboolean(L, true);
	}
	else
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaDoCreatureSetBaseSpeed(lua_State* L)
{
	if (lua_gettop(L) != 2 || !lua_isinteger(L, -1) || lua_tointeger(L, -1) < 0 || lua_tointeger(L, -1) > 65535)
	{
		errorEx("luaDoCreatureSetBaseSpeed: expected a speed between 0 and 65535");
		lua_pushboolean(L, false);
		return 1;
	}

	const int32_t speed = static_cast<int32_t>(popNumber(L));
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoCreatureSetBaseSpeed: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	if (Creature* creature = env->getCreatureByUID(static_cast<uint32_t>(popNumber(L))))
	{
		g_game.setCreatureSpeed(creature, speed);
		lua_pushboolean(L, true);
	}
	else
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaDoCreatureAddMana(lua_State* L)
{
	// doCreatureAddMana(uid, mana[, aggressive])
	bool aggressive = true;
	if (lua_gettop(L) > 2)
	{
		aggressive = popBoolean(L);
	}

	if (!luaInt32Adjustment(L, -1, std::numeric_limits<int32_t>::min()))
	{
		errorEx("doCreatureAddMana: invalid mana adjustment");
		lua_pushboolean(L, false);
		return 1;
	}
	const int32_t manaChange = static_cast<int32_t>(popNumber(L));
	if (!luaTruncatedNumberInRange(L, -1, 0, std::numeric_limits<uint32_t>::max()))
	{
		errorEx("doCreatureAddMana: invalid creature uid");
		lua_pushboolean(L, false);
		return 1;
	}
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoCreatureAddMana: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Creature* creature = env->getCreatureByUID(static_cast<uint32_t>(popNumber(L)));
	if (creature)
	{
		if (aggressive)
		{
			const bool applied = g_game.combatChangeMana(nullptr, creature, manaChange);
			lua_pushboolean(L, manaChange == 0 || applied);
		}
		else
		{
			creature->changeMana(manaChange);
			lua_pushboolean(L, true);
		}
	}
	else
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaDoPlayerAddSpentMana(lua_State* L)
{
	// doPlayerAddSpentMana(cid, amount[, useMultiplier = true])
	bool multiplier = true;
	if (lua_gettop(L) > 2)
	{
		multiplier = popBoolean(L);
	}

	if ((!lua_isnumber(L, -1) && !lua_isboolean(L, -1)) ||
		(lua_isnumber(L, -1) && (!std::isfinite(lua_tonumber(L, -1)) || lua_tonumber(L, -1) < 0 ||
			lua_tonumber(L, -1) >= static_cast<double>(std::numeric_limits<uint32_t>::max()) + 1.0)))
	{
		errorEx("doPlayerAddSpentMana: amount must be between 0 and 4294967295");
		lua_pushboolean(L, false);
		return 1;
	}
	const uint32_t amount = static_cast<uint32_t>(popNumber(L));
	if (!luaTruncatedNumberInRange(L, -1, 0, std::numeric_limits<uint32_t>::max()))
	{
		errorEx("doPlayerAddSpentMana: invalid player uid");
		lua_pushboolean(L, false);
		return 1;
	}
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoPlayerAddSpentMana: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Player* player = env->getPlayerByUID(static_cast<uint32_t>(popNumber(L)));
	if (player)
	{
		lua_pushboolean(L, player->addManaSpent(amount, multiplier));
	}
	else
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaDoPlayerAddItem(lua_State* L)
{
	// doPlayerAddItem(cid, itemid[, count/subtype = 1[, canDropOnMap = true[, slot = 0]]])
	// doPlayerAddItem(cid, itemid[, count = 1[, canDropOnMap = true[, subtype = 1[, slot = 0]]]])
	const int32_t params = lua_gettop(L);
	int32_t subType = 1;
	int32_t slot = SLOT_WHEREEVER;

	if (params > 4)
	{
		if (!luaTruncatedNumberInRange(L, -1, std::numeric_limits<int32_t>::min(), std::numeric_limits<int32_t>::max()))
		{
			errorEx("doPlayerAddItem: invalid slot");
			lua_pushboolean(L, false);
			return 1;
		}
		slot = static_cast<int32_t>(popNumber(L));
		if (params > 5)
		{
			if (!luaItemCreationCountValid(L, -1))
			{
				errorEx("doPlayerAddItem: invalid item subtype");
				lua_pushboolean(L, false);
				return 1;
			}
			subType = static_cast<int32_t>(popNumber(L));
		}
	}

	bool canDropOnMap = true;
	if (params > 3)
	{
		canDropOnMap = popBoolean(L);
	}

	uint32_t count = 1;
	if (params > 2)
	{
		if (!luaItemCreationCountValid(L, -1))
		{
			errorEx("doPlayerAddItem: invalid item count");
			lua_pushboolean(L, false);
			return 1;
		}
		count = static_cast<uint32_t>(popNumber(L));
	}

	if (!luaTruncatedNumberInRange(L, -1, 1, std::numeric_limits<uint16_t>::max()))
	{
		errorEx("doPlayerAddItem: invalid item id");
		lua_pushboolean(L, false);
		return 1;
	}
	const uint32_t itemId = static_cast<uint32_t>(popNumber(L));
	if (slot > SLOT_AMMO)
	{
		errorEx("Invalid slot");
		lua_pushboolean(L, false);
		return 1;
	}

	if (!luaTruncatedNumberInRange(L, -1, 0, std::numeric_limits<uint32_t>::max()))
	{
		errorEx("doPlayerAddItem: invalid player uid");
		lua_pushboolean(L, false);
		return 1;
	}
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoPlayerAddItem: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Player* player = env->getPlayerByUID(static_cast<uint32_t>(popNumber(L)));
	if (!player)
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	// validate item id
	if (itemId >= Item::items.size())
	{
		errorEx("Invalid item id");
		lua_pushboolean(L, false);
		return 1;
	}

	const ItemType& it = Item::items[itemId];
	if (params <= 4)
	{
		count = clampItemCharges(it, count);
	}
	else if (params > 5 && subType >= 0)
	{
		subType = static_cast<int32_t>(clampItemCharges(it, static_cast<uint32_t>(subType)));
	}
	int32_t itemCount = 1;
	if (params > 4)
	{
		// explicit subtype/slot form: treat count as number of items to create
		itemCount = static_cast<int32_t>(std::max<uint32_t>(1, count));
	}
	else if (it.hasSubType())
	{
		// legacy form: count is subtype; if stackable, compute number of stacks
		if (it.stackable)
		{
			// integer division rounding up: (count + 99) / 100
			itemCount = static_cast<int32_t>((count + 99u) / 100u);
		}

		subType = static_cast<int32_t>(count);
	}
	else
	{
		itemCount = static_cast<int32_t>(std::max<uint32_t>(1, count));
	}

	if (!it.stackable && it.hasSubType() && subType > std::numeric_limits<uint16_t>::max())
	{
		errorEx("doPlayerAddItem: item subtype exceeds its supported range");
		lua_pushboolean(L, false);
		return 1;
	}
	if (!lua_checkstack(L, itemCount))
	{
		errorEx("doPlayerAddItem: too many item results for the Lua stack");
		lua_pushboolean(L, false);
		return 1;
	}
	uint32_t ret = 0;
	Item* newItem = nullptr;
	while (itemCount > 0)
	{
		int32_t stackCount = 1;
		if (it.stackable)
		{
			// ensure subType is positive
			if (subType <= 0)
				subType = 1;

			stackCount = std::min(100, subType);
		}
		else if (it.hasSubType())
		{
			stackCount = subType;
		}

		newItem = Item::CreateItem(itemId, stackCount);
		if (!newItem)
		{
			errorEx(getError(LUA_ERROR_ITEM_NOT_FOUND));
			lua_pushboolean(L, false);
			++ret;
			return static_cast<int32_t>(ret);
		}

		if (it.stackable && params <= 4)
		{
			subType -= stackCount;
		}

		Item* stackItem = nullptr;
		const ReturnValue rv = g_game.internalPlayerAddItem(nullptr, player, newItem, canDropOnMap, static_cast<slots_t>(slot), &stackItem);
		if (rv != RET_NOERROR)
		{
			// failed to add: newItem still owned by us, delete and return failure for this iteration
			delete newItem;
			lua_pushboolean(L, false);
			++ret;
			return static_cast<int32_t>(ret);
		}

		++ret;
		// if newItem was placed on map/inventory, it has a parent; otherwise stackItem points to the actual item
		if (newItem->getParent())
		{
			lua_pushinteger(L, env->addThing(newItem));
		}
		else if (stackItem)
		{
			lua_pushinteger(L, env->addThing(stackItem));
		}
		else
		{
			lua_pushnil(L);
		}

		--itemCount;
	}

	// update player weight/stats if last created item is stackable and was added
	if (newItem && newItem->isStackable())
	{
		player->updateInventoryWeight();
		player->sendStats();
	}

	if (ret)
	{
		return static_cast<int32_t>(ret);
	}

	lua_pushnil(L);
	return 1;
}

int32_t LuaInterface::luaDoPlayerAddItemEx(lua_State* L)
{
	// doPlayerAddItemEx(cid, uid[, canDropOnMap = false[, slot = 0]])
	const int32_t params = lua_gettop(L);
	int32_t slot = SLOT_WHEREEVER;
	if (params > 3)
	{
		slot = static_cast<int32_t>(popNumber(L));
	}

	bool canDropOnMap = false;
	if (params > 2)
	{
		canDropOnMap = popBoolean(L);
	}

	const uint32_t uid = static_cast<uint32_t>(popNumber(L));
	if (slot > SLOT_AMMO)
	{
		errorEx("Invalid slot");
		lua_pushboolean(L, false);
		return 1;
	}

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoPlayerAddItemEx: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Player* player = env->getPlayerByUID(popNumber(L));
	if (!player)
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	Item* item = env->getItemByUID(uid);
	if (!item)
	{
		errorEx(getError(LUA_ERROR_ITEM_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	if (item->getParent() == VirtualCylinder::virtualCylinder)
	{
		env->removeTempItem(env, item);
		const ReturnValue ret = g_game.internalPlayerAddItem(nullptr, player, item, canDropOnMap, static_cast<slots_t>(slot));
		if (ret != RET_NOERROR)
		{
			// restore temp ownership on failure
			env->addTempItem(env, item);
		}

		lua_pushinteger(L, ret);
	}
	else
	{
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaDoTileAddItemEx(lua_State* L)
{
	// doTileAddItemEx(pos, uid)
	const uint32_t uid = static_cast<uint32_t>(popNumber(L));
	PositionEx pos;
	popPosition(L, pos);

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoTileAddItemEx: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Item* item = env->getItemByUID(uid);
	if (!item)
	{
		errorEx(getError(LUA_ERROR_ITEM_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	Tile* tile = g_game.getTile(pos);
	if (!tile)
	{
		// if tile doesn't exist but item is a ground tile and temporary, create tile from item
		if (item->isGroundTile())
		{
			if (item->getParent() == VirtualCylinder::virtualCylinder)
			{
				tile = IOMap::createTile(item, nullptr, pos.x, pos.y, pos.z);
				g_game.setTile(tile);

				env->removeTempItem(env, item);
				lua_pushinteger(L, RET_NOERROR);
			}
			else
			{
				lua_pushboolean(L, false);
			}
		}
		else
		{
			errorEx(getError(LUA_ERROR_TILE_NOT_FOUND));
			lua_pushboolean(L, false);
		}

		return 1;
	}

	if (item->getParent() == VirtualCylinder::virtualCylinder)
	{
		const ReturnValue ret = g_game.internalAddItem(nullptr, tile, item);
		if (ret == RET_NOERROR)
		{
			env->removeTempItem(env, item);
		}

		lua_pushinteger(L, ret);
	}
	else
	{
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaDoRelocate(lua_State* L)
{
	// doRelocate(pos, posTo[, creatures = true[, unmovable = true]])
	bool unmovable = true;
	bool creatures = true;
	const int32_t params = lua_gettop(L);
	if (params > 3)
	{
		unmovable = popBoolean(L);
	}

	if (params > 2)
	{
		creatures = popBoolean(L);
	}

	PositionEx toPos;
	popPosition(L, toPos);

	PositionEx fromPos;
	popPosition(L, fromPos);

	Tile* fromTile = g_game.getTile(fromPos);
	if (!fromTile)
	{
		errorEx(getError(LUA_ERROR_TILE_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	Tile* toTile = g_game.getTile(toPos);
	if (!toTile)
	{
		errorEx(getError(LUA_ERROR_TILE_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	if (fromTile == toTile)
	{
		lua_pushboolean(L, false);
		return 1;
	}

	TileItemVector* fromItems = fromTile->getItemList();
	TileItemVector* toItems = fromItems ? toTile->makeItemList() : nullptr;
	bool relocated = true;
	if (fromItems && toItems)
	{
		uint32_t itemLimit = g_config.getNumber(
			toTile->hasFlag(TILESTATE_PROTECTIONZONE) ? ConfigManager::PROTECTION_TILE_LIMIT : ConfigManager::TILE_LIMIT);
		if (!itemLimit)
			itemLimit = 0xFFFF;
		int32_t count = 0;

		for (auto it = fromItems->getBeginDownItem(); it != fromItems->getEndDownItem();)
		{
			Item* item = *it;
			if (!item)
			{
				++it;
				continue;
			}

			const ItemType& iType = Item::items[item->getID()];
			if (!iType.isGroundTile() && !iType.alwaysOnTop && !iType.isMagicField() && (unmovable || iType.movable) && !iType.isDoor())
			{
				if (toItems->size() >= itemLimit)
				{
					errorEx("doRelocate: destination tile is full");
					relocated = false;
					break;
				}
				it = fromItems->erase(it);
				fromItems->removeDownItem();
				fromTile->updateTileFlags(item, true);

				g_moveEvents->onItemMove(nullptr, item, fromTile, false);
				g_moveEvents->onRemoveTileItem(fromTile, item);

				item->setParent(toTile);
				++count;

				toItems->insert(toItems->getBeginDownItem(), item);
				toItems->addDownItem();
				toTile->updateTileFlags(item, false);

				g_moveEvents->onAddTileItem(toTile, item);
				g_moveEvents->onItemMove(nullptr, item, toTile, true);
			}
			else
			{
				++it;
			}
		}

		if (count)
		{
			fromTile->updateThingCount(-count);
			toTile->updateThingCount(count);

			fromTile->onUpdateTile();
			toTile->onUpdateTile();

			if (g_config.getBool(ConfigManager::STORE_TRASH) && fromTile->hasFlag(TILESTATE_TRASHED))
			{
				g_game.addTrash(toPos);
				toTile->setFlag(TILESTATE_TRASHED);
			}
		}
	}

	if (creatures)
	{
		CreatureVector* creatureVector = fromTile->getCreatures();
		std::vector<uint32_t> creatureIds;
		if (creatureVector)
		{
			creatureIds.reserve(creatureVector->size());
			for (Creature* creature : *creatureVector)
			{
				if (creature && !creature->isRemoved())
					creatureIds.push_back(creature->getID());
			}
		}

		for (uint32_t id : creatureIds)
		{
			Creature* creature = g_game.getCreatureByID(id);
			if (!creature || creature->isRemoved() || creature->getTile() != fromTile)
				continue;
			const ReturnValue result = g_game.internalMoveCreature(nullptr, creature, fromTile, toTile, FLAG_NOLIMIT);
			creature = g_game.getCreatureByID(id);
			if (result != RET_NOERROR || (creature && !creature->isRemoved() && creature->getTile() == fromTile))
			{
				errorEx("doRelocate: could not move creature " + std::to_string(id));
				relocated = false;
			}
		}
	}

	lua_pushboolean(L, relocated);
	return 1;
}

int32_t LuaInterface::luaDoCleanTile(lua_State* L)
{
	// doCleanTile(pos, forceMapLoaded = false)
	bool forceMapLoaded = false;
	if (lua_gettop(L) > 1)
	{
		forceMapLoaded = popBoolean(L);
	}

	PositionEx pos;
	popPosition(L, pos);

	Tile* tile = g_game.getTile(pos);
	if (!tile)
	{
		errorEx(getError(LUA_ERROR_TILE_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	// iterate backwards ignoring ground (index 0)
	for (int32_t i = tile->getThingCount() - 1; i >= 1; --i)
	{
		Thing* thing = tile->__getThing(i);
		Item* item = thing ? thing->getItem() : nullptr;
		if (!item)
			continue;

		if (!item->isLoadedFromMap() || forceMapLoaded)
		{
			g_game.internalRemoveItem(nullptr, item);
		}
	}

	lua_pushboolean(L, true);
	return 1;
}

int32_t LuaInterface::luaDoPlayerSendTextMessage(lua_State* L)
{
	// doPlayerSendTextMessage(cid, MessageClasses, message[, value[, color[, position]]])
	const int32_t args = lua_gettop(L);
	if (args < 3)
	{
		errorEx("doPlayerSendTextMessage: expected a player uid, message class and text");
		lua_pushboolean(L, false);
		return 1;
	}
	int32_t value = 0;
	int32_t color = COLOR_WHITE;
	PositionEx position;

	if (args > 5)
	{
		popPosition(L, position);
	}

	if (args > 4)
	{
		color = static_cast<int32_t>(popNumber(L));
	}

	if (args > 3)
	{
		value = static_cast<int32_t>(popNumber(L));
	}

	const std::string text = popString(L);
	const uint32_t messageClass = static_cast<uint32_t>(popNumber(L));

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoPlayerSendTextMessage: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Player* player = env->getPlayerByUID(popNumber(L));
	if (!player)
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	if (args > 3)
	{
		if (!position.x || !position.y)
		{
			position = player->getPosition();
		}

		auto* details = new MessageDetails(value, static_cast<Color_t>(color));
		player->sendStatsMessage(static_cast<MessageClasses>(messageClass), text, position, details);
		delete details;
	}
	else
	{
		player->sendTextMessage(static_cast<MessageClasses>(messageClass), text);
	}

	lua_pushboolean(L, true);
	return 1;
}

int32_t LuaInterface::luaDoPlayerSendChannelMessage(lua_State* L)
{
	// doPlayerSendChannelMessage(cid, author, message, MessageClasses, channel)
	if (lua_gettop(L) < 5)
	{
		errorEx("doPlayerSendChannelMessage: expected a player uid, author, text, message class and channel");
		lua_pushboolean(L, false);
		return 1;
	}
	const uint16_t channelId = static_cast<uint16_t>(popNumber(L));
	const uint32_t speakClass = static_cast<uint32_t>(popNumber(L));
	const std::string text = popString(L);
	const std::string name = popString(L);

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoPlayerSendChannelMessage: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Player* player = env->getPlayerByUID(popNumber(L));
	if (!player)
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	player->sendChannelMessage(name, text, static_cast<MessageClasses>(speakClass), channelId);
	lua_pushboolean(L, true);
	return 1;
}

int32_t LuaInterface::luaDoPlayerOpenChannel(lua_State* L)
{
	// doPlayerOpenChannel(cid, channelId)
	const uint16_t channelId = static_cast<uint16_t>(popNumber(L));
	const uint32_t cid = static_cast<uint32_t>(popNumber(L));

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoPlayerOpenChannel: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	if (env->getPlayerByUID(cid))
	{
		lua_pushboolean(L, g_game.playerOpenChannel(cid, channelId));
		return 1;
	}

	errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
	lua_pushboolean(L, false);
	return 1;
}

int32_t LuaInterface::luaDoPlayerOpenPrivateChannel(lua_State* L)
{
	// doPlayerOpenPrivateChannel(cid)
	const uint32_t cid = static_cast<uint32_t>(popNumber(L));

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoPlayerOpenPrivateChannel: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	if (env->getPlayerByUID(cid))
	{
		lua_pushboolean(L, g_game.playerCreatePrivateChannel(cid));
		return 1;
	}

	errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
	lua_pushboolean(L, false);
	return 1;
}

int32_t LuaInterface::luaDoPlayerSendChannels(lua_State* L)
{
	// doPlayerSendChannels(cid[, list])
	ChannelsList channels;
	const int32_t params = lua_gettop(L);
	if (params > 1)
	{
		if (!lua_istable(L, -1))
		{
			errorEx("Channel list is not a table");
			lua_pushboolean(L, false);
			return 1;
		}

		lua_pushnil(L);
		while (lua_next(L, -2))
		{
			// key at -2, value at -1
			const uint16_t chanId = static_cast<uint16_t>(lua_tonumber(L, -2));
			const char* chanName = lua_tostring(L, -1);
			channels.emplace_back(chanId, chanName ? chanName : "");
			lua_pop(L, 1); // pop value, keep key for next
		}

		lua_pop(L, 1); // pop the table
	}

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoPlayerSendChannels: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	const uint32_t uid = static_cast<uint32_t>(popNumber(L));
	Player* player = env->getPlayerByUID(uid);
	if (player)
	{
		if (params < 2)
		{
			channels = g_chat.getChannelList(player);
		}

		player->sendChannelsDialog(channels);
		player->setSentChat(params < 2);
		lua_pushboolean(L, true);
		return 1;
	}

	errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
	lua_pushboolean(L, false);
	return 1;
}

int32_t LuaInterface::luaDoSendCreatureSquare(lua_State* L)
{
	// doSendCreatureSquare(cid, color[, player])
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoSendCreatureSquare: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	SpectatorVec list;
	if (lua_gettop(L) > 2)
	{
		const uint32_t playerUid = static_cast<uint32_t>(popNumber(L));
		if (Creature* creature = env->getCreatureByUID(playerUid))
		{
			if (creature->isRemoved())
			{
				errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
				lua_pushboolean(L, false);
				return 1;
			}
			list.insert(creature);
		}
		else if (playerUid != 0)
		{
			errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
			lua_pushboolean(L, false);
			return 1;
		}
	}

	const uint8_t color = static_cast<uint8_t>(popNumber(L));
	const uint32_t cid = static_cast<uint32_t>(popNumber(L));
	if (Creature* creature = env->getCreatureByUID(cid))
	{
		if (!list.empty())
		{
			g_game.addCreatureSquare(list, creature, color);
		}
		else
		{
			g_game.addCreatureSquare(creature, color);
		}

		lua_pushboolean(L, true);
	}
	else
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaDoSendAnimatedText(lua_State* L)
{
	// doSendAnimatedText(pos, text, color[, player])
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoSendAnimatedText: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	SpectatorVec list;
	if (lua_gettop(L) > 3)
	{
		const uint32_t playerUid = static_cast<uint32_t>(popNumber(L));
		if (Creature* creature = env->getCreatureByUID(playerUid))
		{
			if (creature->isRemoved())
			{
				errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
				lua_pushboolean(L, false);
				return 1;
			}
			list.insert(creature);
		}
		else if (playerUid != 0)
		{
			errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
			lua_pushboolean(L, false);
			return 1;
		}
	}

	const uint8_t color = static_cast<uint8_t>(popNumber(L));
	const std::string text = popString(L);

	PositionEx pos;
	popPosition(L, pos);
	if (pos.x == 0xFFFF)
	{
		pos = env->getRealPos();
	}

	if (!list.empty())
	{
		g_game.addAnimatedText(list, pos, color, text);
	}
	else
	{
		g_game.addAnimatedText(pos, color, text);
	}

	lua_pushboolean(L, true);
	return 1;
}

int32_t LuaInterface::luaGetPlayerSkillLevel(lua_State* L)
{
	// getPlayerSkillLevel(cid, skill[, ignoreModifiers = false])
	bool ignoreModifiers = false;
	if (lua_gettop(L) > 2)
	{
		ignoreModifiers = popBoolean(L);
	}

	const uint32_t skill = static_cast<uint32_t>(popNumber(L));
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetPlayerSkillLevel: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	const uint32_t uid = static_cast<uint32_t>(popNumber(L));
	const Player* player = env->getPlayerByUID(uid);
	if (player)
	{
		if (skill <= SKILL_LAST)
		{
			const int32_t baseLevel = player->skills[skill][SKILL_LEVEL];
			const int32_t varSkill = static_cast<int32_t>(player->getVarSkill(static_cast<skills_t>(skill)));
			const int32_t result = ignoreModifiers ? baseLevel : (baseLevel + varSkill);
			lua_pushinteger(L, static_cast<lua_Integer>(result));
		}
		else
		{
			lua_pushboolean(L, false);
		}
	}
	else
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaGetPlayerSkillTries(lua_State* L)
{
	// getPlayerSkillTries(cid, skill)
	const uint32_t skill = static_cast<uint32_t>(popNumber(L));
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetPlayerSkillTries: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	const uint32_t uid = static_cast<uint32_t>(popNumber(L));
	const Player* player = env->getPlayerByUID(uid);
	if (player)
	{
		if (skill <= SKILL_LAST)
		{
			lua_pushinteger(L, static_cast<lua_Integer>(player->skills[skill][SKILL_TRIES]));
		}
		else
		{
			lua_pushboolean(L, false);
		}
	}
	else
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaDoPlayerSetOfflineTrainingSkill(lua_State* L)
{
	// doPlayerSetOfflineTrainingSkill(cid, skillid)
	if (lua_gettop(L) < 2 || !luaTruncatedNumberInRange(L, -2, 0, std::numeric_limits<uint32_t>::max()) ||
		(!luaTruncatedNumberInRange(L, -1, -1, std::numeric_limits<int32_t>::max()) &&
			!luaTruncatedNumberInRange(L, -1, std::numeric_limits<uint32_t>::max(), std::numeric_limits<uint32_t>::max())))
	{
		errorEx("doPlayerSetOfflineTrainingSkill: invalid player uid or skill");
		lua_pushboolean(L, false);
		return 1;
	}
	const int64_t rawSkill = popNumber(L);
	const int32_t skillid = rawSkill == std::numeric_limits<uint32_t>::max() ? -1 : static_cast<int32_t>(rawSkill);
	const uint32_t cid = static_cast<uint32_t>(popNumber(L));

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoPlayerSetOfflineTrainingSkill: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Player* player = env->getPlayerByUID(cid);
	if (player)
	{
		player->setOfflineTrainingSkill(skillid);
		lua_pushboolean(L, true);
	}
	else
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaDoCreatureSetDropLoot(lua_State* L)
{
	// doCreatureSetDropLoot(cid, doDrop)
	const bool doDrop = popBoolean(L);

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoCreatureSetDropLoot: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	const uint32_t uid = static_cast<uint32_t>(popNumber(L));
	if (Creature* creature = env->getCreatureByUID(uid))
	{
		creature->setDropLoot(doDrop ? LOOT_DROP_FULL : LOOT_DROP_NONE);
		lua_pushboolean(L, true);
	}
	else
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaDoCreatureSetLootMode(lua_State* L)
{
	if (lua_gettop(L) != 2 || !luaValidThingUid(L, 1) || !luaIntegerInRange(L, 2, LOOT_DROP_FULL, LOOT_DROP_NONE))
	{
		errorEx("luaDoCreatureSetLootMode: expected a creature uid and loot mode 0, 1 or 2");
		lua_pushboolean(L, false);
		return 1;
	}

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoCreatureSetLootMode: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Creature* creature = env->getCreatureByUID(static_cast<uint32_t>(lua_tonumber(L, 1)));
	if (!creature)
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	creature->setDropLoot(static_cast<lootDrop_t>(static_cast<int>(lua_tonumber(L, 2))));
	lua_pushboolean(L, true);
	return 1;
}

int32_t LuaInterface::luaDoCreatureSetSpeakTypeRaw(lua_State* L)
{
	if (lua_gettop(L) != 2 || !luaValidThingUid(L, 1) || lua_type(L, 2) != LUA_TNUMBER || !std::isfinite(lua_tonumber(L, 2)) ||
		lua_tonumber(L, 2) < std::numeric_limits<int32_t>::min() || lua_tonumber(L, 2) > std::numeric_limits<int32_t>::max())
	{
		errorEx("luaDoCreatureSetSpeakTypeRaw: expected a creature uid and int32 speak type");
		lua_pushboolean(L, false);
		return 1;
	}

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoCreatureSetSpeakTypeRaw: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Creature* creature = env->getCreatureByUID(static_cast<uint32_t>(lua_tonumber(L, 1)));
	if (!creature)
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	creature->setSpeakType(static_cast<MessageClasses>(static_cast<int32_t>(lua_tonumber(L, 2))));
	lua_pushboolean(L, true);
	return 1;
}

int32_t LuaInterface::luaDoCreatureSetLossSkill(lua_State* L)
{
	if (lua_gettop(L) != 2 || !luaValidThingUid(L, 1) || !lua_isboolean(L, 2))
	{
		errorEx("luaDoCreatureSetLossSkill: expected a creature uid and boolean");
		lua_pushboolean(L, false);
		return 1;
	}

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoCreatureSetLossSkill: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Creature* creature = env->getCreatureByUID(static_cast<uint32_t>(lua_tonumber(L, 1)));
	if (!creature)
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	creature->setLossSkill(lua_toboolean(L, 2) != 0);
	lua_pushboolean(L, true);
	return 1;
}

int32_t LuaInterface::luaGetPlayerLossPercent(lua_State* L)
{
	// getPlayerLossPercent(cid, lossType)
	const uint8_t lossType = static_cast<uint8_t>(popNumber(L));

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetPlayerLossPercent: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	const uint32_t uid = static_cast<uint32_t>(popNumber(L));
	const Player* player = env->getPlayerByUID(uid);
	if (player)
	{
		if (lossType <= LOSS_LAST)
		{
			const uint32_t value = player->getLossPercent(static_cast<lossTypes_t>(lossType));
			lua_pushinteger(L, static_cast<lua_Integer>(value));
		}
		else
		{
			lua_pushboolean(L, false);
		}
	}
	else
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaDoPlayerSetLossPercent(lua_State* L)
{
	// doPlayerSetLossPercent(cid, lossType, newPercent)
	const uint32_t newPercent = static_cast<uint32_t>(popNumber(L));
	const uint8_t lossType = static_cast<uint8_t>(popNumber(L));

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoPlayerSetLossPercent: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	const uint32_t uid = static_cast<uint32_t>(popNumber(L));
	Player* player = env->getPlayerByUID(uid);
	if (player)
	{
		if (lossType <= LOSS_LAST)
		{
			player->setLossPercent(static_cast<lossTypes_t>(lossType), newPercent);
			lua_pushboolean(L, true);
		}
		else
		{
			lua_pushboolean(L, false);
		}
	}
	else
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaDoPlayerSetLossSkill(lua_State* L)
{
	// doPlayerSetLossSkill(cid, doLose)
	const bool doLose = popBoolean(L);

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoPlayerSetLossSkill: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	const uint32_t uid = static_cast<uint32_t>(popNumber(L));
	Player* player = env->getPlayerByUID(uid);
	if (player)
	{
		player->setLossSkill(doLose);
		lua_pushboolean(L, true);
	}
	else
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaDoShowTextDialog(lua_State* L)
{
	// doShowTextDialog(cid, itemid[, (text/canWrite)[, (canWrite/length)[, length]]])
	int32_t length = -1;
	const int32_t params = lua_gettop(L);
	if (params < 2)
	{
		errorEx("doShowTextDialog: expected a player uid and item id");
		lua_pushboolean(L, false);
		return 1;
	}
	if (params > 4)
	{
		if (!luaTruncatedNumberInRange(L, -1, -static_cast<double>(NetworkMessage::MAX_STRING_LENGTH),
			static_cast<double>(NetworkMessage::MAX_STRING_LENGTH)))
		{
			errorEx("doShowTextDialog: invalid maximum length");
			lua_pushboolean(L, false);
			return 1;
		}
		length = std::abs(static_cast<int32_t>(popNumber(L)));
	}

	bool canWrite = false;
	if (params > 3)
	{
		if (lua_isboolean(L, -1))
		{
			canWrite = popBoolean(L);
		}
		else
		{
			if (!luaTruncatedNumberInRange(L, -1, std::numeric_limits<int32_t>::min(),
				static_cast<double>(NetworkMessage::MAX_STRING_LENGTH)))
			{
				errorEx("doShowTextDialog: invalid maximum length");
				lua_pushboolean(L, false);
				return 1;
			}
			length = static_cast<int32_t>(popNumber(L));
		}
	}

	std::string text;
	if (params > 2)
	{
		if (lua_isboolean(L, -1))
		{
			canWrite = popBoolean(L);
		}
		else
		{
			size_t textLength = 0;
			const char* textValue = lua_tolstring(L, -1, &textLength);
			if (textValue && textLength > NetworkMessage::MAX_STRING_LENGTH)
			{
				errorEx("doShowTextDialog: text exceeds the protocol string limit");
				lua_pushboolean(L, false);
				return 1;
			}
			text = popString(L);
		}
	}

	if (!luaTruncatedNumberInRange(L, -1, 1, std::numeric_limits<uint16_t>::max()))
	{
		errorEx("doShowTextDialog: invalid item id");
		lua_pushboolean(L, false);
		return 1;
	}
	const uint32_t itemId = static_cast<uint32_t>(popNumber(L));
	if (!luaTruncatedNumberInRange(L, -1, 0, std::numeric_limits<uint32_t>::max()))
	{
		errorEx("doShowTextDialog: invalid player uid");
		lua_pushboolean(L, false);
		return 1;
	}
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoShowTextDialog: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	const uint32_t cid = static_cast<uint32_t>(popNumber(L));
	Player* player = env->getPlayerByUID(cid);
	if (!player)
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	Item* item = Item::CreateItem(itemId);
	if (!item)
	{
		errorEx("luaDoShowTextDialog: failed to create item");
		lua_pushboolean(L, false);
		return 1;
	}

	if (length < 0)
	{
		length = item->getMaxWriteLength();
	}
	if (length > static_cast<int32_t>(NetworkMessage::MAX_STRING_LENGTH))
	{
		delete item;
		errorEx("doShowTextDialog: item maximum length exceeds the protocol string limit");
		lua_pushboolean(L, false);
		return 1;
	}

	if (!text.empty())
	{
		item->setText(text);
		length = std::max(static_cast<int32_t>(text.size()), length);
	}

	if (!canWrite)
	{
		player->setWriteItem(nullptr);
		player->sendTextWindow(item, length, false);
		item->unRef();
		lua_pushboolean(L, true);
		return 1;
	}

	// temporarily add item to player's transfer container
	player->transferContainer.__addThing(nullptr, item);
	player->setWriteItem(item, length);
	player->transferContainer.setParent(player);
	player->sendTextWindow(item, length, canWrite);

	lua_pushboolean(L, true);
	return 1;
}

int32_t LuaInterface::luaDoDecayItem(lua_State* L)
{
	// doDecayItem(uid)
	// Note: to stop decay set decayTo = 0 in items.xml
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoDecayItem: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Item* item = env->getItemByUID(popNumber(L));
	if (item)
	{
		g_game.startDecay(item);
		lua_pushboolean(L, true);
	}
	else
	{
		errorEx(getError(LUA_ERROR_ITEM_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaGetThingFromPosition(lua_State* L)
{
	// getThingFromPosition(pos)
	PositionEx pos;
	popPosition(L, pos);

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetThingFromPosition: script environment not available");
		pushThing(L, nullptr, 0);
		return 1;
	}

	Thing* thing = nullptr;
	Tile* tile = g_game.getMap()->getTile(pos);
	if (tile)
	{
		if (pos.stackpos == 255)
		{
			thing = tile->getTopCreature();
			if (!thing)
			{
				Item* item = tile->getTopDownItem();
				if (item && item->isMovable())
				{
					thing = item;
				}
			}
		}
		else if (pos.stackpos == 254)
		{
			thing = tile->getFieldItem();
		}
		else if (pos.stackpos == 253)
		{
			thing = tile->getTopCreature();
		}
		else if (pos.stackpos == 0)
		{
			thing = tile->ground;
		}
		else if (pos.stackpos == -1)
		{
			lua_pushinteger(L, static_cast<lua_Integer>(tile->getThingCount()));
			return 1;
		}
		else
		{
			thing = tile->__getThing(pos.stackpos);
		}

		if (thing)
		{
			pushThing(L, thing, env->addThing(thing));
		}
		else
		{
			pushThing(L, nullptr, 0);
		}

		return 1;
	}

	// tile not found
	if (pos.stackpos != -1)
	{
		pushThing(L, nullptr, 0);
	}
	else
	{
		lua_pushnil(L);
	}

	return 1;
}

int32_t LuaInterface::luaGetTileItemById(lua_State* L)
{
	// getTileItemById(pos, itemId[, subType = -1])
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetTileItemById: script environment not available");
		pushThing(L, nullptr, 0);
		return 1;
	}

	int32_t subType = -1;
	if (lua_gettop(L) > 2)
	{
		subType = static_cast<int32_t>(popNumber(L));
	}

	const int32_t itemId = static_cast<int32_t>(popNumber(L));
	PositionEx pos;
	popPosition(L, pos);

	Tile* tile = g_game.getTile(pos);
	if (!tile)
	{
		pushThing(L, nullptr, 0);
		return 1;
	}

	Item* item = g_game.findItemOfType(tile, itemId, false, subType);
	if (!item)
	{
		pushThing(L, nullptr, 0);
		return 1;
	}

	pushThing(L, item, env->addThing(item));
	return 1;
}

int32_t LuaInterface::luaGetTileItemByType(lua_State* L)
{
	// getTileItemByType(pos, type)
	const uint32_t rType = static_cast<uint32_t>(popNumber(L));
	if (rType >= ITEM_TYPE_LAST)
	{
		errorEx("Not a valid item type");
		pushThing(L, nullptr, 0);
		return 1;
	}

	PositionEx pos;
	popPosition(L, pos);

	Tile* tile = g_game.getTile(pos);
	if (!tile)
	{
		pushThing(L, nullptr, 0);
		return 1;
	}

	bool found = true;
	switch (static_cast<ItemTypes_t>(rType))
	{
		case ITEM_TYPE_TELEPORT:
			if (!tile->hasFlag(TILESTATE_TELEPORT))
				found = false;
			break;
		case ITEM_TYPE_MAGICFIELD:
			if (!tile->hasFlag(TILESTATE_MAGICFIELD))
				found = false;
			break;
		case ITEM_TYPE_MAILBOX:
			if (!tile->hasFlag(TILESTATE_MAILBOX))
				found = false;
			break;
		case ITEM_TYPE_TRASHHOLDER:
			if (!tile->hasFlag(TILESTATE_TRASHHOLDER))
				found = false;
			break;
		case ITEM_TYPE_BED:
			if (!tile->hasFlag(TILESTATE_BED))
				found = false;
			break;
		case ITEM_TYPE_DEPOT:
			if (!tile->hasFlag(TILESTATE_DEPOT))
				found = false;
			break;
		default:
			break;
	}

	if (!found)
	{
		pushThing(L, nullptr, 0);
		return 1;
	}

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetTileItemByType: script environment not available");
		pushThing(L, nullptr, 0);
		return 1;
	}

	if (tile->ground)
	{
		const ItemType& it = Item::items[tile->ground->getID()];
		if (it.type == static_cast<ItemTypes_t>(rType))
		{
			const uint32_t uid = env->addThing(tile->ground);
			pushThing(L, tile->ground, uid);
			return 1;
		}
	}

	if (TileItemVector* items = tile->getItemList())
	{
		for (auto it = items->begin(), end = items->end(); it != end; ++it)
		{
			if (Item::items[(*it)->getID()].type != static_cast<ItemTypes_t>(rType))
			{
				continue;
			}

			pushThing(L, *it, env->addThing(*it));
			return 1;
		}
	}

	pushThing(L, nullptr, 0);
	return 1;
}

int32_t LuaInterface::luaGetTileThingByPos(lua_State* L)
{
	// getTileThingByPos(pos)
	PositionEx pos;
	popPosition(L, pos);
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetTileThingByPos: script environment not available");
		pushThing(L, nullptr, 0);
		return 1;
	}

	Tile* tile = g_game.getTile(pos.x, pos.y, pos.z);
	if (!tile)
	{
		if (pos.stackpos == -1)
		{
			lua_pushinteger(L, -1);
			return 1;
		}
		else
		{
			pushThing(L, nullptr, 0);
			return 1;
		}
	}

	if (pos.stackpos == -1)
	{
		lua_pushinteger(L, static_cast<lua_Integer>(tile->getThingCount()));
		return 1;
	}

	Thing* thing = tile->__getThing(pos.stackpos);
	if (!thing)
	{
		pushThing(L, nullptr, 0);
		return 1;
	}

	pushThing(L, thing, env->addThing(thing));
	return 1;
}

int32_t LuaInterface::luaGetTopCreature(lua_State* L)
{
	// getTopCreature(pos)
	PositionEx pos;
	popPosition(L, pos);

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetTopCreature: script environment not available");
		pushThing(L, nullptr, 0);
		return 1;
	}

	Tile* tile = g_game.getTile(pos);
	if (!tile)
	{
		pushThing(L, nullptr, 0);
		return 1;
	}

	Thing* thing = tile->getTopCreature();
	if (!thing || !thing->getCreature())
	{
		pushThing(L, nullptr, 0);
		return 1;
	}

	pushThing(L, thing, env->addThing(thing));
	return 1;
}

int32_t LuaInterface::luaGetBottomCreature(lua_State* L)
{
	// getBottomCreature(pos)
	PositionEx pos;
	popPosition(L, pos);

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetBottomCreature: script environment not available");
		pushThing(L, nullptr, 0);
		return 1;
	}

	Tile* tile = g_game.getTile(pos);
	if (!tile)
	{
		pushThing(L, nullptr, 0);
		return 1;
	}

	Thing* thing = tile->getBottomCreature();
	if (!thing || !thing->getCreature())
	{
		pushThing(L, nullptr, 0);
		return 1;
	}

	pushThing(L, thing, env->addThing(thing));
	return 1;
}

int32_t LuaInterface::luaDoCreateItem(lua_State* L)
{
	// doCreateItem(itemid[, type/count = 1], pos)
	// Returns uid of the created item, only works on tiles.
	if (lua_gettop(L) < 2)
	{
		errorEx("luaDoCreateItem: expected an item id and position");
		lua_pushboolean(L, false);
		return 1;
	}
	PositionEx pos;
	popPosition(L, pos);

	uint32_t count = 1;
	if (lua_gettop(L) > 1)
	{
		if (!luaItemCreationCountValid(L, -1))
		{
			errorEx("doCreateItem: invalid item count");
			lua_pushboolean(L, false);
			return 1;
		}
		count = static_cast<uint32_t>(popNumber(L));
	}

	if (!luaTruncatedNumberInRange(L, -1, 1, std::numeric_limits<uint16_t>::max()))
	{
		errorEx("doCreateItem: invalid item id");
		lua_pushboolean(L, false);
		return 1;
	}
	const uint32_t itemId = static_cast<uint32_t>(popNumber(L));
	if (itemId >= Item::items.size())
	{
		errorEx("luaDoCreateItem: invalid item id");
		lua_pushboolean(L, false);
		return 1;
	}

	const ItemType& it = Item::items[itemId];
	count = clampItemCharges(it, count);
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoCreateItem: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Tile* tile = g_game.getTile(pos);
	if (!tile)
	{
		if (it.group == ITEM_GROUP_GROUND)
		{
			Item* item = Item::CreateItem(it.id);
			if (!item)
			{
				errorEx(getError(LUA_ERROR_ITEM_NOT_FOUND));
				lua_pushboolean(L, false);
				return 1;
			}

			tile = IOMap::createTile(item, nullptr, pos.x, pos.y, pos.z);
			g_game.setTile(tile);
			lua_pushinteger(L, env->addThing(item));
		}
		else
		{
			errorEx(getError(LUA_ERROR_TILE_NOT_FOUND));
			lua_pushboolean(L, false);
		}
		return 1;
	}

	int32_t itemCount = 1;
	int32_t subType = 1;
	if (it.hasSubType())
	{
		if (it.stackable)
		{
			itemCount = static_cast<int32_t>((count + 99u) / 100u); // ceil(count/100)
		}

		subType = static_cast<int32_t>(count);
	}
	else
	{
		itemCount = static_cast<int32_t>(std::max<uint32_t>(1, count));
	}

	if (!it.stackable && it.hasSubType() && subType > std::numeric_limits<uint16_t>::max())
	{
		errorEx("doCreateItem: item subtype exceeds its supported range");
		lua_pushboolean(L, false);
		return 1;
	}
	if (!lua_checkstack(L, itemCount))
	{
		errorEx("doCreateItem: too many item results for the Lua stack");
		lua_pushboolean(L, false);
		return 1;
	}
	uint32_t ret = 0;
	Item* newItem = nullptr;
	while (itemCount > 0)
	{
		int32_t stackCount = it.stackable ? std::min(100, subType) : (it.hasSubType() ? subType : 1);
		newItem = Item::CreateItem(it.id, stackCount);
		if (!newItem)
		{
			errorEx(getError(LUA_ERROR_ITEM_NOT_FOUND));
			lua_pushboolean(L, false);
			return ++ret;
		}

		if (it.stackable)
		{
			subType -= stackCount;
		}

		uint32_t dummy = 0;
		Item* stackItem = nullptr;
		if (g_game.internalAddItem(nullptr, tile, newItem, INDEX_WHEREEVER, FLAG_NOLIMIT, false, dummy, &stackItem) != RET_NOERROR)
		{
			delete newItem;
			lua_pushboolean(L, false);
			return ++ret;
		}

		++ret;
		if (newItem->getParent())
		{
			lua_pushinteger(L, env->addThing(newItem));
		}
		else if (stackItem)
		{
			lua_pushinteger(L, env->addThing(stackItem));
		}
		else
		{
			lua_pushnil(L);
		}

		--itemCount;
	}

	if (ret)
	{
		return static_cast<int32_t>(ret);
	}

	lua_pushnil(L);
	return 1;
}

int32_t LuaInterface::luaDoCreateItemEx(lua_State* L)
{
	// doCreateItemEx(itemid[, count/subType])
	uint32_t count = 0;
	if (lua_gettop(L) > 1)
	{
		if (!luaItemCreationCountValid(L, -1))
		{
			errorEx("doCreateItemEx: invalid item count");
			lua_pushboolean(L, false);
			return 1;
		}
		count = static_cast<uint32_t>(popNumber(L));
	}

	if (!luaTruncatedNumberInRange(L, -1, 1, std::numeric_limits<uint16_t>::max()))
	{
		errorEx("doCreateItemEx: invalid item id");
		lua_pushboolean(L, false);
		return 1;
	}
	const uint32_t itemId = static_cast<uint32_t>(popNumber(L));
	if (itemId >= Item::items.size())
	{
		errorEx("luaDoCreateItemEx: invalid item id");
		lua_pushboolean(L, false);
		return 1;
	}

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoCreateItemEx: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	const ItemType& it = Item::items[itemId];
	count = clampItemCharges(it, count);
	if (it.stackable && count > 100)
	{
		count = 100;
	}
	else if (!it.stackable && it.hasSubType() && count > std::numeric_limits<uint16_t>::max())
	{
		errorEx("doCreateItemEx: item subtype exceeds its supported range");
		lua_pushboolean(L, false);
		return 1;
	}

	Item* newItem = Item::CreateItem(it.id, count);
	if (!newItem)
	{
		errorEx(getError(LUA_ERROR_ITEM_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	newItem->setParent(VirtualCylinder::virtualCylinder);
	env->addTempItem(env, newItem);

	lua_pushinteger(L, env->addThing(newItem));
	return 1;
}

int32_t LuaInterface::luaDoCreateTeleport(lua_State* L)
{
	// doCreateTeleport(itemid, destination, position)
	if (lua_gettop(L) < 3)
	{
		errorEx("luaDoCreateTeleport: expected an item id, destination and position");
		lua_pushboolean(L, false);
		return 1;
	}
	PositionEx position;
	popPosition(L, position);
	PositionEx destination;
	popPosition(L, destination);

	if (!luaTruncatedNumberInRange(L, -1, 1, std::numeric_limits<uint16_t>::max()))
	{
		errorEx("luaDoCreateTeleport: invalid item id");
		lua_pushboolean(L, false);
		return 1;
	}
	const uint32_t itemId = static_cast<uint32_t>(popNumber(L));
	if (itemId >= Item::items.size())
	{
		errorEx("luaDoCreateTeleport: invalid item id");
		lua_pushboolean(L, false);
		return 1;
	}

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoCreateTeleport: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Tile* tile = g_game.getMap()->getTile(position);
	if (!tile)
	{
		errorEx(getError(LUA_ERROR_TILE_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	Item* newItem = Item::CreateItem(itemId);
	if (!newItem)
	{
		errorEx(getError(LUA_ERROR_ITEM_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	Teleport* newTeleport = newItem->getTeleport();
	if (!newTeleport)
	{
		delete newItem;
		errorEx("Item " + asString(itemId) + " is not a teleport.");
		lua_pushboolean(L, false);
		return 1;
	}

	newTeleport->setDestination(destination);
	uint32_t dummy = 0;
	Item* stackItem = nullptr;
	const ReturnValue result = g_game.internalAddItem(nullptr, tile, newItem, INDEX_WHEREEVER, FLAG_NOLIMIT, false, dummy, &stackItem);
	if (result != RET_NOERROR)
	{
		delete newItem;
		errorEx("luaDoCreateTeleport: could not add teleport (return value " + std::to_string(result) + ")");
		lua_pushboolean(L, false);
		return 1;
	}

	if (newItem->getParent())
	{
		lua_pushinteger(L, env->addThing(newItem));
	}
	else if (stackItem)
	{
		lua_pushinteger(L, env->addThing(stackItem));
	}
	else
	{
		lua_pushnil(L);
	}

	return 1;
}

int32_t LuaInterface::luaGetCreatureStorageList(lua_State* L)
{
	// getCreatureStorageList(cid)
	if (lua_gettop(L) < 1)
	{
		errorEx("getCreatureStorageList: expected a creature uid");
		lua_pushboolean(L, false);
		return 1;
	}
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetCreatureStorageList: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Creature* creature = env->getCreatureByUID(popNumber(L));
	if (!creature)
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	auto it = creature->getStorageBegin();
	lua_newtable(L);
	for (uint32_t i = 1; it != creature->getStorageEnd(); ++i, ++it)
	{
		lua_pushinteger(L, i);
		lua_pushstring(L, it->first.c_str());
		pushTable(L);
	}

	return 1;
}

int32_t LuaInterface::luaGetCreatureStorage(lua_State* L)
{
	// getCreatureStorage(cid, key)
	if (lua_gettop(L) < 2)
	{
		errorEx("getCreatureStorage: expected a creature uid and key");
		lua_pushboolean(L, false);
		return 1;
	}
	std::string key = popString(L);
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetCreatureStorage: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Creature* creature = env->getCreatureByUID(popNumber(L));
	if (!creature)
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	std::string strValue;
	if (creature->getStorage(key, strValue))
	{
		int64_t intValue = 0;
		STR2INT_ERROR ret = str2int64(intValue, strValue.c_str(), 10);

		switch (ret)
		{
			case STR2INT_ERROR::SUCCESS:
				lua_pushinteger(L, intValue);
				break;

			case STR2INT_ERROR::OVERFLOWS:
				std::clog << "[Warning - getCreatureStorage] The " << (creature->getPlayer() ? " player [" : " creature [")
					<< creature->getName() << "] has exceeded the MAXIMUM value for the storage [" << key << "]!" << std::endl;
				lua_pushinteger(L, std::numeric_limits<int64_t>::max());
				break;

			case STR2INT_ERROR::UNDERFLOWS:
				std::clog << "[Warning - getCreatureStorage] The " << (creature->getPlayer() ? " player [" : " creature [")
					<< creature->getName() << "] has exceeded the MINIMUM value for the storage [" << key << "]!" << std::endl;
				lua_pushinteger(L, std::numeric_limits<int64_t>::min());
				break;

			case STR2INT_ERROR::INCONVERTIBLE:
			default:
				lua_pushstring(L, strValue.c_str());
				break;
		}
	}
	else
	{
		lua_pushinteger(L, -1);
	}
	return 1;
}

int32_t LuaInterface::luaDoCreatureSetStorage(lua_State* L)
{
	// doCreatureSetStorage(cid, key[, value])
	if (lua_gettop(L) < 2)
	{
		errorEx("doCreatureSetStorage: expected a creature uid and key");
		lua_pushboolean(L, false);
		return 1;
	}
	std::string value;
	bool tmp = true;
	if (lua_gettop(L) > 2)
	{
		if (!lua_isnil(L, -1))
		{
			if (lua_isnumber(L, -1))
			{
				int isInteger = 0;
				const lua_Integer integer = lua_tointegerx(L, -1, &isInteger);
				if (isInteger)
				{
					value = std::to_string(integer);
					lua_pop(L, 1);
				}
				else
				{
					const double number = lua_tonumber(L, -1);
					if (!std::isfinite(number) || number < -std::ldexp(1.0, 63) || number >= std::ldexp(1.0, 63))
					{
						errorEx("doCreatureSetStorage: numeric value outside the signed 64-bit range");
						lua_pushboolean(L, false);
						return 1;
					}
					value = std::to_string(popNumber(L));
				}
			}
			else
			{
				value = popString(L);
			}

			tmp = false;
		}
		else
		{
			lua_pop(L, 1);
		}
	}

	std::string key = popString(L);
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoCreatureSetStorage: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Creature* creature = env->getCreatureByUID(popNumber(L));
	if (creature)
	{
		if (!tmp)
		{
			tmp = creature->setStorage(key, value);
		}
		else
		{
			creature->eraseStorage(key);
		}

		lua_pushboolean(L, tmp);
	}
	else
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaDoCreatureSetStorageText(lua_State* L)
{
	if (lua_gettop(L) != 3 || !luaValidThingUid(L, 1) || lua_type(L, 2) != LUA_TSTRING || lua_type(L, 3) != LUA_TSTRING)
	{
		errorEx("luaDoCreatureSetStorageText: expected a creature uid and two strings");
		lua_pushboolean(L, false);
		return 1;
	}

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoCreatureSetStorageText: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Creature* creature = env->getCreatureByUID(static_cast<uint32_t>(lua_tonumber(L, 1)));
	if (!creature)
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	size_t keyLength = 0, valueLength = 0;
	const char* key = lua_tolstring(L, 2, &keyLength);
	const char* value = lua_tolstring(L, 3, &valueLength);
	const bool result = creature->setStorage(std::string(key, keyLength), std::string(value, valueLength));
	if (!result)
		errorEx("luaDoCreatureSetStorageText: could not set storage");

	lua_pushboolean(L, result);
	return 1;
}

int32_t LuaInterface::luaGetPlayerSpectators(lua_State* L)
{
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetPlayerSpectators: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	const uint32_t uid = static_cast<uint32_t>(popNumber(L));
	Player* player = env->getPlayerByUID(uid);
	if (!player)
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	if (!player->client)
	{
		errorEx("luaGetPlayerSpectators: player has no client");
		lua_pushboolean(L, false);
		return 1;
	}

	lua_newtable(L);
	setFieldBool(L, "broadcast", player->client->isBroadcasting());
	setField(L, "password", player->client->getPassword());
	setFieldBool(L, "auth", player->client->isAuth());
	setField(L, "bonusMode", player->client->getBonusModeName());

	// Names
	createTable(L, "names");
	{
		StringVec names = player->client->list();
		uint32_t i = 1;
		for (auto it = names.begin(); it != names.end(); ++it, ++i)
		{
			lua_pushinteger(L, i);
			lua_pushstring(L, it->c_str());
			pushTable(L);
		}
	}
	pushTable(L);

	// Mutes
	createTable(L, "mutes");
	{
		StringVec mutes = player->client->muteList();
		uint32_t i = 1;
		for (auto it = mutes.begin(); it != mutes.end(); ++it, ++i)
		{
			lua_pushinteger(L, i);
			lua_pushstring(L, it->c_str());
			pushTable(L);
		}
	}
	pushTable(L);

	// Bans
	createTable(L, "bans");
	{
		std::map<std::string, uint32_t> bans = player->client->banList();
		uint32_t i = 1;
		for (auto it = bans.begin(); it != bans.end(); ++it, ++i)
		{
			lua_pushinteger(L, i);
			lua_pushstring(L, it->first.c_str());
			pushTable(L);
		}
	}
	pushTable(L);

	// Kick (empty table for now)
	createTable(L, "kick");
	pushTable(L);

	return 1;
}

int32_t LuaInterface::luaDoPlayerSetSpectators(lua_State* L)
{
	// expects: (cid, dataTable)
	if (lua_gettop(L) < 2 || !luaTruncatedNumberInRange(L, -2, 0, std::numeric_limits<uint32_t>::max()) || !lua_istable(L, -1))
	{
		errorEx("doPlayerSetSpectators: expected a valid player uid and data table");
		lua_pushboolean(L, false);
		return 1;
	}
	std::string password = getFieldString(L, "password");
	std::string bonusMode = getFieldString(L, "bonusMode");
	bool broadcast = getFieldBool(L, "broadcast");
	bool auth = getFieldBool(L, "auth");

	StringVec m, b, k;

	// mutes
	lua_pushstring(L, "mutes");
	lua_gettable(L, -2);
	if (lua_istable(L, -1))
	{
		lua_pushnil(L);
		while (lua_next(L, -2))
		{
			const char* s = lua_tostring(L, -1);
			if (s)
			{
				m.push_back(asLowerCaseString(s));
			}

			lua_pop(L, 1);
		}
	}

	lua_pop(L, 1); // pop mutes table

	// bans
	lua_pushstring(L, "bans");
	lua_gettable(L, -2);
	if (lua_istable(L, -1))
	{
		lua_pushnil(L);
		while (lua_next(L, -2))
		{
			const char* s = lua_tostring(L, -1);
			if (s)
			{
				b.push_back(asLowerCaseString(s));
			}

			lua_pop(L, 1);
		}
	}

	lua_pop(L, 1); // pop bans table

	// kick
	lua_pushstring(L, "kick");
	lua_gettable(L, -2);
	if (lua_istable(L, -1))
	{
		lua_pushnil(L);
		while (lua_next(L, -2))
		{
			const char* s = lua_tostring(L, -1);
			if (s)
			{
				k.push_back(asLowerCaseString(s));
			}

			lua_pop(L, 1);
		}
	}

	lua_pop(L, 1); // pop kick table
	lua_pop(L, 1); // pop dataTable

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoPlayerSetSpectators: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	const uint32_t uid = static_cast<uint32_t>(popNumber(L));
	Player* player = env->getPlayerByUID(uid);
	if (!player)
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	if (!player->client)
	{
		errorEx("luaDoPlayerSetSpectators: player has no client");
		lua_pushboolean(L, false);
		return 1;
	}

	CastBonusMode parsedBonusMode = CAST_BONUS_EXPERIENCE;
	if (!bonusMode.empty() && !Spectators::parseBonusMode(bonusMode, parsedBonusMode))
	{
		errorEx("luaDoPlayerSetSpectators: invalid bonus mode");
		lua_pushboolean(L, false);
		return 1;
	}

	if (player->client->getPassword() != password && !password.empty())
	{
		player->client->clear(false);
	}

	player->client->setPassword(password);
	if (!broadcast && player->client->isBroadcasting())
	{
		player->client->clear(false);
	}

	player->client->kick(k);
	player->client->mute(m);
	player->client->ban(b);

	player->client->setBroadcast(broadcast);
	player->client->setAuth(auth);
	if (!bonusMode.empty())
		player->client->setBonusMode(parsedBonusMode);

	lua_pushboolean(L, true);
	return 1;
}

int32_t LuaInterface::luaGetTileInfo(lua_State* L)
{
	// getTileInfo(pos)
	PositionEx pos;
	popPosition(L, pos);

	Tile* tile = g_game.getMap()->getTile(pos);
	if (!tile)
	{
		errorEx(getError(LUA_ERROR_TILE_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetTileInfo: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	// ground may be null; pushThing handles nullptr
	pushThing(L, tile->ground, env->addThing(tile->ground));

	setFieldBool(L, "protection", tile->hasFlag(TILESTATE_PROTECTIONZONE));
	setFieldBool(L, "optional", tile->hasFlag(TILESTATE_OPTIONALZONE));
	setFieldBool(L, "hardcore", tile->hasFlag(TILESTATE_HARDCOREZONE));
	setFieldBool(L, "noLogout", tile->hasFlag(TILESTATE_NOLOGOUT));
	setFieldBool(L, "refresh", tile->hasFlag(TILESTATE_REFRESH));
	setFieldBool(L, "trashed", tile->hasFlag(TILESTATE_TRASHED));
	setFieldBool(L, "magicField", tile->hasFlag(TILESTATE_MAGICFIELD));
	setFieldBool(L, "trashHolder", tile->hasFlag(TILESTATE_TRASHHOLDER));
	setFieldBool(L, "mailbox", tile->hasFlag(TILESTATE_MAILBOX));
	setFieldBool(L, "depot", tile->hasFlag(TILESTATE_DEPOT));
	setFieldBool(L, "bed", tile->hasFlag(TILESTATE_BED));

	createTable(L, "floorChange");
	for (int32_t i = CHANGE_FIRST; i <= CHANGE_LAST; ++i)
	{
		lua_pushinteger(L, i);
		lua_pushboolean(L, tile->floorChange(static_cast<FloorChange_t>(i)));
		pushTable(L);
	}
	pushTable(L);

	setFieldBool(L, "teleport", tile->hasFlag(TILESTATE_TELEPORT));

	setField(L, "things", tile->getThingCount());
	setField(L, "creatures", tile->getCreatureCount());
	setField(L, "items", tile->getItemCount());
	setField(L, "topItems", tile->getTopItemCount());
	setField(L, "downItems", tile->getDownItemCount());
	if (House* house = tile->getHouse())
	{
		setField(L, "house", house->getId());
	}
	return 1;
}

int32_t LuaInterface::luaGetHouseFromPosition(lua_State* L)
{
	// getHouseFromPosition(pos)
	PositionEx pos;
	popPosition(L, pos);

	Tile* tile = g_game.getMap()->getTile(pos);
	if (!tile)
	{
		errorEx(getError(LUA_ERROR_TILE_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	HouseTile* houseTile = tile->getHouseTile();
	if (!houseTile)
	{
		lua_pushboolean(L, false);
		return 1;
	}

	House* house = houseTile->getHouse();
	if (!house)
	{
		lua_pushboolean(L, false);
		return 1;
	}

	lua_pushinteger(L, static_cast<lua_Integer>(house->getId()));
	return 1;
}

int32_t LuaInterface::luaDoCreateMonster(lua_State* L)
{
	// doCreateMonster(name, pos[, extend = false[, force = false]])
	bool force = false, extend = false;
	const int32_t params = lua_gettop(L);
	if (params > 3)
	{
		force = popBoolean(L);
	}

	if (params > 2)
	{
		extend = popBoolean(L);
	}

	PositionEx pos;
	popPosition(L, pos);

	std::string name = popString(L);
	Monster* monster = Monster::createMonster(name.c_str());
	if (!monster)
	{
		errorEx("Monster with name '" + name + "' not found");
		lua_pushboolean(L, false);
		return 1;
	}

	if (!g_game.placeCreature(monster, pos, extend, force))
	{
		delete monster;
		errorEx("Cannot create monster: " + name);
		lua_pushboolean(L, false);
		return 1;
	}

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		// environment missing: remove monster to avoid leak
		g_game.removeCreature(monster);
		errorEx("luaDoCreateMonster: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	lua_pushinteger(L, env->addThing(static_cast<Thing*>(monster)));
	return 1;
}

int32_t LuaInterface::luaDoCreateNpc(lua_State* L)
{
	// doCreateNpc(name, pos[, extend = false[, force = false]])
	bool force = false;
	bool extend = false;
	const int32_t params = lua_gettop(L);
	if (params > 3)
	{
		force = popBoolean(L);
	}

	if (params > 2)
	{
		extend = popBoolean(L);
	}

	PositionEx pos;
	popPosition(L, pos);
	const std::string name = popString(L);

	Npc* npc = Npc::createNpc(name.c_str());
	if (!npc)
	{
		errorEx("Npc with name '" + name + "' not found");
		lua_pushboolean(L, false);
		return 1;
	}

	if (!g_game.placeCreature(npc, pos, extend, force))
	{
		delete npc;
		errorEx("Cannot create npc: " + name);
		lua_pushboolean(L, false);
		return 1;
	}

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		// environment missing: remove npc to avoid leak
		g_game.removeCreature(npc);
		errorEx("luaDoCreateNpc: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	lua_pushinteger(L, env->addThing(static_cast<Thing*>(npc)));
	return 1;
}

int32_t LuaInterface::luaSetHouseProtection(lua_State* L)
{
	// setHouseProtection(houseid, protected)
	const bool protect = popBoolean(L);
	const int32_t houseId = static_cast<int32_t>(popNumber(L));

	Houses* houses = Houses::getInstance();
	if (!houses)
	{
		errorEx("luaSetHouseProtection: houses manager not available");
		lua_pushboolean(L, false);
		return 1;
	}

	if (House* house = houses->getHouse(houseId))
	{
		house->setProtected(protect);
		lua_pushboolean(L, true);
	}
	else
	{
		errorEx(getError(LUA_ERROR_HOUSE_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaIsHouseProtected(lua_State* L)
{
	// isHouseProtected(houseid)
	const int32_t houseId = static_cast<int32_t>(popNumber(L));
	Houses* houses = Houses::getInstance();
	if (!houses)
	{
		errorEx("luaIsHouseProtected: houses manager not available");
		lua_pushboolean(L, false);
		return 1;
	}

	if (House* house = houses->getHouse(houseId))
	{
		lua_pushboolean(L, house->isProtected());
	}
	else
	{
		errorEx(getError(LUA_ERROR_HOUSE_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaDoRemoveCreature(lua_State* L)
{
	// doRemoveCreature(cid[, forceLogout = true])
	bool forceLogout = true;
	if (lua_gettop(L) > 1)
	{
		forceLogout = popBoolean(L);
	}

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoRemoveCreature: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Creature* creature = env->getCreatureByUID(popNumber(L));
	if (creature)
	{
		if (Player* player = creature->getPlayer())
		{
			player->kick(true, forceLogout); // Players will get kicked without restrictions
		}
		else
		{
			g_game.removeCreature(creature); // Monsters/NPCs will get removed
		}

		lua_pushboolean(L, true);
	}
	else
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaDoPlayerAddMoney(lua_State* L)
{
	// doPlayerAddMoney(cid, money)
	if (lua_gettop(L) < 2 || !luaTruncatedNumberInRange(L, -2, 0, std::numeric_limits<uint32_t>::max()) ||
		!luaNonNegativeInt64(L, -1))
	{
		errorEx("doPlayerAddMoney: expected a valid player uid and money amount");
		lua_pushboolean(L, false);
		return 1;
	}
	const uint64_t money = static_cast<uint64_t>(popNumber(L));

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoPlayerAddMoney: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Player* player = env->getPlayerByUID(static_cast<uint32_t>(popNumber(L)));
	if (player)
	{
		lua_pushboolean(L, g_game.addMoney(player, money));
	}
	else
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaDoPlayerRemoveMoney(lua_State* L)
{
	// doPlayerRemoveMoney(cid, money [, canDrop = true [, balanceFirst = false]])
	if (lua_gettop(L) < 2)
	{
		errorEx("doPlayerRemoveMoney: expected a valid player uid and money amount");
		lua_pushboolean(L, false);
		return 1;
	}
	bool balanceFirst = false;
	if (lua_gettop(L) > 3)
	{
		balanceFirst = popBoolean(L);
	}

	bool canDrop = true;
	if (lua_gettop(L) > 2)
	{
		canDrop = popBoolean(L);
	}

	if (!luaTruncatedNumberInRange(L, -2, 0, std::numeric_limits<uint32_t>::max()) || !luaNonNegativeInt64(L, -1))
	{
		errorEx("doPlayerRemoveMoney: expected a valid player uid and money amount");
		lua_pushboolean(L, false);
		return 1;
	}
	const uint64_t money = static_cast<uint64_t>(popNumber(L));
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoPlayerRemoveMoney: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Player* player = env->getPlayerByUID(static_cast<uint32_t>(popNumber(L)));
	if (player)
	{
		lua_pushboolean(L, g_game.removeMoney(player, money, 0, canDrop, balanceFirst));
	}
	else
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaDoPlayerTransferMoneyTo(lua_State* L)
{
	// doPlayerTransferMoneyTo(cid, target, money)
	if (lua_gettop(L) < 3 || !luaTruncatedNumberInRange(L, -3, 0, std::numeric_limits<uint32_t>::max()) ||
		!luaNonNegativeInt64(L, -1))
	{
		errorEx("doPlayerTransferMoneyTo: expected a valid player uid, target and money amount");
		lua_pushboolean(L, false);
		return 1;
	}
	const uint64_t money = static_cast<uint64_t>(popNumber(L));
	const std::string target = popString(L);

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoPlayerTransferMoneyTo: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Player* player = env->getPlayerByUID(static_cast<uint32_t>(popNumber(L)));
	if (player)
	{
		lua_pushboolean(L, player->transferMoneyTo(target, money));
	}
	else
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaDoPlayerSetPzLocked(lua_State* L)
{
	// doPlayerSetPzLocked(cid, locked)
	const bool locked = popBoolean(L);

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoPlayerSetPzLocked: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Player* player = env->getPlayerByUID(static_cast<uint32_t>(popNumber(L)));
	if (player)
	{
		if (player->isPzLocked() != locked)
		{
			player->setPzLocked(locked);
			player->sendIcons();
		}

		lua_pushboolean(L, true);
	}
	else
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaDoPlayerSetTown(lua_State* L)
{
	// doPlayerSetTown(cid, townid)
	const uint32_t townid = static_cast<uint32_t>(popNumber(L));

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoPlayerSetTown: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Player* player = env->getPlayerByUID(popNumber(L));
	if (player)
	{
		if (Town* town = Towns::getInstance()->getTown(townid))
		{
			player->setMasterPosition(town->getPosition());
			player->setTown(townid);
			lua_pushboolean(L, true);
		}
		else
		{
			lua_pushboolean(L, false);
		}
	}
	else
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaDoPlayerSetVocation(lua_State* L)
{
	// doPlayerSetVocation(cid, voc)
	if (lua_gettop(L) < 2 || !luaTruncatedNumberInRange(L, -2, 0, std::numeric_limits<uint32_t>::max()))
	{
		errorEx("doPlayerSetVocation: invalid player uid");
		lua_pushboolean(L, false);
		return 1;
	}
	if (!lua_isboolean(L, -1) && !lua_isnumber(L, -1))
	{
		errorEx("luaDoPlayerSetVocation: invalid vocation id");
		lua_pushboolean(L, false);
		return 1;
	}
	const double value = lua_isboolean(L, -1) ? lua_toboolean(L, -1) : lua_tonumber(L, -1);
	const double truncated = std::trunc(value);
	if (!std::isfinite(value) || truncated < -1 || truncated > std::numeric_limits<uint32_t>::max())
	{
		errorEx("luaDoPlayerSetVocation: invalid vocation id");
		lua_pushboolean(L, false);
		return 1;
	}
	const int64_t rawVocation = popNumber(L);
	const uint32_t voc = rawVocation == -1 || rawVocation == std::numeric_limits<uint32_t>::max()
		? static_cast<uint32_t>(VOCATION_NONE) : static_cast<uint32_t>(rawVocation);

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoPlayerSetVocation: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Player* player = env->getPlayerByUID(static_cast<uint32_t>(popNumber(L)));
	if (player)
	{
		if (!Vocations::getInstance()->hasVocation(voc))
		{
			errorEx("luaDoPlayerSetVocation: unknown vocation id");
			lua_pushboolean(L, false);
		}
		else
		{
			lua_pushboolean(L, player->setVocation(voc));
		}
	}
	else
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaDoPlayerSetSex(lua_State* L)
{
	// doPlayerSetSex(cid, sex)
	if (!luaIntegerInRange(L, -1, PLAYERSEX_FEMALE, PLAYERSEX_MALE))
	{
		errorEx("doPlayerSetSex: sex must be PLAYERSEX_FEMALE or PLAYERSEX_MALE");
		lua_pushboolean(L, false);
		return 1;
	}
	const uint16_t newSex = static_cast<uint16_t>(popNumber(L));

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoPlayerSetSex: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Player* player = env->getPlayerByUID(popNumber(L));
	if (player)
	{
		player->setSex(newSex);
		lua_pushboolean(L, true);
	}
	else
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaDoPlayerAddSoul(lua_State* L)
{
	// doPlayerAddSoul(cid, amount)
	if (!luaInt32Adjustment(L, -1, std::numeric_limits<int32_t>::min()))
	{
		errorEx("doPlayerAddSoul: invalid soul adjustment");
		lua_pushboolean(L, false);
		return 1;
	}
	const int32_t amount = static_cast<int32_t>(popNumber(L));

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoPlayerAddSoul: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Player* player = env->getPlayerByUID(popNumber(L));
	if (player)
	{
		player->changeSoul(amount);
		lua_pushboolean(L, true);
	}
	else
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaDoPlayerSetExtraAttackSpeed(lua_State* L)
{
	// doPlayerSetExtraAttackSpeed(cid, speed)
	const uint32_t speed = static_cast<uint32_t>(popNumber(L));

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoPlayerSetExtraAttackSpeed: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Player* player = env->getPlayerByUID(popNumber(L));
	if (player)
	{
		player->setPlayerExtraAttackSpeed(speed);
		lua_pushboolean(L, true);
	}
	else
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaGetPlayerItemCount(lua_State* L)
{
	// getPlayerItemCount(cid, itemid[, subType = -1])
	int32_t subType = -1;
	if (lua_gettop(L) > 2)
	{
		if (!luaTruncatedNumberInRange(L, -1, std::numeric_limits<int32_t>::min(), std::numeric_limits<int32_t>::max()))
		{
			errorEx("getPlayerItemCount: invalid item subtype");
			lua_pushboolean(L, false);
			return 1;
		}
		subType = static_cast<int32_t>(popNumber(L));
	}

	if (lua_gettop(L) < 2 || !luaTruncatedNumberInRange(L, -2, 0, std::numeric_limits<uint32_t>::max()) ||
		!luaTruncatedNumberInRange(L, -1, 0, std::numeric_limits<uint16_t>::max()))
	{
		errorEx("getPlayerItemCount: expected a valid player uid and item id");
		lua_pushboolean(L, false);
		return 1;
	}
	const uint32_t itemId = static_cast<uint32_t>(popNumber(L));
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetPlayerItemCount: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	const uint32_t uid = static_cast<uint32_t>(popNumber(L));
	const Player* player = env->getPlayerByUID(uid);
	if (player)
	{
		lua_pushinteger(L, static_cast<lua_Integer>(player->__getItemTypeCount(itemId, subType)));
	}
	else
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

static void stopForUncertainHouseSale(HouseSaleResult result)
{
	if (result == HOUSE_SALE_UNCERTAIN)
	{
		g_game.broadcastMessage("A house sale could not be verified. The server is shutting down for safety.", MSG_STATUS_WARNING);
		auto shutdown = []()
		{
			g_game.setGameState(GAMESTATE_SHUTDOWN_NOW);
		};
		g_dispatcher.addTask(createTask(std::move(shutdown)), true);
	}
}

int32_t LuaInterface::luaDoHouseSaleOffer(lua_State* L)
{
	if (lua_gettop(L) != 3 || lua_type(L, 1) != LUA_TNUMBER || lua_type(L, 2) != LUA_TNUMBER || lua_type(L, 3) != LUA_TNUMBER)
	{
		lua_pushinteger(L, HOUSE_SALE_INVALID);
		return 1;
	}

	int validCid = 0, validTarget = 0, validPrice = 0;
	const lua_Integer cid = lua_tointegerx(L, 1, &validCid);
	const lua_Integer target = lua_tointegerx(L, 2, &validTarget);
	const lua_Integer price = lua_tointegerx(L, 3, &validPrice);
	if (!validCid || !validTarget || !validPrice || cid <= 0 || target < 0 || price < 0 ||
		static_cast<uint64_t>(cid) > std::numeric_limits<uint32_t>::max() ||
		static_cast<uint64_t>(target) > std::numeric_limits<uint32_t>::max())
	{
		lua_pushinteger(L, HOUSE_SALE_INVALID);
		return 1;
	}

	ScriptEnviroment* env = getEnv();
	Player* seller = env ? env->getPlayerByUID(static_cast<uint32_t>(cid)) : nullptr;
	Player* buyer = env && target ? env->getPlayerByUID(static_cast<uint32_t>(target)) : nullptr;
	const HouseSaleResult result = !seller || (target && !buyer)
		? HOUSE_SALE_INVALID
		: Houses::getInstance()->createSaleOffer(seller, buyer, static_cast<uint64_t>(price));
	stopForUncertainHouseSale(result);
	lua_pushinteger(L, result);
	return 1;
}

int32_t LuaInterface::luaDoHouseSaleAccept(lua_State* L)
{
	const std::string seller = popString(L);
	const uint32_t cid = static_cast<uint32_t>(popNumber(L));
	ScriptEnviroment* env = getEnv();
	Player* buyer = env ? env->getPlayerByUID(cid) : nullptr;
	const HouseSaleResult result = Houses::getInstance()->acceptSaleOffer(buyer, seller);
	stopForUncertainHouseSale(result);
	lua_pushinteger(L, result);
	return 1;
}

int32_t LuaInterface::luaDoHouseSaleCancel(lua_State* L)
{
	const uint32_t cid = static_cast<uint32_t>(popNumber(L));
	ScriptEnviroment* env = getEnv();
	Player* seller = env ? env->getPlayerByUID(cid) : nullptr;
	const HouseSaleResult result = Houses::getInstance()->cancelSaleOffer(seller);
	stopForUncertainHouseSale(result);
	lua_pushinteger(L, result);
	return 1;
}

int32_t LuaInterface::luaGetHouseSaleInfo(lua_State* L)
{
	const uint32_t targetId = lua_gettop(L) > 1 ? static_cast<uint32_t>(popNumber(L)) : 0;
	const uint32_t playerId = static_cast<uint32_t>(popNumber(L));
	ScriptEnviroment* env = getEnv();
	Player* player = env ? env->getPlayerByUID(playerId) : nullptr;
	Player* target = env && targetId ? env->getPlayerByUID(targetId) : nullptr;
	if (!player || (targetId && !target))
	{
		errorEx("luaGetHouseSaleInfo: player or target not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Houses* houses = Houses::getInstance();
	Tile* tile = g_game.getTile(player->getPosition());
	House* current = tile && tile->getHouseTile() ? tile->getHouseTile()->getHouse() : nullptr;
	House* house = houses->getHouseByPlayerId(player->getGUID());
	if (current && (current->isGuild() ? player->getGuildId() && current->getOwner() == player->getGuildId()
		: current->getOwner() == player->getGUID()))
		house = current;

	if (!house && player->getGuildId())
		house = houses->getHouseByGuildId(player->getGuildId());

	lua_newtable(L);
	setFieldBool(L, "enabled", g_config.getBool(ConfigManager::HOUSE_BUY_AND_SELL));
	if (house)
		setField(L, "houseId", house->getId());
	else
		setFieldBool(L, "houseId", false);

	setFieldBool(L, "guildHall", house && house->isGuild());
	setFieldBool(L, "sellerLeader", player->getGuildLevel() == GUILDLEVEL_LEADER);
	setFieldBool(L, "inside", house && tile && tile->getHouseTile() && tile->getHouseTile()->getHouse() == house);
	if (target)
	{
		const bool targetOwnsHouse = houses->getHouseByPlayerId(target->getGUID()) != nullptr;
		const uint16_t limit = static_cast<uint16_t>(g_config.getNumber(ConfigManager::HOUSES_PER_ACCOUNT));
		setFieldBool(L, "targetOwnsHouse", targetOwnsHouse);
		setField(L, "accountLimit", limit);
		setField(L, "accountHouses",
			house && !house->isGuild() && !targetOwnsHouse && limit ? houses->getHousesCount(target->getAccount()) : 0);
		setFieldBool(L, "needPremium", g_config.getBool(ConfigManager::HOUSE_NEED_PREMIUM));
		setFieldBool(L, "targetPremium", target->isPremium());
		setField(L, "minimumLevel", static_cast<uint32_t>(g_config.getNumber(ConfigManager::LEVEL_TO_BUY_HOUSE)));
		setField(L, "targetLevel", target->getLevel());
		setFieldBool(L, "targetLeader", target->getGuildId() && target->getGuildLevel() == GUILDLEVEL_LEADER);
		setFieldBool(L, "targetGuildOwnsHouse", target->getGuildId() && houses->getHouseByGuildId(target->getGuildId()));
		setFieldBool(L, "nearby", Position::areInRange<3, 3, 0>(target->getPosition(), player->getPosition()));
	}
	return 1;
}

int32_t LuaInterface::luaDoHouseStartTrade(lua_State* L)
{
	const uint32_t targetId = static_cast<uint32_t>(popNumber(L));
	const uint32_t houseId = static_cast<uint32_t>(popNumber(L));
	const uint32_t playerId = static_cast<uint32_t>(popNumber(L));
	ScriptEnviroment* env = getEnv();
	Player* player = env ? env->getPlayerByUID(playerId) : nullptr;
	Player* target = env ? env->getPlayerByUID(targetId) : nullptr;
	Houses* houses = Houses::getInstance();
	House* house = houses->getHouse(houseId);
	Tile* tile = player ? g_game.getTile(player->getPosition()) : nullptr;
	bool valid = player && target && player != target && house && tile && tile->getHouseTile() &&
		tile->getHouseTile()->getHouse() == house && g_config.getBool(ConfigManager::HOUSE_BUY_AND_SELL) &&
		Position::areInRange<3, 3, 0>(target->getPosition(), player->getPosition());
	if (valid && house->isGuild())
	{
		valid = player->getGuildId() == house->getOwner() && player->getGuildLevel() == GUILDLEVEL_LEADER && target->getGuildId() &&
			target->getGuildLevel() == GUILDLEVEL_LEADER && !houses->getHouseByGuildId(target->getGuildId());
	}
	else if (valid)
	{
		const uint16_t limit = static_cast<uint16_t>(g_config.getNumber(ConfigManager::HOUSES_PER_ACCOUNT));
		valid = house->getOwner() == player->getGUID() && !houses->getHouseByPlayerId(target->getGUID()) &&
			(!limit || houses->getHousesCount(target->getAccount()) < limit) &&
			(!g_config.getBool(ConfigManager::HOUSE_NEED_PREMIUM) || target->isPremium()) &&
			target->getLevel() >= static_cast<uint32_t>(g_config.getNumber(ConfigManager::LEVEL_TO_BUY_HOUSE));
	}

	if (!valid)
	{
		lua_pushinteger(L, 1);
		return 1;
	}

	if (!houses->payRent(player, house, 0))
	{
		lua_pushinteger(L, 2);
		return 1;
	}

	Item* transferItem = TransferItem::createTransferItem(house);
	if (!transferItem)
	{
		lua_pushinteger(L, 3);
		return 1;
	}

	player->transferContainer.__addThing(nullptr, transferItem);
	player->transferContainer.setParent(player);
	if (!g_game.internalStartTrade(player, target, transferItem))
	{
		transferItem->onTradeEvent(ON_TRADE_CANCEL, player, nullptr);
		lua_pushinteger(L, 4);
		return 1;
	}

	lua_pushinteger(L, 0);
	return 1;
}

int32_t LuaInterface::luaDoPlayerOpenHouseWindow(lua_State* L)
{
	if (lua_gettop(L) < 2 || !luaTruncatedNumberInRange(L, -1, 0, std::numeric_limits<uint32_t>::max()))
	{
		errorEx("doPlayerOpenHouseWindow: expected a valid player uid and list id");
		lua_pushboolean(L, false);
		return 1;
	}
	const uint32_t listId = static_cast<uint32_t>(popNumber(L));
	if (!luaTruncatedNumberInRange(L, -1, 0, std::numeric_limits<uint32_t>::max()))
	{
		errorEx("doPlayerOpenHouseWindow: invalid player uid");
		lua_pushboolean(L, false);
		return 1;
	}
	const uint32_t playerId = static_cast<uint32_t>(popNumber(L));
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoPlayerOpenHouseWindow: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Player* player = env->getPlayerByUID(playerId);
	if (!player)
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	House* house = Houses::getInstance()->getHouseByPlayer(player);
	std::string accessList;
	if (!house || !house->canEditAccessList(listId, player) || !house->getAccessList(listId, accessList))
	{
		lua_pushboolean(L, false);
		return 1;
	}
	if (accessList.size() > NetworkMessage::MAX_STRING_LENGTH)
	{
		errorEx("doPlayerOpenHouseWindow: access list exceeds the protocol string limit");
		player->sendCancelMessage(RET_NOTPOSSIBLE);
		lua_pushboolean(L, false);
		return 1;
	}

	player->setEditHouse(house, listId);
	player->sendHouseWindow(house, listId);
	lua_pushboolean(L, true);
	return 1;
}

int32_t LuaInterface::luaDoHouseKickPlayer(lua_State* L)
{
	const uint32_t targetId = static_cast<uint32_t>(popNumber(L));
	const uint32_t playerId = static_cast<uint32_t>(popNumber(L));
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoHouseKickPlayer: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Player* player = env->getPlayerByUID(playerId);
	Player* target = env->getPlayerByUID(targetId);
	if (!player || !target)
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	House* house = Houses::getInstance()->getHouseByPlayer(target);
	lua_pushboolean(L, house && house->kickPlayer(player, target));
	return 1;
}

int32_t LuaInterface::luaGetHouseInfo(lua_State* L)
{
	// getHouseInfo(houseId[, full = true])
	bool full = true;
	if (lua_gettop(L) > 1)
	{
		full = popBoolean(L);
	}

	const uint32_t houseId = static_cast<uint32_t>(popNumber(L));
	Houses* houses = Houses::getInstance();
	if (!houses)
	{
		errorEx("luaGetHouseInfo: houses manager not available");
		lua_pushboolean(L, false);
		return 1;
	}

	House* house = houses->getHouse(houseId);
	if (!house)
	{
		errorEx(getError(LUA_ERROR_HOUSE_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	lua_newtable(L);
	setField(L, "id", house->getId());
	setField(L, "name", house->getName());
	setField(L, "owner", house->getOwner());

	lua_pushstring(L, "entry");
	pushPosition(L, house->getEntry(), 0);
	pushTable(L);

	setField(L, "rent", house->getRent());
	setField(L, "price", house->getPrice());
	setField(L, "town", house->getTownId());
	setField(L, "paidUntil", house->getPaidUntil());
	setField(L, "warnings", house->getRentWarnings());
	setField(L, "lastWarning", house->getLastWarning());

	setFieldBool(L, "guildHall", house->isGuild());
	setField(L, "size", house->getSize());

	if (full)
	{
		createTable(L, "doors");
		{
			uint32_t i = 1;
			for (auto it = house->getHouseDoorBegin(); it != house->getHouseDoorEnd(); ++it, ++i)
			{
				lua_pushinteger(L, i);
				pushPosition(L, (*it)->getPosition(), 0);
				pushTable(L);
			}
		}
		pushTable(L);

		createTable(L, "beds");
		{
			uint32_t i = 1;
			for (auto it = house->getHouseBedsBegin(); it != house->getHouseBedsEnd(); ++it, ++i)
			{
				lua_pushinteger(L, i);
				pushPosition(L, (*it)->getPosition(), 0);
				pushTable(L);
			}
		}
		pushTable(L);

		createTable(L, "tiles");
		{
			uint32_t i = 1;
			for (auto it = house->getHouseTileBegin(); it != house->getHouseTileEnd(); ++it, ++i)
			{
				lua_pushinteger(L, i);
				pushPosition(L, (*it)->getPosition(), 0);
				pushTable(L);
			}
		}
		pushTable(L);
	}
	return 1;
}

int32_t LuaInterface::luaDoHouseCancelPurchase(lua_State* L)
{
	const uint32_t houseId = static_cast<uint32_t>(popNumber(L));
	const uint32_t playerId = static_cast<uint32_t>(popNumber(L));
	ScriptEnviroment* env = getEnv();
	Player* player = env ? env->getPlayerByUID(playerId) : nullptr;
	if (!player || player->isRemoved())
	{
		errorEx("luaDoHouseCancelPurchase: player or script environment not available");
		lua_pushinteger(L, HOUSE_PURCHASE_REFUND_FAILED);
		return 1;
	}

	Houses* houses = Houses::getInstance();
	House* house = houses->getHouse(houseId);
	const Position position = getNextPosition(player->getDirection(), player->getPosition());
	Tile* tile = g_game.getTile(position);
	if (!house || !tile || tile->getHouse() != house || !house->getDoorByPosition(position))
	{
		lua_pushinteger(L, HOUSE_PURCHASE_REFUND_FAILED);
		return 1;
	}

	const HousePurchaseRefundResult result = houses->refundPurchase(houseId, player->getGUID());
	if (result == HOUSE_PURCHASE_REFUND_UNCERTAIN)
	{
		g_game.broadcastMessage("A house refund could not be verified. The server is shutting down for safety.", MSG_STATUS_WARNING);
		auto shutdown = []()
		{
			g_game.setGameState(GAMESTATE_SHUTDOWN_NOW);
		};
		g_dispatcher.addTask(createTask(std::move(shutdown)), true);
	}

	lua_pushinteger(L, result);
	return 1;
}

int32_t LuaInterface::luaGetHousePurchaseInfo(lua_State* L)
{
	PositionEx position;
	popPosition(L, position);
	const uint32_t playerId = static_cast<uint32_t>(popNumber(L));
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetHousePurchaseInfo: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Player* player = env->getPlayerByUID(playerId);
	if (!player)
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	const bool enabled = g_config.getBool(ConfigManager::HOUSE_BUY_AND_SELL);
	const Position expected = getNextPosition(player->getDirection(), player->getPosition());
	Tile* tile = position.x == expected.x && position.y == expected.y && position.z == expected.z ? g_game.getTile(expected) : nullptr;
	House* house = tile ? tile->getHouse() : nullptr;
	if (house && !house->getDoorByPosition(expected))
		house = nullptr;

	uint32_t pendingPersonal = 0, pendingAccount = 0, pendingGuild = 0;
	bool bidded = false, ownReservation = false;
	if (house)
	{
		const uint32_t worldId = static_cast<uint32_t>(g_config.getNumber(ConfigManager::WORLD_ID));
		std::ostringstream query;
		query << "SELECT (SELECT COUNT(*) FROM `house_auctions` WHERE `world_id` = " << worldId << " AND `house_id` = " << house->getId()
			<< ") AS `bidded`, "
			<< "(SELECT COUNT(*) FROM `house_purchase_reservations` WHERE `world_id` = " << worldId
			<< " AND `house_id` = " << house->getId() << " AND `buyer_id` = " << player->getGUID() << ") AS `own_reservation`, "
			<< "(SELECT COUNT(*) FROM `house_purchase_reservations` WHERE `world_id` = " << worldId
			<< " AND `buyer_id` = " << player->getGUID() << " AND `guild_id` = 0) AS `personal`, "
			<< "(SELECT COUNT(*) FROM `house_purchase_reservations` WHERE `world_id` = " << worldId
			<< " AND `account_id` = " << player->getAccount() << " AND `guild_id` = 0) AS `account`, "
			<< "(SELECT COUNT(*) FROM `house_purchase_reservations` WHERE `world_id` = " << worldId
			<< " AND `guild_id` = " << player->getGuildId() << " AND `guild_id` <> 0) AS `guild`";
		DBResult* result = Database::getInstance()->storeQuery(query.str());
		if (!result)
		{
			errorEx("luaGetHousePurchaseInfo: failed to query house purchase status");
			lua_pushboolean(L, false);
			return 1;
		}

		bidded = result->getDataInt("bidded") != 0;
		ownReservation = result->getDataInt("own_reservation") != 0;
		pendingPersonal = static_cast<uint32_t>(result->getDataInt("personal"));
		pendingAccount = static_cast<uint32_t>(result->getDataInt("account"));
		pendingGuild = static_cast<uint32_t>(result->getDataInt("guild"));
		result->free();
	}

	Houses* houses = Houses::getInstance();
	const bool checkOwnership = enabled && house;
	const uint32_t accountHouseCount = checkOwnership ? houses->getHousesCount(player->getAccount()) + pendingAccount : 0;
	lua_newtable(L);
	setFieldBool(L, "enabled", enabled);
	if (house)
		setField(L, "houseId", house->getId());
	else
		setFieldBool(L, "houseId", false);

	setFieldBool(L, "bidded", bidded);
	setFieldBool(L, "ownReservation", ownReservation);
	setFieldBool(L, "guildHall", house && house->isGuild());
	setFieldBool(L, "ownsHouse", checkOwnership && (pendingPersonal != 0 || houses->getHouseByPlayerId(player->getGUID())));
	setField(L, "accountHouseCount", accountHouseCount);
	setField(L, "accountLimit", static_cast<uint16_t>(g_config.getNumber(ConfigManager::HOUSES_PER_ACCOUNT)));
	setFieldBool(L, "needPremium", g_config.getBool(ConfigManager::HOUSE_NEED_PREMIUM));
	setFieldBool(L, "premium", player->isPremium());
	setField(L, "minimumLevel", static_cast<uint32_t>(g_config.getNumber(ConfigManager::LEVEL_TO_BUY_HOUSE)));
	setFieldBool(L, "guildOwnsHouse",
		checkOwnership && player->getGuildId() && (pendingGuild != 0 || houses->getHouseByGuildId(player->getGuildId())));
	setField(L, "owner", house ? house->getOwner() : 0);
	setField(L, "price", house ? house->getPrice() : 0);
	return 1;
}

int32_t LuaInterface::luaDoHouseReservePurchase(lua_State* L)
{
	const uint32_t houseId = static_cast<uint32_t>(popNumber(L));
	const uint32_t playerId = static_cast<uint32_t>(popNumber(L));
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoHouseReservePurchase: script environment not available");
		lua_pushinteger(L, HOUSE_PURCHASE_FAILED);
		return 1;
	}

	Player* player = env->getPlayerByUID(playerId);
	if (!player)
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushinteger(L, HOUSE_PURCHASE_FAILED);
		return 1;
	}

	const HousePurchaseResult result = Houses::getInstance()->reservePurchase(player, houseId);
	if (result == HOUSE_PURCHASE_UNCERTAIN)
	{
		g_game.broadcastMessage("A house purchase could not be verified. The server is shutting down for safety.", MSG_STATUS_WARNING);
		auto shutdown = []()
		{
			g_game.setGameState(GAMESTATE_SHUTDOWN_NOW);
		};
		g_dispatcher.addTask(createTask(std::move(shutdown)), true);
	}

	lua_pushinteger(L, result);
	return 1;
}

int32_t LuaInterface::luaGetHouseDoorId(lua_State* L)
{
	PositionEx position;
	popPosition(L, position);
	const uint32_t houseId = static_cast<uint32_t>(popNumber(L));
	Houses* houses = Houses::getInstance();
	if (!houses)
	{
		errorEx("luaGetHouseDoorId: houses manager not available");
		lua_pushnil(L);
		return 1;
	}

	House* house = houses->getHouse(houseId);
	if (!house)
	{
		errorEx(getError(LUA_ERROR_HOUSE_NOT_FOUND));
		lua_pushnil(L);
		return 1;
	}

	Door* door = house->getDoorByPosition(position);
	if (door)
		lua_pushinteger(L, door->getDoorId());
	else
		lua_pushnil(L);
	return 1;
}

int32_t LuaInterface::luaGetHouseAccessList(lua_State* L)
{
	// getHouseAccessList(houseid, listid)
	if (lua_gettop(L) < 2 || !luaTruncatedNumberInRange(L, -1, 0, std::numeric_limits<uint32_t>::max()) ||
		!luaTruncatedNumberInRange(L, -2, 0, std::numeric_limits<uint32_t>::max()))
	{
		errorEx("getHouseAccessList: expected a valid house id and list id");
		lua_pushnil(L);
		return 1;
	}
	const uint32_t listid = static_cast<uint32_t>(popNumber(L));
	const uint32_t houseId = static_cast<uint32_t>(popNumber(L));

	Houses* houses = Houses::getInstance();
	if (!houses)
	{
		errorEx("luaGetHouseAccessList: houses manager not available");
		lua_pushnil(L);
		return 1;
	}

	House* house = houses->getHouse(houseId);
	if (!house)
	{
		errorEx(getError(LUA_ERROR_HOUSE_NOT_FOUND));
		lua_pushnil(L);
		return 1;
	}

	std::string list;
	if (house->getAccessList(listid, list))
	{
		lua_pushlstring(L, list.c_str(), list.size());
	}
	else
	{
		lua_pushnil(L);
	}
	return 1;
}

int32_t LuaInterface::luaGetHouseByPlayerGUID(lua_State* L)
{
	// getHouseByPlayerGUID(guid)
	const uint32_t guid = static_cast<uint32_t>(popNumber(L));
	Houses* houses = Houses::getInstance();
	if (!houses)
	{
		errorEx("luaGetHouseByPlayerGUID: houses manager not available");
		lua_pushnil(L);
		return 1;
	}

	House* house = houses->getHouseByPlayerId(guid);
	if (house)
	{
		lua_pushinteger(L, static_cast<lua_Integer>(house->getId()));
	}
	else
	{
		lua_pushnil(L);
	}
	return 1;
}

int32_t LuaInterface::luaSetHouseAccessList(lua_State* L)
{
	// setHouseAccessList(houseid, listid, listtext)
	if (lua_gettop(L) < 3 || !luaTruncatedNumberInRange(L, -2, 0, std::numeric_limits<uint32_t>::max()) ||
		!luaTruncatedNumberInRange(L, -3, 0, std::numeric_limits<uint32_t>::max()))
	{
		errorEx("setHouseAccessList: expected a valid house id and list id and a list value");
		lua_pushboolean(L, false);
		return 1;
	}
	const std::string list = popString(L);
	const uint32_t listid = static_cast<uint32_t>(popNumber(L));
	const uint32_t houseId = static_cast<uint32_t>(popNumber(L));

	Houses* houses = Houses::getInstance();
	if (!houses)
	{
		errorEx("luaSetHouseAccessList: houses manager not available");
		lua_pushboolean(L, false);
		return 1;
	}

	House* house = houses->getHouse(houseId);
	if (!house)
	{
		errorEx(getError(LUA_ERROR_HOUSE_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	if (!house->setAccessList(listid, list))
	{
		errorEx("setHouseAccessList: access list not found");
		lua_pushboolean(L, false);
		return 1;
	}
	lua_pushboolean(L, true);
	return 1;
}

int32_t LuaInterface::luaSetHouseOwner(lua_State* L)
{
	// setHouseOwner(houseId, owner[, clean = true])
	bool clean = true;
	if (lua_gettop(L) > 2)
	{
		clean = popBoolean(L);
	}

	const uint32_t owner = static_cast<uint32_t>(popNumber(L));
	const uint32_t houseId = static_cast<uint32_t>(popNumber(L));

	Houses* houses = Houses::getInstance();
	if (!houses)
	{
		errorEx("luaSetHouseOwner: houses manager not available");
		lua_pushboolean(L, false);
		return 1;
	}

	House* house = houses->getHouse(houseId);
	if (!house)
	{
		errorEx(getError(LUA_ERROR_HOUSE_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	lua_pushboolean(L, house->setOwnerEx(owner, clean));
	return 1;
}

int32_t LuaInterface::luaGetWorldType(lua_State* L)
{
	lua_pushinteger(L, static_cast<uint32_t>(g_game.getWorldType(nullptr)));
	return 1;
}

int32_t LuaInterface::luaGetWorldId(lua_State* L)
{
	lua_pushinteger(L, static_cast<lua_Integer>(g_config.getNumber(ConfigManager::WORLD_ID)));
	return 1;
}

int32_t LuaInterface::luaSetWorldType(lua_State* L)
{
	// setWorldType(type)
	const WorldType_t type = static_cast<WorldType_t>(popNumber(L));
	if (type >= WORLDTYPE_FIRST && type <= WORLDTYPE_LAST)
	{
		g_game.setWorldType(type);
		lua_pushboolean(L, true);
	}
	else
	{
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaGetWorldTime(lua_State* L)
{
	// getWorldTime()
	lua_pushinteger(L, static_cast<lua_Integer>(g_game.getLightHour()));
	return 1;
}

int32_t LuaInterface::luaGetWorldLight(lua_State* L)
{
	// getWorldLight()
	LightInfo lightInfo;
	g_game.getWorldLightInfo(lightInfo);

	lua_pushinteger(L, static_cast<lua_Integer>(lightInfo.level));
	lua_pushinteger(L, static_cast<lua_Integer>(lightInfo.color));
	return 2;
}

int32_t LuaInterface::luaGetWorldCreatures(lua_State* L)
{
	// getWorldCreatures(type)
	// 0 players, 1 monsters, 2 npcs, 3 all
	const uint32_t type = static_cast<uint32_t>(popNumber(L));
	uint32_t value = 0;
	switch (type)
	{
		case 0:
			value = g_game.getPlayersOnline();
			break;
		case 1:
			value = g_game.getMonstersOnline();
			break;
		case 2:
			value = g_game.getNpcsOnline();
			break;
		case 3:
			value = g_game.getCreaturesOnline();
			break;
		default:
			lua_pushboolean(L, false);
			return 1;
	}

	lua_pushinteger(L, static_cast<lua_Integer>(value));
	return 1;
}

int32_t LuaInterface::luaGetWorldUpTime(lua_State* L)
{
	// getWorldUpTime()
	lua_pushinteger(L, (OTSYS_TIME() - ProtocolStatus::start) / 1000);
	return 1;
}

int32_t LuaInterface::luaGetPlayerLight(lua_State* L)
{
	// getPlayerLight(cid)
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetPlayerLight: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	const uint32_t uid = static_cast<uint32_t>(popNumber(L));
	const Player* player = env->getPlayerByUID(uid);
	if (player)
	{
		LightInfo lightInfo;
		player->getCreatureLight(lightInfo);

		lua_pushinteger(L, static_cast<lua_Integer>(lightInfo.level));
		lua_pushinteger(L, static_cast<lua_Integer>(lightInfo.color));
		return 2;
	}
	else
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}
}

int32_t LuaInterface::luaGetPlayerSoul(lua_State* L)
{
	// getPlayerSoul(cid[, ignoreModifiers = false])
	bool ignoreModifiers = false;
	if (lua_gettop(L) > 1)
	{
		ignoreModifiers = popBoolean(L);
	}

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetPlayerSoul: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	const uint32_t uid = static_cast<uint32_t>(popNumber(L));
	const Player* player = env->getPlayerByUID(uid);
	if (player)
	{
		lua_pushinteger(L, static_cast<lua_Integer>(ignoreModifiers ? player->soul : player->getSoul()));
	}
	else
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaDoPlayerAddExperience(lua_State* L)
{
	// doPlayerAddExperience(cid, amount)
	if (!lua_isinteger(L, -1) && !lua_isboolean(L, -1))
	{
		const double amountNumber = lua_tonumber(L, -1);
		const double int64Limit = std::ldexp(1.0, 63);
		if (!lua_isnumber(L, -1) || !std::isfinite(amountNumber) ||
			amountNumber < -int64Limit || amountNumber >= int64Limit)
		{
			errorEx("doPlayerAddExperience: amount must be finite and representable as int64");
			lua_pushboolean(L, false);
			return 1;
		}
	}
	const int64_t amount = static_cast<int64_t>(popNumber(L));

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoPlayerAddExperience: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	if (!luaTruncatedNumberInRange(L, -1, 0, std::numeric_limits<uint32_t>::max()))
	{
		errorEx("doPlayerAddExperience: invalid player uid");
		lua_pushboolean(L, false);
		return 1;
	}
	const uint32_t uid = static_cast<uint32_t>(popNumber(L));
	Player* player = env->getPlayerByUID(uid);
	if (player)
	{
		if (amount > 0)
		{
			const uint64_t gain = static_cast<uint64_t>(amount);
			if (gain > std::numeric_limits<uint64_t>::max() - player->getExperience())
			{
				errorEx("doPlayerAddExperience: experience overflow");
				lua_pushboolean(L, false);
				return 1;
			}
			player->addExperience(gain);
		}
		else if (amount < 0)
		{
			const uint64_t loss = static_cast<uint64_t>(-(amount + 1)) + 1;
			player->removeExperience(loss);
		}
		else
		{
			lua_pushboolean(L, false);
			return 1;
		}

		lua_pushboolean(L, true);
	}
	else
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaGetPlayerSlotItem(lua_State* L)
{
	// getPlayerSlotItem(cid, slot)
	const uint32_t slot = static_cast<uint32_t>(popNumber(L));

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetPlayerSlotItem: script environment not available");
		pushThing(L, nullptr, 0);
		return 1;
	}

	const uint32_t uid = static_cast<uint32_t>(popNumber(L));
	const Player* player = env->getPlayerByUID(uid);
	if (player)
	{
		if (Thing* thing = player->__getThing(slot))
		{
			pushThing(L, thing, env->addThing(thing));
		}
		else
		{
			pushThing(L, nullptr, 0);
		}
	}
	else
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		pushThing(L, nullptr, 0);
	}
	return 1;
}

int32_t LuaInterface::luaGetPlayerWeapon(lua_State* L)
{
	// getPlayerWeapon(cid[, ignoreAmmo = false])
	bool ignoreAmmo = false;
	if (lua_gettop(L) > 1)
	{
		ignoreAmmo = popBoolean(L);
	}

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetPlayerWeapon: script environment not available");
		pushThing(L, nullptr, 0);
		return 1;
	}

	const uint32_t uid = static_cast<uint32_t>(popNumber(L));
	Player* player = env->getPlayerByUID(uid);
	if (player)
	{
		if (Item* weapon = player->getWeapon(ignoreAmmo))
		{
			pushThing(L, weapon, env->addThing(weapon));
		}
		else
		{
			pushThing(L, nullptr, 0);
		}
	}
	else
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		pushThing(L, nullptr, 0);
	}
	return 1;
}

int32_t LuaInterface::luaGetPlayerItemById(lua_State* L)
{
	// getPlayerItemById(cid, deepSearch, itemId[, subType = -1])
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetPlayerItemById: script environment not available");
		pushThing(L, nullptr, 0);
		return 1;
	}

	int32_t subType = -1;
	if (lua_gettop(L) > 3)
	{
		subType = static_cast<int32_t>(popNumber(L));
	}

	const int32_t itemId = static_cast<int32_t>(popNumber(L));
	const bool deepSearch = popBoolean(L);

	const uint32_t uid = static_cast<uint32_t>(popNumber(L));
	Player* player = env->getPlayerByUID(uid);
	if (!player)
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		pushThing(L, nullptr, 0);
		return 1;
	}

	Item* item = g_game.findItemOfType(player, itemId, deepSearch, subType);
	if (!item)
	{
		pushThing(L, nullptr, 0);
		return 1;
	}

	pushThing(L, item, env->addThing(item));
	return 1;
}

int32_t LuaInterface::luaGetThing(lua_State* L)
{
	// getThing(uid[, recursive = RECURSE_FIRST])
	Recursive_t recursive = RECURSE_FIRST;
	if (lua_gettop(L) > 1)
	{
		recursive = static_cast<Recursive_t>(popNumber(L));
	}

	const uint32_t uid = static_cast<uint32_t>(popNumber(L));
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetThing: script environment not available");
		pushThing(L, nullptr, 0);
		return 1;
	}

	if (Thing* thing = env->getThingByUID(uid))
	{
		pushThing(L, thing, uid, recursive);
	}
	else
	{
		errorEx(getError(LUA_ERROR_THING_NOT_FOUND));
		pushThing(L, nullptr, 0);
	}
	return 1;
}

int32_t LuaInterface::luaDoTileQueryAdd(lua_State* L)
{
	// doTileQueryAdd(uid, pos[, flags[, displayError = true]])
	uint32_t flags = 0;
	const uint32_t params = lua_gettop(L);
	bool displayError = true;

	if (params > 3)
	{
		displayError = popBoolean(L);
	}

	if (params > 2)
	{
		flags = static_cast<uint32_t>(popNumber(L));
	}

	PositionEx pos;
	popPosition(L, pos);
	const uint32_t uid = static_cast<uint32_t>(popNumber(L));

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoTileQueryAdd: script environment not available");
		lua_pushinteger(L, static_cast<uint32_t>(RET_NOTPOSSIBLE));
		return 1;
	}

	Tile* tile = g_game.getTile(pos);
	if (!tile)
	{
		if (displayError)
		{
			errorEx(getError(LUA_ERROR_TILE_NOT_FOUND));
		}

		lua_pushinteger(L, static_cast<uint32_t>(RET_NOTPOSSIBLE));
		return 1;
	}

	Thing* thing = env->getThingByUID(uid);
	if (!thing)
	{
		if (displayError)
		{
			errorEx(getError(LUA_ERROR_THING_NOT_FOUND));
		}

		lua_pushinteger(L, static_cast<uint32_t>(RET_NOTPOSSIBLE));
		return 1;
	}

	lua_pushinteger(L, static_cast<uint32_t>(tile->__queryAdd(0, thing, 1, flags)));
	return 1;
}

int32_t LuaInterface::luaDoItemRaidUnref(lua_State* L)
{
	// doItemRaidUnref(uid)
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoItemRaidUnref: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Item* item = env->getItemByUID(popNumber(L));
	if (!item)
	{
		errorEx(getError(LUA_ERROR_ITEM_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	if (Raid* raid = item->getRaid())
	{
		raid->unRef();
		item->setRaid(nullptr);
		lua_pushboolean(L, true);
	}
	else
	{
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaGetThingPosition(lua_State* L)
{
	// getThingPosition(uid)
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetThingPosition: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	const uint32_t uid = static_cast<uint32_t>(popNumber(L));
	Thing* thing = env->getThingByUID(uid);
	if (thing)
	{
		Position pos = thing->getPosition();
		uint32_t stackpos = 0;
		if (Tile* tile = thing->getTile())
		{
			stackpos = tile->__getIndexOfThing(thing);
		}

		pushPosition(L, pos, stackpos);
	}
	else
	{
		errorEx(getError(LUA_ERROR_THING_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaCreateCombatObject(lua_State* L)
{
	// createCombatObject()
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaCreateCombatObject: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	if (env->getScriptId() != EVENT_ID_LOADING)
	{
		errorEx("This function can only be used while loading the script");
		lua_pushboolean(L, false);
		return 1;
	}

	Combat* combat = new Combat;
	if (!combat)
	{
		errorEx(getError(LUA_ERROR_COMBAT_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	lua_pushinteger(L, env->addCombatObject(combat));
	return 1;
}

bool LuaInterface::getArea(lua_State* L, std::list<uint32_t>& list, uint32_t& rows)
{
	rows = 0;
	list.clear();
	if (!lua_istable(L, -1))
	{
		errorEx("Object on the stack is not a table");
		if (lua_gettop(L) > 0)
			lua_pop(L, 1);

		return false;
	}

	size_t columns = 0;
	bool invalidRows = false;
	lua_pushnil(L);
	while (lua_next(L, -2))
	{
		// now at -1 is a row table
		if (!lua_istable(L, -1))
		{
			lua_pop(L, 1); // pop non-table value
			continue;
		}

		size_t rowColumns = 0;
		lua_pushnil(L);
		while (lua_next(L, -2))
		{
			// value at -1
			list.push_back(static_cast<uint32_t>(lua_tonumber(L, -1)));
			++rowColumns;
			lua_pop(L, 1); // pop value, keep key
		}

		lua_pop(L, 1); // pop row table
		if (rowColumns == 0 || (rows != 0 && rowColumns != columns))
			invalidRows = true;

		columns = rowColumns;
		++rows;
	}

	lua_pop(L, 1); // pop original table
	if (rows == 0 || invalidRows || rows > std::numeric_limits<uint16_t>::max() || columns > std::numeric_limits<uint16_t>::max())
	{
		errorEx("Combat area must have non-empty rows of equal length and valid dimensions");
		list.clear();
		rows = 0;
		return false;
	}

	return true;
}

int32_t LuaInterface::luaCreateCombatArea(lua_State* L)
{
	// createCombatArea({area}[, {extArea}])
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaCreateCombatArea: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	if (env->getScriptId() != EVENT_ID_LOADING)
	{
		errorEx("This function can only be used while loading the script");
		lua_pushboolean(L, false);
		return 1;
	}

	CombatArea* area = new CombatArea;
	if (!area)
	{
		errorEx(getError(LUA_ERROR_AREA_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	// optional extended area (diagonal)
	if (lua_gettop(L) > 1)
	{
		uint32_t rowsExtArea = 0;
		std::list<uint32_t> listExtArea;
		if (!getArea(L, listExtArea, rowsExtArea))
		{
			delete area;
			lua_pushboolean(L, false);
			return 1;
		}

		area->setupExtArea(listExtArea, rowsExtArea);
	}

	uint32_t rowsArea = 0;
	std::list<uint32_t> listArea;
	if (getArea(L, listArea, rowsArea))
	{
		area->setupArea(listArea, rowsArea);
		lua_pushinteger(L, env->addCombatArea(area));
	}
	else
	{
		delete area;
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaCreateConditionObject(lua_State* L)
{
	// createConditionObject(type[, ticks = 0[, buff = false[, subId = 0[, conditionId = CONDITIONID_COMBAT]]]])
	int32_t conditionId = CONDITIONID_COMBAT;
	const uint32_t params = lua_gettop(L);
	uint32_t subId = 0;
	if (params > 4)
	{
		conditionId = static_cast<int32_t>(popNumber(L));
	}

	if (params > 3)
	{
		subId = static_cast<uint32_t>(popNumber(L));
	}

	bool buff = false;
	if (params > 2)
	{
		buff = popBoolean(L);
	}

	int32_t ticks = 0;
	if (params > 1)
	{
		ticks = static_cast<int32_t>(popNumber(L));
	}

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaCreateConditionObject: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	const ConditionType_t type = static_cast<ConditionType_t>(popNumber(L));
	Condition* condition = Condition::createCondition(static_cast<ConditionId_t>(conditionId), type, ticks, 0, buff, subId);

	if (condition)
	{
		if (env->getScriptId() != EVENT_ID_LOADING)
		{
			lua_pushinteger(L, env->addTempConditionObject(condition));
		}
		else
		{
			lua_pushinteger(L, env->addConditionObject(condition));
		}
	}
	else
	{
		errorEx(getError(LUA_ERROR_CONDITION_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaSetCombatArea(lua_State* L)
{
	// setCombatArea(combat, area)
	const uint32_t areaId = static_cast<uint32_t>(popNumber(L));
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaSetCombatArea: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	if (env->getScriptId() != EVENT_ID_LOADING)
	{
		errorEx("This function can only be used while loading the script");
		lua_pushboolean(L, false);
		return 1;
	}

	Combat* combat = env->getCombatObject(static_cast<uint32_t>(popNumber(L)));
	if (!combat)
	{
		errorEx(getError(LUA_ERROR_COMBAT_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	const CombatArea* area = env->getCombatArea(areaId);
	if (!area)
	{
		errorEx(getError(LUA_ERROR_AREA_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	combat->setArea(new CombatArea(*area));
	lua_pushboolean(L, true);
	return 1;
}

int32_t LuaInterface::luaSetCombatCondition(lua_State* L)
{
	// setCombatCondition(combat, condition[, loaded])
	bool loaded = true;
	if (lua_gettop(L) > 2)
	{
		loaded = popBoolean(L);
	}

	const uint32_t conditionId = static_cast<uint32_t>(popNumber(L));
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaSetCombatCondition: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Combat* combat = env->getCombatObject(static_cast<uint32_t>(popNumber(L)));
	if (!combat)
	{
		errorEx(getError(LUA_ERROR_COMBAT_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	const Condition* condition = env->getConditionObject(conditionId, loaded);
	if (!condition)
	{
		errorEx(getError(LUA_ERROR_CONDITION_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	combat->setCondition(condition->clone());
	lua_pushboolean(L, true);
	return 1;
}

int32_t LuaInterface::luaSetCombatParam(lua_State* L)
{
	// setCombatParam(combat, key, value)
	const uint32_t value = static_cast<uint32_t>(popNumber(L));
	const CombatParam_t key = static_cast<CombatParam_t>(popNumber(L));

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaSetCombatParam: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	if (env->getScriptId() != EVENT_ID_LOADING)
	{
		errorEx("This function can only be used while loading the script");
		lua_pushboolean(L, false);
		return 1;
	}

	Combat* combat = env->getCombatObject(static_cast<uint32_t>(popNumber(L)));
	if (!combat)
	{
		errorEx(getError(LUA_ERROR_COMBAT_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	else
	{
		combat->setParam(key, value);
		lua_pushboolean(L, true);
	}
	return 1;
}

int32_t LuaInterface::luaSetConditionParam(lua_State* L)
{
	// setConditionParam(condition, key, value[, loaded])
	bool loaded = true;
	if (lua_gettop(L) > 3)
	{
		loaded = popBoolean(L);
	}

	const int32_t value = static_cast<int32_t>(popNumber(L));
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaSetConditionParam: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	const ConditionParam_t key = static_cast<ConditionParam_t>(popNumber(L));
	Condition* condition = env->getConditionObject(static_cast<uint32_t>(popNumber(L)), loaded);
	if (condition)
	{
		condition->setParam(key, value);
		lua_pushboolean(L, true);
	}
	else
	{
		errorEx(getError(LUA_ERROR_CONDITION_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaAddDamageCondition(lua_State* L)
{
	// addDamageCondition(condition, rounds, time, value[, loaded])
	bool loaded = true;
	if (lua_gettop(L) > 4)
	{
		loaded = popBoolean(L);
	}

	const int32_t value = static_cast<int32_t>(popNumber(L));
	const int32_t time = static_cast<int32_t>(popNumber(L));
	const int32_t rounds = static_cast<int32_t>(popNumber(L));

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaAddDamageCondition: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	ConditionDamage* condition = dynamic_cast<ConditionDamage*>(env->getConditionObject(static_cast<uint32_t>(popNumber(L)), loaded));
	if (condition)
	{
		condition->addDamage(rounds, time, value);
		lua_pushboolean(L, true);
	}
	else
	{
		errorEx(getError(LUA_ERROR_CONDITION_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaAddOutfitCondition(lua_State* L)
{
	// addOutfitCondition(condition, outfit[, loaded])
	bool loaded = true;
	if (lua_gettop(L) > 2)
	{
		loaded = popBoolean(L);
	}

	Outfit_t outfit = popOutfit(L);
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaAddOutfitCondition: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	ConditionOutfit* condition = dynamic_cast<ConditionOutfit*>(env->getConditionObject(static_cast<uint32_t>(popNumber(L)), loaded));
	if (condition)
	{
		condition->addOutfit(outfit);
		lua_pushboolean(L, true);
	}
	else
	{
		errorEx(getError(LUA_ERROR_CONDITION_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaSetCombatCallBack(lua_State* L)
{
	// setCombatCallBack(combat, key, functionName)
	const std::string function = popString(L);
	const CallBackParam_t key = static_cast<CallBackParam_t>(popNumber(L));

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaSetCombatCallBack: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	if (env->getScriptId() != EVENT_ID_LOADING)
	{
		errorEx("This function can only be used while loading the script");
		lua_pushboolean(L, false);
		return 1;
	}

	Combat* combat = env->getCombatObject(static_cast<uint32_t>(popNumber(L)));
	if (!combat)
	{
		errorEx(getError(LUA_ERROR_COMBAT_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	LuaInterface* interface = env->getInterface();
	combat->setCallback(key);

	CallBack* callback = combat->getCallback(key);
	if (!callback)
	{
		errorEx(asString<uint32_t>(key) + " is not a valid callback key");
		lua_pushboolean(L, false);
		return 1;
	}

	if (!callback->loadCallBack(interface, function))
	{
		errorEx("Cannot load callback");
		lua_pushboolean(L, false);
	}
	else
	{
		lua_pushboolean(L, true);
	}
	return 1;
}

int32_t LuaInterface::luaSetCombatFormula(lua_State* L)
{
	// setCombatFormula(combat, type, mina, minb, maxa, maxb[, minl, maxl[, minm, maxm[, minc[, maxc]]]])
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaSetCombatFormula: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	if (env->getScriptId() != EVENT_ID_LOADING)
	{
		errorEx("This function can only be used while loading the script");
		lua_pushboolean(L, false);
		return 1;
	}

	const int32_t params = lua_gettop(L);
	if (params < 6 || params > 12 || params == 7 || params == 9)
	{
		errorEx("setCombatFormula: invalid number of arguments");
		lua_pushboolean(L, false);
		return 1;
	}
	int32_t minc = 0, maxc = 0;
	if (params > 11)
	{
		maxc = static_cast<int32_t>(popNumber(L));
	}

	if (params > 10)
	{
		minc = static_cast<int32_t>(popNumber(L));
	}

	double minm = g_config.getDouble(ConfigManager::FORMULA_MAGIC);
	double maxm = minm;
	double minl = g_config.getDouble(ConfigManager::FORMULA_LEVEL);
	double maxl = minl;

	if (params > 8)
	{
		maxm = popFloatNumber(L);
		minm = popFloatNumber(L);
	}

	if (params > 6)
	{
		maxl = popFloatNumber(L);
		minl = popFloatNumber(L);
	}

	const double maxb = popFloatNumber(L);
	const double maxa = popFloatNumber(L);
	const double minb = popFloatNumber(L);
	const double mina = popFloatNumber(L);

	const formulaType_t type = static_cast<formulaType_t>(popNumber(L));
	Combat* combat = env->getCombatObject(static_cast<uint32_t>(popNumber(L)));
	if (!combat)
	{
		errorEx(getError(LUA_ERROR_COMBAT_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	combat->setPlayerCombatValues(type, mina, minb, maxa, maxb, minl, maxl, minm, maxm, minc, maxc);
	lua_pushboolean(L, true);
	return 1;
}

int32_t LuaInterface::luaSetConditionFormula(lua_State* L)
{
	// setConditionFormula(condition, mina, minb, maxa, maxb[, loaded])
	bool loaded = true;
	if (lua_gettop(L) > 5)
	{
		loaded = popBoolean(L);
	}

	const double maxb = popFloatNumber(L);
	const double maxa = popFloatNumber(L);
	const double minb = popFloatNumber(L);
	const double mina = popFloatNumber(L);

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaSetConditionFormula: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Condition* cond = env->getConditionObject(static_cast<uint32_t>(popNumber(L)), loaded);
	if (ConditionSpeed* condition = dynamic_cast<ConditionSpeed*>(cond))
	{
		condition->setFormulaVars(mina, minb, maxa, maxb);
		lua_pushboolean(L, true);
	}
	else
	{
		errorEx(getError(LUA_ERROR_CONDITION_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaDoCombat(lua_State* L)
{
	// doCombat(cid, combat, param)
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoCombat: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	LuaVariant var = popVariant(L);
	const uint32_t combatId = static_cast<uint32_t>(popNumber(L));
	const uint32_t cid = static_cast<uint32_t>(popNumber(L));

	Creature* creature = nullptr;
	if (cid != 0)
	{
		creature = env->getCreatureByUID(cid);
		if (!creature)
		{
			errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
			lua_pushboolean(L, false);
			return 1;
		}
	}

	const Combat* combat = env->getCombatObject(combatId);
	if (!combat)
	{
		errorEx(getError(LUA_ERROR_COMBAT_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	if (var.type == VARIANT_NONE)
	{
		errorEx(getError(LUA_ERROR_VARIANT_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	switch (var.type)
	{
		case VARIANT_NUMBER:
		{
			Creature* target = g_game.getCreatureByID(var.number);
			if (!target || !creature || !creature->canSeeCreature(target))
			{
				lua_pushboolean(L, false);
				return 1;
			}

			if (combat->hasArea())
			{
				combat->doCombat(creature, target->getPosition());
			}
			else
			{
				combat->doCombat(creature, target);
			}
			break;
		}
		case VARIANT_POSITION:
		{
			combat->doCombat(creature, var.pos);
			break;
		}
		case VARIANT_TARGETPOSITION:
		{
			if (!combat->hasArea())
			{
				combat->postCombatEffects(creature, var.pos);
				g_game.addMagicEffect(var.pos, MAGIC_EFFECT_POFF);
			}
			else
			{
				combat->doCombat(creature, var.pos);
			}
			break;
		}
		case VARIANT_STRING:
		{
			Player* target = g_game.getPlayerByName(var.text);
			if (!target || !creature || !creature->canSeeCreature(target))
			{
				lua_pushboolean(L, false);
				return 1;
			}

			combat->doCombat(creature, target);
			break;
		}
		default:
		{
			errorEx(getError(LUA_ERROR_VARIANT_UNKNOWN));
			lua_pushboolean(L, false);
			return 1;
		}
	}

	lua_pushboolean(L, true);
	return 1;
}

int32_t LuaInterface::luaDoCombatAreaHealth(lua_State* L)
{
	// doCombatAreaHealth(cid, type, pos, area, min, max, effect[, aggressive])
	bool aggressive = true;
	if (lua_gettop(L) > 7)
	{
		aggressive = popBoolean(L);
	}

	const MagicEffect_t effect = static_cast<MagicEffect_t>(popNumber(L));
	const int32_t maxChange = static_cast<int32_t>(popNumber(L));
	const int32_t minChange = static_cast<int32_t>(popNumber(L));
	const uint32_t areaId = static_cast<uint32_t>(popNumber(L));

	PositionEx pos;
	popPosition(L, pos);

	const CombatType_t combatType = static_cast<CombatType_t>(popNumber(L));
	const uint32_t cid = static_cast<uint32_t>(popNumber(L));

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoCombatAreaHealth: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Creature* creature = nullptr;
	if (cid)
	{
		creature = env->getCreatureByUID(cid);
		if (!creature)
		{
			errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
			lua_pushboolean(L, false);
			return 1;
		}
	}

	const CombatArea* area = env->getCombatArea(areaId);
	if (area || !areaId)
	{
		CombatParams params;
		params.combatType = combatType;
		params.effects.impact = effect;
		params.isAggressive = aggressive;

		Combat::doCombatHealth(creature, pos, area, minChange, maxChange, params);
		lua_pushboolean(L, true);
	}
	else
	{
		errorEx(getError(LUA_ERROR_AREA_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaDoTargetCombatHealth(lua_State* L)
{
	// doTargetCombatHealth(cid, target, type, min, max, effect[, aggressive])
	bool aggressive = true;
	if (lua_gettop(L) > 6)
	{
		aggressive = popBoolean(L);
	}

	const MagicEffect_t effect = static_cast<MagicEffect_t>(popNumber(L));
	const int32_t maxChange = static_cast<int32_t>(popNumber(L));
	const int32_t minChange = static_cast<int32_t>(popNumber(L));

	const CombatType_t combatType = static_cast<CombatType_t>(popNumber(L));
	const uint32_t targetCid = static_cast<uint32_t>(popNumber(L));
	const uint32_t cid = static_cast<uint32_t>(popNumber(L));

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoTargetCombatHealth: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Creature* creature = nullptr;
	if (cid)
	{
		creature = env->getCreatureByUID(cid);
		if (!creature)
		{
			errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
			lua_pushboolean(L, false);
			return 1;
		}
	}

	Creature* target = env->getCreatureByUID(targetCid);
	if (!target)
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	CombatParams params;
	params.combatType = combatType;
	params.effects.impact = effect;
	params.isAggressive = aggressive;

	Combat::doCombatHealth(creature, target, minChange, maxChange, params);
	lua_pushboolean(L, true);
	return 1;
}

int32_t LuaInterface::luaDoCombatAreaMana(lua_State* L)
{
	// doCombatAreaMana(cid, pos, area, min, max, effect[, aggressive])
	bool aggressive = true;
	if (lua_gettop(L) > 6)
	{
		aggressive = popBoolean(L);
	}

	const MagicEffect_t effect = static_cast<MagicEffect_t>(popNumber(L));
	const int32_t maxChange = static_cast<int32_t>(popNumber(L));
	const int32_t minChange = static_cast<int32_t>(popNumber(L));
	const uint32_t areaId = static_cast<uint32_t>(popNumber(L));

	PositionEx pos;
	popPosition(L, pos);
	const uint32_t cid = static_cast<uint32_t>(popNumber(L));

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoCombatAreaMana: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Creature* creature = nullptr;
	if (cid)
	{
		creature = env->getCreatureByUID(cid);
		if (!creature)
		{
			errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
			lua_pushboolean(L, false);
			return 1;
		}
	}

	const CombatArea* area = env->getCombatArea(areaId);
	if (area || !areaId)
	{
		CombatParams params;
		params.effects.impact = effect;
		params.isAggressive = aggressive;

		Combat::doCombatMana(creature, pos, area, minChange, maxChange, params);
		lua_pushboolean(L, true);
	}
	else
	{
		errorEx(getError(LUA_ERROR_AREA_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaDoTargetCombatMana(lua_State* L)
{
	// doTargetCombatMana(cid, target, min, max, effect[, aggressive])
	bool aggressive = true;
	if (lua_gettop(L) > 5)
	{
		aggressive = popBoolean(L);
	}

	const MagicEffect_t effect = static_cast<MagicEffect_t>(popNumber(L));
	const int32_t maxChange = static_cast<int32_t>(popNumber(L));
	const int32_t minChange = static_cast<int32_t>(popNumber(L));
	const uint32_t targetCid = static_cast<uint32_t>(popNumber(L));
	const uint32_t cid = static_cast<uint32_t>(popNumber(L));

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoTargetCombatMana: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Creature* creature = nullptr;
	if (cid)
	{
		creature = env->getCreatureByUID(cid);
		if (!creature)
		{
			errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
			lua_pushboolean(L, false);
			return 1;
		}
	}

	Creature* target = env->getCreatureByUID(targetCid);
	if (!target)
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	CombatParams params;
	params.effects.impact = effect;
	params.isAggressive = aggressive;

	Combat::doCombatMana(creature, target, minChange, maxChange, params);
	lua_pushboolean(L, true);
	return 1;
}

int32_t LuaInterface::luaDoCombatAreaCondition(lua_State* L)
{
	// doCombatAreaCondition(cid, pos, area, condition, effect[, loaded])
	bool loaded = true;
	if (lua_gettop(L) > 5)
	{
		loaded = popBoolean(L);
	}

	const MagicEffect_t effect = static_cast<MagicEffect_t>(popNumber(L));
	const uint32_t conditionId = static_cast<uint32_t>(popNumber(L));
	const uint32_t areaId = static_cast<uint32_t>(popNumber(L));

	PositionEx pos;
	popPosition(L, pos);
	const uint32_t cid = static_cast<uint32_t>(popNumber(L));

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoCombatAreaCondition: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Creature* creature = nullptr;
	if (cid)
	{
		creature = env->getCreatureByUID(cid);
		if (!creature)
		{
			errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
			lua_pushboolean(L, false);
			return 1;
		}
	}

	const Condition* condition = env->getConditionObject(conditionId, loaded);
	if (!condition)
	{
		errorEx(getError(LUA_ERROR_CONDITION_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	const CombatArea* area = env->getCombatArea(areaId);
	if (area || !areaId)
	{
		CombatParams params;
		params.effects.impact = effect;
		params.conditionList.push_back(condition);

		Combat::doCombatCondition(creature, pos, area, params);
		lua_pushboolean(L, true);
	}
	else
	{
		errorEx(getError(LUA_ERROR_AREA_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaDoTargetCombatCondition(lua_State* L)
{
	// doTargetCombatCondition(cid, target, condition, effect[, loaded])
	bool loaded = true;
	if (lua_gettop(L) > 4)
	{
		loaded = popBoolean(L);
	}

	const MagicEffect_t effect = static_cast<MagicEffect_t>(popNumber(L));
	const uint32_t conditionId = static_cast<uint32_t>(popNumber(L));
	const uint32_t targetCid = static_cast<uint32_t>(popNumber(L));
	const uint32_t cid = static_cast<uint32_t>(popNumber(L));

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoTargetCombatCondition: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Creature* creature = nullptr;
	if (cid)
	{
		creature = env->getCreatureByUID(cid);
		if (!creature)
		{
			errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
			lua_pushboolean(L, false);
			return 1;
		}
	}

	Creature* target = env->getCreatureByUID(targetCid);
	if (!target)
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	const Condition* condition = env->getConditionObject(conditionId, loaded);
	if (!condition)
	{
		errorEx(getError(LUA_ERROR_CONDITION_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	CombatParams params;
	params.effects.impact = effect;
	params.conditionList.push_back(condition);

	Combat::doCombatCondition(creature, target, params);
	lua_pushboolean(L, true);
	return 1;
}

int32_t LuaInterface::luaDoCombatAreaDispel(lua_State* L)
{
	// doCombatAreaDispel(cid, pos, area, type, effect)
	const MagicEffect_t effect = static_cast<MagicEffect_t>(popNumber(L));
	const ConditionType_t dispelType = static_cast<ConditionType_t>(popNumber(L));
	const uint32_t areaId = static_cast<uint32_t>(popNumber(L));

	PositionEx pos;
	popPosition(L, pos);
	const uint32_t cid = static_cast<uint32_t>(popNumber(L));

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoCombatAreaDispel: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Creature* creature = nullptr;
	if (cid)
	{
		creature = env->getCreatureByUID(cid);
		if (!creature)
		{
			errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
			lua_pushboolean(L, false);
			return 1;
		}
	}

	const CombatArea* area = env->getCombatArea(areaId);
	if (area || !areaId)
	{
		CombatParams params;
		params.effects.impact = effect;
		params.dispelType = dispelType;

		Combat::doCombatDispel(creature, pos, area, params);
		lua_pushboolean(L, true);
	}
	else
	{
		errorEx(getError(LUA_ERROR_AREA_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaDoTargetCombatDispel(lua_State* L)
{
	// doTargetCombatDispel(cid, target, type, effect)
	const MagicEffect_t effect = static_cast<MagicEffect_t>(popNumber(L));
	const ConditionType_t dispelType = static_cast<ConditionType_t>(popNumber(L));
	const uint32_t targetCid = static_cast<uint32_t>(popNumber(L));
	const uint32_t cid = static_cast<uint32_t>(popNumber(L));

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoTargetCombatDispel: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Creature* creature = nullptr;
	if (cid)
	{
		creature = env->getCreatureByUID(cid);
		if (!creature)
		{
			errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
			lua_pushboolean(L, false);
			return 1;
		}
	}

	Creature* target = env->getCreatureByUID(targetCid);
	if (!target)
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	CombatParams params;
	params.effects.impact = effect;
	params.dispelType = dispelType;

	Combat::doCombatDispel(creature, target, params);
	lua_pushboolean(L, true);
	return 1;
}

int32_t LuaInterface::luaDoChallengeCreature(lua_State* L)
{
	// doChallengeCreature(cid, target, targetChangeCooldown)
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoChallengeCreature: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	const uint32_t targetCid = static_cast<uint32_t>(popNumber(L));
	Creature* creature = env->getCreatureByUID(static_cast<uint32_t>(popNumber(L)));
	if (!creature)
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	Creature* target = env->getCreatureByUID(targetCid);
	if (!target)
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	// default cooldown: 6000 ms (6 seconds)
	int32_t targetChangeCooldown = 6000;
	if (lua_gettop(L) >= 3)
	{
		targetChangeCooldown = static_cast<int32_t>(popNumber(L));
	}

	target->challengeCreature(creature, targetChangeCooldown);
	lua_pushboolean(L, true);
	return 1;
}

int32_t LuaInterface::luaDoSummonMonster(lua_State* L)
{
	// doSummonMonster(cid, name)
	const std::string name = popString(L);

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoSummonMonster: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Creature* creature = env->getCreatureByUID(static_cast<uint32_t>(popNumber(L)));
	if (!creature)
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	lua_pushinteger(L, g_game.placeSummon(creature, name));
	return 1;
}

int32_t LuaInterface::luaDoConvinceCreature(lua_State* L)
{
	// doConvinceCreature(cid, target)
	const uint32_t cid = static_cast<uint32_t>(popNumber(L));

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoConvinceCreature: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Creature* creature = env->getCreatureByUID(static_cast<uint32_t>(popNumber(L)));
	if (!creature)
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	Creature* target = env->getCreatureByUID(cid);
	if (!target)
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	target->convinceCreature(creature);
	lua_pushboolean(L, true);
	return 1;
}

int32_t LuaInterface::luaGetMonsterTargetList(lua_State* L)
{
	// getMonsterTargetList(cid)
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetMonsterTargetList: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Creature* creature = env->getCreatureByUID(static_cast<uint32_t>(popNumber(L)));
	if (!creature)
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	Monster* monster = creature->getMonster();
	if (!monster)
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	const CreatureList& targetList = monster->getTargetList();

	lua_newtable(L);
	uint32_t i = 1;
	for (const auto& target : targetList)
	{
		if (monster->isTarget(target))
		{
			lua_pushinteger(L, i++);
			lua_pushinteger(L, env->addThing(target));
			pushTable(L);
		}
	}

	return 1;
}

int32_t LuaInterface::luaGetMonsterFriendList(lua_State* L)
{
	// getMonsterFriendList(cid)
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetMonsterFriendList: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Creature* creature = env->getCreatureByUID(static_cast<uint32_t>(popNumber(L)));
	if (!creature)
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	Monster* monster = creature->getMonster();
	if (!monster)
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	const auto& friendList = monster->getFriendList();

	lua_newtable(L);
	uint16_t i = 1;
	for (const auto& element : friendList)
	{
		Creature* friendCreature = element.second;
		if (!friendCreature->isRemoved() && friendCreature->getPosition().z == monster->getPosition().z)
		{
			lua_pushinteger(L, i++);
			lua_pushinteger(L, env->addThing(friendCreature));
			pushTable(L);
		}
	}

	return 1;
}

int32_t LuaInterface::luaDoMonsterSetTarget(lua_State* L)
{
	// doMonsterSetTarget(cid, target)
	const uint32_t targetId = static_cast<uint32_t>(popNumber(L));
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoMonsterSetTarget: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Creature* creature = env->getCreatureByUID(static_cast<uint32_t>(popNumber(L)));
	if (!creature)
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	Monster* monster = creature->getMonster();
	if (!monster)
	{
		errorEx(getError(LUA_ERROR_MONSTER_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	Creature* target = env->getCreatureByUID(targetId);
	if (!target)
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	if (!monster->isSummon())
	{
		lua_pushboolean(L, monster->selectTarget(target));
	}
	else
	{
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaDoMonsterChangeTarget(lua_State* L)
{
	// doMonsterChangeTarget(cid)
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoMonsterChangeTarget: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	const uint32_t uid = static_cast<uint32_t>(popNumber(L));
	Creature* creature = env->getCreatureByUID(uid);
	if (!creature)
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	Monster* monster = creature->getMonster();
	if (!monster)
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	if (!monster->isSummon())
	{
		monster->searchTarget(TARGETSEARCH_RANDOM);
	}

	lua_pushboolean(L, true);
	return 1;
}

int32_t LuaInterface::luaGetMonsterInfo(lua_State* L)
{
	// getMonsterInfo(name)
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetMonsterInfo: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	const std::string name = popString(L);
	const MonsterType* mType = g_monsters.getMonsterType(name);
	if (!mType)
	{
		errorEx(getError(LUA_ERROR_MONSTER_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	lua_newtable(L);
	setField(L, "name", mType->name);
	setField(L, "description", mType->nameDescription);
	setField(L, "file", mType->file);
	setField(L, "experience", mType->experience);
	setField(L, "health", mType->health);
	setField(L, "healthMax", mType->healthMax);
	setField(L, "manaCost", mType->manaCost);
	setField(L, "defense", mType->defense);
	setField(L, "armor", mType->armor);
	setField(L, "baseSpeed", mType->baseSpeed);
	setField(L, "lookCorpse", mType->lookCorpse);
	setField(L, "corpseUnique", mType->corpseUnique);
	setField(L, "corpseAction", mType->corpseAction);
	setField(L, "race", mType->race);
	setField(L, "skull", mType->skull);
	setField(L, "partyShield", mType->partyShield);
	setField(L, "guildEmblem", mType->guildEmblem);
	setFieldBool(L, "summonable", mType->isSummonable);
	setFieldBool(L, "illusionable", mType->isIllusionable);
	setFieldBool(L, "convinceable", mType->isConvinceable);
	setFieldBool(L, "attackable", mType->isAttackable);
	setFieldBool(L, "hostile", mType->isHostile);
	setFieldBool(L, "passive", mType->isPassive);

	lua_pushstring(L, "outfit");
	pushOutfit(L, mType->outfit);
	pushTable(L);

	// Defenses
	createTable(L, "defenses");
	{
		uint32_t i = 1;
		for (const auto& def : mType->spellDefenseList)
		{
			createTable(L, i++);
			setField(L, "speed", def.speed);
			setField(L, "chance", def.chance);
			setField(L, "range", def.range);
			setField(L, "minCombatValue", def.minCombatValue);
			setField(L, "maxCombatValue", def.maxCombatValue);
			setFieldBool(L, "isMelee", def.isMelee);
			pushTable(L);
		}
	}
	pushTable(L);

	// Attacks
	createTable(L, "attacks");
	{
		uint32_t i = 1;
		for (const auto& atk : mType->spellAttackList)
		{
			createTable(L, i++);
			setField(L, "speed", atk.speed);
			setField(L, "chance", atk.chance);
			setField(L, "range", atk.range);
			setField(L, "minCombatValue", atk.minCombatValue);
			setField(L, "maxCombatValue", atk.maxCombatValue);
			setFieldBool(L, "isMelee", atk.isMelee);
			pushTable(L);
		}
	}
	pushTable(L);

	// Loot
	createTable(L, "loot");
	{
		uint32_t i = 1;
		for (const auto& lit : mType->lootItems)
		{
			createTable(L, i++);
			if (lit.ids.size() > 1)
			{
				createTable(L, "ids");
				uint32_t j = 1;
				for (const auto& id : lit.ids)
				{
					lua_pushinteger(L, j++);
					lua_pushinteger(L, id);
					pushTable(L);
				}

				pushTable(L);
			}
			else if (!lit.ids.empty())
			{
				setField(L, "id", lit.ids[0]);
			}

			setField(L, "count", lit.count);
			setField(L, "chance", lit.chance);
			setField(L, "subType", lit.subType);
			setField(L, "actionId", lit.actionId);
			setField(L, "uniqueId", lit.uniqueId);
			setField(L, "text", lit.text);

			if (!lit.childLoot.empty())
			{
				createTable(L, "child");
				uint32_t j = 1;
				for (const auto& cit : lit.childLoot)
				{
					createTable(L, j++);
					if (cit.ids.size() > 1)
					{
						createTable(L, "ids");
						uint32_t k = 1;
						for (const auto& id : cit.ids)
						{
							lua_pushinteger(L, k++);
							lua_pushinteger(L, id);
							pushTable(L);
						}

						pushTable(L);
					}
					else if (!cit.ids.empty())
					{
						setField(L, "id", cit.ids[0]);
					}

					setField(L, "count", cit.count);
					setField(L, "chance", cit.chance);
					setField(L, "subType", cit.subType);
					setField(L, "actionId", cit.actionId);
					setField(L, "uniqueId", cit.uniqueId);
					setField(L, "text", cit.text);
					pushTable(L);
				}

				pushTable(L);
			}

			pushTable(L);
		}
	}
	pushTable(L);

	// Summons
	createTable(L, "summons");
	{
		uint32_t i = 1;
		for (const auto& sit : mType->summonList)
		{
			createTable(L, i++);
			setField(L, "name", sit.name);
			setField(L, "chance", sit.chance);
			setField(L, "interval", sit.interval);
			setField(L, "amount", sit.amount);
			pushTable(L);
		}
	}
	pushTable(L);

	return 1;
}

int32_t LuaInterface::luaGetTalkActionList(lua_State* L)
{
	// getTalkactionList()
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetTalkActionList: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	lua_newtable(L);

	uint32_t i = 1;
	for (auto it = g_talkActions->getFirstTalk(); it != g_talkActions->getLastTalk(); ++it, ++i)
	{
		createTable(L, i);
		setField(L, "words", it->first);
		setField(L, "access", it->second->getAccess());

		createTable(L, "groups");
		{
			uint32_t j = 1;
			for (auto git = it->second->getGroupsBegin(); git != it->second->getGroupsEnd(); ++git, ++j)
			{
				lua_pushinteger(L, j);
				lua_pushinteger(L, *git);
				pushTable(L);
			}
		}
		pushTable(L);

		setFieldBool(L, "log", it->second->isLogged());
		setFieldBool(L, "logged", it->second->isLogged());
		setFieldBool(L, "hide", it->second->isHidden());
		setFieldBool(L, "hidden", it->second->isHidden());

		setField(L, "functionName", it->second->getFunctionName());
		setField(L, "channel", it->second->getChannel());
		pushTable(L);
	}

	return 1;
}

int32_t LuaInterface::luaGetMonsterList(lua_State* L)
{
	// getMonsterList()
	lua_newtable(L);
	uint32_t index = 1;
	for (const std::string& name : g_monsters.getMonsterNames())
	{
		lua_pushinteger(L, index++);
		lua_pushlstring(L, name.c_str(), name.size());
		lua_rawset(L, -3);
	}

	return 1;
}

int32_t LuaInterface::luaGetExperienceStageList(lua_State* L)
{
	// getExperienceStageList()
	if (!g_config.getBool(ConfigManager::EXPERIENCE_STAGES))
	{
		lua_pushboolean(L, false);
		return 1;
	}

	lua_newtable(L);
	uint32_t i = 1;
	for (auto it = g_game.getFirstStage(); it != g_game.getLastStage(); ++it, ++i)
	{
		createTable(L, i);
		setField(L, "level", it->first);
		setFieldFloat(L, "multiplier", it->second);
		pushTable(L);
	}

	return 1;
}

int32_t LuaInterface::luaDoAddCondition(lua_State* L)
{
	// doAddCondition(cid, condition[, loaded])
	bool loaded = true;
	if (lua_gettop(L) > 2)
	{
		loaded = popBoolean(L);
	}

	const uint32_t conditionId = static_cast<uint32_t>(popNumber(L));
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoAddCondition: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Creature* creature = env->getCreatureByUID(static_cast<uint32_t>(popNumber(L)));
	if (!creature)
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	Condition* condition = env->getConditionObject(conditionId, loaded);
	if (!condition)
	{
		errorEx(getError(LUA_ERROR_CONDITION_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	lua_pushboolean(L, creature->addCondition(condition->clone()));
	return 1;
}

int32_t LuaInterface::luaDoRemoveCondition(lua_State* L)
{
	// doRemoveCondition(cid, type[, subId = 0[, conditionId = CONDITIONID_COMBAT]])
	int32_t conditionId = CONDITIONID_COMBAT;
	const uint32_t params = lua_gettop(L);
	uint32_t subId = 0;
	if (params > 3)
	{
		conditionId = static_cast<int32_t>(popNumber(L));
	}

	if (params > 2)
	{
		subId = static_cast<uint32_t>(popNumber(L));
	}

	const ConditionType_t conditionType = static_cast<ConditionType_t>(popNumber(L));
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoRemoveCondition: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Creature* creature = env->getCreatureByUID(static_cast<uint32_t>(popNumber(L)));
	if (!creature)
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	Condition* condition = nullptr;
	while ((condition = creature->getCondition(conditionType, static_cast<ConditionId_t>(conditionId), subId)))
	{
		creature->removeCondition(condition);
	}

	lua_pushboolean(L, true);
	return 1;
}

int32_t LuaInterface::luaDoRemoveConditions(lua_State* L)
{
	// doRemoveConditions(cid[, onlyPersistent])
	bool onlyPersistent = true;
	if (lua_gettop(L) > 1)
	{
		onlyPersistent = popBoolean(L);
	}

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoRemoveConditions: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Creature* creature = env->getCreatureByUID(static_cast<uint32_t>(popNumber(L)));
	if (!creature)
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	creature->removeConditions(CONDITIONEND_ABORT, onlyPersistent);
	lua_pushboolean(L, true);
	return 1;
}

int32_t LuaInterface::luaNumberToVariant(lua_State* L)
{
	// numberToVariant(number)
	LuaVariant var;
	var.type = VARIANT_NUMBER;
	var.number = static_cast<uint32_t>(popNumber(L));

	LuaInterface::pushVariant(L, var);
	return 1;
}

int32_t LuaInterface::luaStringToVariant(lua_State* L)
{
	// stringToVariant(string)
	LuaVariant var;
	var.type = VARIANT_STRING;
	var.text = popString(L);

	LuaInterface::pushVariant(L, var);
	return 1;
}

int32_t LuaInterface::luaPositionToVariant(lua_State* L)
{
	// positionToVariant(pos)
	LuaVariant var;
	var.type = VARIANT_POSITION;
	popPosition(L, var.pos);

	LuaInterface::pushVariant(L, var);
	return 1;
}

int32_t LuaInterface::luaTargetPositionToVariant(lua_State* L)
{
	// targetPositionToVariant(pos)
	LuaVariant var;
	var.type = VARIANT_TARGETPOSITION;
	popPosition(L, var.pos);

	LuaInterface::pushVariant(L, var);
	return 1;
}

int32_t LuaInterface::luaVariantToNumber(lua_State* L)
{
	// variantToNumber(var)
	LuaVariant var = popVariant(L);

	uint32_t number = 0;
	if (var.type == VARIANT_NUMBER)
	{
		number = var.number;
	}

	lua_pushinteger(L, number);
	return 1;
}

int32_t LuaInterface::luaVariantToString(lua_State* L)
{
	// variantToString(var)
	LuaVariant var = popVariant(L);

	std::string text;
	if (var.type == VARIANT_STRING)
	{
		text = var.text;
	}

	lua_pushstring(L, text.c_str());
	return 1;
}

int32_t LuaInterface::luaVariantToPosition(lua_State* L)
{
	// luaVariantToPosition(var)
	LuaVariant var = popVariant(L);

	PositionEx pos(0, 0, 0, 0);
	if (var.type == VARIANT_POSITION || var.type == VARIANT_TARGETPOSITION)
	{
		pos = var.pos;
	}

	pushPosition(L, pos, pos.stackpos);
	return 1;
}

int32_t LuaInterface::luaDoChangeSpeed(lua_State* L)
{
	// doChangeSpeed(cid, delta)
	const int32_t delta = static_cast<int32_t>(popNumber(L));

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoChangeSpeed: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Creature* creature = env->getCreatureByUID(static_cast<uint32_t>(popNumber(L)));
	if (creature)
	{
		g_game.changeSpeed(creature, delta);
		lua_pushboolean(L, true);
	}
	else
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaSetCreatureOutfit(lua_State* L)
{
	// doSetCreatureOutfit(cid, outfit[, time = -1])
	int32_t time = -1;
	if (lua_gettop(L) > 2)
	{
		time = static_cast<int32_t>(popNumber(L));
	}

	Outfit_t outfit = popOutfit(L);
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaSetCreatureOutfit: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Creature* creature = env->getCreatureByUID(static_cast<uint32_t>(popNumber(L)));
	if (creature)
	{
		lua_pushboolean(L, Spell::CreateIllusion(creature, outfit, time) == RET_NOERROR);
	}
	else
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaGetCreatureOutfit(lua_State* L)
{
	// getCreatureOutfit(cid)
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetCreatureOutfit: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	const Creature* creature = env->getCreatureByUID(static_cast<uint32_t>(popNumber(L)));
	if (creature)
	{
		pushOutfit(L, creature->getCurrentOutfit());
	}
	else
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaSetMonsterOutfit(lua_State* L)
{
	// doSetMonsterOutfit(cid, name[, time = -1])
	int32_t time = -1;
	if (lua_gettop(L) > 2)
	{
		time = static_cast<int32_t>(popNumber(L));
	}

	const std::string name = popString(L);
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaSetMonsterOutfit: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Creature* creature = env->getCreatureByUID(static_cast<uint32_t>(popNumber(L)));
	if (creature)
	{
		lua_pushboolean(L, Spell::CreateIllusion(creature, name, time) == RET_NOERROR);
	}
	else
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaSetItemOutfit(lua_State* L)
{
	// doSetItemOutfit(cid, item[, time = -1])
	int32_t time = -1;
	if (lua_gettop(L) > 2)
	{
		time = static_cast<int32_t>(popNumber(L));
	}

	const uint32_t item = static_cast<uint32_t>(popNumber(L));
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaSetItemOutfit: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Creature* creature = env->getCreatureByUID(static_cast<uint32_t>(popNumber(L)));
	if (creature)
	{
		lua_pushboolean(L, Spell::CreateIllusion(creature, item, time) == RET_NOERROR);
	}
	else
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaGetStorageList(lua_State* L)
{
	// getStorageList()
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetStorageList: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	lua_newtable(L);
	uint32_t i = 1;
	for (auto it = env->getStorageBegin(); it != env->getStorageEnd(); ++it, ++i)
	{
		lua_pushinteger(L, i);
		lua_pushstring(L, it->first.c_str());
		pushTable(L);
	}

	return 1;
}

int32_t LuaInterface::luaGetStorage(lua_State* L)
{
	// getStorage(key)
	if (lua_gettop(L) < 1)
	{
		errorEx("getStorage: expected a key");
		lua_pushboolean(L, false);
		return 1;
	}
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetStorage: script environment not available");
		lua_pushinteger(L, -1);
		lua_pushnil(L);
		return 2;
	}

	std::string key = popString(L);
	std::string strValue;
	if (!env->getStorage(key, strValue))
	{
		lua_pushinteger(L, -1);
		lua_pushnil(L);
		return 2;
	}

	const char* start = strValue.c_str();
	char* endptr = nullptr;
	errno = 0;
	const long long intValue = std::strtoll(start, &endptr, 10);
	if (endptr != start && *endptr == '\0' && errno != ERANGE &&
		intValue >= std::numeric_limits<lua_Integer>::min() && intValue <= std::numeric_limits<lua_Integer>::max())
	{
		lua_pushinteger(L, static_cast<lua_Integer>(intValue));
	}
	else
	{
		lua_pushstring(L, strValue.c_str());
	}
	return 1;
}

int32_t LuaInterface::luaDoSetStorage(lua_State* L)
{
	// doSetStorage(key, value)
	if (lua_gettop(L) < 2)
	{
		errorEx("doSetStorage: expected a key and value");
		lua_pushboolean(L, false);
		return 1;
	}
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoSetStorage: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	std::string value;
	bool erase = false;
	if (lua_isnil(L, -1))
	{
		erase = true;
		lua_pop(L, 1);
	}
	else
	{
		value = popString(L);
	}

	std::string key = popString(L);
	if (!erase)
	{
		env->setStorage(key, value);
	}
	else
	{
		env->eraseStorage(key);
	}

	lua_pushboolean(L, true);
	return 1;
}

int32_t LuaInterface::luaGetPlayerAutoLootState(lua_State* L)
{
	ScriptEnviroment* env = getEnv();
	Player* player = env ? env->getPlayerByUID(static_cast<uint32_t>(popNumber(L))) : nullptr;
	if (!player)
	{
		errorEx("luaGetPlayerAutoLootState: player not available");
		lua_pushboolean(L, false);
		return 1;
	}

	lua_newtable(L);
	const bool enabled = g_config.getBool(ConfigManager::AUTOLOOT_ENABLE_SYSTEM);
	setFieldBool(L, "enabled", enabled);
	if (!enabled)
		return 1;

	setFieldBool(L, "premium", player->isPremium());
	setFieldBool(L, "limitReached", player->limitAutoLoot());
	setField(L, "status", player->statusAutoLoot());
	setField(L, "moneyMode", player->statusAutoMoneyCollect());
	setField(L, "moneyIds", g_config.getString(ConfigManager::AUTOLOOT_MONEYIDS));
	lua_pushinteger(L, static_cast<lua_Integer>(g_config.getNumber(ConfigManager::AUTOLOOT_MAXFREE)));
	lua_setfield(L, -2, "freeSlots");
	lua_pushinteger(L, static_cast<lua_Integer>(g_config.getNumber(ConfigManager::AUTOLOOT_MAXPREMIUM)));
	lua_setfield(L, -2, "premiumSlots");
	const std::list<uint16_t> items = player->getAutoLoot();
	lua_createtable(L, static_cast<int>(items.size()), 0);
	int index = 1;
	for (uint16_t id : items)
	{
		lua_newtable(L);
		setField(L, "id", id);
		setField(L, "name", Item::items[id].name);
		lua_rawseti(L, -2, index++);
	}

	lua_setfield(L, -2, "items");
	return 1;
}

int32_t LuaInterface::luaConfigurePlayerAutoLoot(lua_State* L)
{
	const int count = lua_gettop(L);
	const bool hasValue = count == 3 && lua_isboolean(L, 3);
	const bool value = hasValue && lua_toboolean(L, 3);
	const char* operation = count >= 2 && lua_type(L, 2) == LUA_TSTRING ? lua_tostring(L, 2) : nullptr;
	ScriptEnviroment* env = getEnv();
	Player* player = env && lua_isnumber(L, 1) ? env->getPlayerByUID(static_cast<uint32_t>(lua_tointeger(L, 1))) : nullptr;
	if (!player || !operation || !g_config.getBool(ConfigManager::AUTOLOOT_ENABLE_SYSTEM))
	{
		errorEx("luaConfigurePlayerAutoLoot: player, operation or enabled system not available");
		lua_pushboolean(L, false);
		return 1;
	}

	const std::string action(operation);
	if (action == "clear" && count == 2)
		player->clearAutoLoot();
	else if (action == "enabled" && hasValue)
		player->updateStatusAutoLoot(value);
	else if (action == "moneyToBank" && hasValue)
		player->updateMoneyCollect(value);
	else
	{
		errorEx("luaConfigurePlayerAutoLoot: invalid operation or value");
		lua_pushboolean(L, false);
		return 1;
	}

	lua_pushboolean(L, true);
	return 1;
}

int32_t LuaInterface::luaChangePlayerAutoLootItem(lua_State* L)
{
	ScriptEnviroment* env = getEnv();
	Player* player = env && lua_isnumber(L, 1) ? env->getPlayerByUID(static_cast<uint32_t>(lua_tointeger(L, 1))) : nullptr;
	const lua_Integer itemId = lua_isnumber(L, 2) ? lua_tointeger(L, 2) : 0;
	if (lua_gettop(L) != 3 || !player || itemId <= 0 || itemId > UINT16_MAX || !lua_isboolean(L, 3) ||
		!g_config.getBool(ConfigManager::AUTOLOOT_ENABLE_SYSTEM))
	{
		errorEx("luaChangePlayerAutoLootItem: invalid player, item or enabled system");
		lua_pushboolean(L, false);
		return 1;
	}

	const uint16_t id = static_cast<uint16_t>(itemId);
	const bool adding = lua_toboolean(L, 3);
	const bool exists = player->checkAutoLoot(id);
	if (adding && !exists)
	{
		if (player->limitAutoLoot())
			lua_pushstring(L, "limit");
		else
		{
			player->addAutoLoot(id);
			lua_pushstring(L, "changed");
		}
	}
	else if (!adding && exists)
	{
		player->removeAutoLoot(id);
		lua_pushstring(L, "changed");
	}
	else
		lua_pushstring(L, "unchanged");

	return 1;
}

int32_t LuaInterface::luaGetFacingVisibleItem(lua_State* L)
{
	return luaGetFacingVisibleTarget(L, false);
}

int32_t LuaInterface::luaGetFacingVisibleThing(lua_State* L)
{
	if (lua_gettop(L) != 1 || !luaValidThingUid(L, 1))
	{
		errorEx("luaGetFacingVisibleThing: expected a player uid");
		lua_pushboolean(L, false);
		return 1;
	}

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetFacingVisibleThing: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Player* player = env->getPlayerByUID(static_cast<uint32_t>(lua_tonumber(L, 1)));
	if (!player)
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	const Position pos = getNextPosition(player->getDirection(), player->getPosition());
	Tile* tile = g_game.getTile(pos);
	if (!tile)
	{
		errorEx("luaGetFacingVisibleThing: tile not found");
		lua_pushboolean(L, false);
		lua_pushstring(L, "tile");
		return 2;
	}

	Thing* thing = tile->getTopVisibleThing(player);
	if (!thing)
	{
		errorEx("luaGetFacingVisibleThing: visible thing not available");
		lua_pushboolean(L, false);
		lua_pushstring(L, "thing");
		return 2;
	}

	const uint32_t uid = env->addThing(thing);
	if (!uid)
	{
		errorEx("luaGetFacingVisibleThing: could not register visible thing");
		lua_pushboolean(L, false);
		return 1;
	}

	lua_newtable(L);
	lua_pushinteger(L, uid);
	lua_setfield(L, -2, "uid");
	pushPosition(L, pos, 0);
	lua_setfield(L, -2, "position");
	lua_pushboolean(L, thing->getItem() != nullptr);
	lua_setfield(L, -2, "item");
	Creature* creature = thing->getCreature();
	lua_pushboolean(L, creature && creature->getPlayer());
	lua_setfield(L, -2, "player");
	return 1;
}

int32_t LuaInterface::luaGetFacingVisibleCreature(lua_State* L)
{
	return luaGetFacingVisibleTarget(L, true);
}

int32_t LuaInterface::luaGetFacingVisibleTarget(lua_State* L, bool creature)
{
	ScriptEnviroment* env = getEnv();
	Player* player = env ? env->getPlayerByUID(static_cast<uint32_t>(popNumber(L))) : nullptr;
	if (!player)
	{
		errorEx("player not available");
		lua_pushboolean(L, false);
		return 1;
	}

	const Position pos = getNextPosition(player->getDirection(), player->getPosition());
	Tile* tile = g_game.getTile(pos);
	Thing* thing = tile ? tile->getTopVisibleThing(player) : nullptr;
	const bool matches = thing && (creature ? thing->getCreature() != nullptr : thing->getItem() != nullptr);
	const uint32_t uid = matches ? env->addThing(thing) : 0;
	if (!uid)
	{
		errorEx("visible target not available");
		lua_pushboolean(L, false);
		return 1;
	}

	lua_newtable(L);
	lua_pushinteger(L, uid);
	lua_setfield(L, -2, "uid");
	pushPosition(L, pos, 0);
	lua_setfield(L, -2, "position");
	return 1;
}

int32_t LuaInterface::luaRefreshTile(lua_State* L)
{
	PositionEx pos;
	popPosition(L, pos);
	Tile* tile = g_game.getTile(pos);
	if (!tile)
	{
		errorEx("luaRefreshTile: tile not found");
		lua_pushboolean(L, false);
		return 1;
	}

	const SpectatorVec& spectators = g_game.getSpectators(pos);
	for (Creature* spectator : spectators)
	{
		if (Player* player = spectator->getPlayer())
			player->sendUpdateTile(tile, pos);
	}

	for (Creature* spectator : spectators)
		spectator->onUpdateTile(tile, pos);

	lua_pushboolean(L, true);
	return 1;
}

int32_t LuaInterface::luaGetPlayerDepotSummary(lua_State* L)
{
	// getPlayerDepotSummary(cid)
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetPlayerDepotSummary: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Player* player = env->getPlayerByUID(static_cast<uint32_t>(popNumber(L)));
	if (!player)
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	Depot* depot = player->getDepot(1, true);
	Depot* inbox = player->getInbox(false);
	if (!depot || !inbox)
	{
		errorEx("luaGetPlayerDepotSummary: could not obtain player depot and inbox");
		lua_pushboolean(L, false);
		return 1;
	}

	uint64_t storedItems = 0;
	uint64_t houseItems = 0;
	bool foundChest = false;
	for (Item* item : depot->getItemList())
	{
		if (item == inbox)
			continue;

		bool houseInbox = false;
		if (item->getBooleanAttribute("houseinbox", houseInbox) && houseInbox)
		{
			Container* container = item->getContainer();
			if (!container)
			{
				errorEx("luaGetPlayerDepotSummary: invalid house inbox");
				lua_pushboolean(L, false);
				return 1;
			}

			houseItems += container->getItemHoldingCount();
			continue;
		}

		Container* container = item->getContainer();
		if (item->getID() == ITEM_DEPOT && container)
		{
			foundChest = true;
			for (Item* child : container->getItemList())
			{
				bool depotBox = false;
				if (!child->getBooleanAttribute("depotbox", depotBox) || !depotBox)
					++storedItems;

				if (Container* nested = child->getContainer())
					storedItems += nested->getItemHoldingCount();
			}
		}
		else
		{
			++storedItems;
			if (container)
				storedItems += container->getItemHoldingCount();
		}
	}

	if (!foundChest)
	{
		errorEx("luaGetPlayerDepotSummary: player depot chest is missing");
		lua_pushboolean(L, false);
		return 1;
	}

	lua_newtable(L);
	lua_pushinteger(L, static_cast<lua_Integer>(storedItems));
	lua_setfield(L, -2, "depotItems");
	lua_pushinteger(L, static_cast<lua_Integer>(houseItems));
	lua_setfield(L, -2, "houseItems");
	lua_pushinteger(L, static_cast<lua_Integer>(inbox->size()));
	lua_setfield(L, -2, "mailDeliveries");
	return 1;
}

int32_t LuaInterface::luaGetPlayerDepotItems(lua_State* L)
{
	// getPlayerDepotItems(cid, depotid)
	const uint32_t depotid = static_cast<uint32_t>(popNumber(L));

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetPlayerDepotItems: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	const uint32_t uid = static_cast<uint32_t>(popNumber(L));
	Player* player = env->getPlayerByUID(uid);
	if (player)
	{
		if (const Depot* depot = player->getDepot(depotid, true))
		{
			lua_pushinteger(L, static_cast<lua_Integer>(depot->getItemHoldingCount()));
		}
		else
		{
			lua_pushboolean(L, false);
		}
	}
	else
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaDoPlayerCreateGuild(lua_State* L)
{
	const std::string name = popString(L);
	const uint32_t uid = static_cast<uint32_t>(popNumber(L));
	ScriptEnviroment* env = getEnv();
	Player* player = env ? env->getPlayerByUID(uid) : nullptr;
	if (!player || player->isRemoved() || player->getGuildId())
	{
		errorEx("luaDoPlayerCreateGuild: player unavailable or already in a guild");
		lua_pushinteger(L, GUILD_CREATE_FAILED);
		return 1;
	}

	const std::string previousName = player->getGuildName();
	player->setGuildName(name);
	const GuildCreateResult result = IOGuild::getInstance()->createGuild(player);
	if (result != GUILD_CREATE_SUCCESS)
	{
		player->setGuildName(previousName);
		if (result == GUILD_CREATE_UNCERTAIN)
		{
			if (player->isSaving())
				player->switchSaving();

			g_game.broadcastMessage("A guild creation could not be verified. The server is shutting down for safety.", MSG_STATUS_WARNING);
			auto shutdown = []()
			{
				g_game.setGameState(GAMESTATE_SHUTDOWN_NOW);
			};
			g_dispatcher.addTask(createTask(std::move(shutdown)), true);
		}
		else
		{
			errorEx("luaDoPlayerCreateGuild: guild creation failed");
		}
	}

	lua_pushinteger(L, result);
	return 1;
}

int32_t LuaInterface::luaIsPlayerGuildInvited(lua_State* L)
{
	const uint32_t guildId = static_cast<uint32_t>(popNumber(L));
	const uint32_t uid = static_cast<uint32_t>(popNumber(L));
	ScriptEnviroment* env = getEnv();
	Player* player = env ? env->getPlayerByUID(uid) : nullptr;
	if (!player || player->isRemoved())
	{
		errorEx("luaIsPlayerGuildInvited: player unavailable");
		lua_pushnil(L);
		return 1;
	}

	lua_pushboolean(L, player->isGuildInvited(guildId));
	return 1;
}

int32_t LuaInterface::luaDoGuildChannelMessage(lua_State* L)
{
	const MessageClasses type = lua_gettop(L) > 2 ? static_cast<MessageClasses>(popNumber(L)) : MSG_CHANNEL_HIGHLIGHT;
	const std::string text = popString(L);
	const uint32_t uid = static_cast<uint32_t>(popNumber(L));
	ScriptEnviroment* env = getEnv();
	Player* player = env ? env->getPlayerByUID(uid) : nullptr;
	if (!player || player->isRemoved() || !player->getGuildId() || (type != MSG_CHANNEL_HIGHLIGHT && type != MSG_GAMEMASTER_CHANNEL))
	{
		errorEx("luaDoGuildChannelMessage: player or guild unavailable");
		lua_pushboolean(L, false);
		return 1;
	}

	if (ChatChannel* guildChannel = g_chat.getChannel(player, CHANNEL_GUILD))
		guildChannel->talk("", type, text);

	lua_pushboolean(L, true);
	return 1;
}

int32_t LuaInterface::luaDoPlayerSetGuildId(lua_State* L)
{
	// doPlayerSetGuildId(cid, id)
	if (lua_gettop(L) < 2 || !luaTruncatedNumberInRange(L, -2, 0, std::numeric_limits<uint32_t>::max()) ||
		!luaTruncatedNumberInRange(L, -1, 0, std::numeric_limits<uint32_t>::max()))
	{
		errorEx("doPlayerSetGuildId: expected valid player and guild identifiers");
		lua_pushboolean(L, false);
		return 1;
	}

	const uint32_t id = static_cast<uint32_t>(popNumber(L));

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoPlayerSetGuildId: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	const uint32_t uid = static_cast<uint32_t>(popNumber(L));
	Player* player = env->getPlayerByUID(uid);
	if (!player)
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	if (player->getGuildId())
	{
		player->leaveGuild();

		if (!id)
		{
			lua_pushboolean(L, true);
		}
		else if (IOGuild::getInstance()->guildExists(id))
		{
			lua_pushboolean(L, IOGuild::getInstance()->joinGuild(player, id));
		}
		else
		{
			lua_pushboolean(L, false);
		}
	}
	else if (id && IOGuild::getInstance()->guildExists(id))
	{
		lua_pushboolean(L, IOGuild::getInstance()->joinGuild(player, id));
	}
	else
	{
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaDoPlayerSetGuildRankId(lua_State* L)
{
	if (lua_gettop(L) != 2 || !luaValidThingUid(L, 1) ||
		!luaIntegerInRange(L, 2, 0, std::numeric_limits<uint32_t>::max()))
	{
		errorEx("luaDoPlayerSetGuildRankId: expected a player uid and rank id");
		lua_pushboolean(L, false);
		return 1;
	}

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoPlayerSetGuildRankId: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Player* player = env->getPlayerByUID(static_cast<uint32_t>(lua_tonumber(L, 1)));
	if (!player)
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	player->setRankId(static_cast<uint32_t>(static_cast<int64_t>(lua_tonumber(L, 2))));
	lua_pushboolean(L, true);
	return 1;
}

int32_t LuaInterface::luaGetGuildHouse(lua_State* L)
{
	const uint32_t guildId = static_cast<uint32_t>(popNumber(L));
	House* house = guildId ? Houses::getInstance()->getHouseByGuildId(guildId) : nullptr;
	if (house)
		lua_pushinteger(L, house->getId());
	else
		lua_pushboolean(L, false);
	return 1;
}

int32_t LuaInterface::luaDoPlayerAddGuildInvitation(lua_State* L)
{
	const uint32_t guildId = static_cast<uint32_t>(popNumber(L));
	const uint32_t uid = static_cast<uint32_t>(popNumber(L));
	ScriptEnviroment* env = getEnv();
	Player* player = env ? env->getPlayerByUID(uid) : nullptr;
	if (!player || player->isRemoved() || !guildId || player->isGuildInvited(guildId))
	{
		errorEx("luaDoPlayerAddGuildInvitation: player or guild unavailable, or invitation already exists");
		lua_pushboolean(L, false);
		return 1;
	}

	player->invitationsList.push_back(guildId);
	lua_pushboolean(L, true);
	return 1;
}

int32_t LuaInterface::luaDoPlayerRemoveGuildInvitation(lua_State* L)
{
	const uint32_t guildId = static_cast<uint32_t>(popNumber(L));
	const uint32_t uid = static_cast<uint32_t>(popNumber(L));
	ScriptEnviroment* env = getEnv();
	Player* player = env ? env->getPlayerByUID(uid) : nullptr;
	if (!player || player->isRemoved() || !guildId)
	{
		errorEx("luaDoPlayerRemoveGuildInvitation: player or guild unavailable");
		lua_pushboolean(L, false);
		return 1;
	}

	player->invitationsList.remove(guildId);
	lua_pushboolean(L, true);
	return 1;
}

int32_t LuaInterface::luaDoPlayerDeleteGuildChannel(lua_State* L)
{
	const uint32_t uid = static_cast<uint32_t>(popNumber(L));
	ScriptEnviroment* env = getEnv();
	Player* player = env ? env->getPlayerByUID(uid) : nullptr;
	if (!player || player->isRemoved() || !player->getGuildId())
	{
		errorEx("luaDoPlayerDeleteGuildChannel: player or guild unavailable");
		lua_pushboolean(L, false);
		return 1;
	}

	if (g_chat.getChannel(player, CHANNEL_GUILD) && !g_chat.deleteChannel(player, CHANNEL_GUILD))
	{
		errorEx("luaDoPlayerDeleteGuildChannel: could not delete guild channel");
		lua_pushboolean(L, false);
		return 1;
	}

	lua_pushboolean(L, true);
	return 1;
}

int32_t LuaInterface::luaDoScheduleGameState(lua_State* L)
{
	const uint32_t id = static_cast<uint32_t>(popNumber(L));
	if (id < GAMESTATE_FIRST || id > GAMESTATE_LAST)
	{
		errorEx("luaDoScheduleGameState: invalid game state");
		lua_pushboolean(L, false);
		return 1;
	}

	auto setGameState = [id]()
	{
		g_game.setGameState(static_cast<GameState_t>(id));
	};
	g_dispatcher.addTask(createTask(std::move(setGameState)), true);
	lua_pushboolean(L, true);
	return 1;
}

int32_t LuaInterface::luaDoPlayerSetGuildLevel(lua_State* L)
{
	// doPlayerSetGuildLevel(cid, level[, rank])
	uint32_t rank = 0;
	if (lua_gettop(L) > 2)
	{
		rank = static_cast<uint32_t>(popNumber(L));
	}

	const GuildLevel_t level = static_cast<GuildLevel_t>(popNumber(L));
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoPlayerSetGuildLevel: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	const uint32_t uid = static_cast<uint32_t>(popNumber(L));
	Player* player = env->getPlayerByUID(uid);
	if (player)
	{
		lua_pushboolean(L, player->setGuildLevel(level, rank));
	}
	else
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaDoPlayerSetGuildNick(lua_State* L)
{
	// doPlayerSetGuildNick(cid, nick)
	const std::string nick = popString(L);

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoPlayerSetGuildNick: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	const uint32_t uid = static_cast<uint32_t>(popNumber(L));
	Player* player = env->getPlayerByUID(uid);
	if (player)
	{
		player->setGuildNick(nick);
		lua_pushboolean(L, true);
	}
	else
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaDoPlayerSetGhostMode(lua_State* L)
{
	// doPlayerSetGhostMode(cid, enabled)
	if (lua_gettop(L) != 2 || !lua_isboolean(L, -1))
	{
		errorEx("luaDoPlayerSetGhostMode: expected a player and a boolean state");
		lua_pushboolean(L, false);
		return 1;
	}

	const bool enabled = popBoolean(L);
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoPlayerSetGhostMode: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Player* player = env->getPlayerByUID(static_cast<uint32_t>(popNumber(L)));
	if (!player)
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	lua_pushboolean(L, g_game.setPlayerGhostMode(player, enabled));
	return 1;
}

int32_t LuaInterface::luaGetGuildId(lua_State* L)
{
	// getGuildId(guildName)
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetGuildId: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	uint32_t guildId = 0;
	if (IOGuild::getInstance()->getGuildId(guildId, popString(L)))
	{
		lua_pushinteger(L, guildId);
	}
	else
	{
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaGetGuildMotd(lua_State* L)
{
	// getGuildMotd(guildId)
	const uint32_t guildId = static_cast<uint32_t>(popNumber(L));
	if (IOGuild::getInstance()->guildExists(guildId))
	{
		lua_pushstring(L, IOGuild::getInstance()->getMotd(guildId).c_str());
	}
	else
	{
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaIsPlayerInGuildWar(lua_State* L)
{
	const uint32_t uid = static_cast<uint32_t>(popNumber(L));
	ScriptEnviroment* env = getEnv();
	Player* player = env ? env->getPlayerByUID(uid) : nullptr;
	if (!player || player->isRemoved())
	{
		errorEx("luaIsPlayerInGuildWar: player unavailable");
		lua_pushnil(L);
		return 1;
	}

	lua_pushboolean(L, player->hasEnemy());
	return 1;
}

int32_t LuaInterface::luaDoMoveCreature(lua_State* L)
{
	// doMoveCreature(cid, direction[, flag = FLAG_NOLIMIT])
	uint32_t flags = FLAG_NOLIMIT;
	if (lua_gettop(L) > 2)
	{
		flags = static_cast<uint32_t>(popNumber(L));
	}

	const int32_t direction = static_cast<int32_t>(popNumber(L));
	if (direction < NORTH || direction > NORTHEAST)
	{
		lua_pushboolean(L, false);
		return 1;
	}

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoMoveCreature: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Creature* creature = env->getCreatureByUID(static_cast<uint32_t>(popNumber(L)));
	if (creature)
	{
		lua_pushinteger(L, g_game.internalMoveCreature(creature, static_cast<Direction>(direction), flags));
	}
	else
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaDoSteerCreature(lua_State* L)
{
	// doSteerCreature(cid, position[, maxNodes])
	uint16_t maxNodes = 100;
	if (lua_gettop(L) > 2)
	{
		maxNodes = static_cast<uint16_t>(popNumber(L));
	}

	PositionEx pos;
	popPosition(L, pos);

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoSteerCreature: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Creature* creature = env->getCreatureByUID(static_cast<uint32_t>(popNumber(L)));
	if (creature)
	{
		lua_pushboolean(L, g_game.steerCreature(creature, pos, maxNodes));
	}
	else
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaIsCreature(lua_State* L)
{
	// isCreature(cid)
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaIsCreature: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	lua_pushboolean(L, env->getCreatureByUID(static_cast<uint32_t>(popNumber(L))) != nullptr);
	return 1;
}

int32_t LuaInterface::luaIsMovable(lua_State* L)
{
	// isMovable(uid)
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaIsMovable: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Thing* thing = env->getThingByUID(static_cast<uint32_t>(popNumber(L)));
	lua_pushboolean(L, (thing && thing->isPushable()));
	return 1;
}

int32_t LuaInterface::luaGetCreatureByName(lua_State* L)
{
	// getCreatureByName(name)
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetCreatureByName: script environment not available");
		lua_pushnil(L);
		return 1;
	}

	const std::string name = popString(L);
	if (Creature* creature = g_game.getCreatureByName(name))
	{
		lua_pushinteger(L, env->addThing(creature));
	}
	else
	{
		lua_pushnil(L);
	}
	return 1;
}

int32_t LuaInterface::luaGetPlayerByName(lua_State* L)
{
	// getPlayerByName(name)
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetPlayerByName: script environment not available");
		lua_pushnil(L);
		return 1;
	}

	const std::string name = popString(L);
	if (Player* player = g_game.getPlayerByName(name))
	{
		lua_pushinteger(L, env->addThing(player));
	}
	else
	{
		lua_pushnil(L);
	}
	return 1;
}

int32_t LuaInterface::luaGetPlayerByGUID(lua_State* L)
{
	// getPlayerByGUID(guid)
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetPlayerByGUID: script environment not available");
		lua_pushnil(L);
		return 1;
	}

	const uint32_t guid = static_cast<uint32_t>(popNumber(L));
	if (Player* player = g_game.getPlayerByGuid(guid))
	{
		lua_pushinteger(L, env->addThing(player));
	}
	else
	{
		lua_pushnil(L);
	}
	return 1;
}

int32_t LuaInterface::luaGetPlayerByNameWildcard(lua_State* L)
{
	// getPlayerByNameWildcard(name~[, ret = false])
	Player* player = nullptr;
	bool pushValue = false;
	if (lua_gettop(L) > 1)
	{
		pushValue = popBoolean(L);
	}

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetPlayerByNameWildcard: script environment not available");
		lua_pushnil(L);
		return 1;
	}

	ReturnValue ret = g_game.getPlayerByNameWildcard(popString(L), player);
	if (ret == RET_NOERROR)
	{
		lua_pushinteger(L, env->addThing(player));
	}
	else if (pushValue)
	{
		lua_pushinteger(L, ret);
	}
	else
	{
		lua_pushnil(L);
	}
	return 1;
}

int32_t LuaInterface::luaGetPlayerGUIDByName(lua_State* L)
{
	// getPlayerGUIDByName(name[, multiworld = false])
	bool multiworld = false;
	if (lua_gettop(L) > 1)
	{
		multiworld = popBoolean(L);
	}

	std::string name = popString(L); // variable no-const
	uint32_t guid;
	if (Player* player = g_game.getPlayerByName(name))
	{
		lua_pushinteger(L, player->getGUID());
	}
	else if (IOLoginData::getInstance()->getGuidByName(guid, name, multiworld))
	{
		lua_pushinteger(L, guid);
	}
	else
	{
		lua_pushnil(L);
	}
	return 1;
}

int32_t LuaInterface::luaGetPlayerNameByGUID(lua_State* L)
{
	// getPlayerNameByGUID(guid[, multiworld = false])
	bool multiworld = false;
	if (lua_gettop(L) > 1)
	{
		multiworld = popBoolean(L);
	}

	uint32_t guid = static_cast<uint32_t>(popNumber(L));
	std::string name;
	if (!IOLoginData::getInstance()->getNameByGuid(guid, name, multiworld))
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushnil(L);
		return 1;
	}

	lua_pushstring(L, name.c_str());
	return 1;
}

int32_t LuaInterface::luaDoPlayerChangeName(lua_State* L)
{
	// doPlayerChangeName(guid, oldName, newName)
	const std::string newName = popString(L);
	const std::string oldName = popString(L);
	const uint32_t guid = static_cast<uint32_t>(popNumber(L));

	if (IOLoginData::getInstance()->changeName(guid, newName, oldName))
	{
		if (House* house = Houses::getInstance()->getHouseByPlayerId(guid))
		{
			house->updateDoorDescription(newName);
		}

		lua_pushboolean(L, true);
	}
	else
	{
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaGetPlayersByAccountId(lua_State* L)
{
	// getPlayersByAccountId(accId)
	const uint32_t accId = static_cast<uint32_t>(popNumber(L));
	PlayerVector players = g_game.getPlayersByAccount(accId);

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetPlayersByAccountId: script environment not available");
		lua_newtable(L);
		return 1;
	}

	lua_newtable(L);
	uint32_t i = 1;
	for (auto it = players.begin(); it != players.end(); ++it, ++i)
	{
		lua_pushinteger(L, i);
		lua_pushinteger(L, env->addThing(*it));
		pushTable(L);
	}
	return 1;
}

int32_t LuaInterface::luaGetIpByName(lua_State* L)
{
	// getIpByName(name)
	std::string name = popString(L);
	if (Player* player = g_game.getPlayerByName(name))
	{
		lua_pushinteger(L, player->getIP());
	}
	else if (IOLoginData::getInstance()->playerExists(name))
	{
		lua_pushinteger(L, IOLoginData::getInstance()->getLastIPByName(name));
	}
	else
	{
		lua_pushnil(L);
	}
	return 1;
}

int32_t LuaInterface::luaGetPlayersByIp(lua_State* L)
{
	// getPlayersByIp(ip[, mask])
	uint32_t mask = 0xFFFFFFFF;
	if (lua_gettop(L) > 1)
	{
		mask = static_cast<uint32_t>(popNumber(L));
	}

	const uint32_t ip = static_cast<uint32_t>(popNumber(L));
	PlayerVector players = g_game.getPlayersByIP(ip, mask);

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetPlayersByIp: script environment not available");
		lua_newtable(L);
		return 1;
	}

	lua_newtable(L);
	uint32_t i = 1;
	for (auto it = players.begin(); it != players.end(); ++it, ++i)
	{
		lua_pushinteger(L, i);
		lua_pushinteger(L, env->addThing(*it));
		pushTable(L);
	}
	return 1;
}

int32_t LuaInterface::luaGetAccountIdByName(lua_State* L)
{
	// getAccountIdByName(name)
	const std::string name = popString(L);

	if (Player* player = g_game.getPlayerByName(name))
	{
		lua_pushinteger(L, player->getAccount());
	}
	else
	{
		lua_pushinteger(L, IOLoginData::getInstance()->getAccountIdByName(name));
	}
	return 1;
}

int32_t LuaInterface::luaGetAccountByName(lua_State* L)
{
	// getAccountByName(name)
	const std::string name = popString(L);

	if (Player* player = g_game.getPlayerByName(name))
	{
		lua_pushstring(L, player->getAccountName().c_str());
	}
	else
	{
		std::string tmp;
		IOLoginData::getInstance()->getAccountName(IOLoginData::getInstance()->getAccountIdByName(name), tmp);
		lua_pushstring(L, tmp.c_str());
	}
	return 1;
}

int32_t LuaInterface::luaGetAccountIdByAccount(lua_State* L)
{
	// getAccountIdByAccount(accName)
	uint32_t value = 0;
	IOLoginData::getInstance()->getAccountId(popString(L), value);
	lua_pushinteger(L, static_cast<lua_Integer>(value));
	return 1;
}

int32_t LuaInterface::luaGetAccountByAccountId(lua_State* L)
{
	// getAccountByAccountId(accId)
	std::string value;
	IOLoginData::getInstance()->getAccountName(static_cast<uint32_t>(popNumber(L)), value);
	lua_pushstring(L, value.c_str());
	return 1;
}

int32_t LuaInterface::luaGetAccountFlagValue(lua_State* L)
{
	// getAccountFlagValue(name/id)
	const PlayerFlags flag = static_cast<PlayerFlags>(popNumber(L));
	if (lua_isnumber(L, -1))
	{
		const uint32_t id = static_cast<uint32_t>(popNumber(L));
		lua_pushboolean(L, IOLoginData::getInstance()->hasFlag(id, flag));
	}
	else
	{
		const std::string name = popString(L);
		lua_pushboolean(L, IOLoginData::getInstance()->hasFlag(flag, name));
	}
	return 1;
}

int32_t LuaInterface::luaGetAccountCustomFlagValue(lua_State* L)
{
	// getAccountCustomFlagValue(name/id)
	const PlayerCustomFlags flag = static_cast<PlayerCustomFlags>(popNumber(L));
	if (lua_isnumber(L, -1))
	{
		const uint32_t id = static_cast<uint32_t>(popNumber(L));
		lua_pushboolean(L, IOLoginData::getInstance()->hasCustomFlag(id, flag));
	}
	else
	{
		const std::string name = popString(L);
		lua_pushboolean(L, IOLoginData::getInstance()->hasCustomFlag(flag, name));
	}
	return 1;
}

int32_t LuaInterface::luaRegisterCreatureEvent(lua_State* L)
{
	// registerCreatureEvent(cid, name)
	const std::string name = popString(L);

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaRegisterCreatureEvent: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Creature* creature = env->getCreatureByUID(static_cast<uint32_t>(popNumber(L)));
	if (creature)
	{
		lua_pushboolean(L, creature->registerCreatureEvent(name));
	}
	else
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaUnregisterCreatureEvent(lua_State* L)
{
	// unregisterCreatureEvent(cid, name)
	const std::string name = popString(L);

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaUnregisterCreatureEvent: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Creature* creature = env->getCreatureByUID(static_cast<uint32_t>(popNumber(L)));
	if (creature)
	{
		lua_pushboolean(L, creature->unregisterCreatureEvent(name));
	}
	else
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaUnregisterCreatureEventType(lua_State* L)
{
	// unregisterCreatureEventType(cid, type)
	std::string type = popString(L);

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaUnregisterCreatureEventType: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Creature* creature = env->getCreatureByUID(static_cast<uint32_t>(popNumber(L)));
	if (creature)
	{
		CreatureEventType_t _type = g_creatureEvents->getType(type);
		if (_type != CREATURE_EVENT_NONE)
		{
			creature->unregisterCreatureEvent(_type);
			lua_pushboolean(L, true);
		}
		else
		{
			errorEx("Invalid event type");
			lua_pushboolean(L, false);
		}
	}
	else
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaGetContainerSize(lua_State* L)
{
	// getContainerSize(uid)
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetContainerSize: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Container* container = env->getContainerByUID(static_cast<uint32_t>(popNumber(L)));
	if (container)
	{
		lua_pushinteger(L, container->size());
	}
	else
	{
		errorEx(getError(LUA_ERROR_CONTAINER_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaGetContainerCap(lua_State* L)
{
	// getContainerCap(uid)
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetContainerCap: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Container* container = env->getContainerByUID(static_cast<uint32_t>(popNumber(L)));
	if (container)
	{
		lua_pushinteger(L, container->capacity());
	}
	else
	{
		errorEx(getError(LUA_ERROR_CONTAINER_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaGetContainerItem(lua_State* L)
{
	// getContainerItem(uid, slot)
	const uint32_t slot = static_cast<uint32_t>(popNumber(L));
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetContainerItem: script environment not available");
		pushThing(L, nullptr, 0);
		return 1;
	}

	Container* container = env->getContainerByUID(static_cast<uint32_t>(popNumber(L)));
	if (container)
	{
		if (Item* item = container->getItem(slot))
		{
			pushThing(L, item, env->addThing(item));
		}
		else
		{
			pushThing(L, nullptr, 0);
		}
	}
	else
	{
		errorEx(getError(LUA_ERROR_CONTAINER_NOT_FOUND));
		pushThing(L, nullptr, 0);
	}
	return 1;
}

int32_t LuaInterface::luaDoAddContainerItemEx(lua_State* L)
{
	// doAddContainerItemEx(uid, virtuid)
	const uint32_t virtuid = static_cast<uint32_t>(popNumber(L));
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoAddContainerItemEx: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	const uint32_t containerUid = static_cast<uint32_t>(popNumber(L));
	Container* container = env->getContainerByUID(containerUid);
	if (!container)
	{
		errorEx(getError(LUA_ERROR_CONTAINER_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	Item* item = env->getItemByUID(virtuid);
	if (!item)
	{
		errorEx(getError(LUA_ERROR_ITEM_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	if (item->getParent() != VirtualCylinder::virtualCylinder)
	{
		lua_pushboolean(L, false);
		return 1;
	}

	ReturnValue ret = g_game.internalAddItem(nullptr, container, item, INDEX_WHEREEVER, 0);
	if (ret == RET_NOERROR)
	{
		env->removeTempItem(env, item);
	}

	lua_pushinteger(L, ret);
	return 1;
}

int32_t LuaInterface::luaDoMoveItemToContainer(lua_State* L)
{
	// doMoveItemToContainer(itemuid, containeruid)
	const uint32_t containerUid = static_cast<uint32_t>(popNumber(L));
	const uint32_t itemUid = static_cast<uint32_t>(popNumber(L));

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		lua_pushinteger(L, RET_NOTPOSSIBLE);
		return 1;
	}

	Item* item = env->getItemByUID(itemUid);
	Container* container = env->getContainerByUID(containerUid);
	if (!item || !container || !item->getParent())
	{
		lua_pushinteger(L, RET_NOTPOSSIBLE);
		return 1;
	}

	const ReturnValue ret =
		g_game.internalMoveItem(nullptr, item->getParent(), container, INDEX_WHEREEVER, item, item->getItemCount(), nullptr, FLAG_NOLIMIT);
	lua_pushinteger(L, ret);
	return 1;
}

int32_t LuaInterface::luaDoCreateNestedBackpack(lua_State* L)
{
	// doCreateNestedBackpack(containeruid, itemuid, backpackid)
	const uint16_t backpackId = static_cast<uint16_t>(popNumber(L));
	const uint32_t itemUid = static_cast<uint32_t>(popNumber(L));
	const uint32_t containerUid = static_cast<uint32_t>(popNumber(L));

	ScriptEnviroment* env = getEnv();
	Container* container = env ? env->getContainerByUID(containerUid) : nullptr;
	Item* displaced = env ? env->getItemByUID(itemUid) : nullptr;
	if (!container || !displaced || !displaced->getParent())
	{
		lua_pushinteger(L, 0);
		lua_pushinteger(L, RET_NOTPOSSIBLE);
		return 2;
	}

	Item* backpack = Item::CreateItem(backpackId, 1);
	if (!backpack)
	{
		lua_pushinteger(L, 0);
		lua_pushinteger(L, RET_NOTPOSSIBLE);
		return 2;
	}
	if (!backpack->getContainer() || backpack->isStackable())
	{
		delete backpack;
		errorEx("doCreateNestedBackpack: item is not a non-stackable container");
		lua_pushinteger(L, 0);
		lua_pushinteger(L, RET_NOTPOSSIBLE);
		return 2;
	}

	ReturnValue ret = g_game.internalAddItem(nullptr, container, backpack, INDEX_WHEREEVER, FLAG_NOLIMIT);
	if (ret != RET_NOERROR)
	{
		delete backpack;
		lua_pushinteger(L, 0);
		lua_pushinteger(L, ret);
		return 2;
	}

	ret = g_game.internalMoveItem(nullptr, displaced->getParent(), backpack->getContainer(), INDEX_WHEREEVER, displaced,
		displaced->getItemCount(), nullptr, FLAG_NOLIMIT);
	if (ret != RET_NOERROR)
	{
		g_game.internalRemoveItem(nullptr, backpack);
		lua_pushinteger(L, 0);
		lua_pushinteger(L, ret);
		return 2;
	}

	lua_pushinteger(L, env->addThing(backpack));
	lua_pushinteger(L, RET_NOERROR);
	return 2;
}

int32_t LuaInterface::luaDoAddContainerItem(lua_State* L)
{
	// doAddContainerItem(uid, itemid[, count/subType = 1])
	uint32_t count = 1;
	if (lua_gettop(L) > 2)
	{
		if (!luaItemCreationCountValid(L, -1))
		{
			errorEx("doAddContainerItem: invalid item count");
			lua_pushboolean(L, false);
			return 1;
		}
		count = static_cast<uint32_t>(popNumber(L));
	}

	if (!luaTruncatedNumberInRange(L, -1, 1, std::numeric_limits<uint16_t>::max()))
	{
		errorEx("doAddContainerItem: invalid item id");
		lua_pushboolean(L, false);
		return 1;
	}
	const uint16_t itemId = static_cast<uint16_t>(popNumber(L));
	if (!luaTruncatedNumberInRange(L, -1, 0, std::numeric_limits<uint32_t>::max()))
	{
		errorEx("doAddContainerItem: invalid container uid");
		lua_pushboolean(L, false);
		return 1;
	}
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoAddContainerItem: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Container* container = env->getContainerByUID(static_cast<uint32_t>(popNumber(L)));
	if (!container)
	{
		errorEx(getError(LUA_ERROR_CONTAINER_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	const ItemType& it = Item::items[itemId];
	count = clampItemCharges(it, count);
	int32_t itemCount = 1;
	int32_t subType = 1;
	if (it.hasSubType())
	{
		if (it.stackable)
		{
			// ensure floating point division to avoid integer truncation
			itemCount = static_cast<int32_t>(std::ceil(static_cast<double>(count) / 100.0));
		}

		subType = static_cast<int32_t>(count);
	}
	else
	{
		itemCount = static_cast<int32_t>(std::max<uint32_t>(1, count));
	}

	if (!it.stackable && it.hasSubType() && subType > std::numeric_limits<uint16_t>::max())
	{
		errorEx("doAddContainerItem: item subtype exceeds its supported range");
		lua_pushboolean(L, false);
		return 1;
	}
	if (!lua_checkstack(L, itemCount))
	{
		errorEx("doAddContainerItem: too many item results for the Lua stack");
		lua_pushboolean(L, false);
		return 1;
	}
	uint32_t ret = 0;
	Item* newItem = nullptr;
	while (itemCount > 0)
	{
		int32_t stackCount = it.stackable ? std::min(100, subType) : (it.hasSubType() ? subType : 1);
		newItem = Item::CreateItem(itemId, stackCount);
		if (!newItem)
		{
			errorEx(getError(LUA_ERROR_ITEM_NOT_FOUND));
			lua_pushboolean(L, false);
			return 1;
		}

		if (it.stackable)
		{
			subType -= stackCount;
		}

		uint32_t dummy = 0;
		Item* stackItem = nullptr;
		if (g_game.internalAddItem(nullptr, container, newItem, INDEX_WHEREEVER, FLAG_NOLIMIT, false, dummy, &stackItem) != RET_NOERROR)
		{
			delete newItem;
			lua_pushboolean(L, false);
			return ++ret;
		}

		++ret;
		if (newItem->getParent())
		{
			lua_pushinteger(L, env->addThing(newItem));
		}
		else if (stackItem)
		{
			lua_pushinteger(L, env->addThing(stackItem));
		}
		else
		{
			lua_pushnil(L); // stackable item stacked with existing object, newItem released
		}

		--itemCount;
	}

	if (ret)
	{
		return static_cast<int32_t>(ret);
	}

	lua_pushnil(L);
	return 1;
}

int32_t LuaInterface::luaGetOutfitIdByLooktype(lua_State* L)
{
	// getOutfitIdByLooktype(looktype)
	const uint32_t lookType = static_cast<uint32_t>(popNumber(L));
	lua_pushinteger(L, Outfits::getInstance()->getOutfitId(lookType));
	return 1;
}

int32_t LuaInterface::luaGetOutfitNameByLooktype(lua_State* L)
{
	// getOutfitNameByLooktype(looktype)
	const uint32_t lookType = static_cast<uint32_t>(popNumber(L));
	Outfit outfit;
	if (Outfits::getInstance()->getOutfit(lookType, outfit))
		lua_pushstring(L, outfit.name.c_str());
	else
		lua_pushnil(L);
	return 1;
}

int32_t LuaInterface::luaHasOutfitAddonAttributes(lua_State* L)
{
	// hasOutfitAddonAttributes(looktype, addonMask[, vocationId = 0])
	uint32_t vocationId = 0;
	if (lua_gettop(L) >= 3)
		vocationId = static_cast<uint32_t>(popNumber(L));

	const uint16_t addons = static_cast<uint16_t>(popNumber(L));
	const uint32_t lookType = static_cast<uint32_t>(popNumber(L));

	lua_pushboolean(L, Outfits::hasLuaAddonAttributes(lookType, addons, vocationId));
	return 1;
}

int32_t LuaInterface::luaDoPlayerAddOutfit(lua_State* L)
{
	// doPlayerAddOutfit(cid, looktype, addon)
	const uint32_t addon = static_cast<uint32_t>(popNumber(L));
	const uint32_t lookType = static_cast<uint32_t>(popNumber(L));
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoPlayerAddOutfit: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Player* player = env->getPlayerByUID(static_cast<uint32_t>(popNumber(L)));
	if (!player)
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	Outfit outfit;
	if (Outfits::getInstance()->getOutfit(lookType, outfit))
	{
		lua_pushboolean(L, player->addOutfit(outfit.outfitId, addon));
		return 1;
	}

	lua_pushboolean(L, false);
	return 1;
}

int32_t LuaInterface::luaDoPlayerRemoveOutfit(lua_State* L)
{
	// doPlayerRemoveOutfit(cid, looktype[, addon = 0])
	uint32_t addon = 0xFF;
	if (lua_gettop(L) > 2)
	{
		addon = static_cast<uint32_t>(popNumber(L));
	}

	const uint32_t lookType = static_cast<uint32_t>(popNumber(L));
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoPlayerRemoveOutfit: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Player* player = env->getPlayerByUID(static_cast<uint32_t>(popNumber(L)));
	if (!player)
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	Outfit outfit;
	if (Outfits::getInstance()->getOutfit(lookType, outfit))
	{
		lua_pushboolean(L, player->removeOutfit(outfit.outfitId, addon));
		return 1;
	}

	lua_pushboolean(L, false);
	return 1;
}

int32_t LuaInterface::luaDoPlayerAddOutfitId(lua_State* L)
{
	// doPlayerAddOutfitId(cid, outfitId, addon)
	const uint32_t addon = static_cast<uint32_t>(popNumber(L));
	const uint32_t outfitId = static_cast<uint32_t>(popNumber(L));

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoPlayerAddOutfitId: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Player* player = env->getPlayerByUID(static_cast<uint32_t>(popNumber(L)));
	if (!player)
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	lua_pushboolean(L, player->addOutfit(outfitId, addon));
	return 1;
}

int32_t LuaInterface::luaDoPlayerRemoveOutfitId(lua_State* L)
{
	// doPlayerRemoveOutfitId(cid, outfitId[, addon = 0])
	uint32_t addon = 0xFF;
	if (lua_gettop(L) > 2)
	{
		addon = static_cast<uint32_t>(popNumber(L));
	}

	const uint32_t outfitId = static_cast<uint32_t>(popNumber(L));
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoPlayerRemoveOutfitId: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Player* player = env->getPlayerByUID(static_cast<uint32_t>(popNumber(L)));
	if (!player)
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	lua_pushboolean(L, player->removeOutfit(outfitId, addon));
	return 1;
}

int32_t LuaInterface::luaCanPlayerWearOutfit(lua_State* L)
{
	// canPlayerWearOutfit(cid, looktype[, addon = 0])
	uint32_t addon = 0;
	if (lua_gettop(L) > 2)
	{
		addon = static_cast<uint32_t>(popNumber(L));
	}

	const uint32_t lookType = static_cast<uint32_t>(popNumber(L));
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaCanPlayerWearOutfit: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Player* player = env->getPlayerByUID(static_cast<uint32_t>(popNumber(L)));
	if (!player)
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	Outfit outfit;
	if (Outfits::getInstance()->getOutfit(lookType, outfit))
	{
		lua_pushboolean(L, player->canWearOutfit(outfit.outfitId, addon));
		return 1;
	}

	lua_pushboolean(L, false);
	return 1;
}

int32_t LuaInterface::luaCanPlayerWearOutfitId(lua_State* L)
{
	// canPlayerWearOutfitId(cid, outfitId[, addon = 0])
	uint32_t addon = 0;
	if (lua_gettop(L) > 2)
	{
		addon = static_cast<uint32_t>(popNumber(L));
	}

	const uint32_t outfitId = static_cast<uint32_t>(popNumber(L));
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaCanPlayerWearOutfitId: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Player* player = env->getPlayerByUID(static_cast<uint32_t>(popNumber(L)));
	if (!player)
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	lua_pushboolean(L, player->canWearOutfit(outfitId, addon));
	return 1;
}

int32_t LuaInterface::luaDoCreatureChangeOutfit(lua_State* L)
{
	// doCreatureChangeOutfit(cid, outfit)
	Outfit_t outfit = popOutfit(L);
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoCreatureChangeOutfit: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Creature* creature = env->getCreatureByUID(static_cast<uint32_t>(popNumber(L)));
	if (!creature)
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	if (Player* player = creature->getPlayer())
	{
		if (!player->changeOutfit(outfit, false))
		{
			errorEx("doCreatureChangeOutfit: could not change player outfit");
			lua_pushboolean(L, false);
			return 1;
		}
	}
	else
	{
		creature->defaultOutfit = outfit;
	}

	if (!creature->hasCondition(CONDITION_OUTFIT, -1))
	{
		g_game.internalCreatureChangeOutfit(creature, outfit);
	}

	lua_pushboolean(L, true);
	return 1;
}

int32_t LuaInterface::luaDoPlayerPopupFYI(lua_State* L)
{
	// doPlayerPopupFYI(cid, message)
	std::string message = popString(L);

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoPlayerPopupFYI: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Player* player = env->getPlayerByUID(static_cast<uint32_t>(popNumber(L)));
	if (player)
	{
		player->sendFYIBox(message);
		lua_pushboolean(L, true);
	}
	else
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaDoPlayerSendTutorial(lua_State* L)
{
	// doPlayerSendTutorial(cid, id)
	if (!luaTruncatedNumberInRange(L, -1, 0, std::numeric_limits<uint8_t>::max()))
	{
		errorEx("doPlayerSendTutorial: invalid tutorial id");
		lua_pushboolean(L, false);
		return 1;
	}
	const uint8_t id = static_cast<uint8_t>(popNumber(L));

	if (!luaTruncatedNumberInRange(L, -1, 0, std::numeric_limits<uint32_t>::max()))
	{
		errorEx("doPlayerSendTutorial: invalid player uid");
		lua_pushboolean(L, false);
		return 1;
	}
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoPlayerSendTutorial: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Player* player = env->getPlayerByUID(static_cast<uint32_t>(popNumber(L)));
	if (!player)
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	player->sendTutorial(id);
	lua_pushboolean(L, true);
	return 1;
}

int32_t LuaInterface::luaDoPlayerSendMailByName(lua_State* L)
{
	// doPlayerSendMailByName(name, item[, town[, actor]])
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoPlayerSendMailByName: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	const int32_t params = lua_gettop(L);

	Creature* actor = nullptr;
	if (params > 2)
	{
		actor = env->getCreatureByUID(static_cast<uint32_t>(popNumber(L)));
	}

	Item* item = env->getItemByUID(static_cast<uint32_t>(popNumber(L)));
	if (!item)
	{
		errorEx(getError(LUA_ERROR_ITEM_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	if (item->getParent() != VirtualCylinder::virtualCylinder)
	{
		lua_pushboolean(L, false);
		return 1;
	}

	std::string receiver = popString(L);
	bool result = IOLoginData::getInstance()->playerMail(actor, receiver, item);
	if (result)
	{
		env->removeTempItem(env, item);
	}

	lua_pushboolean(L, result);
	return 1;
}

int32_t LuaInterface::luaDoPlayerAddMapMark(lua_State* L)
{
	// doPlayerAddMapMark(cid, pos, type[, description])
	std::string description;
	if (lua_gettop(L) > 3)
	{
		description = popString(L);
	}

	const MapMarks_t type = static_cast<MapMarks_t>(popNumber(L));
	PositionEx pos;
	popPosition(L, pos);

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoPlayerAddMapMark: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Player* player = env->getPlayerByUID(static_cast<uint32_t>(popNumber(L)));
	if (!player)
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	player->sendAddMarker(pos, type, description);
	lua_pushboolean(L, true);
	return 1;
}

int32_t LuaInterface::luaDoPlayerAddPremiumDays(lua_State* L)
{
	// doPlayerAddPremiumDays(cid, days)
	const int32_t days = static_cast<int32_t>(popNumber(L));

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoPlayerAddPremiumDays: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Player* player = env->getPlayerByUID(static_cast<uint32_t>(popNumber(L)));
	if (player)
	{
		player->addPremiumDays(days);
		lua_pushboolean(L, true);
	}
	else
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaGetCreatureLastPosition(lua_State* L)
{
	// getCreatureLastPosition(cid)
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetCreatureLastPosition: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Creature* creature = env->getCreatureByUID(static_cast<uint32_t>(popNumber(L)));
	if (creature)
	{
		pushPosition(L, creature->getLastPosition(), 0);
	}
	else
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaGetCreatureName(lua_State* L)
{
	// getCreatureName(cid)
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetCreatureName: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Creature* creature = env->getCreatureByUID(static_cast<uint32_t>(popNumber(L)));
	if (creature)
	{
		lua_pushstring(L, creature->getName().c_str());
	}
	else
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaUpdatePlayerStats(lua_State* L)
{
	// doUpdatePlayerStats(cid)
	if (lua_gettop(L) < 1)
	{
		errorEx("doUpdatePlayerStats: expected a player uid");
		lua_pushnil(L);
		return 1;
	}
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaUpdatePlayerStats: script environment not available");
		lua_pushnil(L);
		return 1;
	}

	if (!luaTruncatedNumberInRange(L, -1, 0, std::numeric_limits<uint32_t>::max()))
	{
		errorEx("doUpdatePlayerStats: invalid player uid");
		lua_pushnil(L);
		return 1;
	}
	Player* player = env->getPlayerByUID(static_cast<uint32_t>(popNumber(L)));
	if (player)
	{
		player->sendStats();
		lua_pushboolean(L, true);
		return 1;
	}

	errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
	lua_pushnil(L);
	return 1;
}

int32_t LuaInterface::luaGetPlayerResets(lua_State* L)
{
	// getPlayerResets(cid)
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetPlayerResets: script environment not available");
		lua_pushnil(L);
		return 1;
	}

	Player* player = env->getPlayerByUID(static_cast<uint32_t>(popNumber(L)));
	if (player)
	{
		lua_pushinteger(L, player->getReset());
		return 1;
	}

	errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
	lua_pushnil(L);
	return 1;
}

int32_t LuaInterface::luaSetPlayerResets(lua_State* L)
{
	// setPlayerResets(cid, value)
	const uint32_t value = static_cast<uint32_t>(popNumber(L));
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaSetPlayerResets: script environment not available");
		lua_pushnil(L);
		return 1;
	}

	Player* player = env->getPlayerByUID(static_cast<uint32_t>(popNumber(L)));
	if (player)
	{
		player->setReset(value);
		lua_pushboolean(L, true);
		return 1;
	}

	errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
	lua_pushnil(L);
	return 1;
}

int32_t LuaInterface::luaGetPlayerDamageMultiplier(lua_State* L)
{
	// getPlayerDamageMultiplier(cid)
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetPlayerDamageMultiplier: script environment not available");
		lua_pushnil(L);
		return 1;
	}

	Player* player = env->getPlayerByUID(static_cast<uint32_t>(popNumber(L)));
	if (player)
	{
		lua_pushnumber(L, player->getDamageMultiplier());
		return 1;
	}

	errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
	lua_pushnil(L);
	return 1;
}

int32_t LuaInterface::luaSetPlayerDamageMultiplier(lua_State* L)
{
	// setPlayerDamageMultiplier(cid, multiplier)
	const float multiplier = popFloatNumber(L);
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaSetPlayerDamageMultiplier: script environment not available");
		lua_pushnil(L);
		return 1;
	}

	Player* player = env->getPlayerByUID(static_cast<uint32_t>(popNumber(L)));
	if (player)
	{
		player->setDamageMultiplier(multiplier);
		lua_pushboolean(L, true);
		return 1;
	}

	errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
	lua_pushnil(L);
	return 1;
}

int32_t LuaInterface::luaGetCreatureNoMove(lua_State* L)
{
	// getCreatureNoMove(cid)
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetCreatureNoMove: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Creature* creature = env->getCreatureByUID(static_cast<uint32_t>(popNumber(L)));
	if (creature)
	{
		lua_pushboolean(L, creature->getNoMove());
	}
	else
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaGetCreatureGuildEmblem(lua_State* L)
{
	// getCreatureGuildEmblem(cid[, target])
	uint32_t tid = 0;
	if (lua_gettop(L) > 1)
	{
		tid = static_cast<uint32_t>(popNumber(L));
	}

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetCreatureGuildEmblem: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Creature* creature = env->getCreatureByUID(static_cast<uint32_t>(popNumber(L)));
	if (!creature)
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	if (!tid)
	{
		lua_pushinteger(L, creature->getEmblem());
	}
	else
	{
		Creature* target = env->getCreatureByUID(tid);
		if (target)
		{
			lua_pushinteger(L, creature->getGuildEmblem(target));
		}
		else
		{
			errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
			lua_pushboolean(L, false);
		}
	}
	return 1;
}

int32_t LuaInterface::luaDoCreatureSetGuildEmblem(lua_State* L)
{
	// doCreatureSetGuildEmblem(cid, emblem)
	const GuildEmblems_t emblem = static_cast<GuildEmblems_t>(popNumber(L));
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoCreatureSetGuildEmblem: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Creature* creature = env->getCreatureByUID(static_cast<uint32_t>(popNumber(L)));
	if (creature)
	{
		creature->setEmblem(emblem);
		g_game.updateCreatureEmblem(creature);
		lua_pushboolean(L, true);
	}
	else
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaGetCreaturePartyShield(lua_State* L)
{
	// getCreaturePartyShield(cid[, target])
	uint32_t tid = 0;
	if (lua_gettop(L) > 1)
	{
		tid = static_cast<uint32_t>(popNumber(L));
	}

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetCreaturePartyShield: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Creature* creature = env->getCreatureByUID(static_cast<uint32_t>(popNumber(L)));
	if (!creature)
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	if (!tid)
	{
		lua_pushinteger(L, creature->getShield());
	}
	else
	{
		Creature* target = env->getCreatureByUID(tid);
		if (target)
		{
			lua_pushinteger(L, creature->getPartyShield(target));
		}
		else
		{
			errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
			lua_pushboolean(L, false);
		}
	}
	return 1;
}

int32_t LuaInterface::luaDoCreatureSetPartyShield(lua_State* L)
{
	// doCreatureSetPartyShield(cid, shield)
	const PartyShields_t shield = static_cast<PartyShields_t>(popNumber(L));
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoCreatureSetPartyShield: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Creature* creature = env->getCreatureByUID(static_cast<uint32_t>(popNumber(L)));
	if (creature)
	{
		creature->setShield(shield);
		g_game.updateCreatureShield(creature);
		lua_pushboolean(L, true);
	}
	else
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaGetCreatureSkullType(lua_State* L)
{
	// getCreatureSkullType(cid[, target])
	uint32_t tid = 0;
	if (lua_gettop(L) > 1)
	{
		tid = static_cast<uint32_t>(popNumber(L));
	}

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetCreatureSkullType: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Creature* creature = env->getCreatureByUID(static_cast<uint32_t>(popNumber(L)));
	if (!creature)
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	if (!tid)
	{
		lua_pushinteger(L, creature->getSkull());
	}
	else
	{
		Creature* target = env->getCreatureByUID(tid);
		if (target)
		{
			lua_pushinteger(L, creature->getSkullType(target));
		}
		else
		{
			errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
			lua_pushboolean(L, false);
		}
	}
	return 1;
}

int32_t LuaInterface::luaDoCreatureSetLookDir(lua_State* L)
{
	// doCreatureSetLookDirection(cid, dir)
	const Direction dir = static_cast<Direction>(popNumber(L));
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoCreatureSetLookDir: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Creature* creature = env->getCreatureByUID(static_cast<uint32_t>(popNumber(L)));
	if (!creature)
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	if (dir < NORTH || dir > WEST)
	{
		lua_pushboolean(L, false);
		return 1;
	}

	g_game.internalCreatureTurn(creature, dir);
	lua_pushboolean(L, true);
	return 1;
}

int32_t LuaInterface::luaDoCreatureSetSkullType(lua_State* L)
{
	// doCreatureSetSkullType(cid, skull)
	const Skulls_t skull = static_cast<Skulls_t>(popNumber(L));
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoCreatureSetSkullType: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Creature* creature = env->getCreatureByUID(static_cast<uint32_t>(popNumber(L)));
	if (creature)
	{
		creature->setSkull(skull);
		g_game.updateCreatureSkull(creature);
		lua_pushboolean(L, true);
	}
	else
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaDoPlayerSetSkullEnd(lua_State* L)
{
	// doPlayerSetSkullEnd(cid, time, type)
	const Skulls_t skull = static_cast<Skulls_t>(popNumber(L));
	const int64_t rawTime = static_cast<int64_t>(popNumber(L));
	const time_t timeVal = static_cast<time_t>(std::max<int64_t>(0, rawTime));

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoPlayerSetSkullEnd: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Player* player = env->getPlayerByUID(static_cast<uint32_t>(popNumber(L)));
	if (player)
	{
		player->setSkullEnd(timeVal, false, skull);
		lua_pushboolean(L, true);
	}
	else
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaGetCreatureSpeed(lua_State* L)
{
	// getCreatureSpeed(cid)
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetCreatureSpeed: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Creature* creature = env->getCreatureByUID(static_cast<uint32_t>(popNumber(L)));
	if (creature)
	{
		lua_pushinteger(L, creature->getSpeed());
	}
	else
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaSetCreatureSpeed(lua_State* L)
{
	// setCreatureSpeed(cid, speed)
	if (!luaNonNegativeInt64(L, -1))
	{
		errorEx("setCreatureSpeed: expected a speed between 0 and 65535");
		lua_pushboolean(L, false);
		return 1;
	}
	const int64_t value = popNumber(L);
	if (value > 65535)
	{
		errorEx("setCreatureSpeed: expected a speed between 0 and 65535");
		lua_pushboolean(L, false);
		return 1;
	}
	const int32_t speed = static_cast<int32_t>(value);

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaSetCreatureSpeed: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Creature* creature = env->getCreatureByUID(static_cast<uint32_t>(popNumber(L)));
	if (creature)
	{
		g_game.setCreatureSpeed(creature, speed);
		lua_pushboolean(L, true);
	}
	else
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaSendProgressbar(lua_State* L)
{
	// sendPlayerProgressBar(cid, duration, leftToRight)
	const uint32_t params = lua_gettop(L);
	uint32_t duration = 2;
	bool leftToRight = true;

	if (params > 2)
	{
		leftToRight = popBoolean(L);
	}

	if (params > 1)
	{
		duration = static_cast<uint32_t>(popNumber(L));
	}

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaSendProgressbar: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Creature* creature = env->getCreatureByUID(static_cast<uint32_t>(popNumber(L)));
	if (creature)
	{
		g_game.startProgressbar(creature, duration, leftToRight);
		lua_pushboolean(L, true);
	}
	else
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaGetCreatureBaseSpeed(lua_State* L)
{
	// getCreatureBaseSpeed(cid)
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetCreatureBaseSpeed: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Creature* creature = env->getCreatureByUID(static_cast<uint32_t>(popNumber(L)));
	if (creature)
	{
		lua_pushinteger(L, creature->getBaseSpeed());
	}
	else
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaGetCreatureTarget(lua_State* L)
{
	// getCreatureTarget(cid)
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetCreatureTarget: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Creature* creature = env->getCreatureByUID(static_cast<uint32_t>(popNumber(L)));
	if (creature)
	{
		Creature* target = creature->getAttackedCreature();
		lua_pushinteger(L, target ? env->addThing(target) : 0);
	}
	else
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaIsSightClear(lua_State* L)
{
	// isSightClear(fromPos, toPos, floorCheck)
	PositionEx fromPos, toPos;
	bool floorCheck = popBoolean(L);

	popPosition(L, toPos);
	popPosition(L, fromPos);

	lua_pushboolean(L, g_game.isSightClear(fromPos, toPos, floorCheck));
	return 1;
}

int32_t LuaInterface::luaAddEvent(lua_State* L)
{
	// addEvent(callback, delay, ...)
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaAddEvent: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	LuaInterface* interface = env->getInterface();
	if (!interface)
	{
		errorEx("No valid script interface!");
		lua_pushboolean(L, false);
		return 1;
	}

	const int32_t parameters = lua_gettop(L);
	if (parameters < 2)
	{
		errorEx("addEvent requires at least a callback and a delay");
		lua_pushboolean(L, false);
		return 1;
	}

	// first parameter (callback) is at stack index 1; using negative index -parameters points to it as well
	if (!lua_isfunction(L, -parameters))
	{
		errorEx("Callback parameter should be a function");
		lua_pushboolean(L, false);
		return 1;
	}

	// collect parameters (references) for later use
	std::list<int32_t> params;
	for (int32_t i = 0; i < parameters - 2; ++i)
	{ // -2 because addEvent needs at least two parameters (callback + delay)
		params.push_back(luaL_ref(L, LUA_REGISTRYINDEX));
	}

	LuaTimerEvent event;
	// popNumber(L) here reads the delay (last popped argument)
	const int64_t rawDelay = static_cast<int64_t>(popNumber(L));
	const int64_t delay = std::max<int64_t>(SCHEDULER_MINTICKS, rawDelay);

	uint32_t timerId = ++interface->m_lastTimer;
	if (!interface->m_timerLifetime)
		interface->m_timerLifetime = std::make_shared<uint8_t>(0);

	auto executeTimer = [interface, weak = std::weak_ptr<uint8_t>(interface->m_timerLifetime), timerId]()
	{
		if (!weak.expired())
			interface->executeTimer(timerId);
	};
	event.eventId = g_scheduler.addEvent(createSchedulerTask(delay, std::move(executeTimer)));

	event.parameters = params;
	event.function = luaL_ref(L, LUA_REGISTRYINDEX); // reference the callback function
	event.scriptId = env->getScriptId();
	event.npc = env->getNpc();
	if (event.npc)
		event.npcLifetime = event.npc->getLifetimeToken();

	if (!event.eventId)
	{
		for (auto parameter : event.parameters)
			luaL_unref(L, LUA_REGISTRYINDEX, parameter);

		luaL_unref(L, LUA_REGISTRYINDEX, event.function);
		errorEx("Unable to schedule timer event");
		lua_pushboolean(L, false);
		return 1;
	}

	interface->m_timerEvents[timerId] = event;
	lua_pushinteger(L, timerId);
	return 1;
}

int32_t LuaInterface::luaStopEvent(lua_State* L)
{
	// stopEvent(eventid)
	if (lua_gettop(L) < 1 || !luaTruncatedNumberInRange(L, -1, 0, std::numeric_limits<uint32_t>::max()))
	{
		errorEx("stopEvent: invalid event id");
		lua_pushboolean(L, false);
		return 1;
	}
	const uint32_t eventId = static_cast<uint32_t>(popNumber(L));
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaStopEvent: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	LuaInterface* interface = env->getInterface();
	if (!interface)
	{
		errorEx("No valid script interface!");
		lua_pushboolean(L, false);
		return 1;
	}

	auto it = interface->m_timerEvents.find(eventId);
	if (it != interface->m_timerEvents.end())
	{
		g_scheduler.stopEvent(it->second.eventId);
		for (auto lt : it->second.parameters)
		{
			luaL_unref(interface->m_luaState, LUA_REGISTRYINDEX, lt);
		}

		it->second.parameters.clear();
		luaL_unref(interface->m_luaState, LUA_REGISTRYINDEX, it->second.function);

		interface->m_timerEvents.erase(it);
		lua_pushboolean(L, true);
	}
	else
	{
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaHasCreatureCondition(lua_State* L)
{
	// hasCreatureCondition(cid, conditionType[, subId = 0[, conditionId = (both)]])
	int32_t conditionId = CONDITIONID_COMBAT;
	const uint32_t params = lua_gettop(L);
	uint32_t subId = 0;

	bool both = true;
	if (params > 3)
	{
		conditionId = static_cast<int32_t>(popNumber(L));
		both = false;
	}

	if (params > 2)
	{
		subId = static_cast<uint32_t>(popNumber(L));
	}

	const ConditionType_t conditionType = static_cast<ConditionType_t>(popNumber(L));
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaHasCreatureCondition: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Creature* creature = env->getCreatureByUID(static_cast<uint32_t>(popNumber(L)));
	if (!creature)
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	if (!both)
	{
		lua_pushboolean(L, creature->getCondition(conditionType, static_cast<ConditionId_t>(conditionId), subId) != nullptr);
	}
	else if (creature->getCondition(conditionType, CONDITIONID_DEFAULT, subId) != nullptr)
	{
		lua_pushboolean(L, true);
	}
	else
	{
		lua_pushboolean(L, creature->getCondition(conditionType, CONDITIONID_COMBAT, subId) != nullptr);
	}
	return 1;
}

int32_t LuaInterface::luaGetCreatureConditionInfo(lua_State* L)
{
	// getCreatureConditionInfo(cid, conditionType[, subId = 0[, conditionId = CONDITIONID_COMBAT]])
	int32_t conditionId = CONDITIONID_COMBAT;
	const uint32_t params = lua_gettop(L);
	uint32_t subId = 0;
	if (params > 3)
	{
		conditionId = static_cast<int32_t>(popNumber(L));
	}

	if (params > 2)
	{
		subId = static_cast<uint32_t>(popNumber(L));
	}

	const ConditionType_t conditionType = static_cast<ConditionType_t>(popNumber(L));
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetCreatureConditionInfo: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Creature* creature = env->getCreatureByUID(static_cast<uint32_t>(popNumber(L)));
	if (!creature)
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	if (Condition* condition = creature->getCondition(conditionType, static_cast<ConditionId_t>(conditionId), subId))
	{
		lua_newtable(L);
		setField(L, "icons", condition->getIcons());
		setField(L, "endTime", condition->getEndTime());
		setField(L, "ticks", condition->getTicks());
		setFieldBool(L, "persistent", condition->isPersistent());
		setField(L, "subId", condition->getSubId());
	}
	else
	{
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaGetPlayerBlessing(lua_State* L)
{
	// getPlayerBlessing(cid, blessing)
	if (lua_gettop(L) < 2 || !luaTruncatedNumberInRange(L, -2, 0, std::numeric_limits<uint32_t>::max()))
	{
		errorEx("getPlayerBlessing: invalid player uid");
		lua_pushboolean(L, false);
		return 1;
	}
	if (!luaIntegerInRange(L, -1, 1, 16))
	{
		errorEx("luaGetPlayerBlessing: blessing must be between 1 and 16");
		lua_pushboolean(L, false);
		return 1;
	}
	const int64_t blessingId = popNumber(L);
	const int16_t blessing = static_cast<int16_t>(blessingId - 1);

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetPlayerBlessing: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Player* player = env->getPlayerByUID(static_cast<uint32_t>(popNumber(L)));
	if (player)
	{
		lua_pushboolean(L, player->hasBlessing(blessing));
	}
	else
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaDoPlayerAddBlessing(lua_State* L)
{
	// doPlayerAddBlessing(cid, blessing)
	if (lua_gettop(L) < 2 || !luaTruncatedNumberInRange(L, -2, 0, std::numeric_limits<uint32_t>::max()))
	{
		errorEx("doPlayerAddBlessing: invalid player uid");
		lua_pushboolean(L, false);
		return 1;
	}
	if (!luaIntegerInRange(L, -1, 1, 16))
	{
		errorEx("luaDoPlayerAddBlessing: blessing must be between 1 and 16");
		lua_pushboolean(L, false);
		return 1;
	}
	const int64_t blessingId = popNumber(L);
	const int16_t blessing = static_cast<int16_t>(blessingId - 1);

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoPlayerAddBlessing: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Player* player = env->getPlayerByUID(static_cast<uint32_t>(popNumber(L)));
	if (player)
	{
		if (!player->hasBlessing(blessing))
		{
			player->addBlessing(1 << blessing);
			lua_pushboolean(L, true);
		}
		else
		{
			lua_pushboolean(L, false);
		}
	}
	else
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaGetPlayerPVPBlessing(lua_State* L)
{
	// getPlayerPVPBlessing(cid)
	if (lua_gettop(L) < 1 || !luaTruncatedNumberInRange(L, -1, 0, std::numeric_limits<uint32_t>::max()))
	{
		errorEx("getPlayerPVPBlessing: invalid player uid");
		lua_pushboolean(L, false);
		return 1;
	}
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetPlayerPVPBlessing: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Player* player = env->getPlayerByUID(static_cast<uint32_t>(popNumber(L)));
	if (player)
	{
		lua_pushboolean(L, player->hasPVPBlessing());
	}
	else
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaDoPlayerSetPVPBlessing(lua_State* L)
{
	// doPlayerSetPVPBlessing(cid[, value])
	if (lua_gettop(L) < 1)
	{
		errorEx("doPlayerSetPVPBlessing: expected a player uid");
		lua_pushboolean(L, false);
		return 1;
	}
	bool value = true;
	if (lua_gettop(L) > 1)
	{
		value = popBoolean(L);
	}

	if (!luaTruncatedNumberInRange(L, -1, 0, std::numeric_limits<uint32_t>::max()))
	{
		errorEx("doPlayerSetPVPBlessing: invalid player uid");
		lua_pushboolean(L, false);
		return 1;
	}
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoPlayerSetPVPBlessing: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Player* player = env->getPlayerByUID(static_cast<uint32_t>(popNumber(L)));
	if (player)
	{
		player->setPVPBlessing(value);
		lua_pushboolean(L, true);
	}
	else
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaDoPlayerSetPromotionLevel(lua_State* L)
{
	// doPlayerSetPromotionLevel(cid, level)
	if (lua_gettop(L) < 2 || !luaTruncatedNumberInRange(L, -1, 0, std::numeric_limits<uint32_t>::max()) ||
		!luaTruncatedNumberInRange(L, -2, 0, std::numeric_limits<uint32_t>::max()))
	{
		errorEx("doPlayerSetPromotionLevel: expected a valid player uid and promotion level");
		lua_pushboolean(L, false);
		return 1;
	}
	const uint32_t level = static_cast<uint32_t>(popNumber(L));

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoPlayerSetPromotionLevel: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Player* player = env->getPlayerByUID(static_cast<uint32_t>(popNumber(L)));
	if (player)
	{
		if (!player->setPromotionLevel(level) || player->getPromotionLevel() != level)
		{
			errorEx("doPlayerSetPromotionLevel: promotion could not be applied");
			lua_pushboolean(L, false);
			return 1;
		}
		lua_pushboolean(L, true);
	}
	else
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaDoPlayerSetGroupId(lua_State* L)
{
	// doPlayerSetGroupId(cid, groupId)
	const uint32_t groupId = static_cast<uint32_t>(popNumber(L));

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoPlayerSetGroupId: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Player* player = env->getPlayerByUID(static_cast<uint32_t>(popNumber(L)));
	if (player)
	{
		if (Group* group = Groups::getInstance()->getGroup(groupId))
		{
			player->setGroup(group);
			lua_pushboolean(L, true);
		}
		else
		{
			lua_pushboolean(L, false);
		}
	}
	else
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaDoPlayerSetGroupIdRaw(lua_State* L)
{
	if (lua_gettop(L) != 2 || !luaValidThingUid(L, 1) ||
		!luaIntegerInRange(L, 2, std::numeric_limits<int32_t>::min(), std::numeric_limits<int32_t>::max()))
	{
		errorEx("luaDoPlayerSetGroupIdRaw: expected a player uid and int32 group id");
		lua_pushboolean(L, false);
		return 1;
	}

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoPlayerSetGroupIdRaw: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Player* player = env->getPlayerByUID(static_cast<uint32_t>(lua_tonumber(L, 1)));
	if (!player)
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	player->setGroupId(static_cast<int32_t>(lua_tonumber(L, 2)));
	lua_pushboolean(L, true);
	return 1;
}

int32_t LuaInterface::luaGetCreatureMana(lua_State* L)
{
	// getCreatureMana(cid)
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetCreatureMana: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Creature* creature = env->getCreatureByUID(static_cast<uint32_t>(popNumber(L)));
	if (creature)
	{
		lua_pushinteger(L, creature->getMana());
	}
	else
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaGetCreatureMaxMana(lua_State* L)
{
	// getCreatureMaxMana(cid[, ignoreModifiers = false])
	bool ignoreModifiers = false;
	if (lua_gettop(L) > 1)
	{
		ignoreModifiers = popBoolean(L);
	}

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetCreatureMaxMana: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Creature* creature = env->getCreatureByUID(static_cast<uint32_t>(popNumber(L)));
	if (creature)
	{
		lua_pushinteger(L, (creature->getPlayer() && ignoreModifiers) ? creature->manaMax : creature->getMaxMana());
	}
	else
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaGetCreatureHealth(lua_State* L)
{
	// getCreatureHealth(cid)
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetCreatureHealth: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Creature* creature = env->getCreatureByUID(static_cast<uint32_t>(popNumber(L)));
	if (creature)
	{
		lua_pushinteger(L, creature->getHealth());
	}
	else
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaGetCreatureLookDirection(lua_State* L)
{
	// getCreatureLookDirection(cid)
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetCreatureLookDirection: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Creature* creature = env->getCreatureByUID(static_cast<uint32_t>(popNumber(L)));
	if (creature)
	{
		lua_pushinteger(L, creature->getDirection());
	}
	else
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaExistMonsterByName(lua_State* L)
{
	// existMonsterByName(name)
	// store string in non-const variable to avoid temporaries
	std::string name = popString(L);
	lua_pushboolean(L, g_game.existMonsterByName(name));
	return 1;
}

int32_t LuaInterface::luaGetCreatureMaxHealth(lua_State* L)
{
	// getCreatureMaxHealth(cid[, ignoreModifiers = false])
	bool ignoreModifiers = false;
	if (lua_gettop(L) > 1)
	{
		ignoreModifiers = popBoolean(L);
	}

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetCreatureMaxHealth: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Creature* creature = env->getCreatureByUID(static_cast<uint32_t>(popNumber(L)));
	if (creature)
	{
		lua_pushinteger(L, (creature->getPlayer() && ignoreModifiers) ? creature->healthMax : creature->getMaxHealth());
	}
	else
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaDoPlayerSetStamina(lua_State* L)
{
	// doPlayerSetStamina(cid, minutes)
	if (lua_gettop(L) < 2 || !luaTruncatedNumberInRange(L, -2, 0, std::numeric_limits<uint32_t>::max()) ||
		!luaTruncatedNumberInRange(L, -1, 0, std::numeric_limits<uint32_t>::max()))
	{
		errorEx("doPlayerSetStamina: expected a valid player uid and nonnegative minutes");
		lua_pushboolean(L, false);
		return 1;
	}
	const uint32_t minutes = static_cast<uint32_t>(popNumber(L));

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoPlayerSetStamina: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Player* player = env->getPlayerByUID(static_cast<uint32_t>(popNumber(L)));
	if (player)
	{
		player->setStaminaMinutes(minutes);
		player->sendStats();
		lua_pushboolean(L, true);
	}
	else
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaDoPlayerSetBalance(lua_State* L)
{
	// doPlayerSetBalance(cid, balance)
	if (lua_gettop(L) < 2 || !luaTruncatedNumberInRange(L, -2, 0, std::numeric_limits<uint32_t>::max()) ||
		!luaNonNegativeInt64(L, -1))
	{
		errorEx("doPlayerSetBalance: expected a valid player uid and balance");
		lua_pushboolean(L, false);
		return 1;
	}
	const uint64_t balance = static_cast<uint64_t>(popNumber(L));

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoPlayerSetBalance: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Player* player = env->getPlayerByUID(static_cast<uint32_t>(popNumber(L)));
	if (player)
	{
		player->balance = balance;
		lua_pushboolean(L, true);
	}
	else
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaDoPlayerSetPartner(lua_State* L)
{
	// doPlayerSetPartner(cid, guid)
	const uint32_t guid = static_cast<uint32_t>(popNumber(L));

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoPlayerSetPartner: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Player* player = env->getPlayerByUID(static_cast<uint32_t>(popNumber(L)));
	if (player)
	{
		player->marriage = guid;
		lua_pushboolean(L, true);
	}
	else
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaDoPlayerFollowCreature(lua_State* L)
{
	// doPlayerFollowCreature(cid, target)
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoPlayerFollowCreature: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Creature* creature = env->getCreatureByUID(static_cast<uint32_t>(popNumber(L)));
	if (!creature)
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	Player* player = env->getPlayerByUID(static_cast<uint32_t>(popNumber(L)));
	if (!player)
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	lua_pushboolean(L, g_game.playerFollowCreature(player->getID(), creature->getID()));
	return 1;
}

int32_t LuaInterface::luaGetPlayerParty(lua_State* L)
{
	// getPlayerParty(cid)
	const uint32_t cid = static_cast<uint32_t>(popNumber(L));

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetPlayerParty: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Player* player = env->getPlayerByUID(cid);
	if (player)
	{
		if (Party* party = player->getParty())
		{
			lua_pushinteger(L, env->addThing(party->getLeader()));
		}
		else
		{
			lua_pushnil(L);
		}
	}
	else
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaDoPlayerJoinParty(lua_State* L)
{
	// doPlayerJoinParty(cid, lid)
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoPlayerJoinParty: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Player* leader = env->getPlayerByUID(static_cast<uint32_t>(popNumber(L)));
	if (!leader)
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	Player* player = env->getPlayerByUID(static_cast<uint32_t>(popNumber(L)));
	if (!player)
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	g_game.playerJoinParty(player->getID(), leader->getID());
	lua_pushboolean(L, true);
	return 1;
}

int32_t LuaInterface::luaDoPlayerLeaveParty(lua_State* L)
{
	// doPlayerLeaveParty(cid[, forced = false])
	bool forced = false;
	if (lua_gettop(L) > 1)
	{
		forced = popBoolean(L);
	}

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoPlayerLeaveParty: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Player* player = env->getPlayerByUID(static_cast<uint32_t>(popNumber(L)));
	if (!player)
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	g_game.playerLeaveParty(player->getID(), forced);
	lua_pushboolean(L, true);
	return 1;
}

int32_t LuaInterface::luaIsPlayerUsingOtclient(lua_State* L)
{
	// isPlayerUsingOtclient(cid)
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaIsPlayerUsingOtclient: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Player* player = env->getPlayerByUID(static_cast<uint32_t>(popNumber(L)));
	if (player)
	{
		lua_pushboolean(L, player->isUsingOtclient());
		return 1;
	}

	lua_pushboolean(L, false);
	return 1;
}

int32_t LuaInterface::luaDoSendPlayerExtendedOpcode(lua_State* L)
{
	// doSendPlayerExtendedOpcode(cid, opcode, buffer)
	std::string buffer = popString(L);
	const int32_t opcode = static_cast<int32_t>(popNumber(L));

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoSendPlayerExtendedOpcode: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Player* player = env->getPlayerByUID(static_cast<uint32_t>(popNumber(L)));
	if (player)
	{
		player->sendExtendedOpcode(opcode, buffer);
		lua_pushboolean(L, true);
		return 1;
	}

	lua_pushboolean(L, false);
	return 1;
}

int32_t LuaInterface::luaGetPartyMembers(lua_State* L)
{
	// getPartyMembers(cid)
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetPartyMembers: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Player* player = env->getPlayerByUID(static_cast<uint32_t>(popNumber(L)));
	if (player)
	{
		if (Party* party = player->getParty())
		{
			PlayerVector list = party->getMembers();
			list.push_back(party->getLeader());

			lua_newtable(L);
			uint32_t i = 1;
			for (auto it = list.begin(); it != list.end(); ++it, ++i)
			{
				lua_pushinteger(L, i);
				lua_pushinteger(L, (*it)->getID());
				pushTable(L);
			}

			return 1;
		}
	}

	lua_pushboolean(L, false);
	return 1;
}

int32_t LuaInterface::luaGetVocationInfo(lua_State* L)
{
	// getVocationInfo(id)
	if (lua_gettop(L) < 1 || !luaTruncatedNumberInRange(L, -1, 0, std::numeric_limits<uint32_t>::max()))
	{
		errorEx("getVocationInfo: expected a valid vocation id");
		lua_pushboolean(L, false);
		return 1;
	}
	const uint32_t id = static_cast<uint32_t>(popNumber(L));
	Vocations* vocations = Vocations::getInstance();
	if (id != VOCATION_NONE && !vocations->hasVocation(id))
	{
		errorEx("getVocationInfo: vocation id is not configured");
		lua_pushboolean(L, false);
		return 1;
	}
	Vocation* voc = vocations->getVocation(id);

	lua_newtable(L);
	setField(L, "id", voc->getId());
	setField(L, "name", voc->getName().c_str());
	setField(L, "description", voc->getDescription().c_str());
	setField(L, "healthGain", voc->getGain(GAIN_HEALTH));
	setField(L, "healthGainTicks", voc->getGainTicks(GAIN_HEALTH));
	setField(L, "healthGainAmount", voc->getGainAmount(GAIN_HEALTH));
	setField(L, "manaGain", voc->getGain(GAIN_MANA));
	setField(L, "manaGainTicks", voc->getGainTicks(GAIN_MANA));
	setField(L, "manaGainAmount", voc->getGainAmount(GAIN_MANA));
	setField(L, "attackSpeed", voc->getAttackSpeed());
	setField(L, "baseSpeed", voc->getBaseSpeed());
	setField(L, "fromVocation", voc->getFromVocation());
	setField(L, "promotedVocation", vocations->getPromotedVocation(id));
	setField(L, "soul", voc->getGain(GAIN_SOUL));
	setField(L, "soulAmount", voc->getGainAmount(GAIN_SOUL));
	setField(L, "soulTicks", voc->getGainTicks(GAIN_SOUL));
	setField(L, "capacity", voc->getGainCap());
	setFieldBool(L, "protected", voc->isProtected());
	setFieldBool(L, "needPremium", voc->isPremiumNeeded());
	setFieldFloat(L, "experienceMultiplier", voc->getExperienceMultiplier());
	return 1;
}

int32_t LuaInterface::luaGetGroupInfo(lua_State* L)
{
	// getGroupInfo(id[, premium = false])
	bool premium = false;
	if (lua_gettop(L) > 1)
	{
		premium = popBoolean(L);
	}

	Group* group = Groups::getInstance()->getGroup(static_cast<uint32_t>(popNumber(L)));
	if (!group)
	{
		lua_pushboolean(L, false);
		return 1;
	}

	lua_newtable(L);
	setField(L, "id", group->getId());
	setField(L, "name", group->getName().c_str());
	setField(L, "access", group->getAccess());
	setField(L, "ghostAccess", group->getGhostAccess());
	setField(L, "flags", group->getFlags());
	setField(L, "customFlags", group->getCustomFlags());
	setField(L, "depotLimit", group->getDepotLimit(premium));
	setField(L, "maxVips", group->getMaxVips(premium));
	setField(L, "outfit", group->getOutfit());
	return 1;
}

int32_t LuaInterface::luaGetChannelUsers(lua_State* L)
{
	// getChannelUsers(channelId)
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetChannelUsers: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	const uint16_t channelId = static_cast<uint16_t>(popNumber(L));
	ChatChannel* channel = g_chat.getChannelById(channelId);
	if (!channel)
	{
		lua_pushboolean(L, false);
		return 1;
	}

	UsersMap usersMap = channel->getUsers();
	lua_newtable(L);
	int32_t i = 1;
	for (auto it = usersMap.begin(); it != usersMap.end(); ++it, ++i)
	{
		lua_pushinteger(L, i);
		lua_pushinteger(L, env->addThing(it->second));
		pushTable(L);
	}
	return 1;
}

int32_t LuaInterface::luaGetPlayersOnline(lua_State* L)
{
	// getPlayersOnline()
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetPlayersOnline: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	lua_newtable(L);
	int32_t i = 1;
	for (auto it = Player::autoList.begin(); it != Player::autoList.end(); ++it, ++i)
	{
		lua_pushinteger(L, i);
		lua_pushinteger(L, env->addThing(it->second));
		pushTable(L);
	}
	return 1;
}

int32_t LuaInterface::luaSetCreatureMaxHealth(lua_State* L)
{
	// setCreatureMaxHealth(uid, health)
	if (!luaNonNegativeInt64(L, -1))
	{
		errorEx("setCreatureMaxHealth: invalid maximum health");
		lua_pushboolean(L, false);
		return 1;
	}
	const int64_t maxHealth = popNumber(L);
	if (maxHealth > std::numeric_limits<int32_t>::max())
	{
		errorEx("setCreatureMaxHealth: maximum health exceeds the supported range");
		lua_pushboolean(L, false);
		return 1;
	}

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaSetCreatureMaxHealth: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Creature* creature = env->getCreatureByUID(static_cast<uint32_t>(popNumber(L)));
	if (creature)
	{
		Player* player = creature->getPlayer();
		if (player && maxHealth + player->getVarStats(STAT_MAXHEALTH) > std::numeric_limits<int32_t>::max())
		{
			errorEx("setCreatureMaxHealth: maximum health with modifiers exceeds the supported range");
			lua_pushboolean(L, false);
			return 1;
		}
		creature->changeMaxHealth(static_cast<int32_t>(maxHealth));
		lua_pushboolean(L, true);
	}
	else
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaSetCreatureMaxMana(lua_State* L)
{
	// setCreatureMaxMana(uid, mana)
	if (!luaNonNegativeInt64(L, -1))
	{
		errorEx("setCreatureMaxMana: invalid maximum mana");
		lua_pushboolean(L, false);
		return 1;
	}
	const int64_t maxMana = popNumber(L);
	if (maxMana > std::numeric_limits<int32_t>::max())
	{
		errorEx("setCreatureMaxMana: maximum mana exceeds the supported range");
		lua_pushboolean(L, false);
		return 1;
	}

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaSetCreatureMaxMana: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Creature* creature = env->getCreatureByUID(static_cast<uint32_t>(popNumber(L)));
	if (creature)
	{
		Player* player = creature->getPlayer();
		if (player && maxMana + player->getVarStats(STAT_MAXMANA) > std::numeric_limits<int32_t>::max())
		{
			errorEx("setCreatureMaxMana: maximum mana with modifiers exceeds the supported range");
			lua_pushboolean(L, false);
			return 1;
		}
		creature->changeMaxMana(static_cast<int32_t>(maxMana));
		lua_pushboolean(L, true);
	}
	else
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaDoPlayerSetMaxCapacity(lua_State* L)
{
	// doPlayerSetMaxCapacity(uid, cap)
	if (!lua_isnumber(L, -1) && !lua_isboolean(L, -1))
	{
		errorEx("doPlayerSetMaxCapacity: expected a numeric capacity");
		lua_pushboolean(L, false);
		return 1;
	}
	const double cap = popFloatNumber(L);
	if (!std::isfinite(cap) || cap < 0 || cap > std::numeric_limits<int32_t>::max())
	{
		errorEx("doPlayerSetMaxCapacity: capacity outside the supported range");
		lua_pushboolean(L, false);
		return 1;
	}

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoPlayerSetMaxCapacity: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Player* player = env->getPlayerByUID(static_cast<uint32_t>(popNumber(L)));
	if (player)
	{
		player->setCapacity(cap);
		player->sendStats();
		lua_pushboolean(L, true);
	}
	else
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaGetCreatureMaster(lua_State* L)
{
	// getCreatureMaster(cid)
	const uint32_t cid = static_cast<uint32_t>(popNumber(L));
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetCreatureMaster: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Creature* creature = env->getCreatureByUID(cid);
	if (!creature)
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	if (Creature* master = creature->getMaster())
	{
		lua_pushinteger(L, env->addThing(master));
	}
	else
	{
		lua_pushnil(L);
	}
	return 1;
}

int32_t LuaInterface::luaGetCreatureSummons(lua_State* L)
{
	// getCreatureSummons(cid)
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetCreatureSummons: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Creature* creature = env->getCreatureByUID(static_cast<uint32_t>(popNumber(L)));
	if (!creature)
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	const auto& summons = creature->getSummons();
	lua_newtable(L);
	uint32_t i = 1;
	for (auto it = summons.begin(); it != summons.end(); ++it, ++i)
	{
		lua_pushinteger(L, i);
		lua_pushinteger(L, env->addThing(*it));
		pushTable(L);
	}
	return 1;
}

int32_t LuaInterface::luaDoPlayerSetIdleTime(lua_State* L)
{
	// doPlayerSetIdleTime(cid, amount)
	if (!luaTruncatedNumberInRange(L, -1, 0, std::numeric_limits<uint32_t>::max()))
	{
		errorEx("doPlayerSetIdleTime: invalid idle time");
		lua_pushboolean(L, false);
		return 1;
	}
	const uint32_t amount = static_cast<uint32_t>(popNumber(L));

	if (!luaTruncatedNumberInRange(L, -1, 0, std::numeric_limits<uint32_t>::max()))
	{
		errorEx("doPlayerSetIdleTime: invalid player uid");
		lua_pushboolean(L, false);
		return 1;
	}

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoPlayerSetIdleTime: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Player* player = env->getPlayerByUID(static_cast<uint32_t>(popNumber(L)));
	if (player)
	{
		player->setIdleTime(amount);
		lua_pushboolean(L, true);
	}
	else
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaDoCreatureSetNoMove(lua_State* L)
{
	// doCreatureSetNoMove(cid, block)
	const bool block = popBoolean(L);

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoCreatureSetNoMove: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Creature* creature = env->getCreatureByUID(static_cast<uint32_t>(popNumber(L)));
	if (creature)
	{
		creature->setNoMove(block);
		creature->onWalkAborted();
		lua_pushboolean(L, true);
	}
	else
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaGetPlayerModes(lua_State* L)
{
	// getPlayerModes(cid)
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetPlayerModes: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Player* player = env->getPlayerByUID(static_cast<uint32_t>(popNumber(L)));
	if (!player)
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	lua_newtable(L);
	setField(L, "chase", player->getChaseMode());
	setField(L, "fight", player->getFightMode());
	setField(L, "secure", player->getSecureMode());
	return 1;
}

int32_t LuaInterface::luaGetPlayerRates(lua_State* L)
{
	// getPlayerRates(cid)
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetPlayerRates: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Player* player = env->getPlayerByUID(static_cast<uint32_t>(popNumber(L)));
	if (!player)
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	lua_newtable(L);
	for (uint32_t i = SKILL_FIRST; i <= SKILL__LAST; ++i)
	{
		lua_pushinteger(L, i);
		lua_pushnumber(L, player->rates[static_cast<skills_t>(i)]);
		pushTable(L);
	}
	return 1;
}

int32_t LuaInterface::luaDoPlayerSetRate(lua_State* L)
{
	// doPlayerSetRate(cid, type, value)
	const double value = popFloatNumber(L);
	const uint32_t type = static_cast<uint32_t>(popNumber(L));

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoPlayerSetRate: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Player* player = env->getPlayerByUID(static_cast<uint32_t>(popNumber(L)));
	if (!player)
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	if (type <= SKILL__LAST)
	{
		player->rates[static_cast<skills_t>(type)] = value;
		lua_pushboolean(L, true);
	}
	else
	{
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaDoPlayerSwitchSaving(lua_State* L)
{
	// doPlayerSwitchSaving(cid)
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoPlayerSwitchSaving: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Player* player = env->getPlayerByUID(static_cast<uint32_t>(popNumber(L)));
	if (player)
	{
		player->switchSaving();
		lua_pushboolean(L, true);
	}
	else
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaDoPlayerSave(lua_State* L)
{
	// doPlayerSave(cid[, shallow = false])
	bool shallow = false;
	if (lua_gettop(L) > 1)
	{
		shallow = popBoolean(L);
	}

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoPlayerSave: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Player* player = env->getPlayerByUID(static_cast<uint32_t>(popNumber(L)));
	if (player)
	{
		player->loginPosition = player->getPosition();
		lua_pushboolean(L, IOLoginData::getInstance()->savePlayer(player, false, shallow));
	}
	else
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaDoPlayerSaveItems(lua_State* L)
{
	// doPlayerSaveItems(cid)
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoPlayerSaveItems: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Player* player = env->getPlayerByUID(static_cast<uint32_t>(popNumber(L)));
	if (player)
	{
		player->loginPosition = player->getPosition();
		lua_pushboolean(L, IOLoginData::getInstance()->savePlayerItems(player));
	}
	else
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaGetTownId(lua_State* L)
{
	// getTownId(townName)
	std::string townName = popString(L);
	Town* town = Towns::getInstance()->getTown(townName);
	if (town)
	{
		lua_pushinteger(L, town->getID());
	}
	else
	{
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaGetTownName(lua_State* L)
{
	// getTownName(townId)
	const uint32_t townId = static_cast<uint32_t>(popNumber(L));
	Town* town = Towns::getInstance()->getTown(townId);
	if (town)
	{
		lua_pushstring(L, town->getName().c_str());
	}
	else
	{
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaGetTownTemplePosition(lua_State* L)
{
	// getTownTemplePosition(townId)
	const uint32_t townId = static_cast<uint32_t>(popNumber(L));
	Town* town = Towns::getInstance()->getTown(townId);
	if (town)
	{
		pushPosition(L, town->getPosition(), 255);
	}
	else
	{
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaGetTownHouses(lua_State* L)
{
	// getTownHouses([townId])
	uint32_t townId = 0;
	if (lua_gettop(L) > 0)
	{
		townId = static_cast<uint32_t>(popNumber(L));
	}

	auto it = Houses::getInstance()->getHouseBegin();
	lua_newtable(L);
	uint32_t i = 1;
	for (; it != Houses::getInstance()->getHouseEnd(); ++it)
	{
		if (townId && it->second->getTownId() != townId)
		{
			continue;
		}

		lua_pushinteger(L, i++);
		lua_pushinteger(L, it->second->getId());
		pushTable(L);
	}
	return 1;
}

int32_t LuaInterface::luaGetSpectators(lua_State* L)
{
	// getSpectators(centerPos, rangex, rangey[, multifloor = false])
	bool multifloor = false;
	if (lua_gettop(L) > 3)
	{
		multifloor = popBoolean(L);
	}

	if (!luaIntegerInRange(L, -2, 0, 0xFFFF) || !luaIntegerInRange(L, -1, 0, 0xFFFF))
	{
		errorEx("getSpectators: ranges must be integers between 0 and 65535");
		lua_pushnil(L);
		return 1;
	}
	const uint32_t rangey = static_cast<uint32_t>(popNumber(L));
	const uint32_t rangex = static_cast<uint32_t>(popNumber(L));
	PositionEx centerPos;
	popPosition(L, centerPos);

	SpectatorVec list;
	g_game.getSpectators(list, centerPos, multifloor, false, rangex, rangex, rangey, rangey);
	if (list.empty())
	{
		lua_pushnil(L);
		return 1;
	}

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetSpectators: script environment not available");
		lua_pushnil(L);
		return 1;
	}

	lua_newtable(L);
	uint32_t i = 1;
	for (auto it = list.begin(); it != list.end(); ++it, ++i)
	{
		lua_pushinteger(L, i);
		lua_pushinteger(L, env->addThing(*it));
		pushTable(L);
	}
	return 1;
}

int32_t LuaInterface::luaGetHighscoreString(lua_State* L)
{
	// getHighscoreString(skillId)
	const uint16_t skillId = static_cast<uint16_t>(popNumber(L));
	if (skillId <= SKILL__LAST)
	{
		lua_pushstring(L, g_game.getHighscoreString(skillId).c_str());
	}
	else
	{
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaGetVocationList(lua_State* L)
{
	// getVocationList()
	auto it = Vocations::getInstance()->getFirstVocation();
	lua_newtable(L);
	uint32_t i = 1;
	for (; it != Vocations::getInstance()->getLastVocation(); ++it)
	{
		createTable(L, i++);
		setField(L, "id", it->first);
		setField(L, "name", it->second->getName());
		pushTable(L);
	}
	return 1;
}

int32_t LuaInterface::luaGetGroupList(lua_State* L)
{
	// getGroupList()
	auto it = Groups::getInstance()->getFirstGroup();
	lua_newtable(L);
	uint32_t i = 1;
	for (; it != Groups::getInstance()->getLastGroup(); ++it)
	{
		createTable(L, i++);
		setField(L, "id", it->first);
		setField(L, "name", it->second->getName());
		pushTable(L);
	}
	return 1;
}

int32_t LuaInterface::luaGetChannelList(lua_State* L)
{
	// getChannelList()
	lua_newtable(L);
	ChannelList list = g_chat.getPublicChannels();

	uint32_t i = 1;
	for (auto it = list.begin(); it != list.end(); ++it)
	{
		createTable(L, i++);
		setField(L, "id", (*it)->getId());
		setField(L, "name", (*it)->getName());
		setField(L, "flags", (*it)->getFlags());
		setField(L, "level", (*it)->getLevel());
		setField(L, "access", (*it)->getAccess());
		pushTable(L);
	}
	return 1;
}

int32_t LuaInterface::luaGetTownList(lua_State* L)
{
	// getTownList()
	auto it = Towns::getInstance()->getFirstTown();
	lua_newtable(L);
	uint32_t i = 1;
	for (; it != Towns::getInstance()->getLastTown(); ++it)
	{
		createTable(L, i++);
		setField(L, "id", it->first);
		setField(L, "name", it->second->getName());
		pushTable(L);
	}
	return 1;
}

int32_t LuaInterface::luaGetWaypointList(lua_State* L)
{
	// getWaypointList()
	WaypointMap waypointsMap = g_game.getMap()->waypoints.getWaypointsMap();

	lua_newtable(L);
	uint32_t i = 1;
	for (const auto& it : waypointsMap)
	{
		createTable(L, i++);

		// name
		setField(L, "name", it.first);

		// pos table
		lua_newtable(L);
		const Position& pos = it.second->getPosition();

		setField(L, "x", pos.x);
		setField(L, "y", pos.y);
		setField(L, "z", pos.z);

		lua_setfield(L, -2, "pos");

		pushTable(L);
	}
	return 1;
}

int32_t LuaInterface::luaGetWaypointPosition(lua_State* L)
{
	// getWaypointPosition(name)
	std::string name = popString(L);
	WaypointPtr waypoint = g_game.getMap()->waypoints.getWaypointByName(name);

	if (waypoint)
	{
		pushPosition(L, waypoint->getPosition(), 0);
	}
	else
	{
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaDoWaypointAddTemporial(lua_State* L)
{
	// doWaypointAddTemporial(name, pos)
	PositionEx pos;
	popPosition(L, pos);

	std::string name = popString(L);
	g_game.getMap()->waypoints.addWaypoint(std::make_shared<Waypoint>(name, pos));
	lua_pushboolean(L, true);
	return 1;
}

int32_t LuaInterface::luaGetGameState(lua_State* L)
{
	// getGameState()
	lua_pushinteger(L, g_game.getGameState());
	return 1;
}

int32_t LuaInterface::luaDoSetGameState(lua_State* L)
{
	// doSetGameState(id)
	const uint32_t id = static_cast<uint32_t>(popNumber(L));
	if (id >= GAMESTATE_FIRST && id <= GAMESTATE_LAST)
	{
		g_game.setGameState(static_cast<GameState_t>(id));
		lua_pushboolean(L, true);
	}
	else
	{
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaDoCreatureExecuteTalkAction(lua_State* L)
{
	// doCreatureExecuteTalkAction(cid, text[, ignoreAccess = false[, channelId = CHANNEL_DEFAULT]])
	const uint32_t params = lua_gettop(L);
	uint32_t channelId = CHANNEL_DEFAULT;
	if (params > 3)
	{
		channelId = static_cast<uint32_t>(popNumber(L));
	}

	bool ignoreAccess = false;
	if (params > 2)
	{
		ignoreAccess = popBoolean(L);
	}

	std::string text = popString(L);
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoCreatureExecuteTalkAction: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Creature* creature = env->getCreatureByUID(static_cast<uint32_t>(popNumber(L)));
	if (creature)
	{
		lua_pushboolean(L, g_talkActions->onPlayerSay(creature, channelId, text, ignoreAccess));
	}
	else
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaDoExecuteRaid(lua_State* L)
{
	// doExecuteRaid(name)
	std::string raidName = popString(L);
	if (Raids::getInstance()->getRunning())
	{
		lua_pushboolean(L, false);
		return 1;
	}

	Raid* raid = Raids::getInstance()->getRaidByName(raidName);
	if (!raid || !raid->isLoaded())
	{
		errorEx("Raid with name " + raidName + " does not exist");
		lua_pushboolean(L, false);
		return 1;
	}

	lua_pushboolean(L, raid->startRaid());
	return 1;
}

int32_t LuaInterface::luaDoReloadInfo(lua_State* L)
{
	// doReloadInfo(id[, cid])
	uint32_t cid = 0;
	if (lua_gettop(L) > 1)
	{
		cid = static_cast<uint32_t>(popNumber(L));
	}

	const uint32_t id = static_cast<uint32_t>(popNumber(L));
	if ((id >= RELOAD_FIRST && id <= RELOAD_LAST) || id == RELOAD_ALL)
	{
		auto reloadInfo = [id, cid]()
		{
			g_game.reloadInfo(static_cast<ReloadInfo_t>(id), cid, false);
		};
		const uint32_t eventId = g_scheduler.addEvent(createSchedulerTask(SCHEDULER_MINTICKS, std::move(reloadInfo)));
		if (!eventId)
			std::clog << "[Error - LuaInterface::luaDoReloadInfo] Failed to schedule reload." << std::endl;
		lua_pushboolean(L, eventId != 0);
	}
	else
	{
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaDoSaveServer(lua_State* L)
{
	// doSaveServer([flags = 13])
	uint8_t flags = 13;
	if (lua_gettop(L) > 0)
	{
		flags = static_cast<uint8_t>(popNumber(L));
	}

	lua_pushboolean(L, g_game.saveGameState(flags));
	return 1;
}

int32_t LuaInterface::luaDoGlobalSave(lua_State* L)
{
	lua_pushboolean(L, g_game.requestGlobalSave());
	return 1;
}

int32_t LuaInterface::luaDoSaveHouse(lua_State* L)
{
	// doSaveHouse({list})
	IntegerVec list;
	if (lua_istable(L, -1))
	{
		lua_pushnil(L);
		while (lua_next(L, -2))
		{
			list.push_back(static_cast<uint32_t>(popNumber(L)));
		}

		lua_pop(L, 2);
	}
	else
	{
		list.push_back(static_cast<uint32_t>(popNumber(L)));
	}

	std::vector<House*> houses;
	for (auto it = list.begin(); it != list.end(); ++it)
	{
		House* house = Houses::getInstance()->getHouse(*it);
		if (!house)
		{
			errorEx("House not found, ID: " + std::to_string(*it));
			lua_pushboolean(L, false);
			return 1;
		}

		houses.push_back(house);
	}

	Database* db = Database::getInstance();
	DBTransaction trans(db);
	if (!trans.begin())
	{
		lua_pushboolean(L, false);
		return 1;
	}

	for (auto* house : houses)
	{
		if (!IOMapSerialize::getInstance()->saveHouse(db, house))
		{
			errorEx("Unable to save house information, ID: " + std::to_string(house->getId()));
			lua_pushboolean(L, false);
			return 1;
		}

		if (!IOMapSerialize::getInstance()->saveHouseItems(db, house))
		{
			errorEx("Unable to save house items, ID: " + std::to_string(house->getId()));
			lua_pushboolean(L, false);
			return 1;
		}
	}

	lua_pushboolean(L, trans.commit());
	return 1;
}

int32_t LuaInterface::luaDoCleanHouse(lua_State* L)
{
	// doCleanHouse(houseId)
	const uint32_t houseId = static_cast<uint32_t>(popNumber(L));
	if (House* house = Houses::getInstance()->getHouse(houseId))
	{
		house->clean();
		lua_pushboolean(L, true);
	}
	else
	{
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaDoCleanMap(lua_State* L)
{
	// doCleanMap()
	uint32_t count = 0;
	g_game.cleanMapEx(count);
	lua_pushinteger(L, count);
	return 1;
}

int32_t LuaInterface::luaDoRefreshMap(lua_State* L)
{
	// doRefreshMap()
	g_game.proceduralRefresh();
	lua_pushnil(L);
	return 1;
}

int32_t LuaInterface::luaDoUpdateHouseAuctions(lua_State* L)
{
	// doUpdateHouseAuctions()
	lua_pushboolean(L, g_game.getMap()->updateAuctions());
	return 1;
}

int32_t LuaInterface::luaGetItemIdByName(lua_State* L)
{
	// getItemIdByName(name[, quiet = false])
	const bool quiet = lua_gettop(L) > 1 && popBoolean(L);
	std::string name = popString(L);
	int32_t itemId = Item::items.getItemIdByName(name);
	if (itemId == -1)
	{
		if (!quiet)
			errorEx(getError(LUA_ERROR_ITEM_NOT_FOUND));

		lua_pushboolean(L, false);
	}
	else
	{
		lua_pushinteger(L, itemId);
	}
	return 1;
}

int32_t LuaInterface::luaIsItemDoor(lua_State* L)
{
	// isItemDoor(itemId)
	const int32_t itemId = static_cast<int32_t>(popNumber(L));
	if (itemId <= 0 || itemId >= static_cast<int32_t>(Item::items.size()))
	{
		lua_pushboolean(L, false);
		return 1;
	}

	const ItemType& iType = Item::items[itemId];
	lua_pushboolean(L, iType.isDoor());
	return 1;
}

int32_t LuaInterface::luaGetItemInfo(lua_State* L)
{
	// getItemInfo(itemid)
	if (!luaTruncatedNumberInRange(L, -1, 0, std::numeric_limits<uint16_t>::max()))
	{
		errorEx("getItemInfo: invalid item id");
		lua_pushboolean(L, false);
		return 1;
	}
	const uint16_t itemId = static_cast<uint16_t>(popNumber(L));
	const ItemType* item = Item::items.getElement(itemId);
	if (!item)
	{
		lua_pushboolean(L, false);
		return 1;
	}

	lua_newtable(L);
	setField(L, "type", static_cast<int32_t>(item->type));
	setFieldBool(L, "isDoor", item->isDoor());
	setFieldBool(L, "stopTime", item->stopTime);
	setFieldBool(L, "showCount", item->showCount);
	setFieldBool(L, "stackable", item->stackable);
	setFieldBool(L, "showDuration", item->showDuration);
	setFieldBool(L, "showCharges", item->showCharges);
	setFieldBool(L, "showAttributes", item->showAttributes);
	setFieldBool(L, "distRead", item->allowDistRead);
	setFieldBool(L, "readable", item->canReadText);
	setFieldBool(L, "writable", item->canWriteText);
	setFieldBool(L, "forceSerialize", item->forceSerialize);
	setFieldBool(L, "vertical", item->isVertical);
	setFieldBool(L, "horizontal", item->isHorizontal);
	setFieldBool(L, "hangable", item->isHangable);
	setFieldBool(L, "usable", item->usable);
	setFieldBool(L, "movable", item->movable);
	setFieldBool(L, "pickupable", item->pickupable);
	setFieldBool(L, "rotable", item->rotable);
	setFieldBool(L, "replacable", item->replacable);
	setFieldBool(L, "hasHeight", item->hasHeight);
	setFieldBool(L, "blockSolid", item->blockSolid);
	setFieldBool(L, "blockPickupable", item->blockPickupable);
	setFieldBool(L, "blockProjectile", item->blockProjectile);
	setFieldBool(L, "blockPathing", item->blockPathFind);
	setFieldBool(L, "allowPickupable", item->allowPickupable);
	setFieldBool(L, "alwaysOnTop", item->alwaysOnTop);
	setFieldBool(L, "dualWield", item->dualWield);

	createTable(L, "floorChange");
	for (int32_t i = CHANGE_FIRST; i <= CHANGE_LAST; ++i)
	{
		lua_pushinteger(L, i);
		lua_pushboolean(L, item->floorChange[i - 1]);
		pushTable(L);
	}
	pushTable(L);

	setField(L, "magicEffect", static_cast<int32_t>(item->magicEffect));
	setField(L, "fluidSource", static_cast<int32_t>(item->fluidSource));
	setField(L, "weaponType", static_cast<int32_t>(item->weaponType));
	setField(L, "bedPartnerDirection", static_cast<int32_t>(item->bedPartnerDir));
	setField(L, "ammoAction", static_cast<int32_t>(item->ammoAction));
	setField(L, "combatType", static_cast<int32_t>(item->combatType));
	setField(L, "corpseType", static_cast<int32_t>(item->corpseType));
	setField(L, "shootType", static_cast<int32_t>(item->shootType));
	setField(L, "ammoType", static_cast<int32_t>(item->ammoType));

	createTable(L, "transformBed");
	setField(L, "female", item->transformBed[PLAYERSEX_FEMALE]);
	setField(L, "male", item->transformBed[PLAYERSEX_MALE]);
	pushTable(L);

	setField(L, "transformUseTo", item->transformUseTo);
	setField(L, "transformEquipTo", item->transformEquipTo);
	setField(L, "transformDeEquipTo", item->transformDeEquipTo);
	setField(L, "clientId", item->clientId);
	setField(L, "primaryType", item->primaryType.c_str());
	setField(L, "maxItems", item->maxItems);
	setField(L, "slotPosition", item->slotPosition);
	setField(L, "wieldPosition", item->wieldPosition);
	setField(L, "speed", item->speed);
	setField(L, "maxTextLength", item->maxTextLength);
	setField(L, "writeOnceItemId", item->writeOnceItemId);
	setField(L, "date", item->date);
	setField(L, "writer", item->writer);
	setField(L, "text", item->text);
	setField(L, "criticalHitChance", item->criticalHitChance);
	setField(L, "attack", item->attack);
	setField(L, "reduceskillloss", item->reduceSkillLoss);
	setField(L, "extraAttack", item->extraAttack);
	setField(L, "defense", item->defense);
	setField(L, "extraDefense", item->extraDefense);
	setField(L, "armor", item->armor);
	setField(L, "breakChance", item->breakChance);
	setField(L, "hitChance", item->hitChance);
	setField(L, "maxHitChance", item->maxHitChance);
	setField(L, "runeLevel", item->runeLevel);
	setField(L, "runeMagicLevel", item->runeMagLevel);
	setField(L, "lightLevel", item->lightLevel);
	setField(L, "lightColor", item->lightColor);
	setField(L, "decayTo", item->decayTo);
	setField(L, "rotateTo", item->rotateTo);
	setField(L, "alwaysOnTopOrder", item->alwaysOnTopOrder);
	setField(L, "shootRange", item->shootRange);
	setField(L, "charges", item->charges);
	setField(L, "decayTime", item->decayTime);
	setField(L, "attackSpeed", item->attackSpeed);
	setField(L, "wieldInfo", item->wieldInfo);
	setField(L, "minRequiredLevel", item->minReqLevel);
	setField(L, "minRequiredMagicLevel", item->minReqMagicLevel);
	setField(L, "worth", item->worth);
	setField(L, "levelDoor", item->levelDoor);
	setFieldBool(L, "specialDoor", item->specialDoor);
	setFieldBool(L, "closingDoor", item->closingDoor);
	setField(L, "name", item->name.c_str());
	setField(L, "plural", item->pluralName.c_str());
	setField(L, "article", item->article.c_str());
	setField(L, "description", item->description.c_str());
	setField(L, "runeSpellName", item->runeSpellName.c_str());
	setField(L, "vocationString", item->vocationString.c_str());

	createTable(L, "abilities");
	setFieldBool(L, "manaShield", item->hasAbilities() ? item->abilities->manaShield : false);
	setFieldBool(L, "invisible", item->hasAbilities() ? item->abilities->invisible : false);
	setFieldBool(L, "regeneration", item->hasAbilities() ? item->abilities->regeneration : false);
	setFieldBool(L, "preventLoss", item->hasAbilities() ? item->abilities->preventLoss : false);
	setFieldBool(L, "preventDrop", item->hasAbilities() ? item->abilities->preventDrop : false);
	setField(L, "elementType", static_cast<int32_t>(item->getElementType()));
	setField(L, "elementDamage", item->getElementDamage());
	setField(L, "speed", item->hasAbilities() ? item->abilities->speed : 0);
	setField(L, "healthGain", item->hasAbilities() ? item->abilities->healthGain : 0);
	setField(L, "healthTicks", item->hasAbilities() ? item->abilities->healthTicks : 0);
	setField(L, "manaGain", item->hasAbilities() ? item->abilities->manaGain : 0);
	setField(L, "manaTicks", item->hasAbilities() ? item->abilities->manaTicks : 0);
	setField(L, "conditionSuppressions", item->hasAbilities() ? item->abilities->conditionSuppressions : 0);
	pushTable(L);

	setField(L, "group", static_cast<int32_t>(item->group));
	setField(L, "type", static_cast<int32_t>(item->type));
	setFieldFloat(L, "weight", item->weight);
	return 1;
}

int32_t LuaInterface::luaGetItemAttribute(lua_State* L)
{
	// getItemAttribute(uid, key)
	std::string key = popString(L);
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetItemAttribute: script environment not available");
		lua_pushnil(L);
		return 1;
	}

	Item* item = env->getItemByUID(static_cast<uint32_t>(popNumber(L)));
	if (!item)
	{
		errorEx(getError(LUA_ERROR_ITEM_NOT_FOUND));
		lua_pushnil(L);
		return 1;
	}

	ItemAttribute::Value value = item->getAttribute(key.c_str());
	if (otx::get<otx::blank>(&value))
	{
		lua_pushnil(L);
	}
	else if (auto s = otx::get<std::string>(&value))
	{
		lua_pushstring(L, s->c_str());
	}
	else if (auto i = otx::get<int32_t>(&value))
	{
		lua_pushinteger(L, *i);
	}
	else if (auto f = otx::get<float>(&value))
	{
		lua_pushnumber(L, *f);
	}
	else if (auto b = otx::get<bool>(&value))
	{
		lua_pushboolean(L, *b);
	}
	else
	{
		lua_pushnil(L);
	}
	return 1;
}

int32_t LuaInterface::luaDoItemSetAttribute(lua_State* L)
{
	// doItemSetAttribute(uid, key, value)
	ItemAttribute::Value attrValue;
	if (lua_isnumber(L, -1))
	{
		double tmp = popFloatNumber(L);
		const bool fractional = std::floor(tmp) < tmp;
		if (!std::isfinite(tmp) || (fractional && std::abs(tmp) > std::numeric_limits<float>::max()) ||
			(!fractional && (tmp < std::numeric_limits<int32_t>::min() || tmp > std::numeric_limits<int32_t>::max())))
		{
			errorEx("doItemSetAttribute: numeric value is out of range");
			lua_pushboolean(L, false);
			return 1;
		}
		if (std::floor(tmp) < tmp)
		{
			attrValue = static_cast<float>(tmp);
		}
		else
		{
			attrValue = static_cast<int32_t>(tmp);
		}
	}
	else if (lua_isboolean(L, -1))
	{
		attrValue = popBoolean(L);
	}
	else if (lua_isstring(L, -1))
	{
		attrValue = popString(L);
	}
	else
	{
		lua_pop(L, 1);
		errorEx("Invalid data type");
		lua_pushboolean(L, false);
		return 1;
	}

	std::string key = popString(L);
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoItemSetAttribute: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Item* item = env->getItemByUID(static_cast<uint32_t>(popNumber(L)));
	if (!item)
	{
		errorEx(getError(LUA_ERROR_ITEM_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	if (auto i = otx::get<int32_t>(&attrValue))
	{
		if (key == "uid")
		{
			if (*i < 1000 || *i > 0xFFFF)
			{
				errorEx("Value for protected key \"uid\" must be in range of 1000 to 65535");
				lua_pushboolean(L, false);
				return 1;
			}

			item->setUniqueId(*i);
		}
		else if (key == "aid")
		{
			item->setActionId(*i);
		}
		else
		{
			item->setAttribute(key.c_str(), attrValue);
		}
	}
	else
	{
		item->setAttribute(key.c_str(), attrValue);
	}

	lua_pushboolean(L, true);
	return 1;
}

int32_t LuaInterface::luaDoItemSetTypedAttribute(lua_State* L)
{
	if (lua_gettop(L) != 4 || !luaValidThingUid(L, 1) || lua_type(L, 2) != LUA_TSTRING || lua_type(L, 4) != LUA_TSTRING)
	{
		errorEx("luaDoItemSetTypedAttribute: expected uid, key, value and kind");
		lua_pushboolean(L, false);
		return 1;
	}

	size_t keyLength = 0, kindLength = 0;
	const char* keyData = lua_tolstring(L, 2, &keyLength);
	const char* kindData = lua_tolstring(L, 4, &kindLength);
	const std::string key(keyData, keyLength), kind(kindData, kindLength);
	if (key.find('\0') != std::string::npos)
	{
		errorEx("luaDoItemSetTypedAttribute: key contains a null character");
		lua_pushboolean(L, false);
		return 1;
	}

	const bool validInt =
		kind == "int" && luaIntegerInRange(L, 3, std::numeric_limits<int32_t>::min(), std::numeric_limits<int32_t>::max());
	const bool validFloat = kind == "float" && lua_type(L, 3) == LUA_TNUMBER && std::isfinite(lua_tonumber(L, 3)) &&
		std::fabs(lua_tonumber(L, 3)) <= std::numeric_limits<float>::max();
	const bool validBool = kind == "bool" && lua_isboolean(L, 3);
	const bool validString = kind == "string" && lua_type(L, 3) == LUA_TSTRING;
	if (!validInt && !validFloat && !validBool && !validString)
	{
		errorEx("luaDoItemSetTypedAttribute: invalid kind or value");
		lua_pushboolean(L, false);
		return 1;
	}

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoItemSetTypedAttribute: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Item* item = env->getItemByUID(static_cast<uint32_t>(lua_tonumber(L, 1)));
	if (!item)
	{
		errorEx(getError(LUA_ERROR_ITEM_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	if (validInt)
		item->setAttribute(key.c_str(), static_cast<int32_t>(lua_tonumber(L, 3)));
	else if (validFloat)
		item->setAttribute(key.c_str(), static_cast<float>(lua_tonumber(L, 3)));
	else if (validBool)
		item->setAttribute(key.c_str(), lua_toboolean(L, 3) != 0);
	else
	{
		size_t length = 0;
		const char* value = lua_tolstring(L, 3, &length);
		item->setAttribute(key.c_str(), std::string(value, length));
	}

	lua_pushboolean(L, true);
	return 1;
}

int32_t LuaInterface::luaDoItemEraseRawAttribute(lua_State* L)
{
	if (lua_gettop(L) != 2 || !luaValidThingUid(L, 1) || lua_type(L, 2) != LUA_TSTRING)
	{
		errorEx("luaDoItemEraseRawAttribute: expected uid and key");
		lua_pushboolean(L, false);
		return 1;
	}

	size_t keyLength = 0;
	const char* keyData = lua_tolstring(L, 2, &keyLength);
	const std::string key(keyData, keyLength);
	if (key.find('\0') != std::string::npos)
	{
		errorEx("luaDoItemEraseRawAttribute: key contains a null character");
		lua_pushboolean(L, false);
		return 1;
	}

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoItemEraseRawAttribute: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Item* item = env->getItemByUID(static_cast<uint32_t>(lua_tonumber(L, 1)));
	if (!item)
	{
		errorEx(getError(LUA_ERROR_ITEM_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	item->eraseAttribute(key.c_str());
	lua_pushboolean(L, true);
	return 1;
}

int32_t LuaInterface::luaDoItemEraseAttribute(lua_State* L)
{
	// doItemEraseAttribute(uid, key)
	std::string key = popString(L);
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoItemEraseAttribute: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Item* item = env->getItemByUID(static_cast<uint32_t>(popNumber(L)));
	if (!item)
	{
		errorEx(getError(LUA_ERROR_ITEM_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	bool ret = true;
	if (key == "uid")
	{
		errorEx("Attempt to erase protected key \"uid\"");
		ret = false;
	}
	else if (key != "aid")
	{
		item->eraseAttribute(key.c_str());
	}
	else
	{
		item->resetActionId();
	}

	lua_pushboolean(L, ret);
	return 1;
}

int32_t LuaInterface::luaDoItemSetDuration(lua_State* L)
{
	// doItemSetDuration(uid, duration)
	if (lua_gettop(L) < 2 || !luaTruncatedNumberInRange(L, -1, 0, std::numeric_limits<int32_t>::max() / 1000) ||
		!luaTruncatedNumberInRange(L, -2, 0, std::numeric_limits<uint32_t>::max()))
	{
		errorEx("doItemSetDuration: expected a valid item uid and duration in seconds");
		lua_pushboolean(L, false);
		return 1;
	}
	const int32_t duration = static_cast<int32_t>(popNumber(L) * 1000);
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoItemSetDuration: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Item* item = env->getItemByUID(static_cast<uint32_t>(popNumber(L)));
	if (!item)
	{
		errorEx(getError(LUA_ERROR_ITEM_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	item->setDuration(duration);
	lua_pushboolean(L, true);
	return 1;
}

int32_t LuaInterface::luaGetItemDurationTime(lua_State* L)
{
	// getItemDurationTime(uid)
	if (lua_gettop(L) < 1 || !luaTruncatedNumberInRange(L, -1, 0, std::numeric_limits<uint32_t>::max()))
	{
		errorEx("getItemDurationTime: expected a valid item uid");
		lua_pushboolean(L, false);
		return 1;
	}
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetItemDurationTime: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Item* item = env->getItemByUID(static_cast<uint32_t>(popNumber(L)));
	if (!item)
	{
		errorEx(getError(LUA_ERROR_ITEM_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	const int32_t duration = item->getDuration();
	if (duration < 0)
	{
		errorEx("getItemDurationTime: item has a negative duration");
		lua_pushboolean(L, false);
		return 1;
	}
	lua_pushinteger(L, duration / 1000);
	return 1;
}

int32_t LuaInterface::luaGetItemWeight(lua_State* L)
{
	// getItemWeight(itemid[, precise = true])
	bool precise = true;
	if (lua_gettop(L) > 1)
	{
		precise = popBoolean(L);
	}

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetItemWeight: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Item* item = env->getItemByUID(static_cast<uint32_t>(popNumber(L)));
	if (!item)
	{
		errorEx(getError(LUA_ERROR_ITEM_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	double weight = item->getWeight();
	if (precise)
	{
		std::ostringstream ws;
		ws << std::fixed << std::setprecision(2) << weight;
		weight = std::stod(ws.str());
	}

	lua_pushnumber(L, weight);
	return 1;
}

int32_t LuaInterface::luaGetItemParent(lua_State* L)
{
	// getItemParent(uid)
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaGetItemParent: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Thing* thing = env->getThingByUID(static_cast<uint32_t>(popNumber(L)));
	if (!thing)
	{
		errorEx(getError(LUA_ERROR_THING_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	if (!thing->getParent())
	{
		pushThing(L, nullptr, 0);
		return 1;
	}

	if (Item* container = thing->getParent()->getItem())
	{
		pushThing(L, container, env->addThing(container));
	}
	else if (Creature* creature = thing->getParent()->getCreature())
	{
		pushThing(L, creature, env->addThing(creature));
	}
	else if (Tile* tile = thing->getParent()->getTile())
	{
		if (tile->ground && tile->ground != thing)
		{
			pushThing(L, tile->ground, env->addThing(tile->ground));
		}
		else
		{
			pushThing(L, nullptr, 0);
		}
	}
	else
	{
		pushThing(L, nullptr, 0);
	}
	return 1;
}

int32_t LuaInterface::luaHasItemProperty(lua_State* L)
{
	// hasItemProperty(uid, prop)
	const uint32_t prop = static_cast<uint32_t>(popNumber(L));
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaHasItemProperty: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Item* item = env->getItemByUID(static_cast<uint32_t>(popNumber(L)));
	if (!item)
	{
		errorEx(getError(LUA_ERROR_ITEM_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	bool tmp = item->hasProperty(static_cast<ITEMPROPERTY>(prop));
	if (item->getTile() && item->getTile()->ground == item)
	{
		tmp = item->getTile()->hasProperty(static_cast<ITEMPROPERTY>(prop));
	}

	lua_pushboolean(L, tmp);
	return 1;
}

int32_t LuaInterface::luaHasMonsterRaid(lua_State* L)
{
	// hasMonsterRaid(cid)
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaHasMonsterRaid: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Creature* creature = env->getCreatureByUID(static_cast<uint32_t>(popNumber(L)));
	if (!creature)
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	Monster* monster = creature->getMonster();
	if (!monster)
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	lua_pushboolean(L, monster->hasRaid());
	return 1;
}

int32_t LuaInterface::luaIsIpBanished(lua_State* L)
{
	// isIpBanished(ip[, mask])
	uint32_t mask = 0xFFFFFFFF;
	if (lua_gettop(L) > 1)
	{
		mask = static_cast<uint32_t>(popNumber(L));
	}

	const uint32_t ip = static_cast<uint32_t>(popNumber(L));
	lua_pushboolean(L, IOBan::getInstance()->isIpBanished(ip, mask));
	return 1;
}

int32_t LuaInterface::luaIsPlayerBanished(lua_State* L)
{
	// isPlayerBanished(name/guid, type)
	const PlayerBan_t type = static_cast<PlayerBan_t>(popNumber(L));
	if (lua_isnumber(L, -1))
	{
		const uint32_t guid = static_cast<uint32_t>(popNumber(L));
		lua_pushboolean(L, IOBan::getInstance()->isPlayerBanished(guid, type));
	}
	else
	{
		std::string name = popString(L);
		lua_pushboolean(L, IOBan::getInstance()->isPlayerBanished(name, type));
	}
	return 1;
}

int32_t LuaInterface::luaIsAccountBanished(lua_State* L)
{
	// isAccountBanished(accountId[, playerId])
	uint32_t playerId = 0;
	if (lua_gettop(L) > 1)
	{
		playerId = static_cast<uint32_t>(popNumber(L));
	}

	const uint32_t accountId = static_cast<uint32_t>(popNumber(L));
	lua_pushboolean(L, IOBan::getInstance()->isAccountBanished(accountId, playerId));
	return 1;
}

int32_t LuaInterface::luaDoAddIpBanishment(lua_State* L)
{
	// doAddIpBanishment(ip[, mask[, length[, reason[, comment[, admin[, statement]]]]]])
	uint32_t admin = 0;
	uint32_t reason = 21;
	uint32_t mask = 0xFFFFFFFF;
	const uint32_t params = lua_gettop(L);
	int64_t length = static_cast<int64_t>(time(nullptr)) + g_config.getNumber(ConfigManager::IPBAN_LENGTH);
	std::string statement;
	std::string comment;

	if (params > 6)
		statement = popString(L);
	if (params > 5)
		admin = static_cast<uint32_t>(popNumber(L));
	if (params > 4)
		comment = popString(L);
	if (params > 3)
		reason = static_cast<uint32_t>(popNumber(L));
	if (params > 2)
		length = static_cast<int64_t>(popNumber(L));
	if (params > 1)
		mask = static_cast<uint32_t>(popNumber(L));

	const uint32_t ip = static_cast<uint32_t>(popNumber(L));
	lua_pushboolean(L, IOBan::getInstance()->addIpBanishment(ip, length, reason, comment, admin, mask, statement));
	return 1;
}

int32_t LuaInterface::luaDoAddPlayerBanishment(lua_State* L)
{
	// doAddPlayerBanishment(name/guid[, type[, length[, reason[, action[, comment[, admin[, statement]]]]]]])
	uint32_t admin = 0;
	uint32_t reason = 21;
	const uint32_t params = lua_gettop(L);
	int64_t length = -1;
	std::string statement;
	std::string comment;

	ViolationAction_t action = ACTION_NAMELOCK;
	PlayerBan_t type = PLAYERBAN_LOCK;

	if (params > 7)
		statement = popString(L);
	if (params > 6)
		admin = static_cast<uint32_t>(popNumber(L));
	if (params > 5)
		comment = popString(L);
	if (params > 4)
		action = static_cast<ViolationAction_t>(popNumber(L));
	if (params > 3)
		reason = static_cast<uint32_t>(popNumber(L));
	if (params > 2)
		length = static_cast<int64_t>(popNumber(L));
	if (params > 1)
		type = static_cast<PlayerBan_t>(popNumber(L));

	if (lua_isnumber(L, -1))
	{
		const uint32_t guid = static_cast<uint32_t>(popNumber(L));
		lua_pushboolean(L, IOBan::getInstance()->addPlayerBanishment(guid, length, reason, action, comment, admin, type, statement));
	}
	else
	{
		std::string name = popString(L);
		lua_pushboolean(L, IOBan::getInstance()->addPlayerBanishment(name, length, reason, action, comment, admin, type, statement));
	}
	return 1;
}

int32_t LuaInterface::luaDoAddAccountBanishment(lua_State* L)
{
	// doAddAccountBanishment(accountId[, playerId[, length[, reason[, action[, comment[, admin[, statement]]]]]]])
	uint32_t admin = 0;
	uint32_t reason = 21;
	uint32_t playerId = 0;
	const uint32_t params = lua_gettop(L);
	int64_t length = static_cast<int64_t>(time(nullptr)) + g_config.getNumber(ConfigManager::BAN_LENGTH);
	std::string statement;
	std::string comment;

	ViolationAction_t action = ACTION_BANISHMENT;

	if (params > 7)
		statement = popString(L);
	if (params > 6)
		admin = static_cast<uint32_t>(popNumber(L));
	if (params > 5)
		comment = popString(L);
	if (params > 4)
		action = static_cast<ViolationAction_t>(popNumber(L));
	if (params > 3)
		reason = static_cast<uint32_t>(popNumber(L));
	if (params > 2)
		length = static_cast<int64_t>(popNumber(L));
	if (params > 1)
		playerId = static_cast<uint32_t>(popNumber(L));

	const uint32_t accountId = static_cast<uint32_t>(popNumber(L));
	lua_pushboolean(L, IOBan::getInstance()->addAccountBanishment(accountId, length, reason, action, comment, admin, playerId, statement));
	return 1;
}

int32_t LuaInterface::luaDoAddAccountWarnings(lua_State* L)
{
	// doAddAccountWarnings(accountId[, warnings])
	uint32_t warnings = 1;
	const int32_t params = lua_gettop(L);
	if (params > 1)
	{
		warnings = static_cast<uint32_t>(popNumber(L));
	}

	const uint32_t accountId = static_cast<uint32_t>(popNumber(L));
	Account account = IOLoginData::getInstance()->loadAccount(accountId, true);
	account.warnings += warnings;
	IOLoginData::getInstance()->saveAccount(account);
	lua_pushboolean(L, true);
	return 1;
}

int32_t LuaInterface::luaDoAddNotation(lua_State* L)
{
	// doAddNotation(accountId[, playerId[, reason[, comment[, admin[, statement]]]]]])
	uint32_t admin = 0;
	uint32_t reason = 21;
	uint32_t playerId = 0;
	const uint32_t params = lua_gettop(L);
	std::string statement;
	std::string comment;

	if (params > 5)
		statement = popString(L);
	if (params > 4)
		admin = static_cast<uint32_t>(popNumber(L));
	if (params > 3)
		comment = popString(L);
	if (params > 2)
		reason = static_cast<uint32_t>(popNumber(L));
	if (params > 1)
		playerId = static_cast<uint32_t>(popNumber(L));

	const uint32_t accountId = static_cast<uint32_t>(popNumber(L));
	lua_pushboolean(L, IOBan::getInstance()->addNotation(accountId, reason, comment, admin, playerId, statement));
	return 1;
}

int32_t LuaInterface::luaDoAddStatement(lua_State* L)
{
	// doAddStatement(name/guid[, channelId[, reason[, comment[, admin[, statement]]]]]])
	uint32_t admin = 0;
	uint32_t reason = 21;
	const uint32_t params = lua_gettop(L);
	int16_t channelId = -1;
	std::string statement;
	std::string comment;

	if (params > 5)
		statement = popString(L);
	if (params > 4)
		admin = static_cast<uint32_t>(popNumber(L));
	if (params > 3)
		comment = popString(L);
	if (params > 2)
		reason = static_cast<uint32_t>(popNumber(L));
	if (params > 1)
		channelId = static_cast<int16_t>(popNumber(L));

	if (lua_isnumber(L, -1))
	{
		const uint32_t guid = static_cast<uint32_t>(popNumber(L));
		lua_pushboolean(L, IOBan::getInstance()->addStatement(guid, reason, comment, admin, channelId, statement));
	}
	else
	{
		std::string name = popString(L);
		lua_pushboolean(L, IOBan::getInstance()->addStatement(name, reason, comment, admin, channelId, statement));
	}
	return 1;
}

int32_t LuaInterface::luaDoRemoveIpBanishment(lua_State* L)
{
	// doRemoveIpBanishment(ip[, mask])
	uint32_t mask = 0xFFFFFFFF;
	if (lua_gettop(L) > 1)
	{
		mask = static_cast<uint32_t>(popNumber(L));
	}

	const uint32_t ip = static_cast<uint32_t>(popNumber(L));
	lua_pushboolean(L, IOBan::getInstance()->removeIpBanishment(ip, mask));
	return 1;
}

int32_t LuaInterface::luaDoRemovePlayerBanishment(lua_State* L)
{
	// doRemovePlayerBanishment(name/guid, type)
	const PlayerBan_t type = static_cast<PlayerBan_t>(popNumber(L));
	if (lua_isnumber(L, -1))
	{
		const uint32_t guid = static_cast<uint32_t>(popNumber(L));
		lua_pushboolean(L, IOBan::getInstance()->removePlayerBanishment(guid, type));
	}
	else
	{
		std::string name = popString(L);
		lua_pushboolean(L, IOBan::getInstance()->removePlayerBanishment(name, type));
	}
	return 1;
}

int32_t LuaInterface::luaDoRemoveAccountBanishment(lua_State* L)
{
	// doRemoveAccountBanishment(accountId[, playerId])
	uint32_t playerId = 0;
	if (lua_gettop(L) > 1)
	{
		playerId = static_cast<uint32_t>(popNumber(L));
	}

	const uint32_t accountId = static_cast<uint32_t>(popNumber(L));
	lua_pushboolean(L, IOBan::getInstance()->removeAccountBanishment(accountId, playerId));
	return 1;
}

int32_t LuaInterface::luaDoRemoveNotations(lua_State* L)
{
	// doRemoveNotations(accountId[, playerId])
	uint32_t playerId = 0;
	if (lua_gettop(L) > 1)
	{
		playerId = static_cast<uint32_t>(popNumber(L));
	}

	const uint32_t accountId = static_cast<uint32_t>(popNumber(L));
	lua_pushboolean(L, IOBan::getInstance()->removeNotations(accountId, playerId));
	return 1;
}

int32_t LuaInterface::luaGetAccountWarnings(lua_State* L)
{
	// getAccountWarnings(accountId)
	const uint32_t accountId = static_cast<uint32_t>(popNumber(L));
	Account account = IOLoginData::getInstance()->loadAccount(accountId, true);
	lua_pushinteger(L, account.warnings);
	return 1;
}

int32_t LuaInterface::luaGetNotationsCount(lua_State* L)
{
	// getNotationsCount(accountId[, playerId])
	uint32_t playerId = 0;
	if (lua_gettop(L) > 1)
	{
		playerId = static_cast<uint32_t>(popNumber(L));
	}

	const uint32_t accountId = static_cast<uint32_t>(popNumber(L));
	lua_pushinteger(L, IOBan::getInstance()->getNotationsCount(accountId, playerId));
	return 1;
}

int32_t LuaInterface::luaGetBanData(lua_State* L)
{
	// getBanData(value[, type[, param]])
	Ban tmp;
	const uint32_t params = lua_gettop(L);
	if (params > 2)
	{
		tmp.param = static_cast<int32_t>(popNumber(L));
	}

	if (params > 1)
	{
		tmp.type = static_cast<Ban_t>(popNumber(L));
	}

	tmp.value = static_cast<uint32_t>(popNumber(L));
	if (!IOBan::getInstance()->getData(tmp))
	{
		lua_pushboolean(L, false);
		return 1;
	}

	lua_newtable(L);
	setField(L, "id", tmp.id);
	setField(L, "type", tmp.type);
	setField(L, "value", tmp.value);
	setField(L, "param", tmp.param);
	setField(L, "added", tmp.added);
	setField(L, "expires", tmp.expires);
	setField(L, "adminId", tmp.adminId);
	setField(L, "comment", tmp.comment);
	return 1;
}

int32_t LuaInterface::luaGetBanList(lua_State* L)
{
	// getBanList(type[, value[, param]])
	int32_t param = 0;
	const uint32_t params = lua_gettop(L);
	if (params > 2)
	{
		param = static_cast<int32_t>(popNumber(L));
	}

	uint32_t value = 0;
	if (params > 1)
	{
		value = static_cast<uint32_t>(popNumber(L));
	}

	BansVec bans = IOBan::getInstance()->getList(static_cast<Ban_t>(popNumber(L)), value, param);

	lua_newtable(L);
	uint32_t i = 1;
	for (auto it = bans.begin(); it != bans.end(); ++it, ++i)
	{
		createTable(L, i);
		setField(L, "id", it->id);
		setField(L, "type", it->type);
		setField(L, "value", it->value);
		setField(L, "param", it->param);
		setField(L, "added", it->added);
		setField(L, "expires", it->expires);
		setField(L, "adminId", it->adminId);
		setField(L, "comment", it->comment);
		pushTable(L);
	}
	return 1;
}

int32_t LuaInterface::luaGetExperienceStage(lua_State* L)
{
	// getExperienceStage(level[, divider])
	double divider = 1.0;
	if (lua_gettop(L) > 1)
	{
		divider = popFloatNumber(L);
	}

	const uint32_t level = static_cast<uint32_t>(popNumber(L));
	lua_pushnumber(L, g_game.getExperienceStage(level, divider));
	return 1;
}

int32_t LuaInterface::luaGetDataDir(lua_State* L)
{
	// getDataDir()
	lua_pushstring(L, getFilePath(FILE_TYPE_OTHER, "").c_str());
	return 1;
}

int32_t LuaInterface::luaGetLogsDir(lua_State* L)
{
	// getLogsDir()
	lua_pushstring(L, getFilePath(FILE_TYPE_LOG, "").c_str());
	return 1;
}

int32_t LuaInterface::luaGetConfigFile(lua_State* L)
{
	// getConfigFile()
	lua_pushstring(L, g_config.getString(ConfigManager::CONFIG_FILE).c_str());
	return 1;
}

int32_t LuaInterface::luaDoPlayerSetWalkthrough(lua_State* L)
{
	// doPlayerSetWalkthrough(cid, uid, walkthrough)
	const bool walkthrough = popBoolean(L);
	const uint32_t uid = static_cast<uint32_t>(popNumber(L));

	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDoPlayerSetWalkthrough: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	Player* player = env->getPlayerByUID(static_cast<uint32_t>(popNumber(L)));
	if (!player)
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	Creature* creature = env->getCreatureByUID(uid);
	if (!creature)
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	if (player != creature)
	{
		player->setWalkthrough(creature, walkthrough);
		lua_pushboolean(L, true);
	}
	else
	{
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaDoGuildAddEnemy(lua_State* L)
{
	// doGuildAddEnemy(guild, enemy, war, type)
	War_t war;
	war.type = static_cast<WarType_t>(popNumber(L));
	war.war = static_cast<uint32_t>(popNumber(L));

	const uint32_t enemy = static_cast<uint32_t>(popNumber(L));
	const uint32_t guild = static_cast<uint32_t>(popNumber(L));
	uint32_t count = 0;

	for (auto it = Player::autoList.begin(); it != Player::autoList.end(); ++it)
	{
		if (it->second->isRemoved() || it->second->getGuildId() != guild)
		{
			continue;
		}

		++count;
		it->second->addEnemy(enemy, war);
		g_game.updateCreatureEmblem(it->second);
	}

	lua_pushinteger(L, count);
	return 1;
}

int32_t LuaInterface::luaDoGuildRemoveEnemy(lua_State* L)
{
	// doGuildRemoveEnemy(guild, enemy)
	const uint32_t enemy = static_cast<uint32_t>(popNumber(L));
	const uint32_t guild = static_cast<uint32_t>(popNumber(L));
	uint32_t count = 0;

	for (auto it = Player::autoList.begin(); it != Player::autoList.end(); ++it)
	{
		if (it->second->isRemoved() || it->second->getGuildId() != guild)
		{
			continue;
		}

		++count;
		it->second->removeEnemy(enemy);
		g_game.updateCreatureEmblem(it->second);
	}

	lua_pushinteger(L, count);
	return 1;
}

int32_t LuaInterface::luaDoNpcSellItemDrop(lua_State* L)
{
	// doNpcSellItemDrop(cid, itemid, subtype, amount)
	uint32_t amount = popNumber(L);
	uint8_t subType = popNumber(L);
	uint16_t itemId = popNumber(L);
	uint32_t cid = popNumber(L);

	Player* player = g_game.getPlayerByID(cid);
	if (!player || player->isRemoved())
	{
		lua_pushinteger(L, 0);
		return 1;
	}

	uint32_t delivered = g_game.npcSellItemDrop(player, itemId, subType, amount);
	lua_pushinteger(L, delivered);
	return 1;
}

// Software
int LuaInterface::luaGetNetworkVersion(lua_State* L)
{
	lua_pushfstring(L, "standalone Asio %d.%d.%d", ASIO_VERSION / 100000, ASIO_VERSION / 100 % 1000, ASIO_VERSION % 100);
	return 1;
}

int LuaInterface::luaGetPlatform(lua_State* L)
{
	lua_pushstring(L, OTX_PLATFORM_INFO);
	return 1;
}

int LuaInterface::luaGetCompiler(lua_State* L)
{
#if defined(__clang__)
	lua_pushfstring(L, "Clang %s", __clang_version__);
#elif defined(_MSC_VER)
	lua_pushfstring(L, "Microsoft Visual C++ %d", _MSC_FULL_VER);
#elif defined(__GNUC__)
	lua_pushfstring(L, "GCC %s", __VERSION__);
#else
	lua_pushstring(L, OTX_COMPILER_INFO);
#endif
	return 1;
}

int LuaInterface::luaGetXMLVersion(lua_State* L)
{
	lua_pushfstring(L, "pugixml %d.%d.%d", PUGIXML_VERSION / 1000, PUGIXML_VERSION / 10 % 100, PUGIXML_VERSION % 10);
	return 1;
}

int LuaInterface::luaGetLuaVersion(lua_State* L)
{
	const int version = static_cast<int>(lua_version(L));
	lua_pushfstring(L, "Lua %d.%d", version / 100, version % 100);
	return 1;
}

int LuaInterface::luaGetAdditionalLibraryVersions(lua_State* L)
{
	std::string versions = std::string("MySQL/MariaDB client runtime: ") + mysql_get_client_info();
#ifdef __MPIR_VERSION
	versions += std::string("\nMPIR runtime: ") + mpir_version;
#else
	versions += std::string("\nGMP runtime: ") + gmp_version;
#endif
#ifdef _WIN32
	versions += std::string("\nzlib runtime: ") + zlibVersion();
#endif
#ifdef OTX_ENABLE_WINDOWS_GUI
	versions += "\nDear ImGui headers: " IMGUI_VERSION;
#endif
	lua_pushlstring(L, versions.c_str(), versions.size());
	return 1;
}

int LuaInterface::luaGetServerName(lua_State* L)
{
	lua_pushstring(L, SOFTWARE_NAME);
	return 1;
}

int LuaInterface::luaGetServerVersion(lua_State* L)
{
	lua_pushstring(L, SOFTWARE_VERSION "." MINOR_VERSION);
	return 1;
}

int LuaInterface::luaGetServerCodename(lua_State* L)
{
	lua_pushstring(L, SOFTWARE_CODENAME);
	return 1;
}

int LuaInterface::luaGetServerDevelopers(lua_State* L)
{
	lua_pushstring(L, SOFTWARE_DEVELOPERS);
	return 1;
}

int LuaInterface::luaGetServerArchitecture(lua_State* L)
{
	lua_pushfstring(L, "%d bits", static_cast<int>(sizeof(void*) * CHAR_BIT));
	return 1;
}

int LuaInterface::luaGetServerOS(lua_State* L)
{
#if defined(_WIN32)
	lua_pushstring(L, "Windows");
#elif defined(__linux__)
	lua_pushstring(L, "Linux");
#else
	lua_pushstring(L, "Unknown");
#endif
	return 1;
}

int LuaInterface::luaGetServerBuildDate(lua_State* L)
{
	lua_pushstring(L, __DATE__ " " __TIME__);
	return 1;
}

int LuaInterface::luaGetServerBuildMode(lua_State* L)
{
#ifdef _DEBUG
	lua_pushstring(L, "Debug");
#else
	lua_pushstring(L, "Release");
#endif
	return 1;
}

int LuaInterface::luaGetServerDiagnostics(lua_State* L)
{
#ifdef __ENABLE_SERVER_DIAGNOSTIC__
	lua_createtable(L, 0, 9);
	lua_pushinteger(L, g_game.getPlayersOnline());
	lua_setfield(L, -2, "playersOnline");
	lua_pushinteger(L, Player::playerCount);
	lua_setfield(L, -2, "playerCount");
	lua_pushinteger(L, g_game.getNpcsOnline());
	lua_setfield(L, -2, "npcsOnline");
	lua_pushinteger(L, Npc::npcCount);
	lua_setfield(L, -2, "npcCount");
	lua_pushinteger(L, g_game.getMonstersOnline());
	lua_setfield(L, -2, "monstersOnline");
	lua_pushinteger(L, Monster::monsterCount);
	lua_setfield(L, -2, "monsterCount");
	lua_pushinteger(L, ProtocolGame::protocolGameCount);
	lua_setfield(L, -2, "protocolGameCount");
	lua_pushinteger(L, ProtocolLogin::protocolLoginCount);
	lua_setfield(L, -2, "protocolLoginCount");
	lua_pushinteger(L, static_cast<lua_Integer>(ConnectionManager::getInstance().getConnectionCount()));
	lua_setfield(L, -2, "connectionCount");
#else
	lua_pushboolean(L, false);
#endif
	return 1;
}

int32_t LuaInterface::luaGetConfigValue(lua_State* L)
{
	// getConfigValue(key)
	std::string key = popString(L);
	g_config.getValue(key, L);
	return 1;
}

int32_t LuaInterface::luaGetModList(lua_State* L)
{
	// getModList()
	auto it = ScriptManager::getInstance()->getFirstMod();
	lua_newtable(L);
	uint32_t i = 1;
	for (; it != ScriptManager::getInstance()->getLastMod(); ++it, ++i)
	{
		createTable(L, i);
		setField(L, "name", it->first);
		setField(L, "description", it->second.description);
		setField(L, "file", it->second.file);
		setField(L, "version", it->second.version);
		setField(L, "author", it->second.author);
		setField(L, "contact", it->second.contact);
		setFieldBool(L, "enabled", it->second.enabled);
		pushTable(L);
	}
	return 1;
}

int32_t LuaInterface::luaL_loadmodlib(lua_State* L)
{
	// loadmodlib(lib)
	std::string name = asLowerCaseString(popString(L));
	for (auto it = ScriptManager::getInstance()->getFirstLib(); it != ScriptManager::getInstance()->getLastLib(); ++it)
	{
		if (asLowerCaseString(it->first) != name)
		{
			continue;
		}

		luaL_loadstring(L, it->second.second.c_str());
		lua_pushvalue(L, -1);
		break;
	}
	return 1;
}

int32_t LuaInterface::luaL_domodlib(lua_State* L)
{
	// domodlib(lib)
	std::string name = asLowerCaseString(popString(L));
	for (auto it = ScriptManager::getInstance()->getFirstLib(); it != ScriptManager::getInstance()->getLastLib(); ++it)
	{
		if (asLowerCaseString(it->first) != name)
		{
			continue;
		}

		bool ret = luaL_dostring(L, it->second.second.c_str());
		if (ret)
		{
			error(nullptr, popString(L));
		}

		lua_pushboolean(L, !ret);
		break;
	}
	return 1;
}

int32_t LuaInterface::luaL_dodirectory(lua_State* L)
{
	// dodirectory(dir[, recursively = false[, loadSystems = true]])
	bool recursively = false;
	bool loadSystems = true;
	const int32_t params = lua_gettop(L);
	if (params > 2)
	{
		loadSystems = popBoolean(L);
	}

	if (params > 1)
	{
		recursively = popBoolean(L);
	}

	std::string dir = popString(L);
	if (!getEnv()->getInterface()->loadDirectory(dir, recursively, loadSystems, nullptr))
	{
		errorEx("Failed to load directory " + dir);
		lua_pushboolean(L, false);
	}
	else
	{
		lua_pushboolean(L, true);
	}
	return 1;
}

int32_t LuaInterface::luaL_errors(lua_State* L)
{
	// errors(var)
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaL_errors: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	bool status = env->getInterface()->m_errors;
	env->getInterface()->m_errors = popBoolean(L);
	lua_pushboolean(L, status);
	return 1;
}

#define EXPOSE_LOG(Name, Stream) \
	int32_t LuaInterface::luaStd##Name(lua_State* L) \
	{ \
		StringVec data; \
		for (int32_t i = 0, params = lua_gettop(L); i < params; ++i) \
		{ \
			if (lua_isnil(L, -1)) \
			{ \
				data.push_back("nil"); \
				lua_pop(L, 1); \
			} \
			else if (lua_isboolean(L, -1)) \
			{ \
				data.push_back(popBoolean(L) ? "true" : "false"); \
			} \
			else if (lua_istable(L, -1)) \
			{ \
				/* represent table as "table" */ \
				data.push_back("table"); \
				lua_pop(L, 1); \
			} \
			else if (lua_isfunction(L, -1)) \
			{ \
				/* represent function as "function" */ \
				data.push_back("function"); \
				lua_pop(L, 1); \
			} \
			else \
			{ \
				data.push_back(popString(L)); \
			} \
		} \
		for (auto it = data.rbegin(); it != data.rend(); ++it) \
		{ \
			Stream << (*it) << std::endl; \
		} \
		lua_pushinteger(L, static_cast<lua_Integer>(data.size())); \
		return 1; \
	}

// Logging: expose standard streams to Lua (kept grouped consistently)
EXPOSE_LOG(Cout, std::cout)
EXPOSE_LOG(Clog, std::clog)
EXPOSE_LOG(Cerr, std::cerr)

#undef EXPOSE_LOG

int32_t LuaInterface::luaStdSHA1(lua_State* L)
{
	// std.sha1(string[, upperCase = false])
	bool upperCase = false;
	if (lua_gettop(L) > 1)
	{
		upperCase = popBoolean(L);
	}

	std::string input = popString(L);
	lua_pushstring(L, transformToSHA1(input, upperCase).c_str());
	return 1;
}

int32_t LuaInterface::luaStdCheckName(lua_State* L)
{
	// std.checkName(string[, forceUppercaseOnFirstLetter = true])
	bool forceUppercaseOnFirstLetter = true;
	if (lua_gettop(L) > 1)
	{
		forceUppercaseOnFirstLetter = popBoolean(L);
	}

	std::string name = popString(L);
	lua_pushboolean(L, isValidName(name, forceUppercaseOnFirstLetter));
	return 1;
}

int32_t LuaInterface::luaSystemTime(lua_State* L)
{
	// os.mtime()
	lua_pushinteger(L, OTSYS_TIME());
	return 1;
}

int32_t LuaInterface::luaDatabaseExecute(lua_State* L)
{
	// db.query(query)
	std::ostringstream query;
	query << popString(L);

	lua_pushboolean(L, Database::getInstance()->query(query.str()));
	return 1;
}

int32_t LuaInterface::luaDatabaseStoreQuery(lua_State* L)
{
	// db.storeQuery(query)
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaDatabaseStoreQuery: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	std::ostringstream query;
	query << popString(L);

	if (DBResult* res = Database::getInstance()->storeQuery(query.str()))
	{
		lua_pushinteger(L, env->addResult(res));
	}
	else
	{
		lua_pushboolean(L, false);
	}
	return 1;
}

int32_t LuaInterface::luaDatabaseEscapeString(lua_State* L)
{
	// db.escapeString(str)
	std::string s = popString(L);
	lua_pushstring(L, Database::getInstance()->escapeString(s).c_str());
	return 1;
}

int32_t LuaInterface::luaDatabaseEscapeBlob(lua_State* L)
{
	// db.escapeBlob(s, length)
	// The database escape buffer uses a 32-bit size of 2 * length + 1.
	if (!luaIntegerInRange(L, 2, 0, std::numeric_limits<uint32_t>::max() / 2))
	{
		errorEx("db.escapeBlob: length exceeds the supported range");
		lua_pushboolean(L, false);
		return 1;
	}
	size_t available = 0;
	const char* data = lua_tolstring(L, 1, &available);
	const uint32_t length = static_cast<uint32_t>(lua_tointeger(L, 2));
	if (!data || length > available)
	{
		errorEx("db.escapeBlob: length exceeds the provided string or data is not a string");
		lua_pushboolean(L, false);
		return 1;
	}
	const std::string escaped = Database::getInstance()->escapeBlob(data, length);
	lua_pushlstring(L, escaped.data(), escaped.size());
	return 1;
}

int32_t LuaInterface::luaDatabaseLastInsertId(lua_State* L)
{
	// db.lastInsertId()
	lua_pushnumber(L, static_cast<lua_Number>(Database::getInstance()->getLastInsertId()));
	return 1;
}

int32_t LuaInterface::luaDatabaseStringComparer(lua_State* L)
{
	// db.stringComparer()
	lua_pushstring(L, Database::getInstance()->getStringComparer().c_str());
	return 1;
}

int32_t LuaInterface::luaDatabaseUpdateLimiter(lua_State* L)
{
	// db.updateLimiter()
	lua_pushstring(L, Database::getInstance()->getUpdateLimiter().c_str());
	return 1;
}

int32_t LuaInterface::luaDatabaseConnected(lua_State* L)
{
	// db.connected()
	lua_pushboolean(L, Database::getInstance()->isConnected());
	return 1;
}

int32_t LuaInterface::luaDatabaseTableExists(lua_State* L)
{
	// db.tableExists(table)
	std::string table = popString(L);
	lua_pushboolean(L, DatabaseManager::getInstance()->tableExists(table));
	return 1;
}

static thread_local bool luaAtomicTransactionActive = false;
static bool luaLegacyTransactionActive = false;

int32_t LuaInterface::luaDatabaseTransBegin(lua_State* L)
{
	// db.transBegin()
	Database* db = Database::getInstance();
	std::lock_guard<Database> lock(*db);
	if (luaAtomicTransactionActive || luaLegacyTransactionActive || db->isTransactionActive())
	{
		std::clog << "[Error - db.transBegin] Cannot start a nested transaction." << std::endl;
		lua_pushboolean(L, false);
		return 1;
	}

	const bool started = db->beginTransaction();
	luaLegacyTransactionActive = started;
	lua_pushboolean(L, started);
	return 1;
}

int32_t LuaInterface::luaDatabaseTransRollback(lua_State* L)
{
	// db.transRollback()
	Database* db = Database::getInstance();
	std::lock_guard<Database> lock(*db);
	if (luaAtomicTransactionActive)
	{
		std::clog << "[Error - db.transRollback] Cannot end an atomic callback transaction." << std::endl;
		lua_pushboolean(L, false);
		return 1;
	}
	if (!luaLegacyTransactionActive && db->isTransactionActive())
	{
		std::clog << "[Error - db.transRollback] Cannot end a transaction started outside db.transBegin." << std::endl;
		lua_pushboolean(L, false);
		return 1;
	}

	const bool rolledBack = db->rollback();
	luaLegacyTransactionActive = false;
	if (!rolledBack)
	{
		std::clog << "[Error - db.transRollback] Rollback failed; invalidating database connection." << std::endl;
		db->invalidateConnection();
	}
	lua_pushboolean(L, rolledBack);
	return 1;
}

int32_t LuaInterface::luaDatabaseTransCommit(lua_State* L)
{
	// db.transCommit()
	Database* db = Database::getInstance();
	std::lock_guard<Database> lock(*db);
	if (luaAtomicTransactionActive)
	{
		std::clog << "[Error - db.transCommit] Cannot end an atomic callback transaction." << std::endl;
		lua_pushboolean(L, false);
		return 1;
	}
	if (!luaLegacyTransactionActive && db->isTransactionActive())
	{
		std::clog << "[Error - db.transCommit] Cannot end a transaction started outside db.transBegin." << std::endl;
		lua_pushboolean(L, false);
		return 1;
	}

	const bool committed = db->commit();
	luaLegacyTransactionActive = false;
	if (!committed)
	{
		std::clog << "[Error - db.transCommit] Commit outcome uncertain; attempting rollback." << std::endl;
		if (!db->rollback())
		{
			std::clog << "[Error - db.transCommit] Rollback failed; invalidating database connection." << std::endl;
			db->invalidateConnection();
		}
	}
	lua_pushboolean(L, committed);
	return 1;
}

int32_t LuaInterface::luaDatabaseAtomic(lua_State* L)
{
	luaL_checktype(L, 1, LUA_TFUNCTION);
	if (luaAtomicTransactionActive)
	{
		std::clog << "[Error - db.atomic] Cannot start a nested transaction." << std::endl;
		lua_pushinteger(L, 3);
		return 1;
	}

	Database* db = Database::getInstance();
	std::unique_lock<Database> lock(*db);
	if (luaLegacyTransactionActive || db->isTransactionActive())
	{
		std::clog << "[Error - db.atomic] Cannot start inside another transaction." << std::endl;
		lua_pushinteger(L, 3);
		return 1;
	}

	DBTransaction transaction(db);
	const bool started = transaction.begin();
	lock.unlock();
	if (!started)
	{
		std::clog << "[Error - db.atomic] Cannot begin transaction." << std::endl;
		lua_pushinteger(L, 3);
		return 1;
	}

	luaAtomicTransactionActive = true;
	lua_pushvalue(L, 1);
	const int status = lua_pcall(L, 0, 1, 0);
	luaAtomicTransactionActive = false;
	if (status != 0)
	{
		const char* error = lua_tostring(L, -1);
		std::clog << "[Error - db.atomic] Callback failed: " << (error ? error : "unknown Lua error") << std::endl;
		lua_pop(L, 1);
		lua_pushinteger(L, transaction.rollback() ? 3 : 2);
		return 1;
	}

	const bool proceed = lua_type(L, -1) == LUA_TBOOLEAN && lua_toboolean(L, -1);
	lua_pop(L, 1);
	if (!proceed)
	{
		lua_pushinteger(L, transaction.rollback() ? 1 : 2);
		return 1;
	}

	bool rolledBack = false;
	if (!transaction.commit(&rolledBack))
	{
		std::clog << "[Error - db.atomic] Commit outcome uncertain." << std::endl;
		lua_pushinteger(L, 2);
		return 1;
	}

	lua_pushinteger(L, 0);
	return 1;
}

#define CHECK_RESULT() \
	if (!res) \
	{ \
		lua_pushboolean(L, false); \
		return 1; \
	}

int32_t LuaInterface::luaResultGetDataInt(lua_State* L)
{
	// result.getDataInt(res, s)
	const std::string s = popString(L);
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaResultGetDataInt: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	DBResult* res = env->getResultByID(static_cast<uint32_t>(popNumber(L)));
	CHECK_RESULT()

	lua_pushinteger(L, static_cast<lua_Integer>(res->getDataInt(s)));
	return 1;
}

int32_t LuaInterface::luaResultGetDataLong(lua_State* L)
{
	// result.getDataLong(res, s)
	const std::string s = popString(L);
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaResultGetDataLong: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	DBResult* res = env->getResultByID(static_cast<uint32_t>(popNumber(L)));
	CHECK_RESULT()

	lua_pushinteger(L, static_cast<lua_Integer>(res->getDataLong(s)));
	return 1;
}

int32_t LuaInterface::luaResultGetDataString(lua_State* L)
{
	// result.getDataString(res, s)
	const std::string s = popString(L);
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaResultGetDataString: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	DBResult* res = env->getResultByID(static_cast<uint32_t>(popNumber(L)));
	CHECK_RESULT()

	lua_pushstring(L, res->getDataString(s).c_str());
	return 1;
}

int32_t LuaInterface::luaResultGetDataStream(lua_State* L)
{
	// result.getDataStream(res, s)
	const std::string s = popString(L);
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaResultGetDataStream: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	DBResult* res = env->getResultByID(static_cast<uint32_t>(popNumber(L)));
	CHECK_RESULT()

	uint64_t length = 0;
	const char* stream = res->getDataStream(s, length);
	if (!stream)
	{
		lua_pushnil(L);
		lua_pushnumber(L, 0);
		return 2;
	}
	if (length > std::numeric_limits<size_t>::max())
	{
		errorEx("result.getDataStream: data is too large");
		lua_pushboolean(L, false);
		return 1;
	}
	lua_pushlstring(L, stream, static_cast<size_t>(length));
	lua_pushnumber(L, static_cast<lua_Number>(length));
	return 2;
}

int32_t LuaInterface::luaResultNext(lua_State* L)
{
	// result.next(res)
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaResultNext: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	DBResult* res = env->getResultByID(static_cast<uint32_t>(popNumber(L)));
	CHECK_RESULT()

	lua_pushboolean(L, res->next());
	return 1;
}

int32_t LuaInterface::luaResultFree(lua_State* L)
{
	// result.free(res)
	const uint32_t rid = static_cast<uint32_t>(popNumber(L));
	ScriptEnviroment* env = getEnv();
	if (!env)
	{
		errorEx("luaResultFree: script environment not available");
		lua_pushboolean(L, false);
		return 1;
	}

	DBResult* res = env->getResultByID(rid);
	CHECK_RESULT()

	lua_pushboolean(L, env->removeResult(rid));
	return 1;
}

#undef CHECK_RESULT

int32_t LuaInterface::luaBitNot(lua_State* L)
{
	int32_t number = static_cast<int32_t>(popNumber(L));
	lua_pushinteger(L, ~number);
	return 1;
}

int32_t LuaInterface::luaBitUNot(lua_State* L)
{
	uint64_t number = static_cast<uint64_t>(popNumber(L));
	lua_pushnumber(L, static_cast<lua_Number>(~number));
	return 1;
}

#define MULTI_OPERATOR(type, name, op) \
	int32_t LuaInterface::luaBit##name(lua_State* L) \
	{ \
		const int32_t params = lua_gettop(L); \
		if (params < 1) \
		{ \
			lua_pushinteger(L, 0); \
			return 1; \
		} \
		type value = static_cast<type>(popNumber(L)); \
		for (int32_t i = 2; i <= params; ++i) \
		{ \
			value op static_cast<type>(popNumber(L)); \
		} \
		lua_pushinteger(L, value); \
		return 1; \
	}

MULTI_OPERATOR(int32_t, And, &=)
MULTI_OPERATOR(int32_t, Or, |=)
MULTI_OPERATOR(int32_t, Xor, ^=)
MULTI_OPERATOR(uint32_t, UAnd, &=)
MULTI_OPERATOR(uint32_t, UOr, |=)
MULTI_OPERATOR(uint32_t, UXor, ^=)

#undef MULTI_OPERATOR

#define SHIFT_OPERATOR(name, expression, signedResult) \
	int32_t LuaInterface::luaBit##name(lua_State* L) \
	{ \
		if (!luaIntegerInRange(L, -1, 0, 31)) \
		{ \
			errorEx("bit shift count must be an integer between 0 and 31"); \
			lua_pushboolean(L, false); \
			return 1; \
		} \
		if (!lua_isinteger(L, -2) && !lua_isboolean(L, -2)) \
		{ \
			const double input = lua_tonumber(L, -2); \
			if (!lua_isnumber(L, -2) || !std::isfinite(input) || input < -std::ldexp(1.0, 63) || input >= std::ldexp(1.0, 63)) \
			{ \
				errorEx("bit shift value is not a representable integer"); \
				lua_pushboolean(L, false); \
				return 1; \
			} \
		} \
		const uint32_t shift = static_cast<uint32_t>(popNumber(L)); \
		const uint32_t value = static_cast<uint32_t>(popNumber(L)); \
		const uint32_t bits = (expression); \
		const int64_t result = signedResult && bits > static_cast<uint32_t>(std::numeric_limits<int32_t>::max()) \
			? static_cast<int64_t>(bits) - (int64_t(1) << 32) : static_cast<int64_t>(bits); \
		lua_pushinteger(L, static_cast<lua_Integer>(result)); \
		return 1; \
	}

SHIFT_OPERATOR(LeftShift, value << shift, true)
SHIFT_OPERATOR(RightShift, (value & 0x80000000u) ? ~(~value >> shift) : (value >> shift), true)
SHIFT_OPERATOR(ULeftShift, value << shift, false)
SHIFT_OPERATOR(URightShift, value >> shift, false)

#undef SHIFT_OPERATOR

int32_t LuaInterface::luaDoPlayerValidateLevelChange(lua_State* L)
{
	// doPlayerValidateLevelChange(cid, targetLevel)
	if (!luaIntegerInRange(L, -1, 1, std::numeric_limits<uint32_t>::max()))
	{
		lua_pushboolean(L, false);
		return 1;
	}
	const uint32_t target = static_cast<uint32_t>(popNumber(L));
	if (!luaIntegerInRange(L, -1, 0, std::numeric_limits<uint32_t>::max()))
	{
		lua_pushboolean(L, false);
		return 1;
	}
	const uint32_t uid = static_cast<uint32_t>(popNumber(L));
	ScriptEnviroment* env = getEnv();
	Player* player = env ? env->getPlayerByUID(uid) : nullptr;
	lua_pushboolean(L, player && player->canApplyLevelChange(target));
	return 1;
}

int32_t LuaInterface::luaDoPlayerAdvanceOneSkill(lua_State* L)
{
	// doPlayerAdvanceOneSkill(cid, skill)
	const auto fail = [L](const char* reason) {
		lua_pushboolean(L, false);
		lua_pushstring(L, reason);
		return 2;
	};
	if (!luaIntegerInRange(L, -1, SKILL_FIRST, SKILL__MAGLEVEL))
		return fail("invalid skill");
	const int32_t skill = static_cast<int32_t>(popNumber(L));
	if (!luaIntegerInRange(L, -1, 0, std::numeric_limits<uint32_t>::max()))
		return fail("invalid player uid");
	const uint32_t uid = static_cast<uint32_t>(popNumber(L));
	ScriptEnviroment* env = getEnv();
	Player* player = env ? env->getPlayerByUID(uid) : nullptr;
	if (!player || !player->vocation)
		return fail("player or vocation unavailable");

	uint64_t required;
	bool success;
	if (skill == SKILL__MAGLEVEL)
	{
		const uint32_t level = player->magLevel;
		if (level == std::numeric_limits<uint32_t>::max() ||
			!player->vocation->tryGetReqMana(level + 1, required) || required < player->manaSpent)
			return fail("invalid or unavailable mana requirement");
		const uint64_t amount = required - player->manaSpent;
		success = player->addManaSpent(amount, false, amount == 0);
		if (!success || player->magLevel != level + 1)
			return fail("magic level change failed or was applied only partially");
	}
	else
	{
		const uint64_t level = player->skills[skill][SKILL_LEVEL];
		if (level >= static_cast<uint64_t>(std::numeric_limits<int32_t>::max()) ||
			!player->vocation->tryGetReqSkillTries(skill, static_cast<int32_t>(level + 1), required) ||
			required < player->skills[skill][SKILL_TRIES])
			return fail("invalid or unavailable skill requirement");
		const uint64_t amount = required - player->skills[skill][SKILL_TRIES];
		success = player->addSkillAdvance(static_cast<skills_t>(skill), amount, false, amount == 0);
		if (!success || player->skills[skill][SKILL_LEVEL] != level + 1)
			return fail("skill change failed or was applied only partially");
	}
	lua_pushboolean(L, true);
	return 1;
}
