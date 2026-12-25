/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Spells: Handles instant spells, rune spells, conjure spells, exhaustion rules,
 * casting validation, vocation restrictions, and Lua spell execution.
 */

#ifndef OTX_SPELLS_H
#define OTX_SPELLS_H
#include "otsystem.h"

#include "enums.h"
#include "player.h"
#include "luascript.h"

#include "baseevents.h"
#include "actions.h"
#include "talkaction.h"

#include <unordered_map>
#include <map>
#include <string>
#include <vector>

class Spell;
class InstantSpell;
class ConjureSpell;
class RuneSpell;
class Combat;
class Item;

typedef bool(InstantSpellFunction)(const InstantSpell* spell, Creature* creature, const std::string& param);
typedef bool(ConjureSpellFunction)(const ConjureSpell* spell, Creature* creature, const std::string& param);
typedef bool(RuneSpellFunction)(const RuneSpell* spell, Creature* creature, Item* item, const Position& posFrom, const Position& posTo);

using RunesMap = std::unordered_map<uint32_t, RuneSpell*>;
using InstantsMap = std::map<std::string, InstantSpell*>;
using SpellGroup = std::map<SpellGroup_t, uint32_t>;

class Spells : public BaseEvents
{
	public:
		Spells();
		~Spells() override { clearEvents(); }
		static bool reloadGlobal();
		uint64_t getRevision() const { return revision; }

		Spell* getSpellByName(const std::string& name);

		RuneSpell* getRuneSpell(uint32_t id);
		RuneSpell* getRuneSpellByName(const std::string& name);

		InstantSpell* getInstantSpell(const std::string& words);
		InstantSpell* getInstantSpellByName(const std::string& name);
		InstantSpell* getInstantSpellByIndex(const Player* player, uint32_t index);

		uint32_t getInstantSpellCount(const Player* player);
		std::vector<const InstantSpell*> getInstantSpellsForVocation(uint32_t vocationId) const;
		ReturnValue onPlayerSay(Player* player, const std::string& words);
		std::string getScriptBaseName() const override { return "spells"; }
		static Position getCasterPosition(Creature* creature, Direction dir);

	protected:
		void clear() override;
		void clearEvents();

		Event* getEvent(const std::string& nodeName) override;
		bool registerEvent(Event* event, pugi::xml_node p, bool override) override;

		LuaInterface& getInterface() override { return m_interface; }
		LuaInterface m_interface;

		RunesMap runes;
		InstantsMap instants;
		std::unordered_map<std::string, InstantSpell*> instantsLookup;
		std::unordered_map<std::string, InstantSpell*> instantsWithParam;

		uint32_t spellId;
		uint64_t revision = 0;
		friend class CombatSpell;
};

enum class DirectionalAreaMatch
{
	Unknown,
	Inside,
	Outside
};

class BaseSpell
{
	public:
		BaseSpell() = default;
		virtual ~BaseSpell() = default;

		virtual bool castSpell(Creature* creature);
		virtual bool castSpell(Creature* creature, Creature* target);
		virtual bool requiresTargetDirection() const { return false; }
		virtual DirectionalAreaMatch getDirectionalAreaMatch(const Creature*, const Creature*, Direction) const
		{
			return DirectionalAreaMatch::Unknown;
		}
};

class CombatSpell : public Event, public BaseSpell
{
	public:
		CombatSpell(Combat* combat, bool needTarget, bool needDirection);
		~CombatSpell() override;

		bool castSpell(Creature* creature) override;
		bool castSpell(Creature* creature, Creature* target) override;
		bool requiresTargetDirection() const override;
		DirectionalAreaMatch getDirectionalAreaMatch(const Creature* creature, const Creature* target, Direction direction) const override;
		bool configureEvent(pugi::xml_node) override { return true; }

		bool executeCastSpell(Creature* creature, const LuaVariant& var);

		bool loadScriptCombat();
		Combat* getCombat() { return combat; }
		void setMonsterHitChance(uint32_t chance, ShootEffect_t effect) { monsterHitChance = static_cast<int32_t>(chance); monsterShootEffect = effect; }

	protected:
		std::string getScriptEventName() const override { return "onCastSpell"; }
		std::string getScriptEventParams() const override { return "cid, var"; }

		bool needDirection;
		bool needTarget;
		Combat* combat;
		int32_t monsterHitChance = -1;
		ShootEffect_t monsterShootEffect = SHOOT_EFFECT_NONE;
};

class Spell : public BaseSpell
{
	public:
		Spell();
		~Spell() override = default;

		bool configureSpell(pugi::xml_node xmlspell);
		const std::string& getName() const { return name; }

		void postSpell(Player* player) const;
		void postSpell(Player* player, uint32_t manaCost, uint32_t soulCost) const;

		int32_t getManaCost(const Player* player) const;
		int32_t getSoulCost() const { return soul; }
		uint32_t getLevel() const { return level; }
		int32_t getMagicLevel() const { return magLevel; }
		int32_t getMana() const { return mana; }
		int32_t getManaPercent() const { return manaPercent; }
		uint32_t getExhaustion() const { return exhaustion; }
		SpellGroup getGroupExhaustions() const { return groupExhaustions; }
		uint16_t getId() const { return spellId; }
		void setId(uint16_t id) { spellId = id; }

		bool isEnabled() const { return enabled; }
		bool isPremium() const { return premium; }

		virtual bool isInstant() const = 0;
		bool isLearnable() const { return learnable; }
		bool isVocationAllowed(uint32_t vocationId) const
		{
			return vocSpellMap.empty() || vocSpellMap.find(vocationId) != vocSpellMap.end();
		}

		static ReturnValue CreateIllusion(Creature* creature, const Outfit_t& outfit, int32_t time);
		static ReturnValue CreateIllusion(Creature* creature, const std::string& name, int32_t time);
		static ReturnValue CreateIllusion(Creature* creature, uint32_t itemId, int32_t time);

	protected:
		bool checkSpell(Player* player) const;
		bool checkInstantSpell(Player* player, Creature* creature);
		bool checkInstantSpell(Player* player, const Position& toPos);
		bool checkRuneSpell(Player* player, const Position& toPos, bool allowWallStack);

	private:
		uint16_t spellId;

	protected:
		int32_t level;
		int32_t magLevel;
		int32_t skills[SKILL_LAST + 1];

		bool premium;
		bool learnable;
		bool enabled;
		bool scriptedMana;

		std::string exhaustedGroup;
		int32_t mana;
		int32_t manaPercent;
		int32_t soul;
		int32_t range;
		uint32_t exhaustion;

		bool needTarget;
		bool needWeapon;
		bool blockingSolid;
		bool blockingCreature;
		bool selfTarget;
		bool isAggressive;

		SpellGroup groupExhaustions;
		std::string name;

		VocationMap vocSpellMap;
		StringVec vocStringVec;
};

class InstantSpell : public TalkAction, public Spell
{
	public:
		InstantSpell(LuaInterface* interface);
		~InstantSpell() override = default;

		bool configureEvent(pugi::xml_node p) override;
		bool loadFunction(const std::string& functionName);

		virtual bool castInstant(Player* player, const std::string& param);

		bool castSpell(Creature* creature) override;
		bool castSpell(Creature* creature, Creature* target) override;
		bool requiresTargetDirection() const override { return needDirection && !needTarget && !casterTargetOrDirection; }

		bool executeCastSpell(Creature* creature, const LuaVariant& var);

		bool isInstant() const override { return true; }
		bool getHasParam() const { return hasParam; }
		bool canCast(const Player* player) const;
		bool canThrowSpell(const Creature* creature, const Creature* target) const;

	protected:
		std::string getScriptEventName() const override { return "onCastSpell"; }
		std::string getScriptEventParams() const override { return "cid, var"; }

		static InstantSpellFunction SearchPlayer;
		static InstantSpellFunction SummonMonster;
		static InstantSpellFunction Levitate;
		static InstantSpellFunction Illusion;

		bool internalCastSpell(Creature* creature, const LuaVariant& var);

		bool needDirection;
		bool hasParam;
		bool checkLineOfSight;
		bool casterTargetOrDirection;
		uint8_t limitRange;

		InstantSpellFunction* function;
};

class ConjureSpell : public InstantSpell
{
	public:
		ConjureSpell(LuaInterface* interface);
		~ConjureSpell() override = default;

		bool configureEvent(pugi::xml_node p) override;
		bool loadFunction(const std::string& functionName) override;

		bool castInstant(Player* player, const std::string& param) override;

		bool castSpell(Creature*) override { return false; }
		bool castSpell(Creature*, Creature*) override { return false; }
		bool requiresTargetDirection() const override { return false; }

		uint32_t getConjureId() const { return conjureId; }
		uint32_t getConjureCount() const { return conjureCount; }
		uint32_t getReagentId() const { return conjureReagentId; }

	protected:
		std::string getScriptEventName() const override { return "onCastSpell"; }
		std::string getScriptEventParams() const override { return "cid, var"; }

		static ReturnValue internalConjureItem(Player* player, uint32_t conjureId, uint32_t conjureCount, bool transform = false,
			uint32_t reagentId = 0);

		static ConjureSpellFunction ConjureItem;

		bool internalCastSpell(Creature* creature, const LuaVariant& var);
		Position getCasterPosition(Creature* creature);

		ConjureSpellFunction* function;

		uint32_t conjureId;
		uint32_t conjureCount;
		uint32_t conjureReagentId;
};

class RuneSpell : public Action, public Spell
{
	public:
		RuneSpell(LuaInterface* interface);
		~RuneSpell() override = default;

		bool configureEvent(pugi::xml_node p) override;
		bool loadFunction(const std::string& functionName) override;

		ReturnValue canExecuteAction(const Player* player, const Position& toPos) override;
		bool hasOwnErrorHandler() override { return true; }

		bool executeUse(Player* player, Item* item, const PositionEx& posFrom, const PositionEx& posTo, bool extendedUse,
			uint32_t creatureId) override;

		bool castSpell(Creature* creature) override;
		bool castSpell(Creature* creature, Creature* target) override;

		bool executeCastSpell(Creature* creature, const LuaVariant& var);
		bool isInstant() const override { return false; }
		uint32_t getRuneItemId() { return runeId; }

	protected:
		std::string getScriptEventName() const override { return "onCastSpell"; }
		std::string getScriptEventParams() const override { return "cid, var"; }

		static RuneSpellFunction Illusion;
		static RuneSpellFunction Convince;
		static RuneSpellFunction Soulfire;

		bool internalCastSpell(Creature* creature, const LuaVariant& var);

		bool hasCharges;
		bool allowWallStack;
		uint32_t runeId;

		RuneSpellFunction* function;
};
#endif // OTX_SPELLS_H
