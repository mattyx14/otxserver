/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0
 * https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Vocations: Handles vocation definitions, skill progression,
 * mana progression, combat multipliers, absorption, reflection,
 * promotions and XML configuration.
 */

#ifndef OTX_VOCATION_H
#define OTX_VOCATION_H

#include "otsystem.h"
#include "enums.h"
#include "const.h"

#include <cstdint>
#include <map>
#include <string>
#include "pugixml.hpp"

class Vocation
{
	public:
		Vocation() { reset(); }

		explicit Vocation(uint32_t vocationId) : id(vocationId) { reset(); }

		virtual ~Vocation() = default;

		void reset();

		uint32_t getId() const { return id; }

		void setId(int32_t value) { id = value; }

		uint16_t getClientId() const { return clientId; }

		void setClientId(uint16_t value) { clientId = value; }

		uint32_t getFromVocation() const { return fromVocation; }

		void setFromVocation(int32_t value) { fromVocation = value; }

		std::string getName() const { return name; }

		void setName(const std::string& value) { name = value; }

		std::string getDescription() const { return description; }

		void setDescription(const std::string& value) { description = value; }

		bool isProtected() const { return protectedVocation; }

		void setProtected(bool value) { protectedVocation = value; }

		bool isPremiumNeeded() const { return needPremium; }

		void setNeedPremium(bool value) { needPremium = value; }

		bool getDropLoot() const { return dropLoot; }

		void setDropLoot(bool value) { dropLoot = value; }

		bool getLossSkill() const { return skillLoss; }

		void setLossSkill(bool value) { skillLoss = value; }

		uint32_t getAttackSpeed() const { return attackSpeed; }

		void setAttackSpeed(uint32_t value) { attackSpeed = value; }

		uint32_t getBaseSpeed() const { return baseSpeed; }

		void setBaseSpeed(uint32_t value) { baseSpeed = value; }

		int32_t getLessLoss() const { return lessLoss; }

		void setLessLoss(int32_t value) { lessLoss = value; }

		int32_t getGainCap() const { return capGain; }

		void setGainCap(int32_t value) { capGain = value; }

		uint32_t getGain(gain_t type) const { return gain[type]; }

		void setGain(gain_t type, uint32_t value) { gain[type] = value; }

		uint32_t getGainTicks(gain_t type) const { return gainTicks[type]; }

		void setGainTicks(gain_t type, uint32_t value) { gainTicks[type] = value; }

		uint32_t getGainAmount(gain_t type) const { return gainAmount[type]; }

		void setGainAmount(gain_t type, uint32_t value) { gainAmount[type] = value; }

		float getMultiplier(multiplier_t type) const { return formulaMultipliers[type]; }

		void setMultiplier(multiplier_t type, float value) { formulaMultipliers[type] = value; }

		int16_t getAbsorb(CombatType_t combat) const { return absorb[combat]; }

		void increaseAbsorb(CombatType_t combat, int16_t value) { absorb[combat] += value; }

		int16_t getReflect(CombatType_t combat) const;

		void increaseReflect(Reflect_t type, CombatType_t combat, int16_t value) { reflect[type][combat] += value; }

		double getExperienceMultiplier() const { return skillMultipliers[SKILL__LEVEL]; }

		void setSkillMultiplier(skills_t skill, float value) { skillMultipliers[skill] = value; }

		void setSkillBase(skills_t skill, uint32_t value) { skillBase[skill] = value; }

		uint64_t getReqSkillTries(int32_t skill, int32_t level);

		uint64_t getReqMana(uint32_t magicLevel);

		bool tryGetReqSkillTries(int32_t skill, int32_t level, uint64_t& result);

		bool tryGetReqMana(uint32_t magicLevel, uint64_t& result);

	private:
		using cacheMap = std::map<uint32_t, uint64_t>;

		cacheMap cacheSkill[SKILL_LAST + 1];
		cacheMap cacheMana;

		bool protectedVocation;
		bool needPremium;
		bool dropLoot;
		bool skillLoss;

		uint16_t clientId;

		int32_t lessLoss;
		int32_t capGain;

		uint32_t id = 0;
		uint32_t fromVocation;
		uint32_t baseSpeed;
		uint32_t attackSpeed;

		std::string name;
		std::string description;

		int16_t absorb[COMBAT_LAST + 1];

		int16_t reflect[REFLECT_LAST + 1][COMBAT_LAST + 1];

		uint32_t gain[GAIN_LAST + 1];
		uint32_t gainTicks[GAIN_LAST + 1];
		uint32_t gainAmount[GAIN_LAST + 1];
		uint32_t skillBase[SKILL_LAST + 1];

		float skillMultipliers[SKILL__LAST + 1];
		float formulaMultipliers[MULTIPLIER_LAST + 1];
};

using VocationsMap = std::map<uint32_t, Vocation*>;

class Vocations
{
	public:
		~Vocations() { clear(); }

		static Vocations* getInstance()
		{
			static Vocations instance;
			return &instance;
		}

		bool reload();
		bool loadFromXml();
		bool parseVocationNode(pugi::xml_node node);

		Vocation* getVocation(uint32_t vocationId);
		bool hasVocation(uint32_t vocationId) const { return vocationsMap.find(vocationId) != vocationsMap.end(); }

		int32_t getVocationId(const std::string& name);
		int32_t getPromotedVocation(uint32_t vocationId);

		VocationsMap::iterator getFirstVocation() { return vocationsMap.begin(); }

		VocationsMap::iterator getLastVocation() { return vocationsMap.end(); }

	private:
		Vocations() = default;

		Vocations(const Vocations&) = delete;
		Vocations& operator=(const Vocations&) = delete;

		void clear();

		static Vocation defVoc;
		VocationsMap vocationsMap;
};

#endif // OTX_VOCATION_H
