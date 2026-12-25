/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Actions system: item use handlers, script bindings, and event dispatch.
 */

#include "otpch.h"
#include "const.h"
#include "actions.h"
#include "tools.h"
#include "player.h"
#include "monster.h"
#include "npc.h"
#include "item.h"
#include "mailbox.h"
#include "container.h"
#include "game.h"
#include "configmanager.h"
#include "combat.h"
#include "spells.h"
#include "house.h"
#include "beds.h"

extern Game g_game;
extern Spells* g_spells;
extern Actions* g_actions;
extern ConfigManager g_config;

namespace
{
	constexpr int32_t MIN_ACTION_ID = 1;
	constexpr int32_t MAX_ACTION_ID = static_cast<int32_t>(std::numeric_limits<uint16_t>::max());

	bool isValidActionId(int32_t id)
	{
		return id >= MIN_ACTION_ID &&
			id <= MAX_ACTION_ID;
	}

	bool isValidActionRange(int32_t firstId, int32_t lastId)
	{
		return isValidActionId(firstId) &&
			isValidActionId(lastId) &&
			firstId <= lastId;
	}
}

Actions::Actions() :
	defaultAction(nullptr),
	m_interface("Action Interface")
{
	m_interface.initState();
}

Actions::~Actions()
{
	clear();
}

void Actions::clearMap(ActionUseMap& map)
{
	map.clear();
}

void Actions::deleteActionIfUnreferenced(Action* action)
{
	if (!action)
		return;

	const auto isReferenced = [action](const ActionUseMap& map)
	{
		for (const auto& entry : map)
		{
			if (entry.second == action)
				return true;
		}

		return false;
	};

	if (defaultAction == action ||
		isReferenced(useItemMap) ||
		isReferenced(uniqueItemMap) ||
		isReferenced(actionItemMap))
		return;

	delete action;
}

void Actions::clear()
{
	std::unordered_set<Action*> actions;
	for (const auto& entry : useItemMap)
		actions.insert(entry.second);

	for (const auto& entry : uniqueItemMap)
		actions.insert(entry.second);

	for (const auto& entry : actionItemMap)
		actions.insert(entry.second);

	if (defaultAction)
		actions.insert(defaultAction);

	clearMap(useItemMap);
	clearMap(uniqueItemMap);
	clearMap(actionItemMap);

	for (Action* action : actions)
		delete action;

	m_interface.reInitState();

	defaultAction = nullptr;
}

Event* Actions::getEvent(const std::string& nodeName)
{
	if (asLowerCaseString(nodeName) == "action")
		return new Action(&m_interface);

	return nullptr;
}

void Actions::registerItemID(int32_t itemId, Event* event)
{
	if (!event || !isValidActionId(itemId))
		return;

	Action* action = dynamic_cast<Action*>(event);

	if (!action)
		return;

	useItemMap[static_cast<uint16_t>(itemId)] = action;
}

void Actions::registerActionID(int32_t actionId, Event* event)
{
	if (!event || !isValidActionId(actionId))
		return;

	Action* action = dynamic_cast<Action*>(event);

	if (!action)
		return;

	actionItemMap[static_cast<uint16_t>(actionId)] = action;
}

void Actions::registerUniqueID(int32_t uniqueId, Event* event)
{
	if (!event || !isValidActionId(uniqueId))
		return;

	Action* action = dynamic_cast<Action*>(event);

	if (!action)
		return;

	uniqueItemMap[static_cast<uint16_t>(uniqueId)] = action;
}

bool Actions::registerEvent(Event* event, pugi::xml_node node, bool doOverride)
{
	Action* action = dynamic_cast<Action*>(event);

	if (!action || !node)
		return false;

	bool registeredAny = false;

	std::string value;
	std::string endValue;

	if (readXMLString(node, "default", value) && booleanString(value))
	{
		if (!defaultAction)
		{
			defaultAction = action;
		}
		else if (doOverride)
		{
			Action* previousAction = defaultAction;
			defaultAction = action;
			deleteActionIfUnreferenced(previousAction);
		}
		else
		{
			std::clog
				<< "[Warning - Actions::registerEvent] "
				<< "You cannot define more than one default action. "
				<< "Use \"override\" to replace it."
				<< std::endl;

			return false;
		}

		return true;
	}

	const auto registerIdList = [&](ActionUseMap& map, const std::string& source, const char* idName) -> bool
	{
		IntegerVec ids;

		if (!parseIntegerVec(source, ids) || ids.empty())
		{
			std::clog
				<< "[Warning - Actions::registerEvent] Invalid "
				<< idName << " - '" << source << "'."
				<< std::endl;

			return false;
		}

		bool registered = false;

		for (const int32_t id : ids)
		{
			if (!isValidActionId(id))
			{
				std::clog
					<< "[Warning - Actions::registerEvent] Invalid "
					<< idName << ": " << id << "."
					<< std::endl;

				continue;
			}

			const uint16_t mapId = static_cast<uint16_t>(id);

			auto existing = map.find(mapId);

			if (existing != map.end())
			{
				if (!doOverride)
				{
					std::clog
						<< "[Warning - Actions::registerEvent] "
						<< "Duplicate registered "
						<< idName << ": " << id << "."
						<< std::endl;

					continue;
				}

				Action* existingAction = existing->second;
				map.erase(existing);
				deleteActionIfUnreferenced(existingAction);
			}

			map.emplace(mapId, new Action(action));
			registered = true;
			registeredAny = true;
		}

		return registered;
	};

	const auto registerIdRanges = [&](ActionUseMap& map, const std::string& firstValues,
		const std::string& lastValues, const char* idName) -> bool
	{
		const StringVec firstIds = explodeString(firstValues, ";");
		const StringVec lastIds = explodeString(lastValues, ";");

		if (firstIds.empty() || lastIds.empty() || firstIds.size() != lastIds.size())
		{
			std::clog
				<< "[Warning - Actions::registerEvent] Malformed "
				<< idName << " range (from: \""
				<< firstValues << "\", to: \""
				<< lastValues << "\")."
				<< std::endl;

			return false;
		}

		bool registered = false;

		for (size_t index = 0; index < firstIds.size(); ++index)
		{
			int32_t firstId = 0;
			int32_t lastId = 0;

			if (!parseInteger32(firstIds[index], firstId) || !parseInteger32(lastIds[index], lastId))
			{
				std::clog << "[Warning - Actions::registerEvent] Invalid " << idName
					<< " range: " << firstIds[index] << " to " << lastIds[index] << "." << std::endl;
				continue;
			}

			if (!isValidActionRange(firstId, lastId))
			{
				std::clog
					<< "[Warning - Actions::registerEvent] Invalid "
					<< idName << " range: "
					<< firstId << " to " << lastId << "."
					<< std::endl;

				continue;
			}

			for (int32_t currentId = firstId; currentId <= lastId; ++currentId)
			{
				const uint16_t mapId = static_cast<uint16_t>(currentId);

				auto existing = map.find(mapId);

				if (existing != map.end())
				{
					if (!doOverride)
					{
						std::clog
							<< "[Warning - Actions::registerEvent] "
							<< "Duplicate registered "
							<< idName << ": " << currentId
							<< ", in range " << firstId
							<< " to " << lastId << "."
							<< std::endl;

						continue;
					}

					Action* existingAction = existing->second;
					map.erase(existing);
					deleteActionIfUnreferenced(existingAction);
				}

				map.emplace(mapId, new Action(action));
				registered = true;
				registeredAny = true;
			}
		}

		return registered;
	};

	if (readXMLString(node, "itemid", value))
	{
		registerIdList(useItemMap, value, "item id");
	}
	else if (readXMLString(node, "fromid", value) && readXMLString(node, "toid", endValue))
	{
		registerIdRanges(useItemMap, value, endValue, "item id");
	}

	if (readXMLString(node, "uniqueid", value))
	{
		registerIdList(uniqueItemMap, value, "unique id");
	}
	else if (readXMLString(node, "fromuid", value) && readXMLString(node, "touid", endValue))
	{
		registerIdRanges(uniqueItemMap, value, endValue, "unique id");
	}

	if (readXMLString(node, "actionid", value) || readXMLString(node, "aid", value))
	{
		registerIdList(actionItemMap, value, "action id");
	}
	else if (readXMLString(node, "fromaid", value) && readXMLString(node, "toaid", endValue))
	{
		registerIdRanges(actionItemMap, value, endValue, "action id");
	}

	if (registeredAny)
		delete action;
	else
		std::clog << "[Warning - Actions::registerEvent] No valid action IDs registered." << std::endl;

	return registeredAny;
}

ReturnValue Actions::canUse(const Player* player, const Position& pos)
{
	if (!player)
		return RET_NOTPOSSIBLE;

	if (pos.x == 0xFFFF)
		return RET_NOERROR;

	const Position& playerPos = player->getPosition();

	if (playerPos.z > pos.z)
		return RET_FIRSTGOUPSTAIRS;

	if (playerPos.z < pos.z)
		return RET_FIRSTGODOWNSTAIRS;

	if (!Position::areInRange<1, 1, 0>(playerPos, pos))
		return RET_TOOFARAWAY;

	Tile* tile = g_game.getTile(pos);

	if (!tile)
		return RET_NOERROR;

	HouseTile* houseTile = tile->getHouseTile();

	if (!houseTile)
		return RET_NOERROR;

	House* house = houseTile->getHouse();

	if (!house)
		return RET_NOERROR;

	if (!house->isInvited(player))
		return RET_PLAYERISNOTINVITED;

	if (!player->hasCustomFlag(PlayerCustomFlag_CanThrowAnywhere) &&
		house->isProtected() &&
		player->getGUID() != house->getOwner() &&
		g_config.getBool(ConfigManager::HOUSE_PROTECTION) &&
		player->getAccount() != house->getOwnerAccountId())
	{
		return RET_HOUSEPROTECTED;
	}

	return RET_NOERROR;
}

ReturnValue Actions::canUseEx(const Player* player, const Position& pos, const Item* item)
{
	if (!player || !item)
		return RET_CANNOTUSETHISOBJECT;

	const ActionType_t actionTypes[] = {
		ACTION_UNIQUEID,
		ACTION_ACTIONID,
		ACTION_ITEMID,
		ACTION_RUNEID
	};

	for (const ActionType_t actionType : actionTypes)
	{
		Action* action = getAction(item, actionType);

		if (action)
			return action->canExecuteAction(player, pos);
	}

	if (defaultAction)
		return defaultAction->canExecuteAction(player, pos);

	return RET_NOERROR;
}

ReturnValue Actions::canUseFar(const Creature* creature, const Position& toPos, bool checkLineOfSight)
{
	if (!creature)
		return RET_NOTPOSSIBLE;

	if (toPos.x == 0xFFFF)
		return RET_NOERROR;

	const Position& creaturePos = creature->getPosition();

	if (creaturePos.z > toPos.z)
		return RET_FIRSTGOUPSTAIRS;

	if (creaturePos.z < toPos.z)
		return RET_FIRSTGODOWNSTAIRS;

	if (!Position::areInRange<7, 5, 0>(toPos, creaturePos))
	{
		return RET_TOOFARAWAY;
	}

	if (checkLineOfSight && !g_game.canThrowObjectTo(creaturePos, toPos, true,
		Map::maxClientViewportX, Map::maxClientViewportY, creature))
	{
		return RET_CANNOTTHROW;
	}

	return RET_NOERROR;
}

Action* Actions::getAction(const Item* item, ActionType_t type) const
{
	if (!item)
		return nullptr;

	if (item->getUniqueId() && (type == ACTION_ANY || type == ACTION_UNIQUEID))
	{
		const auto it = uniqueItemMap.find(item->getUniqueId());

		if (it != uniqueItemMap.end())
			return it->second;
	}

	if (item->getActionId() && (type == ACTION_ANY || type == ACTION_ACTIONID))
	{
		const auto it = actionItemMap.find(item->getActionId());

		if (it != actionItemMap.end())
			return it->second;
	}

	if (type == ACTION_ANY || type == ACTION_ITEMID)
	{
		const auto it = useItemMap.find(item->getID());

		if (it != useItemMap.end())
			return it->second;
	}

	if (g_spells && (type == ACTION_ANY || type == ACTION_RUNEID))
	{
		Action* runeSpell = g_spells->getRuneSpell(item->getID());

		if (runeSpell)
			return runeSpell;
	}

	return nullptr;
}

bool Actions::executeUse(Action* action, Player* player, Item* item,
	const PositionEx& posEx, uint32_t creatureId)
{
	if (!action || !player || !item)
		return false;

	return action->executeUse(player, item, posEx, posEx, false, creatureId);
}

ReturnValue Actions::internalUseItem(Player* player, const Position& pos, uint8_t index, Item* item, uint32_t creatureId)
{
	if (!player || !item)
		return RET_CANNOTUSETHISOBJECT;

	if (Door* door = item->getDoor())
	{
		if (!door->canUse(player))
			return RET_CANNOTUSETHISOBJECT;
	}

	int32_t stackPosition = 0;

	if (Cylinder* parent = item->getParent())
		stackPosition = parent->__getIndexOfThing(item);

	const PositionEx positionEx(pos, stackPosition);

	const ActionType_t actionTypes[] = {
		ACTION_UNIQUEID,
		ACTION_ACTIONID,
		ACTION_ITEMID,
		ACTION_RUNEID
	};

	for (const ActionType_t actionType : actionTypes)
	{
		Action* action = getAction(item, actionType);

		if (action && executeUse(action, player, item, positionEx, creatureId))
		{
			return RET_NOERROR;
		}
	}

	if (defaultAction && executeUse(defaultAction, player, item, positionEx, creatureId))
	{
		return RET_NOERROR;
	}

	if (BedItem* bed = item->getBed())
	{
		if (!bed->canUse(player))
			return RET_CANNOTUSETHISOBJECT;

		bed->sleep(player);
		return RET_NOERROR;
	}

	if (Container* container = item->getContainer())
	{
		if (Mailbox* mailbox = dynamic_cast<Mailbox*>(item))
		{
			if (!mailbox->isInboxMailbox())
				return RET_NOTPOSSIBLE;
		}

		const uint32_t corpseOwner = container->getCorpseOwner();

		if (corpseOwner && !player->canOpenCorpse(corpseOwner) && g_config.getBool(ConfigManager::CHECK_CORPSE_OWNER))
		{
			return RET_YOUARENOTTHEOWNER;
		}

		Container* targetContainer = container;
		bool dynamicDepot = false;
		uint32_t dynamicDepotId = 0;
		bool dynamicInbox = false;
		bool hasInboxAttribute = false;

		if (Mailbox* mailbox = dynamic_cast<Mailbox*>(item))
			dynamicInbox = mailbox->isInboxMailbox();
		else
			dynamicInbox = item->getBooleanAttribute("inbox", hasInboxAttribute) && hasInboxAttribute;

		bool hasHouseInboxAttribute = false;

		if (item->getBooleanAttribute("houseinbox", hasHouseInboxAttribute) && hasHouseInboxAttribute && container->empty())
			return RET_NOTPOSSIBLE;

		if (item->getID() == ITEM_DEPOT_BOX)
		{
			bool hasDepotId = false;
			const int32_t depotId = item->getIntegerAttribute("depotid", hasDepotId);
			const std::string expectedName = "depot " + std::to_string(depotId);

			if (hasDepotId && depotId > 0 &&
				asLowerCaseString(item->getName()) == expectedName)
			{
				dynamicDepot = true;
				dynamicDepotId = static_cast<uint32_t>(depotId);
			}
		}

		if (dynamicInbox)
		{
			if (player->hasFlag(PlayerFlag_CannotPickupItem))
				return RET_CANNOTUSETHISOBJECT;

			if (container->empty())
				return RET_NOTPOSSIBLE;

			targetContainer = container;
		}
		else if (container->getDepot())
		{
			if (player->hasFlag(PlayerFlag_CannotPickupItem))
			{
				return RET_CANNOTUSETHISOBJECT;
			}

			// All standard lockers expose the player's single global depot.
			// The reserved inbox remains separate and is opened through its
			// dedicated inbox handle.
			constexpr uint32_t GLOBAL_DEPOT_ID = 1;
			Depot* playerDepot = player->getDepot(GLOBAL_DEPOT_ID, true);

			if (playerDepot)
			{
				player->useDepot(GLOBAL_DEPOT_ID, true);
				targetContainer = playerDepot;
			}
		}
		else if (dynamicDepot)
		{
			if (player->hasFlag(PlayerFlag_CannotPickupItem))
				return RET_CANNOTUSETHISOBJECT;

			if (Depot* globalDepot = player->getDepot(1, true))
			{
				for (Item* globalItem : globalDepot->getItemList())
				{
					if (globalItem->getID() != ITEM_DEPOT_BOX)
						continue;

					bool hasDepotId = false;
					const int32_t depotId = globalItem->getIntegerAttribute("depotid", hasDepotId);
					if (hasDepotId && depotId == static_cast<int32_t>(dynamicDepotId))
					{
						if (Container* globalBox = globalItem->getContainer())
							targetContainer = globalBox;

						break;
					}
				}
			}
		}

		const int32_t containerId = player->getContainerID(targetContainer);

		if (containerId != -1)
		{
			player->onCloseContainer(targetContainer);
			player->closeContainer(containerId);
		}
		else
		{
			player->addContainer(index, targetContainer);
			player->onSendContainer(targetContainer);
		}

		return RET_NOERROR;
	}

	if (item->isReadable() || item->canWriteText())
	{
		if (item->canWriteText())
		{
			const uint16_t maxLength = item->getMaxWriteLength();

			player->setWriteItem(item, maxLength);
			player->sendTextWindow(item, maxLength, true);
		}
		else
		{
			player->setWriteItem(nullptr);
			player->sendTextWindow(item, 0, false);
		}

		return RET_NOERROR;
	}

	const ItemType& itemType = Item::items[item->getID()];

	if (itemType.transformUseTo)
	{
		Item* transformed = g_game.transformItem(item, itemType.transformUseTo);
		if (!transformed)
			return RET_CANNOTUSETHISOBJECT;

		g_game.startDecay(transformed);
		return RET_NOERROR;
	}

	if (item->isPremiumScroll())
	{
		std::ostringstream message;

		message << "You have received " << itemType.premiumDays << " premium days.";

		player->sendTextMessage(MSG_INFO_DESCR, message.str());

		player->addPremiumDays(itemType.premiumDays);

		g_game.internalRemoveItem(nullptr, item, 1);

		return RET_NOERROR;
	}

	return RET_CANNOTUSETHISOBJECT;
}

bool Actions::useItem(Player* player, const Position& pos, uint8_t index, Item* item)
{
	if (!player || !item || !player->canDoAction())
	{
		return false;
	}

	if (g_config.getBool(ConfigManager::ITEM_CAN_EXHAUST) &&
		player->hasCondition(CONDITION_EXHAUST, EXHAUST_USEITEM))
	{
		return false;
	}

	player->setNextActionTask(nullptr);
	player->stopWalk();

	if (!player->hasFlag(PlayerFlag_HasNoExhaustion) &&
		g_config.getBool(ConfigManager::ITEM_CAN_EXHAUST))
	{
		Condition* condition = Condition::createCondition(CONDITIONID_DEFAULT, CONDITION_EXHAUST,
			g_config.getNumber(ConfigManager::ACTIONS_DELAY_INTERVAL), 0, false, EXHAUST_USEITEM);

		if (condition)
			player->addCondition(condition);
	}

	const ReturnValue result = internalUseItem(player, pos, index, item, 0);

	if (result == RET_NOERROR)
		return true;

	player->sendCancelMessage(result);
	return false;
}

bool Actions::executeUseEx(Action* action, Player* player, Item* item,
	const PositionEx& fromPosEx, const PositionEx& toPosEx, bool isHotkey, uint32_t creatureId)
{
	if (!action || !player || !item)
		return false;

	return action->executeUse(player, item, fromPosEx, toPosEx, isHotkey, creatureId)
		|| action->hasOwnErrorHandler();
}

ReturnValue Actions::internalUseItemEx(Player* player, const PositionEx& fromPosEx,
	const PositionEx& toPosEx, Item* item, bool isHotkey, uint32_t creatureId)
{
	if (!player || !item)
		return RET_CANNOTUSETHISOBJECT;

	const ActionType_t actionTypes[] = {
		ACTION_UNIQUEID,
		ACTION_ACTIONID,
		ACTION_ITEMID,
		ACTION_RUNEID
	};

	for (const ActionType_t actionType : actionTypes)
	{
		Action* action = getAction(item, actionType);

		if (!action)
			continue;

		const ReturnValue result = action->canExecuteAction(player, toPosEx);

		if (result != RET_NOERROR)
			return result;

		if (executeUseEx(action, player, item, fromPosEx, toPosEx, isHotkey, creatureId))
		{
			return RET_NOERROR;
		}
	}

	if (defaultAction)
	{
		const ReturnValue result = defaultAction->canExecuteAction(player, toPosEx);

		if (result != RET_NOERROR)
			return result;

		if (executeUseEx(defaultAction, player, item, fromPosEx, toPosEx, isHotkey, creatureId))
		{
			return RET_NOERROR;
		}
	}

	const ItemType& itemType = Item::items[item->getID()];

	if (itemType.transformUseTo)
	{
		Item* transformed = g_game.transformItem(item, itemType.transformUseTo);
		if (!transformed)
			return RET_CANNOTUSETHISOBJECT;

		g_game.startDecay(transformed);
		return RET_NOERROR;
	}

	return RET_CANNOTUSETHISOBJECT;
}

bool Actions::useItemEx(Player* player, const Position& fromPos, const Position& toPos,
	uint8_t toStackPos, Item* item, bool isHotkey, uint32_t creatureId)
{
	if (!player || !item || !player->canDoAction())
	{
		return false;
	}

	if (g_config.getBool(ConfigManager::ITEM_CAN_EXHAUST) &&
		player->hasCondition(CONDITION_EXHAUST, EXHAUST_USEITEM))
	{
		return false;
	}

	player->setNextActionTask(nullptr);
	player->stopWalk();

	if (!player->hasFlag(PlayerFlag_HasNoExhaustion) &&
		g_config.getBool(ConfigManager::ITEM_CAN_EXHAUST))
	{
		Condition* condition = Condition::createCondition(CONDITIONID_DEFAULT, CONDITION_EXHAUST,
			g_config.getNumber(ConfigManager::EX_ACTIONS_DELAY_INTERVAL), 0, false, EXHAUST_USEITEM);

		if (condition)
			player->addCondition(condition);
	}

	int32_t fromStackPosition = 0;

	if (Cylinder* parent = item->getParent())
	{
		fromStackPosition = parent->__getIndexOfThing(item);
	}

	const PositionEx fromPositionEx(fromPos, fromStackPosition);

	const PositionEx toPositionEx(toPos, toStackPos);

	const ReturnValue result = internalUseItemEx(player, fromPositionEx, toPositionEx, item, isHotkey, creatureId);

	if (result == RET_NOERROR)
		return true;

	player->sendCancelMessage(result);
	return false;
}

Action::Action(LuaInterface* interface) :
	Event(interface), allowFarUse(false), checkLineOfSight(true)
{}

Action::Action(const Action* copy) :
	Event(copy), allowFarUse(copy ? copy->allowFarUse : false), checkLineOfSight(copy ? copy->checkLineOfSight : true)
{}

bool Action::configureEvent(pugi::xml_node node)
{
	if (!node)
		return false;

	std::string value;

	if (readXMLString(node, "allowfaruse", value) || readXMLString(node, "allowFarUse", value))
	{
		setAllowFarUse(booleanString(value));
	}

	if (readXMLString(node, "blockwalls", value) ||
		readXMLString(node, "blockWalls", value))
	{
		setCheckLineOfSight(booleanString(value));
	}

	return true;
}

ReturnValue Action::canExecuteAction(const Player* player, const Position& pos)
{
	if (!player)
		return RET_NOTPOSSIBLE;

	if (player->hasCustomFlag(PlayerCustomFlag_CanUseFar))
	{
		return RET_NOERROR;
	}

	if (!g_actions)
		return RET_NOTPOSSIBLE;

	if (!getAllowFarUse())
		return g_actions->canUse(player, pos);

	return g_actions->canUseFar(player, pos, getCheckLineOfSight());
}

bool Action::executeUse(Player* player, Item* item, const PositionEx& fromPos,
	const PositionEx& toPos, bool extendedUse, uint32_t)
{
	if (!player || !item || !m_interface)
		return false;

	if (!m_interface->reserveEnv())
	{
		std::clog
			<< "[Error - Action::executeUse] "
			<< "Call stack overflow."
			<< std::endl;

		return false;
	}

	ScriptEnviroment* environment = m_interface->getEnv();

	if (!environment)
	{
		m_interface->releaseEnv();
		return false;
	}

	environment->setRealPos(player->getPosition());

	if (m_scripted == EVENT_SCRIPT_BUFFER)
	{
		std::ostringstream scriptStream;

		scriptStream << "local cid = " << environment->addThing(player) << std::endl;

		environment->streamThing(scriptStream, "item", item, environment->addThing(item));

		environment->streamPosition(scriptStream, "fromPosition", fromPos, fromPos.stackpos);

		Thing* targetThing = g_game.internalGetThing(player, toPos, toPos.stackpos);

		if (targetThing && (targetThing != item || !extendedUse))
		{
			environment->streamThing(scriptStream, "itemEx", targetThing, environment->addThing(targetThing));

			environment->streamPosition(scriptStream, "toPosition", toPos, toPos.stackpos);
		}
		else
		{
			environment->streamThing(scriptStream, "itemEx", nullptr, 0);

			environment->streamPosition(scriptStream, "toPosition", PositionEx());
		}

		if (m_scriptData)
			scriptStream << *m_scriptData;

		bool result = false;

		if (m_interface->loadBuffer(scriptStream.str()))
		{
			lua_State* luaState = m_interface->getState();

			if (luaState)
			{
				result = m_interface->getGlobalBool(luaState, "_result", true);
			}
			else
			{
				result = false;
			}
		}

		m_interface->releaseEnv();
		return result;
	}

	environment->setScriptId(m_scriptId, m_interface);

	lua_State* luaState = m_interface->getState();

	if (!luaState)
	{
		m_interface->releaseEnv();
		return false;
	}

	m_interface->pushFunction(m_scriptId);

	lua_pushinteger(luaState, environment->addThing(player));

	LuaInterface::pushThing(luaState, item, environment->addThing(item));

	LuaInterface::pushPosition(luaState, fromPos, fromPos.stackpos);

	Thing* targetThing = g_game.internalGetThing(player, toPos, toPos.stackpos);

	if (targetThing && (targetThing != item || !extendedUse))
	{
		LuaInterface::pushThing(luaState, targetThing, environment->addThing(targetThing));

		LuaInterface::pushPosition(luaState, toPos, toPos.stackpos);
	}
	else
	{
		LuaInterface::pushThing(luaState, nullptr, 0);

		LuaInterface::pushPosition(luaState, PositionEx());
	}

	const bool result = m_interface->callFunction(5);

	m_interface->releaseEnv();
	return result;
}
