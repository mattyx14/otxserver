/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Monsters system: Global monster management and definitions.
 * Responsible for loading monster data, managing monster types,
 * spawning logic, monster registration, and providing shared
 * access to monster templates used by the game engine.
 */

#ifndef OTX_MONSTERS_H
#define OTX_MONSTERS_H

#include "otsystem.h"
#include "creature.h"

#include <string>
#include <vector>
#include <map>
#include <list>
#include <sstream>
#include <cstdint>
#include <memory>

#define MAX_LOOTCHANCE 100000
#define MAX_STATICWALK 100

class Container;
class Player;
class BaseSpell;
class Item;
class Combat;
class CombatSpell;
struct _xmlNode;
typedef _xmlNode xmlNode;
typedef std::vector<std::string> StringVec;

struct LootBlock;
typedef std::list<LootBlock> LootItems;

enum LootMessage_t
{
	LOOTMSG_IGNORE = -1,
	LOOTMSG_NONE = 0,
	LOOTMSG_PLAYER = 1,
	LOOTMSG_PARTY = 2,
	LOOTMSG_BOTH = 3
};

struct LootBlock
{
	std::vector<uint16_t> ids;
	uint16_t count;
	int32_t subType;
	int32_t actionId;
	int32_t uniqueId;
	uint32_t chance;
	std::string text;
	LootItems childLoot;

	LootBlock()
	{
		count = 1;
		chance = 0;
		subType = actionId = uniqueId = -1;
	}
};

struct summonBlock_t
{
	std::string name;
	uint32_t chance;
	uint32_t interval;
	uint32_t amount;
};

struct spellBlock_t
{
	bool combatSpell;
	bool isMelee;
	int32_t minCombatValue;
	int32_t maxCombatValue;
	uint32_t chance;
	uint32_t speed;
	uint32_t range;
	BaseSpell* spell;
	std::string registeredSpellName;
	BaseSpell* getSpell() const;

	spellBlock_t()
	{
		combatSpell = false;
		isMelee = false;
		minCombatValue = maxCombatValue = 0;
		chance = 100;
		speed = 2000;
		range = 0;
		spell = nullptr;
	}
};

struct voiceBlock_t
{
	bool yellText;
	std::string text;
};

typedef std::list<summonBlock_t> SummonList;
typedef std::list<spellBlock_t> SpellList;
typedef std::vector<voiceBlock_t> VoiceVector;
typedef std::map<CombatType_t, int32_t> ElementMap;

class MonsterType
{
	public:
		MonsterType() { reset(); }
		virtual ~MonsterType() { reset(); }

		void reset();
		void clearSpells();

		// Loot
		void dropLoot(Container* corpse);
		void dropLootOld(Container* corpse);
		ItemList createLoot(const LootBlock& lootBlock, Player* owner = nullptr);
		bool createChildLoot(Container* parent, const LootBlock& lootBlock, uint32_t& money, std::stringstream& str, Player* player);
		bool createChildLootOld(Container* parent, const LootBlock& lootBlock);

		// Flags
		bool isSummonable;
		bool isIllusionable;
		bool isConvinceable;
		bool isAttackable;
		bool isHostile;
		bool isPassive;
		bool isLureable;
		bool isWalkable;
		bool canPushItems;
		bool canPushCreatures;
		bool pushable;
		bool hideName;
		bool hideHealth;
		bool eliminable;
		bool ignoreSpawnBoost;
		bool canWalkOnEnergy;
		bool canWalkOnFire;
		bool canWalkOnPoison;

		// Appearance
		Outfit_t outfit;
		RaceType_t race;
		Skulls_t skull;
		PartyShields_t partyShield;
		GuildEmblems_t guildEmblem;
		LootMessage_t lootMessage;

		// Stats
		int32_t defense;
		int32_t armor;
		int32_t health;
		int32_t healthMin;
		int32_t healthMax;
		int32_t baseSpeed;
		int32_t lookCorpse;
		int32_t corpseUnique;
		int32_t corpseAction;
		int32_t maxSummons;
		int32_t targetDistance;
		int32_t runAwayHealth;
		int32_t conditionImmunities;
		int32_t damageImmunities;
		int32_t lightLevel;
		int32_t lightColor;
		int32_t changeTargetSpeed;
		int32_t changeTargetChance;

		uint32_t yellChance;
		uint32_t yellSpeedTicks;
		uint32_t staticAttackChance;
		uint32_t minimumAttackInterval;
		uint32_t manaCost;
		uint64_t experience;

		std::string name;
		std::string nameDescription;
		std::string file;

		SummonList summonList;
		LootItems lootItems;
		ElementMap elementMap;
		SpellList spellAttackList;
		SpellList spellDefenseList;
		uint64_t spellRevision = 0;
		VoiceVector voiceVector;
		StringVec scriptList;

		// Target selection strategy weights
		int strategiesTargetNearest = 30;
		int strategiesTargetHealth = 10;
		int strategiesTargetDamage = 10;

		// DECLARATIONS ONLY — definitions are in monster.cpp
		bool hasStrategyWeights() const;
		int getStrategyNearest() const;
		int getStrategyHp() const;
		int getStrategyDamage() const;
};

class Monsters
{
	public:
		Monsters() : loaded(false) {}
		virtual ~Monsters();

		/* Loading */
		bool reload() { return loadFromXml(true); }
		void invalidateSpells();
		bool loadFromXml(bool reloading = false);
		bool loadMonster(const std::string& file, const std::string& monsterName, bool reloading = false);

		/* Lookup */
		MonsterType* getMonsterType(const std::string& name);
		MonsterType* getMonsterType(uint32_t mid);
		uint32_t getIdByName(const std::string& name);
		std::vector<std::string> getMonsterNames() const;

		bool isLoaded() const { return loaded; }

		/* Utilities */
		static uint32_t getLootRandom();

		/* Damage-condition helper */
		static ConditionDamage* getDamageCondition(ConditionType_t conditionType, int32_t maxDamage, int32_t minDamage, int32_t startDamage,
			uint32_t tickInterval);

		/* Spell helper */
		static bool deserializeSpell(pugi::xml_node node, spellBlock_t& sb, const std::string& description = "");

	private:
		bool loaded;

		/* XML parsing helpers */
		bool loadLoot(pugi::xml_node node, LootBlock& lootBlock);
		bool loadChildLoot(pugi::xml_node node, LootBlock& parentBlock);

		typedef std::map<std::string, uint32_t> MonsterNameMap;
		MonsterNameMap monsterNames;

		typedef std::map<uint32_t, MonsterType*> MonsterMap;
		MonsterMap monsters;
		std::vector<MonsterType*> retiredMonsterTypes;
};

#endif // OTX_MONSTERS_H
