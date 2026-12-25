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

#include "otpch.h"
#include "vocation.h"

#include "tools.h"

#include "pugixml.hpp"

namespace
{
struct CombatAttribute
{
	const char* name;
	const char* alias;
	CombatType_t combatType;
};

const std::array<CombatType_t, 4> elementCombatTypes = {{COMBAT_ENERGYDAMAGE, COMBAT_FIREDAMAGE, COMBAT_EARTHDAMAGE, COMBAT_ICEDAMAGE}};

const std::array<CombatType_t, 6> magicCombatTypes = {
	{COMBAT_ENERGYDAMAGE, COMBAT_FIREDAMAGE, COMBAT_EARTHDAMAGE, COMBAT_ICEDAMAGE, COMBAT_HOLYDAMAGE, COMBAT_DEATHDAMAGE}};

const std::array<CombatAttribute, 12> percentAttributes = {{
	{"percentEnergy", nullptr, COMBAT_ENERGYDAMAGE},
	{"percentFire", nullptr, COMBAT_FIREDAMAGE},
	{"percentPoison", "percentEarth", COMBAT_EARTHDAMAGE},
	{"percentIce", nullptr, COMBAT_ICEDAMAGE},
	{"percentHoly", nullptr, COMBAT_HOLYDAMAGE},
	{"percentDeath", nullptr, COMBAT_DEATHDAMAGE},
	{"percentLifeDrain", nullptr, COMBAT_LIFEDRAIN},
	{"percentManaDrain", nullptr, COMBAT_MANADRAIN},
	{"percentDrown", nullptr, COMBAT_DROWNDAMAGE},
	{"percentPhysical", nullptr, COMBAT_PHYSICALDAMAGE},
	{"percentHealing", nullptr, COMBAT_HEALING},
	{"percentUndefined", nullptr, COMBAT_UNDEFINEDDAMAGE}
}};

const std::array<CombatAttribute, 12> chanceAttributes = {{
	{"chanceEnergy", nullptr, COMBAT_ENERGYDAMAGE},
	{"chanceFire", nullptr, COMBAT_FIREDAMAGE},
	{"chancePoison", "chanceEarth", COMBAT_EARTHDAMAGE},
	{"chanceIce", nullptr, COMBAT_ICEDAMAGE},
	{"chanceHoly", nullptr, COMBAT_HOLYDAMAGE},
	{"chanceDeath", nullptr, COMBAT_DEATHDAMAGE},
	{"chanceLifeDrain", nullptr, COMBAT_LIFEDRAIN},
	{"chanceManaDrain", nullptr, COMBAT_MANADRAIN},
	{"chanceDrown", nullptr, COMBAT_DROWNDAMAGE},
	{"chancePhysical", nullptr, COMBAT_PHYSICALDAMAGE},
	{"chanceHealing", nullptr, COMBAT_HEALING},
	{"chanceUndefined", nullptr, COMBAT_UNDEFINEDDAMAGE}
}};

template <typename Callback> void applyToAllCombatTypes(int32_t value, Callback&& callback)
{
	for (uint32_t combat = COMBAT_FIRST + 1; combat <= COMBAT_LAST; combat <<= 1)
	{
		callback(static_cast<CombatType_t>(combat), value);

		if (combat == COMBAT_LAST)
			break;
	}
}

template <std::size_t Size, typename Callback>
void applyToCombatTypes(const std::array<CombatType_t, Size>& combatTypes, int32_t value, Callback&& callback)
{
	for (const CombatType_t combatType : combatTypes)
		callback(combatType, value);
}

template <std::size_t Size, typename Callback>
void applyCombatAttributes(pugi::xml_node node, const std::array<CombatAttribute, Size>& attributes, Callback&& callback)
{
	int32_t value = 0;

	for (const CombatAttribute& attribute : attributes)
	{
		const bool found = readXMLInteger(node, attribute.name, value) || (attribute.alias && readXMLInteger(node, attribute.alias, value));

		if (found)
			callback(attribute.combatType, value);
	}
}
}

Vocation Vocations::defVoc{};

void Vocations::clear()
{
	for (auto& vocation : vocationsMap)
		delete vocation.second;

	vocationsMap.clear();
}

bool Vocations::reload()
{
	Vocations temporaryVocations;

	if (!temporaryVocations.loadFromXml())
		return false;

	vocationsMap.swap(temporaryVocations.vocationsMap);
	return true;
}

bool Vocations::parseVocationNode(pugi::xml_node node)
{
	if (!node || !node.name())
		return false;

	if (std::strcmp(node.name(), "vocation") != 0)
	{
		return false;
	}

	std::string stringValue;
	int32_t intValue = 0;
	float floatValue = 0.0f;

	if (!readXMLInteger(node, "id", intValue) || intValue < 0)
	{
		std::clog << "[Error - Vocations::parseVocationNode] "
			<< "Invalid or missing vocation id." << std::endl;

		return false;
	}

	std::unique_ptr<Vocation> vocation(new Vocation(static_cast<uint32_t>(intValue)));

	const auto readIntegerAlias = [](pugi::xml_node attributeNode, const char* primary, const char* alias, int32_t& value) -> bool
	{
		return readXMLInteger(attributeNode, primary, value) || (alias && readXMLInteger(attributeNode, alias, value));
	};

	const auto readFloatAlias = [](pugi::xml_node attributeNode, const char* primary, const char* alias, float& value) -> bool
	{
		return readXMLFloat(attributeNode, primary, value) || (alias && readXMLFloat(attributeNode, alias, value));
	};

	const auto readStringAlias = [](pugi::xml_node attributeNode, const char* primary, const char* alias, std::string& value) -> bool
	{
		return readXMLString(attributeNode, primary, value) || (alias && readXMLString(attributeNode, alias, value));
	};

	if (readXMLString(node, "name", stringValue))
		vocation->setName(stringValue);

	if (readXMLInteger(node, "clientId", intValue))
		vocation->setClientId(intValue);

	if (readXMLString(node, "description", stringValue))
		vocation->setDescription(stringValue);

	if (readXMLString(node, "needpremium", stringValue))
		vocation->setNeedPremium(booleanString(stringValue));

	if (readIntegerAlias(node, "gaincap", "gaincapacity", intValue))
	{
		vocation->setGainCap(intValue);
	}

	if (readIntegerAlias(node, "gainhp", "gainhealth", intValue))
	{
		vocation->setGain(GAIN_HEALTH, intValue);
	}

	if (readXMLInteger(node, "gainmana", intValue))
		vocation->setGain(GAIN_MANA, intValue);

	if (readIntegerAlias(node, "gainhpticks", "gainhealthticks", intValue))
	{
		vocation->setGainTicks(GAIN_HEALTH, intValue);
	}

	if (readIntegerAlias(node, "gainhpamount", "gainhealthamount", intValue))
	{
		vocation->setGainAmount(GAIN_HEALTH, intValue);
	}

	if (readXMLInteger(node, "gainmanaticks", intValue))
		vocation->setGainTicks(GAIN_MANA, intValue);

	if (readXMLInteger(node, "gainmanaamount", intValue))
		vocation->setGainAmount(GAIN_MANA, intValue);

	if (readXMLFloat(node, "manamultiplier", floatValue))
	{
		if (floatValue >= 1.0f)
		{
			vocation->setMultiplier(MULTIPLIER_MANA, floatValue);
		}
		else
		{
			std::clog << "[Error - Vocations::parseVocationNode] "
				<< "Mana multiplier must be equal or greater than 1." << std::endl;
		}
	}

	if (readXMLInteger(node, "attackspeed", intValue))
		vocation->setAttackSpeed(intValue);

	if (readXMLInteger(node, "basespeed", intValue))
		vocation->setBaseSpeed(intValue);

	if (readXMLInteger(node, "soulmax", intValue))
		vocation->setGain(GAIN_SOUL, intValue);

	if (readXMLInteger(node, "gainsoulamount", intValue))
		vocation->setGainAmount(GAIN_SOUL, intValue);

	if (readXMLInteger(node, "gainsoulticks", intValue))
		vocation->setGainTicks(GAIN_SOUL, intValue);

	if (readXMLString(node, "protected", stringValue))
		vocation->setProtected(booleanString(stringValue));

	if (readIntegerAlias(node, "fromvoc", "fromvocation", intValue))
	{
		vocation->setFromVocation(intValue);
	}

	if (readXMLInteger(node, "lessloss", intValue))
		vocation->setLessLoss(intValue);

	if (readStringAlias(node, "droploot", "lootdrop", stringValue))
	{
		vocation->setDropLoot(booleanString(stringValue));
	}

	if (readStringAlias(node, "skillloss", "lossskill", stringValue))
	{
		vocation->setLossSkill(booleanString(stringValue));
	}

	struct CombatAttribute
	{
		const char* primary;
		const char* alias;
		CombatType_t combatType;
	};

	const std::array<CombatType_t, 4> elementTypes = {{COMBAT_ENERGYDAMAGE, COMBAT_FIREDAMAGE, COMBAT_EARTHDAMAGE, COMBAT_ICEDAMAGE}};

	const std::array<CombatType_t, 6> magicTypes = {
		{COMBAT_ENERGYDAMAGE, COMBAT_FIREDAMAGE, COMBAT_EARTHDAMAGE, COMBAT_ICEDAMAGE, COMBAT_HOLYDAMAGE, COMBAT_DEATHDAMAGE}};

	const std::array<CombatAttribute, 12> percentAttributesConfig = {{
		{"percentEnergy", nullptr, COMBAT_ENERGYDAMAGE},
		{"percentFire", nullptr, COMBAT_FIREDAMAGE},
		{"percentPoison", "percentEarth", COMBAT_EARTHDAMAGE},
		{"percentIce", nullptr, COMBAT_ICEDAMAGE},
		{"percentHoly", nullptr, COMBAT_HOLYDAMAGE},
		{"percentDeath", nullptr, COMBAT_DEATHDAMAGE},
		{"percentLifeDrain", nullptr, COMBAT_LIFEDRAIN},
		{"percentManaDrain", nullptr, COMBAT_MANADRAIN},
		{"percentDrown", nullptr, COMBAT_DROWNDAMAGE},
		{"percentPhysical", nullptr, COMBAT_PHYSICALDAMAGE},
		{"percentHealing", nullptr, COMBAT_HEALING},
		{"percentUndefined", nullptr, COMBAT_UNDEFINEDDAMAGE}
	}};

	const std::array<CombatAttribute, 12> chanceAttributesConfig = {{
		{"chanceEnergy", nullptr, COMBAT_ENERGYDAMAGE},
		{"chanceFire", nullptr, COMBAT_FIREDAMAGE},
		{"chancePoison", "chanceEarth", COMBAT_EARTHDAMAGE},
		{"chanceIce", nullptr, COMBAT_ICEDAMAGE},
		{"chanceHoly", nullptr, COMBAT_HOLYDAMAGE},
		{"chanceDeath", nullptr, COMBAT_DEATHDAMAGE},
		{"chanceLifeDrain", nullptr, COMBAT_LIFEDRAIN},
		{"chanceManaDrain", nullptr, COMBAT_MANADRAIN},
		{"chanceDrown", nullptr, COMBAT_DROWNDAMAGE},
		{"chancePhysical", nullptr, COMBAT_PHYSICALDAMAGE},
		{"chanceHealing", nullptr, COMBAT_HEALING},
		{"chanceUndefined", nullptr, COMBAT_UNDEFINEDDAMAGE}
	}};

	const auto applyAll = [](int32_t value, const auto& callback)
	{
		for (uint32_t combat = COMBAT_FIRST + 1; combat <= COMBAT_LAST; combat <<= 1)
		{
			callback(static_cast<CombatType_t>(combat), value);

			if (combat == COMBAT_LAST)
				break;
		}
	};

	const auto applyGroup = [](const auto& combatTypes, int32_t value, const auto& callback)
	{
		for (const CombatType_t combatType : combatTypes)
			callback(combatType, value);
	};

	const auto applyAttributes = [&readIntegerAlias](pugi::xml_node attributeNode, const auto& attributes, const auto& callback)
	{
		for (const CombatAttribute& attribute : attributes)
		{
			int32_t attributeValue = 0;

			if (readIntegerAlias(attributeNode, attribute.primary, attribute.alias, attributeValue))
			{
				callback(attribute.combatType, attributeValue);
			}
		}
	};

	for (pugi::xml_node configNode = node.first_child(); configNode; configNode = configNode.next_sibling())
	{
		if (!std::strcmp(configNode.name(), "skill"))
		{
			struct SkillAttribute
			{
				const char* multiplier;
				const char* multiplierAlias;
				const char* base;
				const char* baseAlias;
				skills_t skill;
			};

			const std::array<SkillAttribute, 7> skills = {{
				{"fist", nullptr, "fistBase", nullptr, SKILL_FIST},
				{"club", nullptr, "clubBase", nullptr, SKILL_CLUB},
				{"axe", nullptr, "axeBase", nullptr, SKILL_AXE},
				{"sword", nullptr, "swordBase", nullptr, SKILL_SWORD},
				{"distance", "dist", "distanceBase", "distBase", SKILL_DIST},
				{"shielding", "shield", "shieldingBase", "shieldBase", SKILL_SHIELD},
				{"fishing", "fish", "fishingBase", "fishBase", SKILL_FISH}
			}};

			for (const SkillAttribute& skillAttribute : skills)
			{
				if (readFloatAlias(configNode, skillAttribute.multiplier, skillAttribute.multiplierAlias, floatValue))
				{
					vocation->setSkillMultiplier(skillAttribute.skill, floatValue);
				}

				if (readIntegerAlias(configNode, skillAttribute.base, skillAttribute.baseAlias, intValue))
				{
					vocation->setSkillBase(skillAttribute.skill, intValue);
				}
			}

			if (readFloatAlias(configNode, "experience", "exp", floatValue))
			{
				vocation->setSkillMultiplier(SKILL__LEVEL, floatValue);
			}

			if (readXMLInteger(configNode, "id", intValue))
			{
				const skills_t skill = static_cast<skills_t>(intValue);

				if (skill < SKILL_FIRST || skill >= SKILL__LAST)
				{
					std::clog << "[Error - Vocations::parseVocationNode] "
						<< "No valid skill id (" << intValue << ")." << std::endl;

					continue;
				}

				if (readXMLInteger(configNode, "base", intValue))
					vocation->setSkillBase(skill, intValue);

				if (readXMLFloat(configNode, "multiplier", floatValue))
				{
					vocation->setSkillMultiplier(skill, floatValue);
				}
			}
		}
		else if (!std::strcmp(configNode.name(), "formula"))
		{
			struct FormulaAttribute
			{
				const char* primary;
				const char* alias;
				multiplier_t multiplier;
			};

			const std::array<FormulaAttribute, 7> formulas = {{
				{"meleeDamage", nullptr, MULTIPLIER_MELEE},
				{"distDamage", "distanceDamage", MULTIPLIER_DISTANCE},
				{"wandDamage", "rodDamage", MULTIPLIER_WAND},
				{"magDamage", "magicDamage", MULTIPLIER_MAGIC},
				{"magHealingDamage", "magicHealingDamage", MULTIPLIER_HEALING},
				{"defense", nullptr, MULTIPLIER_DEFENSE},
				{"magDefense", "magicDefense", MULTIPLIER_MAGICDEFENSE}
			}};

			for (const FormulaAttribute& formula : formulas)
			{
				if (readFloatAlias(configNode, formula.primary, formula.alias, floatValue))
				{
					vocation->setMultiplier(formula.multiplier, floatValue);
				}
			}

			if (readXMLFloat(configNode, "armor", floatValue))
			{
				vocation->setMultiplier(MULTIPLIER_ARMOR, floatValue);
			}
		}
		else if (!std::strcmp(configNode.name(), "absorb"))
		{
			const auto applyAbsorb = [vocation = vocation.get()](CombatType_t combatType, int32_t value)
			{
				vocation->increaseAbsorb(combatType, static_cast<int16_t>(value));
			};

			if (readXMLInteger(configNode, "percentAll", intValue))
				applyAll(intValue, applyAbsorb);

			if (readXMLInteger(configNode, "percentElements", intValue))
			{
				applyGroup(elementTypes, intValue, applyAbsorb);
			}

			if (readXMLInteger(configNode, "percentMagic", intValue))
			{
				applyGroup(magicTypes, intValue, applyAbsorb);
			}

			applyAttributes(configNode, percentAttributesConfig, applyAbsorb);
		}
		else if (!std::strcmp(configNode.name(), "reflect"))
		{
			const auto applyPercent = [vocation = vocation.get()](CombatType_t combatType, int32_t value)
			{
				vocation->increaseReflect(REFLECT_PERCENT, combatType, static_cast<int16_t>(value));
			};

			const auto applyChance = [vocation = vocation.get()](CombatType_t combatType, int32_t value)
			{
				vocation->increaseReflect(REFLECT_CHANCE, combatType, static_cast<int16_t>(value));
			};

			if (readXMLInteger(configNode, "percentAll", intValue))
				applyAll(intValue, applyPercent);

			if (readXMLInteger(configNode, "percentElements", intValue))
				applyGroup(elementTypes, intValue, applyPercent);

			if (readXMLInteger(configNode, "percentMagic", intValue))
				applyGroup(magicTypes, intValue, applyPercent);

			applyAttributes(configNode, percentAttributesConfig, applyPercent);

			if (readXMLInteger(configNode, "chanceAll", intValue))
				applyAll(intValue, applyChance);

			if (readXMLInteger(configNode, "chanceElements", intValue))
				applyGroup(elementTypes, intValue, applyChance);

			if (readXMLInteger(configNode, "chanceMagic", intValue))
				applyGroup(magicTypes, intValue, applyChance);

			applyAttributes(configNode, chanceAttributesConfig, applyChance);
		}
	}

	const uint32_t vocationId = vocation->getId();
	auto existing = vocationsMap.find(vocationId);

	if (existing != vocationsMap.end())
	{
		delete existing->second;
		existing->second = vocation.release();
	}
	else
	{
		vocationsMap.emplace(vocationId, vocation.release());
	}

	return true;
}

bool Vocations::loadFromXml()
{
	const std::string filePath = getFilePath(FILE_TYPE_XML, "vocations.xml");

	pugi::xml_document doc;

	pugi::xml_parse_result result = doc.load_file(filePath.c_str());

	if (!result)
	{
		std::clog << "[Warning - Vocations::loadFromXml] "
			<< "Cannot load vocations file." << std::endl
			<< getLastXMLError() << std::endl;

		return false;
	}

	pugi::xml_node root = doc.child("vocations");

	if (!root)
	{
		std::clog << "[Error - Vocations::loadFromXml] "
			<< "Malformed vocations file." << std::endl;

		return false;
	}

	bool loaded = false;

	for (pugi::xml_node vocationNode = root.child("vocation"); vocationNode; vocationNode = vocationNode.next_sibling("vocation"))
	{
		if (parseVocationNode(vocationNode))
			loaded = true;
	}

	if (!loaded)
	{
		std::clog << "[Error - Vocations::loadFromXml] "
			<< "No valid vocations were loaded." << std::endl;

		return false;
	}

	return true;
}

Vocation* Vocations::getVocation(uint32_t vocationId)
{
	const auto it = vocationsMap.find(vocationId);

	if (it != vocationsMap.end())
		return it->second;

	return &Vocations::defVoc;
}

int32_t Vocations::getVocationId(const std::string& name)
{
	for (const auto& vocation : vocationsMap)
	{
		if (iequals(vocation.second->getName(), name))
			return static_cast<int32_t>(vocation.first);
	}

	return -1;
}

int32_t Vocations::getPromotedVocation(uint32_t vocationId)
{
	for (const auto& vocation : vocationsMap)
	{
		if (vocation.second->getFromVocation() == vocationId && vocation.first != vocationId)
		{
			return static_cast<int32_t>(vocation.first);
		}
	}

	return -1;
}

void Vocation::reset()
{
	std::memset(absorb, 0, sizeof(absorb));

	std::memset(reflect[REFLECT_PERCENT], 0, sizeof(reflect[REFLECT_PERCENT]));

	std::memset(reflect[REFLECT_CHANCE], 0, sizeof(reflect[REFLECT_CHANCE]));

	needPremium = false;

	protectedVocation = false;
	dropLoot = true;
	skillLoss = true;

	lessLoss = 0;
	fromVocation = 0;
	clientId = 0;

	gain[GAIN_SOUL] = 100;
	gainTicks[GAIN_SOUL] = 120;

	baseSpeed = 220;
	attackSpeed = 1500;

	name = {};
	description = {};

	gainAmount[GAIN_HEALTH] = 1;
	gainAmount[GAIN_MANA] = 1;
	gainAmount[GAIN_SOUL] = 1;

	gain[GAIN_HEALTH] = 5;
	gain[GAIN_MANA] = 5;
	capGain = 5;

	gainTicks[GAIN_HEALTH] = 6;
	gainTicks[GAIN_MANA] = 6;

	skillBase[SKILL_SHIELD] = 100;
	skillBase[SKILL_DIST] = 30;
	skillBase[SKILL_FISH] = 20;

	for (int32_t skill = SKILL_FIST; skill < SKILL_DIST; ++skill)
	{
		skillBase[skill] = 50;
	}

	skillMultipliers[SKILL_FIST] = 1.5f;
	skillMultipliers[SKILL_FISH] = 1.1f;
	skillMultipliers[SKILL__LEVEL] = 1.0f;

	for (int32_t skill = SKILL_CLUB; skill < SKILL_FISH; ++skill)
	{
		skillMultipliers[skill] = 2.0f;
	}

	formulaMultipliers[MULTIPLIER_MANA] = 4.0f;

	for (int32_t multiplier = MULTIPLIER_FIRST; multiplier < MULTIPLIER_LAST; ++multiplier)
	{
		formulaMultipliers[multiplier] = 1.0f;
	}
}

int16_t Vocation::getReflect(CombatType_t combat) const
{
	if (reflect[REFLECT_CHANCE][combat] >= random_range(1, 100))
	{
		return reflect[REFLECT_PERCENT][combat];
	}

	return 0;
}

bool Vocation::tryGetReqSkillTries(int32_t skill, int32_t level, uint64_t& result)
{
	if (skill < SKILL_FIRST || skill > SKILL_LAST || level < 0)
		return false;

	if (level > 10)
	{
		const double value = skillBase[skill] * std::pow(skillMultipliers[skill], level - 11);
		if (!std::isfinite(value) || value < 0 || value >= std::ldexp(1.0, 64))
			return false;
	}
	result = getReqSkillTries(skill, level);
	return true;
}

bool Vocation::tryGetReqMana(uint32_t magicLevel, uint64_t& result)
{
	if (magicLevel > 1)
	{
		const double value = 1600 * std::pow(formulaMultipliers[MULTIPLIER_MANA], static_cast<float>(magicLevel - 1));
		if (!std::isfinite(value) || value < 0 || value >= std::ldexp(1.0, 64))
			return false;
	}
	result = getReqMana(magicLevel);
	return true;
}

uint64_t Vocation::getReqSkillTries(int32_t skill, int32_t level)
{
	if (skill < SKILL_FIRST || skill > SKILL_LAST)
		return 0;

	if (level <= 10)
		return 0;

	cacheMap& skillMap = cacheSkill[skill];

	const auto it = skillMap.find(level);

	if (it != skillMap.end())
		return it->second;

	const auto requiredTries = static_cast<uint64_t>(skillBase[skill] * std::pow(skillMultipliers[skill], level - 11));

	skillMap[level] = requiredTries;
	return requiredTries;
}

uint64_t Vocation::getReqMana(uint32_t magicLevel)
{
	if (magicLevel <= 1)
		return 0;

	const auto it = cacheMana.find(magicLevel);

	if (it != cacheMana.end())
		return it->second;

	const auto requiredMana =
		static_cast<uint64_t>(1600 * std::pow(formulaMultipliers[MULTIPLIER_MANA], static_cast<float>(magicLevel - 1)));

	cacheMana[magicLevel] = requiredMana;
	return requiredMana;
}
