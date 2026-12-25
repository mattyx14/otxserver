/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Actions system: item use handlers, script bindings, and event dispatch.
 */

#ifndef OTX_ACTIONS_H
#define OTX_ACTIONS_H

#include "baseevents.h"
#include "luascript.h"
#include "thing.h"

#include <unordered_map>

class Action;
class Container;

enum ActionType_t
{
	ACTION_ANY,
	ACTION_UNIQUEID,
	ACTION_ACTIONID,
	ACTION_ITEMID,
	ACTION_RUNEID
};

class Actions : public BaseEvents
{
	public:
		Actions();
		~Actions() override;

		bool useItem(Player* player, const Position& pos, uint8_t index, Item* item);

		bool useItemEx(Player* player, const Position& fromPos, const Position& toPos,
			uint8_t toStackPos, Item* item, bool isHotkey, uint32_t creatureId = 0);

		ReturnValue canUse(const Player* player, const Position& pos);

		ReturnValue canUseEx(const Player* player, const Position& pos, const Item* item);

		ReturnValue canUseFar(const Creature* creature, const Position& toPos, bool checkLineOfSight);

		bool hasAction(const Item* item) const { return getAction(item, ACTION_ANY) != nullptr; }

	protected:
		Action* defaultAction;

		std::string getScriptBaseName() const override { return "actions"; }

		void clear() override;

		Event* getEvent(const std::string& nodeName) override;

		bool registerEvent(Event* event, pugi::xml_node node, bool doOverride) override;

		LuaInterface& getInterface() override { return m_interface; }

		LuaInterface m_interface;

		void registerItemID(int32_t itemId, Event* event);

		void registerActionID(int32_t actionId, Event* event);

		void registerUniqueID(int32_t uniqueId, Event* event);

		using ActionUseMap = std::unordered_map<uint16_t, Action*>;

		ActionUseMap useItemMap;
		ActionUseMap uniqueItemMap;
		ActionUseMap actionItemMap;

		bool executeUse(Action* action, Player* player, Item* item, const PositionEx& posEx, uint32_t creatureId);

		ReturnValue internalUseItem(Player* player, const Position& pos, uint8_t index, Item* item, uint32_t creatureId);

		bool executeUseEx(Action* action, Player* player, Item* item, const PositionEx& fromPosEx,
			const PositionEx& toPosEx, bool isHotkey, uint32_t creatureId);

		ReturnValue internalUseItemEx(Player* player, const PositionEx& fromPosEx, const PositionEx& toPosEx,
			Item* item, bool isHotkey, uint32_t creatureId);

		Action* getAction(const Item* item, ActionType_t type) const;

		void clearMap(ActionUseMap& map);
		void deleteActionIfUnreferenced(Action* action);
};

class Action : public Event
{
	public:
		explicit Action(LuaInterface* interface);
		Action(const Action* copy);

		~Action() override = default;

		bool configureEvent(pugi::xml_node node) override;

		virtual bool executeUse(Player* player, Item* item, const PositionEx& fromPos,
			const PositionEx& toPos, bool extendedUse, uint32_t creatureId);

		virtual ReturnValue canExecuteAction(const Player* player, const Position& pos);

		virtual bool hasOwnErrorHandler() { return false; }

		bool getAllowFarUse() const noexcept { return allowFarUse; }

		void setAllowFarUse(bool value) noexcept { allowFarUse = value; }

		bool getCheckLineOfSight() const noexcept { return checkLineOfSight; }

		void setCheckLineOfSight(bool value) noexcept { checkLineOfSight = value; }

	protected:
		std::string getScriptEventName() const override { return "onUse"; }

		std::string getScriptEventParams() const override { return "cid, item, fromPosition, itemEx, toPosition"; }

		bool allowFarUse;
		bool checkLineOfSight;
};

#endif // OTX_ACTIONS_H
