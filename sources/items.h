/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Items system: Implementation for item definitions and loading.
 * Provides parsing of OTB files, initialization of ItemType structures, and
 * assignment of attributes and flags. Modularized helpers improve readability
 * and maintainability of the item loading process.
 */

#ifndef OTX_ITEMS_H
#define OTX_ITEMS_H

#include "otsystem.h"
#include "itemloader.h"
#include "const.h"
#include "enums.h"
#include "position.h"
#include "tools.h"
#include <map>
#include <string>
#include <cstring>

constexpr std::size_t ITEMS_SIZE = 12660;
constexpr std::size_t ITEMS_INCREMENT = 500;
constexpr std::size_t ITEMS_RANDOMIZATION = 50;

constexpr uint32_t SLOTP_WHEREVER = 0xFFFFFFFF;
constexpr uint32_t SLOTP_HEAD = 1u << 0;
constexpr uint32_t SLOTP_NECKLACE = 1u << 1;
constexpr uint32_t SLOTP_BACKPACK = 1u << 2;
constexpr uint32_t SLOTP_ARMOR = 1u << 3;
constexpr uint32_t SLOTP_RIGHT = 1u << 4;
constexpr uint32_t SLOTP_LEFT = 1u << 5;
constexpr uint32_t SLOTP_LEGS = 1u << 6;
constexpr uint32_t SLOTP_FEET = 1u << 7;
constexpr uint32_t SLOTP_RING = 1u << 8;
constexpr uint32_t SLOTP_AMMO = 1u << 9;
constexpr uint32_t SLOTP_DEPOT = 1u << 10;
constexpr uint32_t SLOTP_TWO_HAND = 1u << 11;
constexpr uint32_t SLOTP_HAND = SLOTP_LEFT | SLOTP_RIGHT;

enum ItemTypes_t
{
	ITEM_TYPE_NONE = 0,
	ITEM_TYPE_DEPOT,
	ITEM_TYPE_MAILBOX,
	ITEM_TYPE_TRASHHOLDER,
	ITEM_TYPE_CONTAINER,
	ITEM_TYPE_DOOR,
	ITEM_TYPE_MAGICFIELD,
	ITEM_TYPE_TELEPORT,
	ITEM_TYPE_BED,
	ITEM_TYPE_KEY,
	ITEM_TYPE_RUNE,
	ITEM_TYPE_LAST
};

enum FloorChange_t
{
	CHANGE_PRE_FIRST = 0,
	CHANGE_DOWN = CHANGE_PRE_FIRST,
	CHANGE_FIRST = 1,
	CHANGE_NORTH = CHANGE_FIRST,
	CHANGE_EAST = 2,
	CHANGE_SOUTH = 3,
	CHANGE_WEST = 4,
	CHANGE_FIRST_EX = 5,
	CHANGE_NORTH_EX = CHANGE_FIRST_EX,
	CHANGE_EAST_EX = 6,
	CHANGE_SOUTH_EX = 7,
	CHANGE_WEST_EX = 8,
	CHANGE_NONE = 9,
	CHANGE_PRE_LAST = 8,
	CHANGE_LAST = CHANGE_NONE
};

struct Abilities
{
	Abilities()
	{
		memset(skills, 0, sizeof(skills));
		memset(skillsPercent, 0, sizeof(skillsPercent));
		memset(stats, 0, sizeof(stats));
		memset(statsPercent, 0, sizeof(statsPercent));
		memset(absorb, 0, sizeof(absorb));
		memset(fieldAbsorb, 0, sizeof(fieldAbsorb));
		memset(increment, 0, sizeof(increment));
		memset(reflect[REFLECT_PERCENT], 0, sizeof(reflect[REFLECT_PERCENT]));
		memset(reflect[REFLECT_CHANCE], 0, sizeof(reflect[REFLECT_CHANCE]));
		elementType = COMBAT_NONE;
		manaShield = invisible = regeneration = preventLoss = preventDrop = false;
		speed = healthGain = healthTicks = manaGain = manaTicks = 0;

		conditionSuppressions = 0;
	}

	bool manaShield, invisible, regeneration, preventLoss, preventDrop;
	CombatType_t elementType;

	int16_t absorb[COMBAT_LAST + 1], increment[INCREMENT_LAST + 1], reflect[REFLECT_LAST + 1][COMBAT_LAST + 1],
		fieldAbsorb[COMBAT_LAST + 1];
	int32_t skills[SKILL_LAST + 1], skillsPercent[SKILL_LAST + 1], stats[STAT_LAST + 1], statsPercent[STAT_LAST + 1], speed, healthGain,
		healthTicks, manaGain, manaTicks;

	uint32_t conditionSuppressions;
};

class Condition;

enum BedType_t
{
	BED_NONE = 0,
	BED_MALE,
	BED_FEMALE,
	BED_CHILD
};

class ItemType
{
	public:
		ItemType();
		virtual ~ItemType();

		Abilities* getAbilities()
		{
			if (!abilities)
				abilities = new Abilities;

			return abilities;
		}

		const Abilities* getAbilities() const { return abilities; }

		CombatType_t getElementType() const { return abilities ? abilities->elementType : COMBAT_NONE; }

		int32_t getElementDamage() const
		{
			if (!abilities)
			{
				return 0;
			}

			return elementDamage[abilities->elementType];
		}

		bool isGroundTile() const { return (group == ITEM_GROUP_GROUND); }
		bool isContainer() const { return (group == ITEM_GROUP_CONTAINER); }
		bool isSplash() const { return (group == ITEM_GROUP_SPLASH); }
		bool isFluidContainer() const { return (group == ITEM_GROUP_FLUID); }

		bool isDoor() const { return (type == ITEM_TYPE_DOOR); }
		bool isMagicField() const { return (type == ITEM_TYPE_MAGICFIELD); }
		bool isTeleport() const { return (type == ITEM_TYPE_TELEPORT); }
		bool isKey() const { return (type == ITEM_TYPE_KEY); }
		bool isDepot() const { return (type == ITEM_TYPE_DEPOT); }
		bool isMailbox() const { return (type == ITEM_TYPE_MAILBOX); }
		bool isTrashHolder() const { return (type == ITEM_TYPE_TRASHHOLDER); }
		bool isRune() const { return (type == ITEM_TYPE_RUNE); }
		bool isBed() const { return (type == ITEM_TYPE_BED); }

		bool hasSubType() const { return (isFluidContainer() || isSplash() || stackable || charges); }
		bool hasAbilities() const { return abilities != nullptr; }

		bool loaded, stopTime, showCount, stackable, showDuration, showCharges, showAttributes, dualWield, allowDistRead, canReadText,
			canWriteText, forceSerialize, isVertical, isHorizontal, isHangable, usable, movable, pickupable, rotable, replacable,
			lookThrough, walkStack, hasHeight, blockSolid, blockPickupable, blockProjectile, blockPathFind, allowPickupable, alwaysOnTop,
			floorChange[CHANGE_LAST], isAnimation, specialDoor, closingDoor, cache, forceUse, writeable;

		MagicEffect_t magicEffect;
		FluidTypes_t fluidSource;
		WeaponType_t weaponType;
		Direction bedPartnerDir;
		AmmoAction_t ammoAction;
		CombatType_t combatType;
		RaceType_t corpseType;
		ShootEffect_t shootType;
		Ammo_t ammoType;

		uint16_t transformBed[PLAYERSEX_MALE + 1], transformUseTo, transformEquipTo, transformDeEquipTo, id, clientId, maxItems,
			slotPosition, wieldPosition, speed, maxTextLength, writeOnceItemId, wareId, premiumDays;

		int32_t attack, reduceSkillLoss, criticalHitChance, extraAttack, defense, extraDefense, armor, breakChance, hitChance, maxHitChance,
			runeLevel, runeMagLevel, lightLevel, lightColor, decayTo, rotateTo, alwaysOnTopOrder;

		int32_t extraAttackChance, extraDefenseChance, attackSpeedChance;
		int32_t armorRndMin, armorRndMax, defenseRndMin, defenseRndMax, extraDefenseRndMin, extraDefenseRndMax, attackRndMin, attackRndMax,
			extraAttackRndMin, extraAttackRndMax, attackSpeedRndMin, attackSpeedRndMax;

		uint32_t shootRange, charges, decayTime, decayTimeMax, attackSpeed, wieldInfo, minReqLevel, minReqMagicLevel, worth, levelDoor,
			date;

		int32_t elementDamage[COMBAT_LAST + 1];
		int32_t bedType, transformSex, transformFemale, transformMale;

		std::string name, pluralName, article, description, text, writer, runeSpellName, vocationString, primaryType;

		Condition* condition;
		Abilities* abilities;
		itemgroup_t group;
		ItemTypes_t type;
		float weight;
};

template <typename A> class Array
{
	public:
		Array(uint32_t n);
		virtual ~Array() { clear(); }

		void clear()
		{
			if (m_data)
			{
				free(m_data);
				m_data = nullptr;
			}
		}

		void reload()
		{
			clear();
			m_data = (A*)malloc(sizeof(A) * m_size);
			if (m_data)
				memset(m_data, 0, sizeof(A) * m_size);
		}

		A getElement(uint32_t id)
		{
			if (id < m_size)
				return m_data[id];

			return 0;
		}

		const A getElement(uint32_t id) const
		{
			if (id < m_size)
				return m_data[id];

			return 0;
		}

		void addElement(A a, uint32_t pos)
		{
			if (pos >= m_size)
			{
				size_t newSize = static_cast<size_t>(pos) + ITEMS_INCREMENT;
				m_data = static_cast<A*>(realloc(m_data, sizeof(A) * newSize));
				if (!m_data)
				{
					return;
				}

				memset(m_data + m_size, 0, sizeof(A) * (newSize - m_size));
				m_size = static_cast<uint32_t>(newSize);
			}

			m_data[pos] = a;
		}

		uint32_t size() { return m_size; }

	private:
		A* m_data;
		uint32_t m_size;
};

template <typename A> Array<A>::Array(uint32_t n)
{
	m_data = (A*)malloc(sizeof(A) * n);
	memset(m_data, 0, sizeof(A) * n);
	m_size = n;
}

struct RandomizationBlock
{
	int32_t fromRange, toRange, chance;
};

// Generic helpers for XML parsing assignments
template <typename T> bool setIntField(pugi::xml_node node, const char* attr, T& field)
{
	int32_t intValue;
	if (readXMLInteger(node, attr, intValue))
	{
		field = static_cast<T>(intValue);
		return true;
	}

	return false;
}

template <typename T> bool setBoolFlag(pugi::xml_node node, const char* attr, T& field)
{
	const pugi::xml_attribute attribute = node.attribute(attr);
	if (!attribute)
		return false;

	const std::string value = asLowerCaseString(attribute.value());
	if (value == "true")
	{
		field = true;
		return true;
	}

	if (value == "false")
	{
		field = false;
		return true;
	}

	int32_t intValue;
	if (readXMLInteger(node, attr, intValue))
	{
		field = (intValue != 0);
		return true;
	}

	return false;
}

template <typename T> bool setStatField(pugi::xml_node node, int32_t& intValue, T& base, T& rndMin, T& rndMax)
{
	if (readXMLInteger(node, "value", intValue))
		base = static_cast<T>(intValue);

	if (readXMLInteger(node, "random_min", intValue))
		rndMin = static_cast<T>(intValue);

	if (readXMLInteger(node, "random_max", intValue))
		rndMax = static_cast<T>(intValue);

	return true;
}

template <typename T> inline T clamp14(const T& v, const T& lo, const T& hi)
{
	return (v < lo ? lo : (v > hi ? hi : v));
}

using RandomizationMap = std::map<int16_t, RandomizationBlock>;
using IntegerMap = std::map<int32_t, int32_t>;

class Items
{
	public:
		Items() : m_randomizationChance(ITEMS_RANDOMIZATION), items(ITEMS_SIZE) {}
		virtual ~Items() { clear(); }

		bool reload(bool reloadDependencies = true);
		int32_t loadFromOtb(std::string);
		bool loadFromXml();
		void parseItemNode(pugi::xml_node itemNode, uint32_t id);

		void addItemType(ItemType* iType)
		{
			if (!iType)
				return;

			items.addElement(iType, iType->id);
		}

		ItemType& getItemType(int32_t id);
		const ItemType& getItemType(int32_t id) const;
		const ItemType& operator[](int32_t id) const { return getItemType(id); }

		int32_t getItemIdByName(const std::string& name, bool* ambiguous = nullptr);
		const ItemType& getItemIdByClientId(int32_t spriteId) const;

		uint16_t getRandomizedItem(uint16_t id);
		uint8_t getRandomizationChance() const { return m_randomizationChance; }
		const RandomizationBlock getRandomization(int16_t id) { return randomizationMap[id]; }

		uint32_t size() { return items.size(); }
		const IntegerMap getMoneyMap() const { return moneyMap; }
		const ItemType* getElement(uint32_t id) const { return items.getElement(id); }

		static uint32_t dwMajorVersion;
		static uint32_t dwMinorVersion;
		static uint32_t dwBuildNumber;

	private:
		uint8_t m_randomizationChance;
		void clear();
		void parseRandomizationBlock(int32_t id, int32_t fromId, int32_t toId, int32_t chance);

		// Helpers to modularize parseItemNode
		bool applyBasicInfo(ItemType& it, pugi::xml_node node, const std::string& key, const std::string& value);
		bool applyCombatStats(ItemType& it, pugi::xml_node node, const std::string& key, const std::string& value);
		bool applyWeaponData(ItemType& it, pugi::xml_node node, const std::string& key, const std::string& value);
		bool applyFlags(ItemType& it, pugi::xml_node node, const std::string& key, const std::string& value);
		bool applyTextData(ItemType& it, pugi::xml_node node, const std::string& key, const std::string& value);
		bool applySpecial(ItemType& it, pugi::xml_node node, const std::string& key, const std::string& value);
		bool applyEconomy(ItemType& it, pugi::xml_node node, const std::string& key, const std::string& value);
		bool applyDecayAndTransforms(ItemType& it, pugi::xml_node node, const std::string& key, const std::string& value);
		bool applyChargesAndDisplay(ItemType& it, pugi::xml_node node, const std::string& key, const std::string& value);
		bool applyAmmoAndAccuracy(ItemType& it, pugi::xml_node node, const std::string& key, const std::string& value);
		bool applyAbilitiesCore(ItemType& it, pugi::xml_node node, const std::string& key, const std::string& value);
		bool applySkillAndStatBonuses(ItemType& it, pugi::xml_node node, const std::string& key, const std::string& value);
		bool applyResistancesAndAbsorb(ItemType& it, pugi::xml_node node, const std::string& key, const std::string& value);
		bool applyReflects(ItemType& it, pugi::xml_node node, const std::string& key, const std::string& value);
		bool applyConditionSuppressions(ItemType& it, pugi::xml_node node, const std::string& key, const std::string& value);
		bool applyFieldDefinition(ItemType& it, pugi::xml_node node, const std::string& key, const std::string& value);
		bool applyElementalDamage(ItemType& it, pugi::xml_node node, const std::string& key, const std::string& value);
		bool applyBedAndSexTransforms(ItemType& it, pugi::xml_node node, const std::string& key, const std::string& value);
		bool applyMiscCompat(ItemType& it, pugi::xml_node node, const std::string& key, const std::string& value);
		bool applyVisualsAndRange(ItemType& it, pugi::xml_node node, const std::string& key, const std::string& value);
		static void normalizeAbilities(Abilities* ab);
		static bool applyCustomAttributes(ItemType& it, pugi::xml_node node, const std::string& key, const std::string& value);

		Array<ItemType*> items;
		RandomizationMap randomizationMap;
		IntegerMap moneyMap;
		IntegerMap reverseItemMap;
};

#endif // OTX_ITEMS_H
