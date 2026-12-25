/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Equipment: Core weapon subsystem.
 * Handles melee, distance and ammunition combat,
 * damage formulas, hit chance calculation, vocation
 * requirements, weapon attributes and Lua weapon scripts.
 */

#ifndef OTX_EQUIPMENT_H
#define OTX_EQUIPMENT_H

#include "otsystem.h"
#include "const.h"
#include "combat.h"
#include "baseevents.h"
#include "luascript.h"
#include "player.h"
#include "item.h"
#include "movement.h"

#include <cstdint>
#include <string>
#include <unordered_map>

class Weapon;
class WeaponMelee;
class WeaponDistance;
class WeaponWand;
class MoveEvents;

class Equipment final : public BaseEvents
{
	public:
		Equipment();

		~Equipment() override;

		bool loadDefaults();
		bool loadItemDefinitions(bool warnOverrides = true);

		const Weapon* getWeapon(const Item* item) const;
		bool onPlayerEquip(Player* player, Item* item, slots_t slot, bool isCheck);
		ReturnValue getEquipFailure(Player* player, Item* item, slots_t slot);
		bool onPlayerDeEquip(Player* player, Item* item, slots_t slot, bool isRemoval);
		bool hasEquipEvent(Item* item);

		static int32_t getMaxMeleeDamage(int32_t attackSkill, int32_t attackValue);

		static int32_t getMaxWeaponDamage(int32_t level, int32_t attackSkill, int32_t attackValue, float attackFactor,
			double skillAttackFactor = 0.085);

	protected:
		std::string getScriptBaseName() const override { return "equipment"; }

		void clear() override;

		Event* getEvent(const std::string& nodeName) override;

		bool registerEvent(Event* event, pugi::xml_node node, bool overrideEvent) override;

		LuaInterface& getInterface() override { return m_interface; }

		MoveEventScript m_interface;

		using WeaponMap = std::unordered_map<uint32_t, Weapon*>;
		WeaponMap equipment;
		MoveEvents* equipEvents = nullptr;

	private:
		Equipment(const Equipment&) = delete;
		Equipment& operator=(const Equipment&) = delete;
};

class Weapon : public Event
{
	public:
		explicit Weapon(LuaInterface* interface);

		~Weapon() override = default;

		static bool useFist(Player* player, Creature* target);

		bool loadFunction(const std::string& functionName) override;
		bool configureEvent(pugi::xml_node node) override;

		virtual bool configureWeapon(const ItemType& itemType);

		virtual int32_t playerWeaponCheck(Player* player, Creature* target) const;

		uint16_t getID() const { return id; }

		virtual bool interruptSwing() const { return !swing; }

		CombatParams getCombatParam() const { return params; }

		virtual bool useWeapon(Player* player, Item* item, Creature* target) const;

		virtual int32_t getWeaponDamage(const Player* player, const Creature* target, const Item* item, bool& isCritical,
			bool maxDamage = false) const = 0;

		virtual int32_t getWeaponElementDamage(const Player*, const Item*, bool = false) const { return 0; }

		uint32_t getReqLevel() const { return level; }

		uint32_t getReqMagLv() const { return magLevel; }

		bool hasExhaustion() const { return exhaustion != 0; }

		bool isPremium() const { return premium; }

		bool isWieldedUnproperly() const { return wieldUnproperly; }

	protected:
		std::string getScriptEventName() const override { return "onUseWeapon"; }

		std::string getScriptEventParams() const override { return "cid, var"; }

		bool executeUseWeapon(Player* player, const LuaVariant& variant) const;

		bool internalUseWeapon(Player* player, Item* item, Creature* target, int32_t damageModifier) const;

		bool internalUseWeapon(Player* player, Item* item, Tile* tile) const;

		virtual void onUsedWeapon(Player* player, Item* item, Tile* destinationTile) const;

		virtual void onUsedAmmo(Player* player, Item* item, Tile* destinationTile) const;

		virtual bool getSkillType(const Player*, const Item*, skills_t&, uint64_t&) const { return false; }

		int32_t getManaCost(const Player* player) const;

		uint16_t id = 0;
		uint32_t exhaustion = 0;

		bool enabled = true;
		bool premium = false;
		bool wieldUnproperly = false;
		bool swing = true;

		int32_t level = 0;
		int32_t magLevel = 0;
		int32_t mana = 0;
		int32_t manaPercent = 0;
		int32_t soul = 0;

		AmmoAction_t ammoAction = AMMOACTION_NONE;
		CombatParams params;

	private:
		VocationMap vocWeaponMap;
};

class WeaponMelee final : public Weapon
{
	public:
		explicit WeaponMelee(LuaInterface* interface);

		~WeaponMelee() override = default;

		bool useWeapon(Player* player, Item* item, Creature* target) const override;

		int32_t getWeaponDamage(const Player* player, const Creature* target, const Item* item, bool& isCritical,
			bool maxDamage = false) const override;

		int32_t getWeaponElementDamage(const Player* player, const Item* item, bool critical = false) const override;

	protected:
		bool getSkillType(const Player* player, const Item* item, skills_t& skill, uint64_t& skillPoint) const override;
};

class WeaponDistance final : public Weapon
{
	public:
		explicit WeaponDistance(LuaInterface* interface);

		~WeaponDistance() override = default;

		bool configureWeapon(const ItemType& itemType) override;

		int32_t playerWeaponCheck(Player* player, Creature* target) const override;

		bool useWeapon(Player* player, Item* item, Creature* target) const override;

		int32_t getWeaponDamage(const Player* player, const Creature* target, const Item* item, bool& isCritical,
			bool maxDamage = false) const override;

	protected:
		void onUsedAmmo(Player* player, Item* item, Tile* destinationTile) const override;

		bool getSkillType(const Player* player, const Item* item, skills_t& skill, uint64_t& skillPoint) const override;

		int32_t hitChance = -1;
		int32_t maxHitChance = 0;
		int32_t breakChance = 0;
		int32_t attack = 0;
};

class WeaponWand final : public Weapon
{
	public:
		explicit WeaponWand(LuaInterface* interface);

		~WeaponWand() override = default;

		bool configureEvent(pugi::xml_node node) override;
		bool configureWeapon(const ItemType& itemType) override;

		int32_t getWeaponDamage(const Player* player, const Creature* target, const Item* item, bool& isCritical,
			bool maxDamage = false) const override;

	protected:
		bool getSkillType(const Player*, const Item*, skills_t&, uint64_t&) const override { return false; }

		int32_t minChange = 0;
		int32_t maxChange = 0;
};

#endif // OTX_EQUIPMENT_H
