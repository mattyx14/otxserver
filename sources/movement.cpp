/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Movement system: Core handling of creature and player movement.
 * Responsible for pathfinding, tile stepping, speed adjustments,
 * field interactions (energy, fire, poison), and synchronization
 * of movement events with the game engine.
 */

#include "otpch.h"

#include "movement.h"
#include "tools.h"
#include "creature.h"
#include "player.h"
#include "tile.h"
#include "vocation.h"
#include "combat.h"
#include "game.h"

extern Game g_game;
extern MoveEvents* g_moveEvents;

namespace
{
inline float percentScale(const int32_t percent) noexcept
{
	return static_cast<float>(percent - 100) / 100.0f;
}

inline ConditionId_t condId(const slots_t slot) noexcept
{
	return static_cast<ConditionId_t>(slot);
}
}

MoveEvent* MoveEventScript::event = nullptr;

void MoveEventScript::registerFunctions()
{
	LuaInterface::registerFunctions();
	lua_register(m_luaState, "callFunction", MoveEventScript::luaCallFunction);
}

int32_t MoveEventScript::luaCallFunction(lua_State* L)
{
	MoveEvent* moveEvent = MoveEventScript::event;
	if (!moveEvent)
	{
		error(__FUNCTION__, "MoveEvent not set!");
		lua_pushboolean(L, false);
		return 1;
	}

	switch (moveEvent->getEventType())
	{
		case MOVE_EVENT_EQUIP:
		case MOVE_EVENT_DE_EQUIP:
		{
			ScriptEnviroment* env = getEnv();
			const bool boolean = popBoolean(L);
			const slots_t slot = static_cast<slots_t>(popNumber(L));

			Item* item = env->getItemByUID(popNumber(L));
			if (!item)
			{
				error(__FUNCTION__, getError(LUA_ERROR_ITEM_NOT_FOUND));
				lua_pushboolean(L, false);
				return 1;
			}

			Player* player = env->getPlayerByUID(popNumber(L));
			if (!player)
			{
				error(__FUNCTION__, getError(LUA_ERROR_PLAYER_NOT_FOUND));
				lua_pushboolean(L, false);
				return 1;
			}

			if (moveEvent->getEventType() != MOVE_EVENT_EQUIP)
				lua_pushboolean(L, MoveEvent::DeEquipItem(moveEvent, player, item, slot, boolean));
			else
				lua_pushboolean(L, MoveEvent::EquipItem(moveEvent, player, item, slot, boolean));

			return 1;
		}

		case MOVE_EVENT_STEP_IN:
		{
			ScriptEnviroment* env = getEnv();
			Item* item = env->getItemByUID(popNumber(L));
			if (!item)
			{
				error(__FUNCTION__, getError(LUA_ERROR_ITEM_NOT_FOUND));
				lua_pushboolean(L, false);
				return 1;
			}

			Creature* creature = env->getCreatureByUID(popNumber(L));
			if (!creature)
			{
				error(__FUNCTION__, getError(LUA_ERROR_CREATURE_NOT_FOUND));
				lua_pushboolean(L, false);
				return 1;
			}

			lua_pushboolean(L, MoveEvent::StepInField(creature, item));
			return 1;
		}

		case MOVE_EVENT_ADD_ITEM:
		{
			ScriptEnviroment* env = getEnv();
			Item* item = env->getItemByUID(popNumber(L));
			if (!item)
			{
				error(__FUNCTION__, getError(LUA_ERROR_ITEM_NOT_FOUND));
				lua_pushboolean(L, false);
				return 1;
			}

			lua_pushboolean(L, MoveEvent::AddItemField(item));
			return 1;
		}

		default:
			break;
	}

	error(__FUNCTION__, "callFunction not available for current event.");
	lua_pushboolean(L, false);
	return 1;
}

MoveEvents::MoveEvents() : m_lastCacheTile(nullptr)
{
	m_interface.initState();
}

void MoveEvents::clearMap(MoveListMap& map)
{
	for (auto& kv : map)
	{
		for (int32_t i = MOVE_EVENT_FIRST; i <= MOVE_EVENT_LAST; ++i)
		{
			auto& moveEventList = kv.second.moveEvent[i];
			for (auto* e : moveEventList)
				delete e;

			moveEventList.clear();
		}
	}

	map.clear();
}

void MoveEvents::clear()
{
	clearMap(m_itemIdMap);
	clearMap(m_actionIdMap);
	clearMap(m_uniqueIdMap);

	for (auto& kv : m_positionMap)
	{
		for (int32_t i = MOVE_EVENT_FIRST; i <= MOVE_EVENT_LAST; ++i)
		{
			auto& moveEventList = kv.second.moveEvent[i];
			for (auto* e : moveEventList)
				delete e;

			moveEventList.clear();
		}
	}

	m_positionMap.clear();
	m_interface.reInitState();

	m_lastCacheTile = nullptr;
	m_lastCacheItemVector.clear();
}

Event* MoveEvents::getEvent(const std::string& nodeName)
{
	const std::string tmpNodeName = asLowerCaseString(nodeName);
	if (tmpNodeName == "movevent" || tmpNodeName == "moveevent" || tmpNodeName == "movement")
		return new MoveEvent(&m_interface);

	return nullptr;
}

bool MoveEvents::registerEvent(Event* event, pugi::xml_node p, bool override)
{
	auto* moveEvent = dynamic_cast<MoveEvent*>(event);
	if (!moveEvent)
		return false;

	std::string titleItem;
	auto eventType = moveEvent->getEventType();
	if ((eventType == MOVE_EVENT_ADD_ITEM || eventType == MOVE_EVENT_REMOVE_ITEM) && readXMLString(p, "tileitem", titleItem) &&
		booleanString(titleItem))
	{
		if (eventType == MOVE_EVENT_ADD_ITEM)
			moveEvent->setEventType(MOVE_EVENT_ADD_TILEITEM);
		else
			moveEvent->setEventType(MOVE_EVENT_REMOVE_TILEITEM);
	}

	bool success = true;
	const bool equip = (moveEvent->getEventType() == MOVE_EVENT_EQUIP);

	auto applyEquipAttributes = [&](const int32_t id)
	{
		if (!equip)
			return;

		auto& it = Item::items.getItemType(id);
		it.wieldInfo = moveEvent->getWieldInfo();
		it.minReqLevel = moveEvent->getReqLevel();
		it.minReqMagicLevel = moveEvent->getReqMagLv();
		it.vocationString = moveEvent->getVocationString();
	};

	std::string itemIdStr;
	std::string itemIdFunction;
	if (readXMLString(p, "itemidfunction", itemIdFunction))
	{
		lua_State* state = m_interface.getState();
		lua_getglobal(state, itemIdFunction.c_str());
		if (!lua_isfunction(state, -1))
		{
			std::clog << "[Error - MoveEvents::registerEvent] Missing item ID function: " << itemIdFunction << '\n';
			lua_pop(state, 1);
			return false;
		}
		if (lua_pcall(state, 0, 1, 0) != LUA_OK)
		{
			const char* error = lua_tostring(state, -1);
			std::clog << "[Error - MoveEvents::registerEvent] " << itemIdFunction << ": "
				<< (error ? error : "Lua function failed") << '\n';
			lua_pop(state, 1);
			return false;
		}
		if (!lua_istable(state, -1))
		{
			std::clog << "[Error - MoveEvents::registerEvent] " << itemIdFunction << " must return an item ID array.\n";
			lua_pop(state, 1);
			return false;
		}
		const size_t count = lua_rawlen(state, -1);
		IntegerVec ids;
		bool valid = count > 0 && count <= 65535;
		lua_pushnil(state);
		while (lua_next(state, -2) != 0)
		{
			if (!lua_isinteger(state, -2) || lua_tointeger(state, -2) < 1 ||
				static_cast<size_t>(lua_tointeger(state, -2)) > count || !lua_isinteger(state, -1) ||
				lua_tointeger(state, -1) < 1 || lua_tointeger(state, -1) > 65535)
			{
				valid = false;
			}
			else
			{
				const int32_t id = static_cast<int32_t>(lua_tointeger(state, -1));
				if (std::find(ids.begin(), ids.end(), id) != ids.end())
					valid = false;
				ids.push_back(id);
			}
			lua_pop(state, 1);
		}
		lua_pop(state, 1);
		if (!valid || ids.size() != count)
		{
			std::clog << "[Error - MoveEvents::registerEvent] " << itemIdFunction << " returned an invalid item ID array.\n";
			return false;
		}
		for (const int32_t id : ids)
		{
			addEvent(new MoveEvent(moveEvent), id, m_itemIdMap, override);
			applyEquipAttributes(id);
		}
	}

	if (readXMLString(p, "itemid", itemIdStr))
	{
		IntegerVec itemIds;
		if (parseIntegerVec(itemIdStr, itemIds) && !itemIds.empty())
		{
			for (const auto id : itemIds)
			{
				addEvent(new MoveEvent(moveEvent), id, m_itemIdMap, override);
				applyEquipAttributes(id);
			}
		}
		else
		{
			std::clog << "[Warning - MoveEvents::registerEvent] Malformed entry (itemid: \"" << itemIdStr << "\")\n";
			success = false;
		}
	}

	std::string fromIdsStr, toIdsStr;
	if (readXMLString(p, "fromid", fromIdsStr) && readXMLString(p, "toid", toIdsStr))
	{
		IntegerVec fromIds, toIds;
		if (parseIntegerVec(fromIdsStr, fromIds) && parseIntegerVec(toIdsStr, toIds) && fromIds.size() == toIds.size())
		{
			for (size_t i = 0; i < fromIds.size(); ++i)
			{
				for (int32_t id = fromIds[i]; id <= toIds[i]; ++id)
				{
					addEvent(new MoveEvent(moveEvent), id, m_itemIdMap, override);
					applyEquipAttributes(id);
				}
			}
		}
		else
		{
			std::clog << "[Warning - MoveEvents::registerEvent] Malformed entry (fromid: \"" << fromIdsStr << "\", toid: \"" << toIdsStr
				<< "\")\n";
			success = false;
		}
	}

	std::string uniqueIdStr;
	if (readXMLString(p, "uniqueid", uniqueIdStr))
	{
		IntegerVec uniqueIds;
		if (parseIntegerVec(uniqueIdStr, uniqueIds) && !uniqueIds.empty())
		{
			for (const auto uid : uniqueIds)
				addEvent(new MoveEvent(moveEvent), uid, m_uniqueIdMap, override);
		}
		else
		{
			std::clog << "[Warning - MoveEvents::registerEvent] Malformed entry (uniqueid: \"" << uniqueIdStr << "\")\n";
			success = false;
		}
	}

	std::string fromUidStr, toUidStr;
	if (readXMLString(p, "fromuid", fromUidStr) && readXMLString(p, "touid", toUidStr))
	{
		IntegerVec fromUids, toUids;
		if (parseIntegerVec(fromUidStr, fromUids) && parseIntegerVec(toUidStr, toUids) && fromUids.size() == toUids.size())
		{
			for (size_t i = 0; i < fromUids.size(); ++i)
			{
				for (int32_t uid = fromUids[i]; uid <= toUids[i]; ++uid)
					addEvent(new MoveEvent(moveEvent), uid, m_uniqueIdMap, override);
			}
		}
		else
		{
			std::clog << "[Warning - MoveEvents::registerEvent] Malformed entry (fromuid: \"" << fromUidStr << "\", touid: \"" << toUidStr
				<< "\")\n";
			success = false;
		}
	}

	std::string aidStr;
	if (readXMLString(p, "actionid", aidStr) || readXMLString(p, "aid", aidStr))
	{
		IntegerVec aids;
		if (parseIntegerVec(aidStr, aids) && !aids.empty())
		{
			for (const auto aid : aids)
				addEvent(new MoveEvent(moveEvent), aid, m_actionIdMap, override);
		}
		else
		{
			std::clog << "[Warning - MoveEvents::registerEvent] Malformed entry (actionid/aid: \"" << aidStr << "\")\n";
			success = false;
		}
	}

	std::string fromAidStr, toAidStr;
	if (readXMLString(p, "fromaid", fromAidStr) && readXMLString(p, "toaid", toAidStr))
	{
		IntegerVec fromAids, toAids;
		if (parseIntegerVec(fromAidStr, fromAids) && parseIntegerVec(toAidStr, toAids) && fromAids.size() == toAids.size())
		{
			for (size_t i = 0; i < fromAids.size(); ++i)
			{
				for (int32_t aid = fromAids[i]; aid <= toAids[i]; ++aid)
					addEvent(new MoveEvent(moveEvent), aid, m_actionIdMap, override);
			}
		}
		else
		{
			std::clog << "[Warning - MoveEvents::registerEvent] Malformed entry (fromaid: \"" << fromAidStr << "\", toaid: \"" << toAidStr
				<< "\")\n";
			success = false;
		}
	}

	std::string posStr;
	if (readXMLString(p, "pos", posStr) || readXMLString(p, "position", posStr))
	{
		const auto positions = explodeString(posStr, ";");
		for (const auto& position : positions)
		{
			IntegerVec coordinates;
			if (parseIntegerVec(position, coordinates) && coordinates.size() > 2)
			{
				addEvent(new MoveEvent(moveEvent), Position(coordinates[0], coordinates[1], coordinates[2]), m_positionMap, override);
			}
			else
			{
				std::clog << "[Warning - MoveEvents::registerEvent] Malformed entry (pos: \"" << position << "\")\n";
				success = false;
			}
		}
	}

	if (success)
		delete moveEvent;

	return success;
}

void MoveEvents::addEvent(MoveEvent* moveEvent, int32_t id, MoveListMap& map, bool override)
{
	auto it = map.find(id);
	if (it != map.end())
	{
		auto& moveEventList = it->second.moveEvent[moveEvent->getEventType()];
		for (auto*& e : moveEventList)
		{
			if (e->getSlot() != moveEvent->getSlot())
				continue;

			if (override)
			{
				delete e;
				e = moveEvent;
			}
			else
			{
				std::clog << "[Warning - MoveEvents::addEvent] Duplicate move event found: " << id << '\n';
				delete moveEvent;
			}
			return;
		}

		moveEventList.push_back(moveEvent);
	}
	else
	{
		MoveEventList moveEventList;
		moveEventList.moveEvent[moveEvent->getEventType()].push_back(moveEvent);
		map.emplace(id, std::move(moveEventList));
	}
}

MoveEvent* MoveEvents::getEvent(Item* item, uint16_t uniqueId, uint16_t actionId, MoveEvent_t eventType)
{
	if (uniqueId)
	{
		auto it = m_uniqueIdMap.find(uniqueId);
		if (it != m_uniqueIdMap.end())
		{
			auto& moveEventList = it->second.moveEvent[eventType];
			if (!moveEventList.empty())
				return moveEventList.front();
		}
	}

	if (actionId)
	{
		auto it = m_actionIdMap.find(actionId);
		if (it != m_actionIdMap.end())
		{
			auto& moveEventList = it->second.moveEvent[eventType];
			if (!moveEventList.empty())
				return moveEventList.front();
		}
	}

	if (!item)
		return nullptr;

	auto it = m_itemIdMap.find(item->getID());
	if (it != m_itemIdMap.end())
	{
		auto& moveEventList = it->second.moveEvent[eventType];
		if (!moveEventList.empty())
			return moveEventList.front();
	}

	return nullptr;
}

bool MoveEvents::registerConfiguredEvent(Event* event, pugi::xml_node node, bool overrideEvent)
{
	return registerEvent(event, node, overrideEvent);
}

void MoveEvents::clearConfiguredEvents()
{
	clear();
}

bool MoveEvents::removeItemEquipEvents(uint32_t itemId)
{
	auto it = m_itemIdMap.find(itemId);
	if (it == m_itemIdMap.end())
		return false;

	bool removed = false;
	for (const auto type : {MOVE_EVENT_EQUIP, MOVE_EVENT_DE_EQUIP})
	{
		auto& events = it->second.moveEvent[type];
		removed = removed || !events.empty();
		for (auto* event : events)
			delete event;

		events.clear();
	}

	return removed;
}

void MoveEvents::restoreItemEquipDescription(uint32_t itemId)
{
	const auto it = m_itemIdMap.find(itemId);
	if (it == m_itemIdMap.end() || it->second.moveEvent[MOVE_EVENT_EQUIP].empty())
		return;

	const MoveEvent* event = it->second.moveEvent[MOVE_EVENT_EQUIP].back();
	auto& item = Item::items.getItemType(itemId);
	item.wieldInfo = event->getWieldInfo();
	item.minReqLevel = event->getReqLevel();
	item.minReqMagicLevel = event->getReqMagLv();
	item.vocationString = event->getVocationString();
}

MoveEvent* MoveEvents::getEvent(Item* item, MoveEvent_t eventType, slots_t slot)
{
	if (!item)
		return nullptr;

	uint32_t slotp = 0;
	switch (slot)
	{
		case SLOT_HEAD:
			slotp = SLOTP_HEAD;
			break;
		case SLOT_NECKLACE:
			slotp = SLOTP_NECKLACE;
			break;
		case SLOT_BACKPACK:
			slotp = SLOTP_BACKPACK;
			break;
		case SLOT_ARMOR:
			slotp = SLOTP_ARMOR;
			break;
		case SLOT_RIGHT:
			slotp = SLOTP_RIGHT;
			break;
		case SLOT_LEFT:
			slotp = SLOTP_LEFT;
			break;
		case SLOT_LEGS:
			slotp = SLOTP_LEGS;
			break;
		case SLOT_FEET:
			slotp = SLOTP_FEET;
			break;
		case SLOT_AMMO:
			slotp = SLOTP_AMMO;
			break;
		case SLOT_RING:
			slotp = SLOTP_RING;
			break;
		default:
			break;
	}

	if (slotp == 0)
		return nullptr;

	auto it = m_itemIdMap.find(item->getID());
	if (it == m_itemIdMap.end())
		return nullptr;

	auto& moveEventList = it->second.moveEvent[eventType];
	for (auto* e : moveEventList)
	{
		if ((e->getSlot() & slotp) != 0)
			return e;
	}

	return nullptr;
}

void MoveEvents::addEvent(MoveEvent* moveEvent, Position pos, MovePosListMap& map, bool override)
{
	auto it = map.find(pos);
	if (it != map.end())
	{
		auto& moveEventList = it->second.moveEvent[moveEvent->getEventType()];
		if (!moveEventList.empty())
		{
			if (!override)
			{
				std::clog << "[Warning - MoveEvents::addEvent] Duplicate move event found at position: " << pos << '\n';
				delete moveEvent;
				return;
			}

			for (auto* e : moveEventList)
				delete e;

			moveEventList.clear();
		}

		moveEventList.push_back(moveEvent);
	}
	else
	{
		MoveEventList moveEventList;
		moveEventList.moveEvent[moveEvent->getEventType()].push_back(moveEvent);
		map.emplace(pos, std::move(moveEventList));
	}
}

MoveEvent* MoveEvents::getEvent(const Tile* tile, MoveEvent_t eventType)
{
	if (!tile)
		return nullptr;

	auto it = m_positionMap.find(tile->getPosition());
	if (it == m_positionMap.end())
		return nullptr;

	auto& moveEventList = it->second.moveEvent[eventType];
	return moveEventList.empty() ? nullptr : moveEventList.front();
}

bool MoveEvents::hasEquipEvent(Item* item)
{
	if (!item)
		return false;

	const auto uniqueId = item->getUniqueId();
	const auto actionId = item->getActionId();

	auto* equipEvent = getEvent(item, uniqueId, actionId, MOVE_EVENT_EQUIP);
	if (!equipEvent || equipEvent->isScripted())
		return false;

	auto* deEquipEvent = getEvent(item, uniqueId, actionId, MOVE_EVENT_DE_EQUIP);
	return deEquipEvent && !deEquipEvent->isScripted();
}

bool MoveEvents::hasTileEvent(Item* item)
{
	if (!item)
		return false;

	const auto uniqueId = item->getUniqueId();
	const auto actionId = item->getActionId();

	return getEvent(item, uniqueId, actionId, MOVE_EVENT_STEP_IN) || getEvent(item, uniqueId, actionId, MOVE_EVENT_STEP_OUT) ||
		getEvent(item, uniqueId, actionId, MOVE_EVENT_STEP_CHECK) ||
		getEvent(item, uniqueId, actionId, MOVE_EVENT_ADD_TILEITEM) || getEvent(item, uniqueId, actionId, MOVE_EVENT_REMOVE_TILEITEM);
}

uint32_t MoveEvents::onCreatureMove(Creature* actor, Creature* creature, const Tile* fromTile, const Tile* toTile, bool isStepping, bool isCheck)
{
	const auto eventType = isCheck ? MOVE_EVENT_STEP_CHECK : (isStepping ? MOVE_EVENT_STEP_IN : MOVE_EVENT_STEP_OUT);
	const Tile* tile = isStepping ? toTile : fromTile;

	Position fromPos;
	if (fromTile)
		fromPos = fromTile->getPosition();

	Position toPos;
	if (toTile)
		toPos = toTile->getPosition();

	uint32_t ret = 1u;

	if (auto* moveEvent = getEvent(tile, eventType))
		ret &= moveEvent->fireStepEvent(actor, creature, nullptr, Position(), fromPos, toPos);

	if (!tile)
		return ret;

	const auto& tilePos = tile->getPosition();

	if (m_lastCacheTile == tile)
	{
		for (auto* tileItem : m_lastCacheItemVector)
		{
			if (!tileItem)
				continue;

			if (auto* moveEvent = getEvent(tileItem, tileItem->getUniqueId(), tileItem->getActionId(), eventType))
			{
				ret &= moveEvent->fireStepEvent(actor, creature, tileItem, tilePos, fromPos, toPos);
			}
		}

		return ret;
	}

	invalidateTileCache(tile);

	for (int32_t i = tile->__getFirstIndex(), j = tile->__getLastIndex(); i < j; ++i)
	{
		auto* thing = tile->__getThing(i);
		if (!thing)
			continue;

		auto* tileItem = thing->getItem();
		if (!tileItem)
			continue;

		if (auto* moveEvent = getEvent(tileItem, tileItem->getUniqueId(), tileItem->getActionId(), eventType))
		{
			cachePushUnique(tileItem);
			ret &= moveEvent->fireStepEvent(actor, creature, tileItem, tilePos, fromPos, toPos);
		}
		else if (hasTileEvent(tileItem))
		{
			cachePushUnique(tileItem);
		}
	}

	return ret;
}

bool MoveEvents::onPlayerEquip(Player* player, Item* item, slots_t slot, bool isCheck)
{
	if (!player || !item)
		return true;

	if (auto* moveEvent = getEvent(item, MOVE_EVENT_EQUIP, slot))
		return moveEvent->fireEquip(player, item, slot, isCheck);

	return true;
}

ReturnValue MoveEvents::getEquipFailure(Player* player, Item* item, slots_t slot)
{
	if (player && item && !player->hasFlag(PlayerFlag_IgnoreEquipCheck))
	{
		const auto* event = getEvent(item, MOVE_EVENT_EQUIP, slot);
		if (event && !event->isScripted() && !event->getVocEquipMap().empty() &&
			event->getVocEquipMap().find(player->getVocationId()) == event->getVocEquipMap().end())
			return RET_YOURVOCATIONCANNOTUSETHISITEM;

		if (event && !event->isScripted() && player->getLevel() < static_cast<uint32_t>(event->getReqLevel()))
			return RET_NOTENOUGHLEVEL;
	}

	return RET_CANNOTBEDRESSED;
}

bool MoveEvents::onPlayerDeEquip(Player* player, Item* item, slots_t slot, bool isRemoval)
{
	if (!player || !item)
		return true;

	if (auto* moveEvent = getEvent(item, MOVE_EVENT_DE_EQUIP, slot))
		return moveEvent->fireEquip(player, item, slot, isRemoval);

	return true;
}

uint32_t MoveEvents::onItemMove(Creature* actor, Item* item, Tile* tile, bool isAdd)
{
	const auto eventType = isAdd ? MOVE_EVENT_ADD_ITEM : MOVE_EVENT_REMOVE_ITEM;
	const auto tileEventType = isAdd ? MOVE_EVENT_ADD_TILEITEM : MOVE_EVENT_REMOVE_TILEITEM;

	uint32_t ret = 1u;

	if (auto* moveEvent = getEvent(tile, eventType))
		ret &= moveEvent->fireAddRemItem(actor, item, nullptr, tile ? tile->getPosition() : Position());

	if (auto* moveEvent = getEvent(item, item ? item->getUniqueId() : 0, item ? item->getActionId() : 0, eventType))
	{
		ret &= moveEvent->fireAddRemItem(actor, item, nullptr, tile ? tile->getPosition() : Position());
	}

	if (!tile)
		return ret;

	const auto& tilePos = tile->getPosition();

	if (m_lastCacheTile == tile)
	{
		for (auto* tileItem : m_lastCacheItemVector)
		{
			if (!tileItem || tileItem == item)
				continue;

			if (auto* moveEvent = getEvent(tileItem, tileItem->getUniqueId(), tileItem->getActionId(), tileEventType))
			{
				ret &= moveEvent->fireAddRemItem(actor, item, tileItem, tilePos);
			}
		}

		return ret;
	}

	invalidateTileCache(tile);

	for (int32_t i = tile->__getFirstIndex(), j = tile->__getLastIndex(); i < j; ++i)
	{
		auto* thing = tile->__getThing(i);
		if (!thing)
			continue;

		auto* tileItem = thing->getItem();
		if (!tileItem || tileItem == item)
			continue;

		if (auto* moveEvent = getEvent(tileItem, tileItem->getUniqueId(), tileItem->getActionId(), tileEventType))
		{
			cachePushUnique(tileItem);
			ret &= moveEvent->fireAddRemItem(actor, item, tileItem, tilePos);
		}
		else if (hasTileEvent(tileItem))
		{
			cachePushUnique(tileItem);
		}
	}

	return ret;
}

void MoveEvents::onAddTileItem(const Tile* tile, Item* item)
{
	if (m_lastCacheTile != tile)
		return;

	if (!cacheHasItem(item) && hasTileEvent(item))
		m_lastCacheItemVector.push_back(item);
}

void MoveEvents::onRemoveTileItem(const Tile* tile, Item* item)
{
	if (m_lastCacheTile != tile)
		return;

	for (auto*& cachedItem : m_lastCacheItemVector)
	{
		if (cachedItem == item)
		{
			cachedItem = nullptr;
			break;
		}
	}

	size_t nulls = 0;
	for (auto* it : m_lastCacheItemVector)
	{
		if (!it)
			++nulls;
	}

	if (m_lastCacheItemVector.size() > 16 && nulls * 4 >= m_lastCacheItemVector.size())
	{
		m_lastCacheItemVector.erase(
			std::remove(m_lastCacheItemVector.begin(), m_lastCacheItemVector.end(), nullptr), m_lastCacheItemVector.end());
	}
}

MoveEvent::MoveEvent(LuaInterface* interface)
	: Event(interface), m_eventType(MOVE_EVENT_NONE), moveFunction(nullptr), stepFunction(nullptr), equipFunction(nullptr), wieldInfo(0),
		slot(SLOTP_WHEREVER), reqLevel(0), reqMagLevel(0), premium(false)
{
}

MoveEvent::MoveEvent(const MoveEvent* copy)
	: Event(copy), m_eventType(copy->m_eventType), moveFunction(copy->moveFunction), stepFunction(copy->stepFunction),
		equipFunction(copy->equipFunction), wieldInfo(copy->wieldInfo), slot(copy->slot), reqLevel(copy->reqLevel),
		reqMagLevel(copy->reqMagLevel), premium(copy->premium), vocEquipMap(copy->vocEquipMap), vocationString(copy->vocationString)
{
}

std::string MoveEvent::getScriptEventName() const
{
	switch (m_eventType)
	{
		case MOVE_EVENT_STEP_IN:
			return "onStepIn";
		case MOVE_EVENT_STEP_OUT:
			return "onStepOut";
		case MOVE_EVENT_STEP_CHECK:
			return "onStepCheck";
		case MOVE_EVENT_EQUIP:
			return "onEquip";
		case MOVE_EVENT_DE_EQUIP:
			return "onDeEquip";
		case MOVE_EVENT_ADD_ITEM:
			return "onAddItem";
		case MOVE_EVENT_REMOVE_ITEM:
			return "onRemoveItem";
		default:
			std::clog << "[Warning - MoveEvent::getScriptEventName] No valid event type.\n";
			return {};
	}
}

std::string MoveEvent::getScriptEventParams() const
{
	switch (m_eventType)
	{
		case MOVE_EVENT_STEP_IN:
		case MOVE_EVENT_STEP_OUT:
		case MOVE_EVENT_STEP_CHECK:
			return "cid, item, position, lastPosition, fromPosition, toPosition, actor";
		case MOVE_EVENT_EQUIP:
		case MOVE_EVENT_DE_EQUIP:
			return "cid, item, slot, boolean";
		case MOVE_EVENT_ADD_ITEM:
		case MOVE_EVENT_REMOVE_ITEM:
			return "moveItem, tileItem, position, cid";
		default:
			std::clog << "[Warning - MoveEvent::getScriptEventParams] No valid event type.\n";
			return {};
	}
}

bool MoveEvent::configureEvent(pugi::xml_node p)
{
	std::string strValue;
	int32_t intValue = 0;

	if (!(readXMLString(p, "type", strValue) || readXMLString(p, "event", strValue)))
	{
		std::clog << "[Error - MoveEvent::configureMoveEvent] No event type found.\n";
		return false;
	}

	const auto tmpStrValue = asLowerCaseString(strValue);
	if (tmpStrValue == "stepin")
		m_eventType = MOVE_EVENT_STEP_IN;
	else if (tmpStrValue == "stepout")
		m_eventType = MOVE_EVENT_STEP_OUT;
	else if (tmpStrValue == "stepcheck")
		m_eventType = MOVE_EVENT_STEP_CHECK;
	else if (tmpStrValue == "equip")
		m_eventType = MOVE_EVENT_EQUIP;
	else if (tmpStrValue == "deequip")
		m_eventType = MOVE_EVENT_DE_EQUIP;
	else if (tmpStrValue == "additem")
		m_eventType = MOVE_EVENT_ADD_ITEM;
	else if (tmpStrValue == "removeitem")
		m_eventType = MOVE_EVENT_REMOVE_ITEM;
	else
	{
		std::clog << "[Error - MoveEvent::configureMoveEvent] Unknown event type \"" << strValue << "\"\n";
		return false;
	}

	if (m_eventType == MOVE_EVENT_EQUIP || m_eventType == MOVE_EVENT_DE_EQUIP)
	{
		if (readXMLString(p, "slot", strValue))
		{
			const auto tmpSlot = asLowerCaseString(strValue);
			if (tmpSlot == "head")
				slot = SLOTP_HEAD;
			else if (tmpSlot == "necklace")
				slot = SLOTP_NECKLACE;
			else if (tmpSlot == "backpack")
				slot = SLOTP_BACKPACK;
			else if (tmpSlot == "armor")
				slot = SLOTP_ARMOR;
			else if (tmpSlot == "left-hand")
				slot = SLOTP_LEFT;
			else if (tmpSlot == "right-hand")
				slot = SLOTP_RIGHT;
			else if (tmpSlot == "hands" || tmpSlot == "two-handed")
				slot = SLOTP_TWO_HAND;
			else if (tmpSlot == "hand" || tmpSlot == "shield")
				slot = SLOTP_RIGHT | SLOTP_LEFT;
			else if (tmpSlot == "legs")
				slot = SLOTP_LEGS;
			else if (tmpSlot == "feet")
				slot = SLOTP_FEET;
			else if (tmpSlot == "ring")
				slot = SLOTP_RING;
			else if (tmpSlot == "ammo" || tmpSlot == "ammunition")
				slot = SLOTP_AMMO;
			else if (tmpSlot == "pickupable")
				slot = SLOTP_RIGHT | SLOTP_LEFT | SLOTP_AMMO;
			else if (tmpSlot == "wherever" || tmpSlot == "any")
				slot = SLOTP_WHEREVER;
		}

		wieldInfo = 0;

		if (readXMLInteger(p, "lvl", intValue) || readXMLInteger(p, "level", intValue))
		{
			reqLevel = intValue;
			if (reqLevel > 0)
				wieldInfo |= WIELDINFO_LEVEL;
		}

		if (readXMLInteger(p, "maglv", intValue) || readXMLInteger(p, "maglevel", intValue))
		{
			reqMagLevel = intValue;
			if (reqMagLevel > 0)
				wieldInfo |= WIELDINFO_MAGLV;
		}

		if (readXMLString(p, "prem", strValue) || readXMLString(p, "premium", strValue))
		{
			premium = booleanString(strValue);
			if (premium)
				wieldInfo |= WIELDINFO_PREMIUM;
		}

		StringVec vocStringVec;
		std::string error;
		for (pugi::xml_node vocationNode = p.first_child(); vocationNode; vocationNode = vocationNode.next_sibling())
		{
			if (!parseVocationNode(vocationNode, vocEquipMap, vocStringVec, error))
				std::clog << "[Warning - MoveEvent::configureEvent] " << error << "\n";
		}

		if (!vocEquipMap.empty())
			wieldInfo |= WIELDINFO_VOCREQ;

		vocationString = parseVocationString(vocStringVec);
	}

	return true;
}

bool MoveEvent::loadFunction(const std::string& functionName)
{
	const auto tmpFunctionName = asLowerCaseString(functionName);
	if (tmpFunctionName == "onstepinfield")
		stepFunction = StepInField;
	else if (tmpFunctionName == "onaddfield")
		moveFunction = AddItemField;
	else if (tmpFunctionName == "onequipitem")
		equipFunction = EquipItem;
	else if (tmpFunctionName == "ondeequipitem")
		equipFunction = DeEquipItem;
	else
	{
		std::clog << "[Warning - MoveEvent::loadFunction] Function \"" << functionName << "\" does not exist.\n";
		return false;
	}

	m_scripted = EVENT_SCRIPT_FALSE;
	return true;
}

MoveEvent_t MoveEvent::getEventType() const
{
	if (m_eventType == MOVE_EVENT_NONE)
		std::clog << "[Warning - MoveEvent::getEventType] MOVE_EVENT_NONE\n";

	return m_eventType;
}

void MoveEvent::setEventType(MoveEvent_t type)
{
	m_eventType = type;
}

uint32_t MoveEvent::StepInField(Creature* creature, Item* item)
{
	if (!item)
		return LUA_ERROR_ITEM_NOT_FOUND;

	if (auto* field = item->getMagicField())
	{
		field->onStepInField(creature);
		return 1u;
	}

	return LUA_ERROR_ITEM_NOT_FOUND;
}

uint32_t MoveEvent::AddItemField(Item* item)
{
	if (!item)
		return LUA_ERROR_ITEM_NOT_FOUND;

	if (auto* field = item->getMagicField())
	{
		if (auto* tile = item->getTile())
		{
			if (auto* creatures = tile->getCreatures())
			{
				for (auto& cit : *creatures)
					field->onStepInField(cit);
			}
		}
		return 1u;
	}

	return LUA_ERROR_ITEM_NOT_FOUND;
}

bool MoveEvent::EquipItem(MoveEvent* moveEvent, Player* player, Item* item, slots_t slot, bool isCheck)
{
	if (!player || !item)
		return false;

	if (!isCheck && player->isItemAbilityEnabled(slot))
		return true;

	if (!player->hasFlag(PlayerFlag_IgnoreEquipCheck) && moveEvent->getWieldInfo() != 0)
	{
		if (player->getLevel() < static_cast<uint32_t>(moveEvent->getReqLevel()) ||
			player->getMagicLevel() < static_cast<uint32_t>(moveEvent->getReqMagLv()))
			return false;

		if (moveEvent->isPremium() && !player->isPremium())
			return false;

		if (!moveEvent->getVocEquipMap().empty() &&
			moveEvent->getVocEquipMap().find(player->getVocationId()) == moveEvent->getVocEquipMap().end())
			return false;
	}

	if (isCheck)
		return true;

	const auto& it = Item::items[item->getID()];

	if (it.transformEquipTo)
	{
		auto* newItem = g_game.transformItem(item, it.transformEquipTo);
		g_game.startDecay(newItem);
		return true;
	}

	player->setItemAbility(slot, true);
	if (!it.hasAbilities())
		return true;

	if (it.abilities->invisible)
	{
		auto* condition = Condition::createCondition(condId(slot), CONDITION_INVISIBLE, -1, 0);
		player->addCondition(condition);
	}

	if (it.abilities->manaShield)
	{
		auto* condition = Condition::createCondition(condId(slot), CONDITION_MANASHIELD, -1, 0);
		player->addCondition(condition);
	}

	if (it.abilities->speed)
		g_game.changeSpeed(player, it.abilities->speed);

	if (it.abilities->conditionSuppressions)
	{
		player->setConditionSuppressions(it.abilities->conditionSuppressions, false);
		player->sendIcons();
	}

	if (it.abilities->regeneration)
	{
		auto* condition = Condition::createCondition(condId(slot), CONDITION_REGENERATION, -1, 0);

		if (it.abilities->healthGain)
			condition->setParam(CONDITIONPARAM_HEALTHGAIN, it.abilities->healthGain);
		if (it.abilities->healthTicks)
			condition->setParam(CONDITIONPARAM_HEALTHTICKS, it.abilities->healthTicks);
		if (it.abilities->manaGain)
			condition->setParam(CONDITIONPARAM_MANAGAIN, it.abilities->manaGain);
		if (it.abilities->manaTicks)
			condition->setParam(CONDITIONPARAM_MANATICKS, it.abilities->manaTicks);

		player->addCondition(condition);
	}

	bool needUpdateSkills = false;
	for (uint32_t i = SKILL_FIRST; i <= SKILL_LAST; ++i)
	{
		if (it.abilities->skills[i])
		{
			player->setVarSkill(static_cast<skills_t>(i), it.abilities->skills[i]);
			needUpdateSkills = true;
		}

		if (it.abilities->skillsPercent[i])
		{
			const float scale = percentScale(it.abilities->skillsPercent[i]);
			const int32_t base = player->getSkill(static_cast<skills_t>(i), SKILL_LEVEL);
			const int32_t bonus = static_cast<int32_t>(base * scale);
			player->setItemSkillPercentBonus(slot, static_cast<skills_t>(i), bonus);
			player->setVarSkill(static_cast<skills_t>(i), bonus);
			needUpdateSkills = true;
		}
	}

	if (needUpdateSkills)
		player->sendSkills();

	bool needUpdateStats = false;
	for (uint32_t s = STAT_FIRST; s <= STAT_LAST; ++s)
	{
		if (it.abilities->stats[s])
		{
			player->setVarStats(static_cast<stats_t>(s), it.abilities->stats[s]);
			needUpdateStats = true;
		}

		if (it.abilities->statsPercent[s])
		{
			const float scale = percentScale(it.abilities->statsPercent[s]);
			const int32_t base = player->getDefaultStats(static_cast<stats_t>(s));
			const int32_t bonus = static_cast<int32_t>(base * scale);
			player->setItemStatPercentBonus(slot, static_cast<stats_t>(s), bonus);
			player->setVarStats(static_cast<stats_t>(s), bonus);
			needUpdateStats = true;
		}
	}

	if (needUpdateStats)
		player->sendStats();

	return true;
}

bool MoveEvent::DeEquipItem(MoveEvent*, Player* player, Item* item, slots_t slot, bool isRemoval)
{
	if (!player || !item)
		return false;

	if (!player->isItemAbilityEnabled(slot))
		return true;

	const auto& it = Item::items[item->getID()];

	if (isRemoval && it.transformDeEquipTo)
	{
		DeEquipItem(nullptr, player, item, slot, false);
		auto* newItem = g_game.transformItem(item, it.transformDeEquipTo);
		g_game.startDecay(newItem);
		return true;
	}

	player->setItemAbility(slot, false);
	if (!it.hasAbilities())
		return true;

	if (it.abilities->invisible)
	{
		if (player->getCurrentOutfit().lookType != SWIMMING_OUTFIT)
		{
			if (Condition* outfit = player->getCondition(CONDITION_OUTFIT, CONDITIONID_COMBAT))
				player->removeCondition(outfit);
		}
		player->removeCondition(CONDITION_INVISIBLE, condId(slot));
	}
	if (it.abilities->manaShield)
		player->removeCondition(CONDITION_MANASHIELD, condId(slot));
	if (it.abilities->speed)
		g_game.changeSpeed(player, -it.abilities->speed);

	if (it.abilities->conditionSuppressions)
	{
		player->setConditionSuppressions(it.abilities->conditionSuppressions, true);
		player->sendIcons();
	}

	if (it.abilities->regeneration)
		player->removeCondition(CONDITION_REGENERATION, condId(slot));

	bool needUpdateSkills = false;
	for (uint32_t i = SKILL_FIRST; i <= SKILL_LAST; ++i)
	{
		if (it.abilities->skills[i])
		{
			player->setVarSkill(static_cast<skills_t>(i), -it.abilities->skills[i]);
			needUpdateSkills = true;
		}

		if (it.abilities->skillsPercent[i])
		{
			const skills_t skill = static_cast<skills_t>(i);
			player->setVarSkill(skill, -player->getItemSkillPercentBonus(slot, skill));
			player->setItemSkillPercentBonus(slot, skill, 0);
			needUpdateSkills = true;
		}
	}

	if (needUpdateSkills)
		player->sendSkills();

	bool needUpdateStats = false;
	for (uint32_t s = STAT_FIRST; s <= STAT_LAST; ++s)
	{
		if (it.abilities->stats[s])
		{
			player->setVarStats(static_cast<stats_t>(s), -it.abilities->stats[s]);
			needUpdateStats = true;
		}

		if (it.abilities->statsPercent[s])
		{
			const stats_t stat = static_cast<stats_t>(s);
			player->setVarStats(stat, -player->getItemStatPercentBonus(slot, stat));
			player->setItemStatPercentBonus(slot, stat, 0);
			needUpdateStats = true;
		}
	}

	if (needUpdateStats)
		player->sendStats();

	return true;
}

uint32_t MoveEvent::fireStepEvent(
	Creature* actor, Creature* creature, Item* item, const Position& pos, const Position& fromPos, const Position& toPos)
{
	if (isScripted())
		return executeStep(actor, creature, item, pos, fromPos, toPos);

	if (stepFunction)
		return stepFunction(creature, item);

	std::clog << "[Error - MoveEvent::fireStepEvent] stepFunction is null.\n";
	return 0u;
}

uint32_t MoveEvent::executeStep(
	Creature* actor, Creature* creature, Item* item, const Position& pos, const Position& fromPos, const Position& toPos)
{
	if (!m_interface->reserveEnv())
	{
		std::clog << "[Error - MoveEvent::executeStep] Call stack overflow.\n";
		return 0u;
	}

	MoveEventScript::event = this;
	auto* env = m_interface->getEnv();

	if (m_scripted == EVENT_SCRIPT_BUFFER)
	{
		env->setRealPos(creature ? creature->getPosition() : Position());
		std::ostringstream scriptstream;

		if (creature)
			scriptstream << "local cid = " << env->addThing(creature) << '\n';

		env->streamThing(scriptstream, "item", item, env->addThing(item));
		env->streamPosition(scriptstream, "position", pos, 0);
		env->streamPosition(scriptstream, "lastPosition", creature ? creature->getLastPosition() : Position(), 0);
		env->streamPosition(scriptstream, "fromPosition", fromPos, 0);
		env->streamPosition(scriptstream, "toPosition", toPos, 0);

		if (actor)
			scriptstream << "local actor = " << env->addThing(actor) << '\n';

		if (m_scriptData)
			scriptstream << *m_scriptData;

		bool result = true;
		if (m_interface->loadBuffer(scriptstream.str()))
		{
			auto* L = m_interface->getState();
			result = m_interface->getGlobalBool(L, "_result", true);
		}

		m_interface->releaseEnv();
		MoveEventScript::event = nullptr;
		return result;
	}

	env->setScriptId(m_scriptId, m_interface);
	env->setRealPos(creature ? creature->getPosition() : Position());

	auto* L = m_interface->getState();
	m_interface->pushFunction(m_scriptId);

	lua_pushinteger(L, env->addThing(creature));
	LuaInterface::pushThing(L, item, env->addThing(item));
	LuaInterface::pushPosition(L, pos, 0);
	LuaInterface::pushPosition(L, creature ? creature->getLastPosition() : Position(), 0);
	LuaInterface::pushPosition(L, fromPos, 0);
	LuaInterface::pushPosition(L, toPos, 0);
	lua_pushinteger(L, env->addThing(actor));

	const bool result = m_interface->callFunction(7);
	m_interface->releaseEnv();
	MoveEventScript::event = nullptr;
	return result;
}

bool MoveEvent::fireEquip(Player* player, Item* item, slots_t equipSlot, bool boolean)
{
	if (isScripted())
		return executeEquip(player, item, equipSlot, boolean);

	if (!equipFunction)
	{
		std::clog << "[Error - MoveEvent::fireEquip] equipFunction is null.\n";
		return false;
	}

	return equipFunction(this, player, item, equipSlot, boolean);
}

bool MoveEvent::executeEquip(Player* player, Item* item, slots_t equipSlot, bool boolean)
{
	if (!m_interface->reserveEnv())
	{
		std::clog << "[Error - MoveEvent::executeEquip] Call stack overflow.\n";
		return false;
	}

	MoveEventScript::event = this;
	auto* env = m_interface->getEnv();

	if (m_scripted == EVENT_SCRIPT_BUFFER)
	{
		env->setRealPos(player ? player->getPosition() : Position());
		std::ostringstream scriptstream;

		if (player)
			scriptstream << "local cid = " << env->addThing(player) << '\n';

		env->streamThing(scriptstream, "item", item, env->addThing(item));
		scriptstream << "local slot = " << slot << '\n';
		scriptstream << "local boolean = " << (boolean ? "true" : "false") << '\n';

		if (m_scriptData)
			scriptstream << *m_scriptData;

		bool result = true;
		if (m_interface->loadBuffer(scriptstream.str()))
		{
			auto* L = m_interface->getState();
			result = m_interface->getGlobalBool(L, "_result", true);
		}

		m_interface->releaseEnv();
		MoveEventScript::event = nullptr;
		return result;
	}

	env->setScriptId(m_scriptId, m_interface);
	env->setRealPos(player ? player->getPosition() : Position());

	auto* L = m_interface->getState();
	m_interface->pushFunction(m_scriptId);

	lua_pushinteger(L, env->addThing(player));
	LuaInterface::pushThing(L, item, env->addThing(item));
	lua_pushinteger(L, equipSlot);
	lua_pushboolean(L, boolean);

	const bool result = m_interface->callFunction(4);
	m_interface->releaseEnv();
	MoveEventScript::event = nullptr;
	return result;
}

uint32_t MoveEvent::fireAddRemItem(Creature* actor, Item* item, Item* tileItem, const Position& pos)
{
	if (isScripted())
		return executeAddRemItem(actor, item, tileItem, pos);

	if (!moveFunction)
	{
		std::clog << "[Error - MoveEvent::fireAddRemItem] moveFunction is null.\n";
		return 0u;
	}

	return moveFunction(item);
}

uint32_t MoveEvent::executeAddRemItem(Creature* actor, Item* item, Item* tileItem, const Position& pos)
{
	if (!m_interface->reserveEnv())
	{
		std::clog << "[Error - MoveEvent::executeAddRemItem] Call stack overflow.\n";
		return 0u;
	}

	MoveEventScript::event = this;
	auto* env = m_interface->getEnv();

	if (m_scripted == EVENT_SCRIPT_BUFFER)
	{
		env->setRealPos(pos);
		std::ostringstream scriptstream;

		env->streamThing(scriptstream, "moveItem", item, env->addThing(item));
		env->streamThing(scriptstream, "tileItem", tileItem, env->addThing(tileItem));
		env->streamPosition(scriptstream, "position", pos, 0);

		if (actor)
			scriptstream << "local cid = " << env->addThing(actor) << '\n';

		if (m_scriptData)
			scriptstream << *m_scriptData;

		bool result = true;
		if (m_interface->loadBuffer(scriptstream.str()))
		{
			auto* L = m_interface->getState();
			result = m_interface->getGlobalBool(L, "_result", true);
		}

		m_interface->releaseEnv();
		MoveEventScript::event = nullptr;
		return result;
	}

	env->setScriptId(m_scriptId, m_interface);
	env->setRealPos(pos);

	auto* L = m_interface->getState();
	m_interface->pushFunction(m_scriptId);

	LuaInterface::pushThing(L, item, env->addThing(item));
	LuaInterface::pushThing(L, tileItem, env->addThing(tileItem));
	LuaInterface::pushPosition(L, pos, 0);
	lua_pushinteger(L, env->addThing(actor));

	const bool result = m_interface->callFunction(4);
	m_interface->releaseEnv();
	MoveEventScript::event = nullptr;
	return result;
}

void MoveEvents::invalidateTileCache(const Tile* tile)
{
	m_lastCacheTile = tile;
	m_lastCacheItemVector.clear();
}

void MoveEvents::cachePushUnique(Item* item)
{
	if (!item)
		return;

	if (!cacheHasItem(item))
		m_lastCacheItemVector.push_back(item);
}

bool MoveEvents::cacheHasItem(const Item* item) const
{
	for (const auto* cachedItem : m_lastCacheItemVector)
	{
		if (cachedItem == item)
			return true;
	}

	return false;
}
