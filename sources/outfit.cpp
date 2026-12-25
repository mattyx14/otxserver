/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Outfits system: Handles outfit definitions, loading, and management.
 * Responsible for parsing outfit data, mapping lookTypes, genders,
 * addon requirements, and applying outfit-based bonuses and effects.
 */

#include "otpch.h"

#include "outfit.h"
#include "tools.h"
#include "player.h"
#include "condition.h"
#include "game.h"
#include "configmanager.h"

extern Game g_game;
extern ConfigManager g_config;

namespace
{
uint64_t luaAddonKey(uint32_t lookType, uint16_t addons, uint32_t vocationId)
{
	return (static_cast<uint64_t>(lookType) << 32) | (static_cast<uint64_t>(addons) << 16) | vocationId;
}
}

#define OUTFIT_ERR(x) std::clog << "[Outfits::Error] " << x << std::endl
#define OUTFIT_WARN(x) std::clog << "[Outfits::Warning] " << x << std::endl

inline int32_t percentDelta(int32_t base, int32_t percent)
{
	return static_cast<int32_t>(base * ((percent - 100) * 0.01f));
}

inline void applyOutfitConditions(Player* player, const Outfit& outfit)
{
	if (outfit.speed)
		g_game.changeSpeed(player, outfit.speed);

	if (outfit.conditionSuppressions)
	{
		player->setOutfitConditionSuppressions(outfit.conditionSuppressions, false);
		player->sendIcons();
	}
}

inline void removeOutfitConditions(Player* player, const Outfit& outfit)
{
	if (outfit.speed)
		g_game.changeSpeed(player, -outfit.speed);

	if (outfit.conditionSuppressions)
	{
		player->setOutfitConditionSuppressions(outfit.conditionSuppressions, true);
		player->sendIcons();
	}
}

void parseReflectNode(pugi::xml_node node, Outfit& outfit)
{
	int32_t intValue;

	auto addPercent = [&](CombatType_t type, int32_t value)
	{
		outfit.reflect[REFLECT_PERCENT][type] += value;
	};

	auto addChance = [&](CombatType_t type, int32_t value)
	{
		outfit.reflect[REFLECT_CHANCE][type] += value;
	};

	// PERCENT ALL
	if (readXMLInteger(node, "percentAll", intValue))
	{
		for (uint32_t type = (COMBAT_FIRST + 1); type <= COMBAT_LAST; type <<= 1)
			addPercent(static_cast<CombatType_t>(type), intValue);
	}

	// PERCENT ELEMENTS
	if (readXMLInteger(node, "percentElements", intValue))
	{
		addPercent(COMBAT_ENERGYDAMAGE, intValue);
		addPercent(COMBAT_FIREDAMAGE, intValue);
		addPercent(COMBAT_EARTHDAMAGE, intValue);
		addPercent(COMBAT_ICEDAMAGE, intValue);
	}

	// PERCENT MAGIC
	if (readXMLInteger(node, "percentMagic", intValue))
	{
		addPercent(COMBAT_ENERGYDAMAGE, intValue);
		addPercent(COMBAT_FIREDAMAGE, intValue);
		addPercent(COMBAT_EARTHDAMAGE, intValue);
		addPercent(COMBAT_ICEDAMAGE, intValue);
		addPercent(COMBAT_HOLYDAMAGE, intValue);
		addPercent(COMBAT_DEATHDAMAGE, intValue);
	}

	// INDIVIDUAL PERCENT TAGS
	if (readXMLInteger(node, "percentEnergy", intValue))
		addPercent(COMBAT_ENERGYDAMAGE, intValue);
	if (readXMLInteger(node, "percentFire", intValue))
		addPercent(COMBAT_FIREDAMAGE, intValue);
	if (readXMLInteger(node, "percentPoison", intValue) || readXMLInteger(node, "percentEarth", intValue))
		addPercent(COMBAT_EARTHDAMAGE, intValue);
	if (readXMLInteger(node, "percentIce", intValue))
		addPercent(COMBAT_ICEDAMAGE, intValue);
	if (readXMLInteger(node, "percentHoly", intValue))
		addPercent(COMBAT_HOLYDAMAGE, intValue);
	if (readXMLInteger(node, "percentDeath", intValue))
		addPercent(COMBAT_DEATHDAMAGE, intValue);
	if (readXMLInteger(node, "percentLifeDrain", intValue))
		addPercent(COMBAT_LIFEDRAIN, intValue);
	if (readXMLInteger(node, "percentManaDrain", intValue))
		addPercent(COMBAT_MANADRAIN, intValue);
	if (readXMLInteger(node, "percentDrown", intValue))
		addPercent(COMBAT_DROWNDAMAGE, intValue);
	if (readXMLInteger(node, "percentPhysical", intValue))
		addPercent(COMBAT_PHYSICALDAMAGE, intValue);
	if (readXMLInteger(node, "percentHealing", intValue))
		addPercent(COMBAT_HEALING, intValue);
	if (readXMLInteger(node, "percentUndefined", intValue))
		addPercent(COMBAT_UNDEFINEDDAMAGE, intValue);

	// CHANCE ALL
	if (readXMLInteger(node, "chanceAll", intValue))
	{
		for (uint32_t type = (COMBAT_FIRST + 1); type <= COMBAT_LAST; type <<= 1)
			addChance(static_cast<CombatType_t>(type), intValue);
	}

	// CHANCE ELEMENTS
	if (readXMLInteger(node, "chanceElements", intValue))
	{
		addChance(COMBAT_ENERGYDAMAGE, intValue);
		addChance(COMBAT_FIREDAMAGE, intValue);
		addChance(COMBAT_EARTHDAMAGE, intValue);
		addChance(COMBAT_ICEDAMAGE, intValue);
	}

	// CHANCE MAGIC
	if (readXMLInteger(node, "chanceMagic", intValue))
	{
		addChance(COMBAT_ENERGYDAMAGE, intValue);
		addChance(COMBAT_FIREDAMAGE, intValue);
		addChance(COMBAT_EARTHDAMAGE, intValue);
		addChance(COMBAT_ICEDAMAGE, intValue);
		addChance(COMBAT_HOLYDAMAGE, intValue);
		addChance(COMBAT_DEATHDAMAGE, intValue);
	}

	// INDIVIDUAL CHANCE TAGS
	if (readXMLInteger(node, "chanceEnergy", intValue))
		addChance(COMBAT_ENERGYDAMAGE, intValue);
	if (readXMLInteger(node, "chanceFire", intValue))
		addChance(COMBAT_FIREDAMAGE, intValue);
	if (readXMLInteger(node, "chancePoison", intValue) || readXMLInteger(node, "chanceEarth", intValue))
		addChance(COMBAT_EARTHDAMAGE, intValue);
	if (readXMLInteger(node, "chanceIce", intValue))
		addChance(COMBAT_ICEDAMAGE, intValue);
	if (readXMLInteger(node, "chanceHoly", intValue))
		addChance(COMBAT_HOLYDAMAGE, intValue);
	if (readXMLInteger(node, "chanceDeath", intValue))
		addChance(COMBAT_DEATHDAMAGE, intValue);
	if (readXMLInteger(node, "chanceLifeDrain", intValue))
		addChance(COMBAT_LIFEDRAIN, intValue);
	if (readXMLInteger(node, "chanceManaDrain", intValue))
		addChance(COMBAT_MANADRAIN, intValue);
	if (readXMLInteger(node, "chanceDrown", intValue))
		addChance(COMBAT_DROWNDAMAGE, intValue);
	if (readXMLInteger(node, "chancePhysical", intValue))
		addChance(COMBAT_PHYSICALDAMAGE, intValue);
	if (readXMLInteger(node, "chanceHealing", intValue))
		addChance(COMBAT_HEALING, intValue);
	if (readXMLInteger(node, "chanceUndefined", intValue))
		addChance(COMBAT_UNDEFINEDDAMAGE, intValue);
}

void parseAbsorbNode(pugi::xml_node node, Outfit& outfit)
{
	int32_t intValue;

	auto addAbsorb = [&](CombatType_t type, int32_t value)
	{
		outfit.absorb[type] += value;
	};

	// ABSORB ALL
	if (readXMLInteger(node, "all", intValue))
	{
		for (uint32_t type = (COMBAT_FIRST + 1); type <= COMBAT_LAST; type <<= 1)
			addAbsorb(static_cast<CombatType_t>(type), intValue);
	}

	// ABSORB ELEMENTS
	if (readXMLInteger(node, "elements", intValue))
	{
		addAbsorb(COMBAT_ENERGYDAMAGE, intValue);
		addAbsorb(COMBAT_FIREDAMAGE, intValue);
		addAbsorb(COMBAT_EARTHDAMAGE, intValue);
		addAbsorb(COMBAT_ICEDAMAGE, intValue);
	}

	// ABSORB MAGIC
	if (readXMLInteger(node, "magic", intValue))
	{
		addAbsorb(COMBAT_ENERGYDAMAGE, intValue);
		addAbsorb(COMBAT_FIREDAMAGE, intValue);
		addAbsorb(COMBAT_EARTHDAMAGE, intValue);
		addAbsorb(COMBAT_ICEDAMAGE, intValue);
		addAbsorb(COMBAT_HOLYDAMAGE, intValue);
		addAbsorb(COMBAT_DEATHDAMAGE, intValue);
	}

	// INDIVIDUAL ABSORB TAGS
	if (readXMLInteger(node, "energy", intValue))
		addAbsorb(COMBAT_ENERGYDAMAGE, intValue);
	if (readXMLInteger(node, "fire", intValue))
		addAbsorb(COMBAT_FIREDAMAGE, intValue);
	if (readXMLInteger(node, "poison", intValue) || readXMLInteger(node, "earth", intValue))
		addAbsorb(COMBAT_EARTHDAMAGE, intValue);
	if (readXMLInteger(node, "ice", intValue))
		addAbsorb(COMBAT_ICEDAMAGE, intValue);
	if (readXMLInteger(node, "holy", intValue))
		addAbsorb(COMBAT_HOLYDAMAGE, intValue);
	if (readXMLInteger(node, "death", intValue))
		addAbsorb(COMBAT_DEATHDAMAGE, intValue);
	if (readXMLInteger(node, "lifedrain", intValue))
		addAbsorb(COMBAT_LIFEDRAIN, intValue);
	if (readXMLInteger(node, "manadrain", intValue))
		addAbsorb(COMBAT_MANADRAIN, intValue);
	if (readXMLInteger(node, "drown", intValue))
		addAbsorb(COMBAT_DROWNDAMAGE, intValue);
	if (readXMLInteger(node, "physical", intValue))
		addAbsorb(COMBAT_PHYSICALDAMAGE, intValue);
	if (readXMLInteger(node, "healing", intValue))
		addAbsorb(COMBAT_HEALING, intValue);
	if (readXMLInteger(node, "undefined", intValue))
		addAbsorb(COMBAT_UNDEFINEDDAMAGE, intValue);
}

void parseSkillsNode(pugi::xml_node node, Outfit& outfit)
{
	int32_t intValue;

	auto addSkill = [&](skills_t skill, int32_t value)
	{
		outfit.skills[skill] += value;
	};

	auto addSkillPercent = [&](skills_t skill, int32_t value)
	{
		outfit.skillsPercent[skill] += value;
	};

	// SKILL ALL
	if (readXMLInteger(node, "all", intValue))
	{
		for (uint32_t s = SKILL_FIRST; s <= SKILL_LAST; ++s)
			addSkill(static_cast<skills_t>(s), intValue);
	}

	// SKILL PERCENT ALL
	if (readXMLInteger(node, "percentAll", intValue))
	{
		for (uint32_t s = SKILL_FIRST; s <= SKILL_LAST; ++s)
			addSkillPercent(static_cast<skills_t>(s), intValue);
	}

	// INDIVIDUAL SKILLS
	if (readXMLInteger(node, "fist", intValue))
		addSkill(SKILL_FIST, intValue);
	if (readXMLInteger(node, "club", intValue))
		addSkill(SKILL_CLUB, intValue);
	if (readXMLInteger(node, "sword", intValue))
		addSkill(SKILL_SWORD, intValue);
	if (readXMLInteger(node, "axe", intValue))
		addSkill(SKILL_AXE, intValue);
	if (readXMLInteger(node, "distance", intValue))
		addSkill(SKILL_DIST, intValue);
	if (readXMLInteger(node, "shield", intValue))
		addSkill(SKILL_SHIELD, intValue);
	if (readXMLInteger(node, "fishing", intValue))
		addSkill(SKILL_FISH, intValue);

	// INDIVIDUAL SKILL PERCENT
	if (readXMLInteger(node, "percentFist", intValue))
		addSkillPercent(SKILL_FIST, intValue);
	if (readXMLInteger(node, "percentClub", intValue))
		addSkillPercent(SKILL_CLUB, intValue);
	if (readXMLInteger(node, "percentSword", intValue))
		addSkillPercent(SKILL_SWORD, intValue);
	if (readXMLInteger(node, "percentAxe", intValue))
		addSkillPercent(SKILL_AXE, intValue);
	if (readXMLInteger(node, "percentDistance", intValue))
		addSkillPercent(SKILL_DIST, intValue);
	if (readXMLInteger(node, "percentShield", intValue))
		addSkillPercent(SKILL_SHIELD, intValue);
	if (readXMLInteger(node, "percentFishing", intValue))
		addSkillPercent(SKILL_FISH, intValue);
}

void parseSuppressNode(pugi::xml_node node, Outfit& outfit)
{
	int32_t intValue;

	auto addSuppress = [&](ConditionType_t type)
	{
		outfit.conditionSuppressions |= type;
	};

	if (readXMLInteger(node, "poison", intValue) && intValue)
		addSuppress(CONDITION_POISON);
	if (readXMLInteger(node, "fire", intValue) && intValue)
		addSuppress(CONDITION_FIRE);
	if (readXMLInteger(node, "energy", intValue) && intValue)
		addSuppress(CONDITION_ENERGY);
	if (readXMLInteger(node, "drown", intValue) && intValue)
		addSuppress(CONDITION_DROWN);
	if (readXMLInteger(node, "freeze", intValue) && intValue)
		addSuppress(CONDITION_FREEZE);
	if (readXMLInteger(node, "drunk", intValue) && intValue)
		addSuppress(CONDITION_DRUNK);
	if (readXMLInteger(node, "regeneration", intValue) && intValue)
		addSuppress(CONDITION_REGENERATION);
	if (readXMLInteger(node, "paralyze", intValue) && intValue)
		addSuppress(CONDITION_PARALYZE);
}

bool Outfits::parseOutfitNode(pugi::xml_node p)
{
	if (!p || std::strcmp(reinterpret_cast<const char*>(p.name()), "outfit") != 0)
		return false;

	int32_t intValue;
	std::string strValue;

	Outfit newOutfit;

	if (!readXMLInteger(p, "id", intValue))
	{
		OUTFIT_ERR("Missing outfit id, skipping");
		return false;
	}

	newOutfit.outfitId = intValue;

	if (readXMLString(p, "default", strValue))
		newOutfit.isDefault = booleanString(strValue);
	if (readXMLString(p, "unlocked", strValue))
	{
		newOutfit.unlocked = booleanString(strValue);
		newOutfit.isDefault = newOutfit.unlocked;
	}
	if (readXMLString(p, "enabled", strValue))
		newOutfit.enabled = booleanString(strValue);
	if (readXMLString(p, "from", strValue))
		newOutfit.source = strValue;

	if (!readXMLString(p, "name", strValue))
	{
		std::stringstream ss;
		ss << "Outfit #" << newOutfit.outfitId;
		ss >> newOutfit.name;
	}
	else
	{
		newOutfit.name = strValue;
	}

	bool override = false;
	if (readXMLString(p, "override", strValue) && booleanString(strValue))
		override = true;

	if (readXMLInteger(p, "access", intValue))
		newOutfit.accessLevel = intValue;

	if (readXMLString(p, "group", strValue) || readXMLString(p, "groups", strValue))
	{
		newOutfit.groups.clear();
		if (!parseIntegerVec(strValue, newOutfit.groups))
			OUTFIT_WARN("Invalid group(s) for outfit id " << newOutfit.outfitId);
	}

	if (readXMLString(p, "quest", strValue))
	{
		newOutfit.storageId = strValue;
		newOutfit.storageValue = "1";
	}
	else
	{
		if (readXMLString(p, "storageId", strValue))
			newOutfit.storageId = strValue;
		if (readXMLString(p, "storageValue", strValue))
			newOutfit.storageValue = strValue;
	}

	if (readXMLString(p, "premium", strValue))
		newOutfit.isPremium = booleanString(strValue);

	for (auto listNode = p.first_child(); listNode; listNode = listNode.next_sibling())
	{
		if (!listNode.name() || !listNode.first_attribute())
			continue;

		if (std::strcmp(reinterpret_cast<const char*>(listNode.name()), "list") != 0)
			continue;

		Outfit outfit = newOutfit;

		if (!readXMLInteger(listNode, "looktype", intValue) && !readXMLInteger(listNode, "lookType", intValue))
		{
			OUTFIT_ERR("Missing looktype for outfit id " << outfit.outfitId);
			continue;
		}

		outfit.lookType = intValue;

		if (!readXMLString(listNode, "gender", strValue) && !readXMLString(listNode, "type", strValue) &&
			!readXMLString(listNode, "sex", strValue))
		{
			OUTFIT_ERR("Missing gender(s) for outfit id " << outfit.outfitId);
			continue;
		}

		IntegerVec genders;
		if (!parseIntegerVec(strValue, genders))
		{
			OUTFIT_ERR("Invalid gender(s) for outfit id " << outfit.outfitId);
			continue;
		}

		if (readXMLInteger(listNode, "addons", intValue))
			outfit.addons = intValue;

		if (readXMLString(listNode, "name", strValue))
			outfit.name = strValue;

		if (readXMLString(listNode, "unlocked", strValue))
		{
			outfit.unlocked = booleanString(strValue);
			outfit.isDefault = outfit.unlocked;
		}
		if (readXMLString(listNode, "enabled", strValue))
			outfit.enabled = booleanString(strValue);
		if (readXMLString(listNode, "from", strValue))
			outfit.source = strValue;

		if (readXMLString(listNode, "quest", strValue))
		{
			outfit.storageId = strValue;
			outfit.storageValue = "1";
		}
		else
		{
			if (readXMLString(listNode, "storageId", strValue))
				outfit.storageId = strValue;
			if (readXMLString(listNode, "storageValue", strValue))
				outfit.storageValue = strValue;
		}

		if (readXMLString(listNode, "premium", strValue))
			outfit.isPremium = booleanString(strValue);

		if (readXMLString(listNode, "requirement", strValue))
		{
			const auto tmp = asLowerCaseString(strValue);
			if (tmp == "none")
				outfit.requirement = REQUIREMENT_NONE;
			else if (tmp == "first")
				outfit.requirement = REQUIREMENT_FIRST;
			else if (tmp == "second")
				outfit.requirement = REQUIREMENT_SECOND;
			else if (tmp == "any")
				outfit.requirement = REQUIREMENT_ANY;
			else if (tmp != "both")
				OUTFIT_WARN("Unknown requirement tag, using default (both)");
		}

		if (readXMLInteger(listNode, "healthGain", intValue))
		{
			outfit.healthGain = intValue;
			outfit.regeneration = true;
		}

		if (readXMLInteger(listNode, "healthTicks", intValue))
		{
			outfit.healthTicks = intValue;
			outfit.regeneration = true;
		}

		if (readXMLInteger(listNode, "manaGain", intValue))
		{
			outfit.manaGain = intValue;
			outfit.regeneration = true;
		}

		if (readXMLInteger(listNode, "manaTicks", intValue))
		{
			outfit.manaTicks = intValue;
			outfit.regeneration = true;
		}

		if (readXMLInteger(listNode, "speed", intValue))
			outfit.speed = intValue;

		if (readXMLInteger(listNode, "attackspeed", intValue) || readXMLInteger(listNode, "attackSpeed", intValue))
			outfit.attackSpeed = intValue;

		for (auto configNode = listNode.first_child(); configNode; configNode = configNode.next_sibling())
		{
			if (!configNode.name() || !configNode.first_attribute())
				continue;

			const std::string tagName = reinterpret_cast<const char*>(configNode.name());

			if (tagName == "reflect")
			{
				parseReflectNode(configNode, outfit);
			}
			else if (tagName == "absorb")
			{
				parseAbsorbNode(configNode, outfit);
			}
			else if (tagName == "skills")
			{
				parseSkillsNode(configNode, outfit);
			}
			else if (tagName == "suppress")
			{
				parseSuppressNode(configNode, outfit);
			}
		}

		bool add = false;

		for (const auto gender : genders)
		{
			auto& mapRef = outfitsMap[gender];
			auto it = mapRef.find(outfit.outfitId);

			if (it != mapRef.end())
			{
				if (override)
				{
					it->second = outfit;
					add = true;
				}
				else
				{
					OUTFIT_WARN("Duplicated outfit for gender " << gender);
				}
			}
			else
			{
				mapRef[outfit.outfitId] = outfit;
				add = true;
			}
		}

		if (add)
		{
			allOutfits.push_back(outfit);
			lookTypeToId[outfit.lookType] = outfit.outfitId;
		}
	}

	return true;
}

void Outfits::swapLuaAddonRegistry(LuaAddonRegistry& registry)
{
	luaAddonAttributes.swap(registry.attributes);
	luaAllowedVocations.swap(registry.allowedVocations);
}

bool Outfits::reload()
{
	Outfits reloaded;
	if (!reloaded.loadFromXml())
		return false;

	std::vector<Player*> activeOutfits;
	for (auto& entry : Player::autoList)
	{
		Player* player = entry.second;
		if (!player->hasOutfitAttributes())
			continue;

		if (!player->removeOutfitAttributes())
		{
			for (Player* previous : activeOutfits)
				previous->applyOutfitAttributes();
			return false;
		}
		activeOutfits.push_back(player);
	}

	allOutfits.swap(reloaded.allOutfits);
	outfitsMap.swap(reloaded.outfitsMap);
	lookTypeToId.swap(reloaded.lookTypeToId);
	for (auto& entry : Player::autoList)
		entry.second->applyOutfitAttributes();
	return true;
}

bool Outfits::hasLuaAddonAttributes(uint32_t lookType, uint16_t addons, uint32_t vocationId)
{
	const auto* instance = getInstance();
	return instance->getLuaAddonAttributes(lookType, addons, vocationId) != nullptr;
}

bool Outfits::loadFromXml()
{
	const auto path = getFilePath(FILE_TYPE_XML, "outfits.xml");
	pugi::xml_document doc;
	pugi::xml_parse_result parseResult = doc.load_file(path.c_str());
	if (!parseResult)
	{
		OUTFIT_WARN("Cannot load outfits file, using defaults.");
		std::clog << parseResult.description() << std::endl;
		return false;
	}

	pugi::xml_node root = doc.child("outfits");
	if (!root)
	{
		OUTFIT_ERR("Malformed outfits file.");
		return false;
	}

	allOutfits.reserve(64);

	for (pugi::xml_node p = root.first_child(); p; p = p.next_sibling())
		parseOutfitNode(p);

	return true;
}

uint32_t Outfits::getOutfitId(uint32_t lookType) noexcept
{
	const auto it = lookTypeToId.find(lookType);
	return (it != lookTypeToId.end()) ? it->second : 0;
}

bool Outfits::getOutfit(uint32_t lookType, Outfit& outfit) noexcept
{
	for (const auto& it : allOutfits)
	{
		if (it.lookType == lookType)
		{
			outfit = it;
			return true;
		}
	}

	return false;
}

bool Outfits::getOutfit(uint32_t outfitId, uint16_t sex, Outfit& outfit) noexcept
{
	const auto mapIt = outfitsMap.find(sex);
	if (mapIt == outfitsMap.end())
		return false;

	const auto& map = mapIt->second;
	const auto it = map.find(outfitId);
	if (it == map.end())
		return false;

	outfit = it->second;
	return true;
}

int16_t Outfits::getOutfitAbsorb(uint32_t lookType, uint16_t sex, uint16_t addons, uint32_t vocationId, CombatType_t combat) noexcept
{
	if (g_config.getOutfitAttributesMode() == OutfitAttributesMode::None)
		return 0;
	const auto* luaAttributes = getLuaAddonAttributes(lookType, addons, vocationId);
	if (luaAttributes)
	{
		if (!luaAttributes->absorb[combat])
			return 0;

		const int16_t chance = luaAttributes->absorbChance[combat];
		if (chance >= random_range(1, 100))
			return luaAttributes->absorb[combat];

		return 0;
	}
	if (g_config.getOutfitAttributesMode() == OutfitAttributesMode::Lua)
		return 0;

	uint32_t id = getOutfitId(lookType);
	if (!id)
		return 0;

	const auto mapIt = outfitsMap.find(sex);
	if (mapIt == outfitsMap.end())
		return 0;

	const auto& map = mapIt->second;
	const auto it = map.find(id);
	if (it == map.end())
		return 0;

	return it->second.absorb[combat];
}

int16_t Outfits::getOutfitReflect(uint32_t lookType, uint16_t sex, uint16_t addons, uint32_t vocationId, CombatType_t combat) noexcept
{
	if (g_config.getOutfitAttributesMode() == OutfitAttributesMode::None)
		return 0;
	const auto* luaAttributes = getLuaAddonAttributes(lookType, addons, vocationId);
	if (luaAttributes)
	{
		if (luaAttributes->reflect[REFLECT_PERCENT][combat] && luaAttributes->reflect[REFLECT_CHANCE][combat] >= random_range(1, 100))
			return luaAttributes->reflect[REFLECT_PERCENT][combat];

		return 0;
	}
	if (g_config.getOutfitAttributesMode() == OutfitAttributesMode::Lua)
		return 0;

	uint32_t id = getOutfitId(lookType);
	if (!id)
		return 0;

	const auto mapIt = outfitsMap.find(sex);
	if (mapIt == outfitsMap.end())
		return 0;

	const auto& map = mapIt->second;
	const auto it = map.find(id);
	if (it == map.end())
		return 0;

	const Outfit& outfit = it->second;

	if (outfit.reflect[REFLECT_PERCENT][combat] && outfit.reflect[REFLECT_CHANCE][combat] >= random_range(1, 100))
		return outfit.reflect[REFLECT_PERCENT][combat];

	return 0;
}

int16_t Outfits::getOutfitSuppressChance(uint32_t lookType, uint16_t addons, uint32_t vocationId, uint32_t condition) noexcept
{
	const auto* luaAttributes = getLuaAddonAttributes(lookType, addons, vocationId);
	if (!luaAttributes || !luaAttributes->conditionSuppressions || !condition ||
		!(luaAttributes->conditionSuppressions & static_cast<uint32_t>(condition)))
		return -1;

	uint32_t bit = 0;
	uint32_t value = condition;
	while (value > 1)
	{
		value >>= 1;
		++bit;
	}

	if (bit >= 32)
		return -1;

	return luaAttributes->conditionSuppressionChance[bit];
}

const Outfit* Outfits::getOutfitByLookType(uint16_t sex, uint16_t lookType) noexcept
{
	uint32_t id = getOutfitId(lookType);
	if (!id)
		return nullptr;

	const auto mapIt = outfitsMap.find(sex);
	if (mapIt == outfitsMap.end())
		return nullptr;

	const auto& map = mapIt->second;
	const auto it = map.find(id);
	if (it == map.end())
		return nullptr;

	return &it->second;
}

bool Outfits::addAttributes(uint32_t playerId, uint32_t outfitId, uint16_t sex, uint16_t addons)
{
	const OutfitAttributesMode mode = g_config.getOutfitAttributesMode();
	if (mode == OutfitAttributesMode::None)
		return false;
	Player* player = g_game.getPlayerByID(playerId);
	if (!player || player->isRemoved())
		return false;

	const auto mapIt = outfitsMap.find(sex);
	if (mapIt == outfitsMap.end())
		return false;

	const auto& map = mapIt->second;
	const auto it = map.find(outfitId);
	if (it == map.end())
		return false;

	const Outfit& outfit = it->second;
	if (mode == OutfitAttributesMode::Lua)
	{
		if (!isLuaVocationAllowed(outfit.lookType, player->getVocation()->getId()) && player->getAccess() < 3)
		{
			if (addons)
				player->sendTextMessage(MSG_STATUS_SMALL, "You can wear this outfit and its addons, but their attributes do not apply to your vocation.");
			return false;
		}
		return applyLuaAddonAttributes(player, outfit.lookType, addons);
	}

	if (outfit.requirement != static_cast<AddonRequirement_t>(addons) && !(outfit.requirement == REQUIREMENT_ANY && addons))
		return false;

	applyOutfitConditions(player, outfit);

	if (outfit.regeneration)
	{
		auto* condition = Condition::createCondition(CONDITIONID_OUTFIT, CONDITION_REGENERATION, -1, 0);

		if (outfit.healthGain)
			condition->setParam(CONDITIONPARAM_HEALTHGAIN, outfit.healthGain);
		if (outfit.healthTicks)
			condition->setParam(CONDITIONPARAM_HEALTHTICKS, outfit.healthTicks);
		if (outfit.manaGain)
			condition->setParam(CONDITIONPARAM_MANAGAIN, outfit.manaGain);
		if (outfit.manaTicks)
			condition->setParam(CONDITIONPARAM_MANATICKS, outfit.manaTicks);

		player->addCondition(condition);
	}

	bool needUpdateSkills = false;
	for (uint32_t i = SKILL_FIRST; i <= SKILL_LAST; ++i)
	{
		if (outfit.skills[i])
		{
			needUpdateSkills = true;
			player->setVarSkill(static_cast<skills_t>(i), outfit.skills[i]);
		}

		if (outfit.skillsPercent[i])
		{
			needUpdateSkills = true;
			const auto base = player->getSkill(static_cast<skills_t>(i), SKILL_LEVEL);
			const auto bonus = percentDelta(base, outfit.skillsPercent[i]);
			player->setOutfitSkillPercentBonus(static_cast<skills_t>(i), bonus);
			player->setVarSkill(static_cast<skills_t>(i), bonus);
		}
	}

	if (needUpdateSkills)
		player->sendSkills();

	return true;
}

bool Outfits::removeAttributes(uint32_t playerId, uint32_t outfitId, uint16_t sex, uint16_t addons)
{
	const OutfitAttributesMode mode = g_config.getOutfitAttributesMode();
	if (mode == OutfitAttributesMode::None)
		return false;
	Player* player = g_game.getPlayerByID(playerId);
	if (!player || player->isRemoved())
		return false;

	const auto mapIt = outfitsMap.find(sex);
	if (mapIt == outfitsMap.end())
		return false;

	const auto& map = mapIt->second;
	const auto it = map.find(outfitId);
	if (it == map.end())
		return false;

	const Outfit& outfit = it->second;
	if (mode == OutfitAttributesMode::Lua)
		return removeLuaAddonAttributes(player, outfit.lookType, addons);

	removeOutfitConditions(player, outfit);

	if (outfit.regeneration)
		player->removeCondition(CONDITION_REGENERATION, CONDITIONID_OUTFIT);

	bool needUpdateSkills = false;
	for (uint32_t i = SKILL_FIRST; i <= SKILL_LAST; ++i)
	{
		if (outfit.skills[i])
		{
			needUpdateSkills = true;
			player->setVarSkill(static_cast<skills_t>(i), -outfit.skills[i]);
		}

		if (outfit.skillsPercent[i])
		{
			needUpdateSkills = true;
			const skills_t skill = static_cast<skills_t>(i);
			player->setVarSkill(skill, -player->getOutfitSkillPercentBonus(skill));
			player->setOutfitSkillPercentBonus(skill, 0);
		}
	}

	if (needUpdateSkills)
		player->sendSkills();

	return true;
}

bool Outfits::registerLuaAddonAttributes(uint32_t lookType, uint16_t addons, uint32_t vocationId, const LuaAddonAttributes& attributes)
{
	if (!lookType || addons > 3)
		return false;

	Outfits* instance = getInstance();
	instance->luaAddonAttributes[luaAddonKey(lookType, addons, vocationId)] = attributes;
	if (vocationId != 0)
	{
		auto& allowedVocations = instance->luaAllowedVocations[lookType];
		if (std::find(allowedVocations.begin(), allowedVocations.end(), vocationId) == allowedVocations.end())
			allowedVocations.push_back(vocationId);
	}

	return true;
}

bool Outfits::isLuaVocationAllowed(uint32_t lookType, uint32_t vocationId)
{
	if (g_config.getOutfitAttributesMode() != OutfitAttributesMode::Lua)
		return true;
	const auto& allowedVocations = getInstance()->luaAllowedVocations;
	const auto it = allowedVocations.find(lookType);
	if (it == allowedVocations.end())
		return true;

	for (const uint32_t allowedVocation : it->second)
	{
		if (allowedVocation == vocationId)
			return true;
	}

	return false;
}

const Outfits::LuaAddonAttributes* Outfits::getLuaAddonAttributes(uint32_t lookType, uint16_t addons, uint32_t vocationId) const
{
	if (g_config.getOutfitAttributesMode() != OutfitAttributesMode::Lua)
		return nullptr;
	const auto vocationIt = luaAddonAttributes.find(luaAddonKey(lookType, addons, vocationId));
	if (vocationIt != luaAddonAttributes.end())
		return &vocationIt->second;

	const auto defaultIt = luaAddonAttributes.find(luaAddonKey(lookType, addons, 0));
	return defaultIt != luaAddonAttributes.end() ? &defaultIt->second : nullptr;
}

int32_t Outfits::getOutfitAttackSpeed(uint32_t lookType, uint16_t sex, uint16_t addons, uint32_t vocationId) const
{
	if (const LuaAddonAttributes* attributes = getLuaAddonAttributes(lookType, addons, vocationId))
		return attributes->attackSpeed;
	if (g_config.getOutfitAttributesMode() != OutfitAttributesMode::Xml)
		return 0;

	const auto id = lookTypeToId.find(lookType);
	const auto sexIt = outfitsMap.find(sex);
	if (id == lookTypeToId.end() || sexIt == outfitsMap.end())
		return 0;

	const auto outfit = sexIt->second.find(id->second);
	return outfit != sexIt->second.end() ? outfit->second.attackSpeed : 0;
}

bool Outfits::applyLuaAddonAttributes(Player* player, uint32_t lookType, uint16_t addons)
{
	if (!player || addons > 3)
		return false;

	const auto* attributes = getLuaAddonAttributes(lookType, addons, player->getVocation()->getId());
	if (!attributes)
		return false;

	if (attributes->speed)
		g_game.changeSpeed(player, attributes->speed);
	if (attributes->conditionSuppressions)
	{
		player->setOutfitConditionSuppressions(attributes->conditionSuppressions, false);
		player->sendIcons();
	}
	if (attributes->healthGain || attributes->healthTicks || attributes->manaGain || attributes->manaTicks)
	{
		auto* condition = Condition::createCondition(CONDITIONID_OUTFIT, CONDITION_REGENERATION, -1, 0);
		if (attributes->healthGain)
			condition->setParam(CONDITIONPARAM_HEALTHGAIN, attributes->healthGain);
		if (attributes->healthTicks)
			condition->setParam(CONDITIONPARAM_HEALTHTICKS, attributes->healthTicks);
		if (attributes->manaGain)
			condition->setParam(CONDITIONPARAM_MANAGAIN, attributes->manaGain);
		if (attributes->manaTicks)
			condition->setParam(CONDITIONPARAM_MANATICKS, attributes->manaTicks);
		player->addCondition(condition);
	}

	bool updated = false;
	for (uint32_t skill = SKILL_FIRST; skill <= SKILL_LAST; ++skill)
	{
		if (attributes->skills[skill])
		{
			player->setVarSkill(static_cast<skills_t>(skill), attributes->skills[skill]);
			updated = true;
		}
		if (attributes->skillsPercent[skill])
		{
			const auto base = player->getSkill(static_cast<skills_t>(skill), SKILL_LEVEL);
			const auto bonus = percentDelta(base, attributes->skillsPercent[skill]);
			player->setOutfitSkillPercentBonus(static_cast<skills_t>(skill), bonus);
			player->setVarSkill(static_cast<skills_t>(skill), bonus);
			updated = true;
		}
	}

	if (updated)
		player->sendSkills();

	return true;
}

bool Outfits::removeLuaAddonAttributes(Player* player, uint32_t lookType, uint16_t addons)
{
	if (!player || addons > 3)
		return false;

	const auto* attributes = getLuaAddonAttributes(lookType, addons, player->getVocation()->getId());
	if (!attributes)
		return false;

	if (attributes->speed)
		g_game.changeSpeed(player, -attributes->speed);
	if (attributes->conditionSuppressions)
	{
		player->setOutfitConditionSuppressions(attributes->conditionSuppressions, true);
		player->sendIcons();
	}
	if (attributes->healthGain || attributes->healthTicks || attributes->manaGain || attributes->manaTicks)
		player->removeCondition(CONDITION_REGENERATION, CONDITIONID_OUTFIT);

	bool updated = false;
	for (uint32_t skill = SKILL_FIRST; skill <= SKILL_LAST; ++skill)
	{
		if (attributes->skills[skill])
		{
			player->setVarSkill(static_cast<skills_t>(skill), -attributes->skills[skill]);
			updated = true;
		}
		if (attributes->skillsPercent[skill])
		{
			const skills_t skillType = static_cast<skills_t>(skill);
			player->setVarSkill(skillType, -player->getOutfitSkillPercentBonus(skillType));
			player->setOutfitSkillPercentBonus(skillType, 0);
			updated = true;
		}
	}

	if (updated)
		player->sendSkills();

	return true;
}
