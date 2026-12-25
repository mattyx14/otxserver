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

#ifndef OTX_MOVEMENT_H
#define OTX_MOVEMENT_H

#include "baseevents.h"
#include "creature.h"

#include <unordered_map>
#include <map>
#include <vector>
#include <list>
#include <string>

class MoveEvent;

class MoveEventScript : public LuaInterface
{
	public:
		explicit MoveEventScript(const std::string& name = "MoveEvents Interface") : LuaInterface(name) {}
		~MoveEventScript() override = default;

		static MoveEvent* event;

	protected:
		void registerFunctions() override;
		static int32_t luaCallFunction(lua_State* L);
};

enum MoveEvent_t
{
	MOVE_EVENT_FIRST = 0,
	MOVE_EVENT_STEP_IN = MOVE_EVENT_FIRST,
	MOVE_EVENT_STEP_OUT = 1,
	MOVE_EVENT_EQUIP = 2,
	MOVE_EVENT_DE_EQUIP = 3,
	MOVE_EVENT_ADD_ITEM = 4,
	MOVE_EVENT_REMOVE_ITEM = 5,
	MOVE_EVENT_ADD_TILEITEM = 6,
	MOVE_EVENT_REMOVE_TILEITEM = 7,
	MOVE_EVENT_STEP_CHECK = 8,
	MOVE_EVENT_NONE = 9,
	MOVE_EVENT_LAST = MOVE_EVENT_STEP_CHECK
};

using EventList = std::list<MoveEvent*>;

class MoveEvents : public BaseEvents
{
	public:
		MoveEvents();
		~MoveEvents() override { clear(); }

		uint32_t onCreatureMove(Creature* actor, Creature* creature, const Tile* fromTile, const Tile* toTile, bool isStepping, bool isCheck = false);
		bool onPlayerEquip(Player* player, Item* item, slots_t slot, bool isCheck);
		ReturnValue getEquipFailure(Player* player, Item* item, slots_t slot);
		bool onPlayerDeEquip(Player* player, Item* item, slots_t slot, bool isRemoval);
		uint32_t onItemMove(Creature* actor, Item* item, Tile* tile, bool isAdd);

		MoveEvent* getEvent(Item* item, uint16_t uniqueId, uint16_t actionId, MoveEvent_t eventType);
		bool registerConfiguredEvent(Event* event, pugi::xml_node node, bool overrideEvent);
		void clearConfiguredEvents();
		bool removeItemEquipEvents(uint32_t itemId);
		void restoreItemEquipDescription(uint32_t itemId);
		bool hasEquipEvent(Item* item);
		bool hasTileEvent(Item* item);

		void onRemoveTileItem(const Tile* tile, Item* item);
		void onAddTileItem(const Tile* tile, Item* item);

	protected:
		struct MoveEventList
		{
			EventList moveEvent[MOVE_EVENT_NONE];
		};

		std::string getScriptBaseName() const override { return "movements"; }
		void clear() override;

		Event* getEvent(const std::string& nodeName) override;
		bool registerEvent(Event* event, pugi::xml_node p, bool override) override;

		LuaInterface& getInterface() override { return m_interface; }
		MoveEventScript m_interface;

		void registerItemID(int32_t itemId, MoveEvent_t eventType);
		void registerActionID(int32_t actionId, MoveEvent_t eventType);
		void registerUniqueID(int32_t uniqueId, MoveEvent_t eventType);

		using MoveListMap = std::unordered_map<int32_t, MoveEventList>;
		MoveListMap m_itemIdMap;
		MoveListMap m_uniqueIdMap;
		MoveListMap m_actionIdMap;

		using MovePosListMap = std::map<Position, MoveEventList>;
		MovePosListMap m_positionMap;
		void clearMap(MoveListMap& map);

		void addEvent(MoveEvent* moveEvent, int32_t id, MoveListMap& map, bool override);
		MoveEvent* getEvent(Item* item, MoveEvent_t eventType, slots_t slot);

		void addEvent(MoveEvent* moveEvent, Position pos, MovePosListMap& map, bool override);
		MoveEvent* getEvent(const Tile* tile, MoveEvent_t eventType);

		const Tile* m_lastCacheTile = nullptr;
		std::vector<Item*> m_lastCacheItemVector;

		// Cache helpers (implemented in movement.cpp)
		void invalidateTileCache(const Tile* tile);
		void cachePushUnique(Item* item);
		bool cacheHasItem(const Item* item) const;
};

using MoveFunction = uint32_t(Item* item);
using StepFunction = uint32_t(Creature* creature, Item* item);
using EquipFunction = bool(MoveEvent* moveEvent, Player* player, Item* item, slots_t slot, bool boolean);

class MoveEvent : public Event
{
	public:
		explicit MoveEvent(LuaInterface* _interface);
		MoveEvent(const MoveEvent* copy);
		~MoveEvent() override = default;

		MoveEvent_t getEventType() const;
		void setEventType(MoveEvent_t type);

		bool configureEvent(pugi::xml_node p) override;
		bool loadFunction(const std::string& functionName) override;

		uint32_t fireStepEvent(Creature* actor, Creature* creature, Item* item, const Position& pos, const Position& fromPos,
			const Position& toPos);
		uint32_t fireAddRemItem(Creature* actor, Item* item, Item* tileItem, const Position& pos);
		bool fireEquip(Player* player, Item* item, slots_t slot, bool boolean);

		uint32_t executeStep(Creature* actor, Creature* creature, Item* item, const Position& pos, const Position& fromPos,
			const Position& toPos);
		bool executeEquip(Player* player, Item* item, slots_t slot, bool boolean);
		uint32_t executeAddRemItem(Creature* actor, Item* item, Item* tileItem, const Position& pos);

		static StepFunction StepInField;
		static MoveFunction AddItemField;
		static EquipFunction EquipItem;
		static EquipFunction DeEquipItem;

		uint32_t getWieldInfo() const { return wieldInfo; }
		uint32_t getSlot() const { return slot; }
		int32_t getReqLevel() const { return reqLevel; }
		int32_t getReqMagLv() const { return reqMagLevel; }
		bool isPremium() const { return premium; }

		const VocationMap& getVocEquipMap() const { return vocEquipMap; }
		const std::string& getVocationString() const { return vocationString; }

	protected:
		MoveEvent_t m_eventType;

		std::string getScriptEventName() const override;
		std::string getScriptEventParams() const override;

		MoveFunction* moveFunction = nullptr;
		StepFunction* stepFunction = nullptr;
		EquipFunction* equipFunction = nullptr;

		uint32_t wieldInfo = 0;
		uint32_t slot = 0;
		int32_t reqLevel = 0;
		int32_t reqMagLevel = 0;
		bool premium = false;

		VocationMap vocEquipMap;
		std::string vocationString;
};

#endif // OTX_MOVEMENT_H
