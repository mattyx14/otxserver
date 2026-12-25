/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Condition system: status effects, serialization, damage over time.
 */

#ifndef OTX_CONDITION_H
#define OTX_CONDITION_H
#include "otsystem.h"

#include "const.h"
#include "enums.h"

#include "fileloader.h"

class Creature;
class Player;
class PropStream;

enum ConditionType_t
{
	CONDITION_NONE = 0,
	CONDITION_POISON = 1 << 0,
	CONDITION_FIRE = 1 << 1,
	CONDITION_ENERGY = 1 << 2,
	CONDITION_BLEEDING = 1 << 3,
	CONDITION_HASTE = 1 << 4,
	CONDITION_PARALYZE = 1 << 5,
	CONDITION_OUTFIT = 1 << 6,
	CONDITION_INVISIBLE = 1 << 7,
	CONDITION_LIGHT = 1 << 8,
	CONDITION_MANASHIELD = 1 << 9,
	CONDITION_INFIGHT = 1 << 10,
	CONDITION_DRUNK = 1 << 11,
	CONDITION_EXHAUST = 1 << 12,
	CONDITION_REGENERATION = 1 << 13,
	CONDITION_SOUL = 1 << 14,
	CONDITION_DROWN = 1 << 15,
	CONDITION_MUTED = 1 << 16,
	CONDITION_ATTRIBUTES = 1 << 17,
	CONDITION_FREEZING = 1 << 18,
	CONDITION_DAZZLED = 1 << 19,
	CONDITION_CURSED = 1 << 20,
	CONDITION_PACIFIED = 1 << 21,
	CONDITION_GAMEMASTER = 1 << 22,
	CONDITION_HUNTING = 1 << 23,
	CONDITION_SPELLCOOLDOWN = 1 << 24,
	CONDITION_LOGINPROTECTION = 1 << 25,
	CONDITION_FREEZE = 1 << 26,
	CONDITION_LAST = 1 << 27
};

inline Icons_t getConditionIcon(ConditionType_t type) noexcept
{
	switch (type)
	{
		case CONDITION_FIRE:
			return ICON_BURN;
		case CONDITION_ENERGY:
			return ICON_ENERGY;
		case CONDITION_POISON:
			return ICON_POISON;
		case CONDITION_FREEZING:
			return ICON_FREEZING;
		case CONDITION_DAZZLED:
			return ICON_DAZZLED;
		case CONDITION_CURSED:
			return ICON_CURSED;
		case CONDITION_DROWN:
			return ICON_DROWNING;
		case CONDITION_BLEEDING:
			return ICON_BLEED;
		case CONDITION_HASTE:
			return ICON_HASTE;
		case CONDITION_PARALYZE:
			return ICON_PARALYZE;
		case CONDITION_INFIGHT:
			return ICON_SWORDS;
		case CONDITION_DRUNK:
			return ICON_DRUNK;
		case CONDITION_MANASHIELD:
			return ICON_MANASHIELD;
		default:
			return ICON_NONE;
	}
}

inline CombatType_t conditionToCombatType(ConditionType_t type) noexcept
{
	switch (type)
	{
		case CONDITION_FIRE:
			return COMBAT_FIREDAMAGE;
		case CONDITION_ENERGY:
			return COMBAT_ENERGYDAMAGE;
		case CONDITION_POISON:
			return COMBAT_EARTHDAMAGE;
		case CONDITION_FREEZING:
			return COMBAT_ICEDAMAGE;
		case CONDITION_DAZZLED:
			return COMBAT_HOLYDAMAGE;
		case CONDITION_CURSED:
			return COMBAT_DEATHDAMAGE;
		case CONDITION_DROWN:
			return COMBAT_DROWNDAMAGE;
		case CONDITION_BLEEDING:
			return COMBAT_PHYSICALDAMAGE;
		default:
			return COMBAT_NONE;
	}
}

inline ConditionType_t combatToConditionType(CombatType_t type) noexcept
{
	switch (type)
	{
		case COMBAT_FIREDAMAGE:
			return CONDITION_FIRE;
		case COMBAT_ENERGYDAMAGE:
			return CONDITION_ENERGY;
		case COMBAT_EARTHDAMAGE:
			return CONDITION_POISON;
		case COMBAT_ICEDAMAGE:
			return CONDITION_FREEZING;
		case COMBAT_HOLYDAMAGE:
			return CONDITION_DAZZLED;
		case COMBAT_DEATHDAMAGE:
			return CONDITION_CURSED;
		case COMBAT_DROWNDAMAGE:
			return CONDITION_DROWN;
		case COMBAT_PHYSICALDAMAGE:
			return CONDITION_BLEEDING;
		default:
			return CONDITION_NONE;
	}
}

inline bool isDamageCondition(ConditionType_t type) noexcept
{
	switch (type)
	{
		case CONDITION_FIRE:
		case CONDITION_ENERGY:
		case CONDITION_POISON:
		case CONDITION_FREEZING:
		case CONDITION_DAZZLED:
		case CONDITION_CURSED:
		case CONDITION_DROWN:
		case CONDITION_BLEEDING:
			return true;
		default:
			return false;
	}
}

inline bool isBuffCondition(ConditionType_t type) noexcept
{
	switch (type)
	{
		case CONDITION_HASTE:
		case CONDITION_REGENERATION:
		case CONDITION_SOUL:
		case CONDITION_MANASHIELD:
		case CONDITION_ATTRIBUTES:
		case CONDITION_LIGHT:
		case CONDITION_OUTFIT:
			return true;
		default:
			return false;
	}
}

enum ConditionEnd_t
{
	CONDITIONEND_CLEANUP,
	CONDITIONEND_DEATH,
	CONDITIONEND_TICKS,
	CONDITIONEND_ABORT
};

enum ConditionAttr_t
{
	CONDITIONATTR_TYPE = 1,
	CONDITIONATTR_ID = 2,
	CONDITIONATTR_TICKS = 3,
	CONDITIONATTR_HEALTHTICKS = 4,
	CONDITIONATTR_HEALTHGAIN = 5,
	CONDITIONATTR_MANATICKS = 6,
	CONDITIONATTR_MANAGAIN = 7,
	CONDITIONATTR_DELAYED = 8,
	CONDITIONATTR_OWNER = 9,
	CONDITIONATTR_INTERVALDATA = 10,
	CONDITIONATTR_SPEEDDELTA = 11,
	CONDITIONATTR_FORMULA_MINA = 12,
	CONDITIONATTR_FORMULA_MINB = 13,
	CONDITIONATTR_FORMULA_MAXA = 14,
	CONDITIONATTR_FORMULA_MAXB = 15,
	CONDITIONATTR_LIGHTCOLOR = 16,
	CONDITIONATTR_LIGHTLEVEL = 17,
	CONDITIONATTR_LIGHTTICKS = 18,
	CONDITIONATTR_LIGHTINTERVAL = 19,
	CONDITIONATTR_SOULTICKS = 20,
	CONDITIONATTR_SOULGAIN = 21,
	CONDITIONATTR_SKILLS = 22,
	CONDITIONATTR_STATS = 23,
	CONDITIONATTR_OUTFIT = 24,
	CONDITIONATTR_PERIODDAMAGE = 25,
	CONDITIONATTR_BUFF = 26,
	CONDITIONATTR_SUBID = 27,
	CONDITIONATTR_FIELD = 28,

	CONDITIONATTR_END = 254
};

struct IntervalInfo
{
	int32_t timeLeft, value, interval;
};

class Condition
{
	public:
		Condition(ConditionId_t _id, ConditionType_t _type, int32_t _ticks, bool _buff, uint32_t _subId);
		virtual ~Condition() {}

		virtual bool startCondition(Creature* creature);
		virtual bool executeCondition(Creature* creature, int32_t interval);
		virtual void endCondition(Creature*, ConditionEnd_t) {}
		virtual void addCondition(Creature*, const Condition*) {}

		virtual Icons_t getIcons() const;
		ConditionId_t getId() const { return id; }
		uint32_t getSubId() const { return subId; }

		virtual Condition* clone() const { return nullptr; }

		ConditionType_t getType() const { return conditionType; }
		int64_t getEndTime() const { return ticks == -1 ? 0 : endTime; }
		int32_t getTicks() const { return ticks; }
		void setTicks(int32_t newTicks);

		static Condition* createCondition(ConditionId_t _id, ConditionType_t _type, int32_t ticks, int32_t param = 0, bool _buff = false,
			uint32_t _subId = 0);
		static Condition* createCondition(PropStream& propStream);

		virtual bool setParam(ConditionParam_t param, int32_t value);

		bool unserialize(PropStream& propStream);
		virtual bool serialize(PropWriteStream& propWriteStream);
		virtual bool unserializeProp(ConditionAttr_t attr, PropStream& propStream);

		bool isPersistent() const { return (ticks > 0 && (id == CONDITIONID_DEFAULT || id == CONDITIONID_COMBAT)); }

	protected:
		virtual bool updateCondition(const Condition* addCondition);

		ConditionId_t id;
		uint32_t subId;

		int32_t ticks;
		int64_t endTime;

		ConditionType_t conditionType;
		bool buff;
};

class ConditionGeneric : public Condition
{
	public:
		ConditionGeneric(ConditionId_t _id, ConditionType_t _type, int32_t _ticks, bool _buff, uint32_t _subId);
		virtual ~ConditionGeneric() {}

		virtual void addCondition(Creature* creature, const Condition* condition);

		virtual Icons_t getIcons() const;

		virtual Condition* clone() const { return new ConditionGeneric(*this); }
};

class ConditionManaShield : public ConditionGeneric
{
	public:
		ConditionManaShield(ConditionId_t _id, ConditionType_t _type, int32_t _ticks, bool _buff, uint32_t _subId);
		virtual ~ConditionManaShield() {}

		virtual Icons_t getIcons() const;

		virtual Condition* clone() const { return new ConditionManaShield(*this); }
};

class ConditionAttributes : public ConditionGeneric
{
	public:
		ConditionAttributes(ConditionId_t _id, ConditionType_t _type, int32_t _ticks, bool _buff, uint32_t _subId);
		virtual ~ConditionAttributes() {}

		virtual bool startCondition(Creature* creature);
		virtual bool executeCondition(Creature* creature, int32_t interval);
		virtual void endCondition(Creature* creature, ConditionEnd_t reason);
		virtual void addCondition(Creature* creature, const Condition* condition);

		virtual Condition* clone() const { return new ConditionAttributes(*this); }

		virtual bool setParam(ConditionParam_t param, int32_t value);

		//serialization
		virtual bool serialize(PropWriteStream& propWriteStream);
		virtual bool unserializeProp(ConditionAttr_t attr, PropStream& propStream);

	protected:
		int32_t skills[SKILL_LAST + 1], stats[STAT_LAST + 1], skillsPercent[SKILL_LAST + 1], statsPercent[STAT_LAST + 1], currentSkill,
			currentStat;

		void updatePercentSkills(Player* player);
		void updatePercentStats(Player* player);
		void updateSkills(Player* player);
		void updateStats(Player* player);
};

class ConditionRegeneration : public ConditionGeneric
{
	public:
		ConditionRegeneration(ConditionId_t _id, ConditionType_t _type, int32_t _ticks, bool _buff, uint32_t _subId);
		virtual ~ConditionRegeneration() {}

		virtual void addCondition(Creature* creature, const Condition* addCondition);
		virtual bool executeCondition(Creature* creature, int32_t interval);

		virtual ConditionRegeneration* clone() const { return new ConditionRegeneration(*this); }

		virtual bool setParam(ConditionParam_t param, int32_t value);

		virtual bool serialize(PropWriteStream& propWriteStream);
		virtual bool unserializeProp(ConditionAttr_t attr, PropStream& propStream);

	protected:
		uint32_t internalHealthTicks, internalManaTicks, healthTicks, manaTicks, healthGain, manaGain;
};

class ConditionSoul : public ConditionGeneric
{
	public:
		ConditionSoul(ConditionId_t _id, ConditionType_t _type, int32_t _ticks, bool _buff, uint32_t _subId);
		virtual ~ConditionSoul() {}

		virtual void addCondition(Creature* creature, const Condition* addCondition);
		virtual bool executeCondition(Creature* creature, int32_t interval);

		virtual ConditionSoul* clone() const { return new ConditionSoul(*this); }

		virtual bool setParam(ConditionParam_t param, int32_t value);

		virtual bool serialize(PropWriteStream& propWriteStream);
		virtual bool unserializeProp(ConditionAttr_t attr, PropStream& propStream);

	protected:
		uint32_t internalSoulTicks, soulTicks, soulGain;
};

class ConditionDamage : public Condition
{
	public:
		ConditionDamage(ConditionId_t _id, ConditionType_t _type, bool _buff, uint32_t _subId);
		virtual ~ConditionDamage() {}

		static void generateDamageList(int32_t amount, int32_t start, std::list<int32_t>& list);

		virtual bool startCondition(Creature* creature);
		virtual bool executeCondition(Creature* creature, int32_t interval);
		virtual void addCondition(Creature* creature, const Condition* condition);

		virtual Icons_t getIcons() const;

		virtual ConditionDamage* clone() const { return new ConditionDamage(*this); }

		virtual bool setParam(ConditionParam_t param, int32_t value);

		int32_t getTotalDamage() const;
		bool doForceUpdate() const { return forceUpdate; }
		bool addDamage(int32_t rounds, int32_t time, int32_t value);

		virtual bool serialize(PropWriteStream& propWriteStream);
		virtual bool unserializeProp(ConditionAttr_t attr, PropStream& propStream);

	protected:
		using Condition::updateCondition;
		bool updateCondition(const ConditionDamage* addCondition);

		bool init();
		bool getNextDamage(int32_t& damage);
		bool doDamage(Creature* creature, int32_t damage);

		bool delayed, forceUpdate, field;
		int32_t maxDamage, minDamage, startDamage, periodDamage, periodDamageTick, tickInterval;
		uint32_t owner;

		typedef std::list<IntervalInfo> DamageList;
		DamageList damageList;
};

class ConditionOutfit : public Condition
{
	public:
		ConditionOutfit(ConditionId_t _id, ConditionType_t _type, int32_t _ticks, bool _buff, uint32_t _subId);
		virtual ~ConditionOutfit() {}

		virtual bool startCondition(Creature* creature);
		virtual void endCondition(Creature* creature, ConditionEnd_t reason);
		virtual void addCondition(Creature* creature, const Condition* condition);

		virtual ConditionOutfit* clone() const { return new ConditionOutfit(*this); }

		void addOutfit(Outfit_t _outfit) { outfits.push_back(_outfit); }
		void setOutfits(std::vector<Outfit_t> _outfits) { outfits = _outfits; }

		virtual bool serialize(PropWriteStream& propWriteStream);
		virtual bool unserializeProp(ConditionAttr_t attr, PropStream& propStream);

	protected:
		void changeOutfit(Creature* creature, int32_t index = -1);
		std::vector<Outfit_t> outfits;
};

class ConditionSpeed : public ConditionOutfit
{
	public:
		ConditionSpeed(ConditionId_t _id, ConditionType_t _type, int32_t _ticks, bool _buff, uint32_t _subId, int32_t changeSpeed);
		virtual ~ConditionSpeed() {}

		virtual bool startCondition(Creature* creature);
		virtual void endCondition(Creature* creature, ConditionEnd_t reason);
		virtual void addCondition(Creature* creature, const Condition* condition);

		virtual Icons_t getIcons() const;

		virtual ConditionSpeed* clone() const { return new ConditionSpeed(*this); }

		virtual bool setParam(ConditionParam_t param, int32_t value);

		void setFormulaVars(float _mina, float _minb, float _maxa, float _maxb);

		virtual bool serialize(PropWriteStream& propWriteStream);
		virtual bool unserializeProp(ConditionAttr_t attr, PropStream& propStream);

	protected:
		void getFormulaValues(int32_t var, int32_t& min, int32_t& max) const;

		int32_t speedDelta;
		float mina, minb, maxa, maxb;
};

class ConditionLight : public Condition
{
	public:
		ConditionLight(ConditionId_t _id, ConditionType_t _type, int32_t _ticks, bool _buff, uint32_t _subId, int32_t lightLevel,
			int32_t lightColor);
		virtual ~ConditionLight() {}

		virtual bool startCondition(Creature* creature);
		virtual bool executeCondition(Creature* creature, int32_t interval);
		virtual void endCondition(Creature* creature, ConditionEnd_t reason);
		virtual void addCondition(Creature* creature, const Condition* addCondition);

		virtual ConditionLight* clone() const { return new ConditionLight(*this); }

		virtual bool setParam(ConditionParam_t param, int32_t value);

		virtual bool serialize(PropWriteStream& propWriteStream);
		virtual bool unserializeProp(ConditionAttr_t attr, PropStream& propStream);

	protected:
		LightInfo lightInfo;
		uint32_t internalLightTicks, lightChangeInterval;
};

#endif // OTX_CONDITION_H
