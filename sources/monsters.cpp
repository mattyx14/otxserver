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

#include "otpch.h"

#include "monsters.h"
#include "tools.h"
#include "monster.h"

#include "luascript.h"
#include "container.h"
#include "equipment.h"

#include "spells.h"
#include "combat.h"

#include "configmanager.h"
#include "game.h"
#include "platform.h"
#include "spectators.h"

#include <algorithm>
#include <sstream>
#include <cmath>
#include <functional>
#include <pugixml.hpp>

extern Game g_game;
extern Spells* g_spells;
extern Monsters g_monsters;
extern ConfigManager g_config;

BaseSpell* spellBlock_t::getSpell() const
{
	// Registry entries can be replaced independently by mod reloads.
	return registeredSpellName.empty() ? spell : g_spells->getSpellByName(registeredSpellName);
}

void MonsterType::reset()
{
	clearSpells();
	canPushItems = canPushCreatures = isSummonable = isIllusionable = isConvinceable = isLureable = isWalkable = hideName = hideHealth =
		eliminable = isPassive = ignoreSpawnBoost = false;

	pushable = isAttackable = isHostile = true;
	canWalkOnEnergy = canWalkOnFire = canWalkOnPoison = false;

	outfit.lookHead = outfit.lookBody = outfit.lookLegs = outfit.lookFeet = outfit.lookType = outfit.lookTypeEx = outfit.lookAddons = 0;

	runAwayHealth = healthMin = manaCost = lightLevel = lightColor = yellSpeedTicks = yellChance = changeTargetSpeed = changeTargetChance =
		0;

	experience = defense = armor = lookCorpse = corpseUnique = corpseAction = conditionImmunities = damageImmunities = 0;

	maxSummons = -1;
	targetDistance = 1;
	minimumAttackInterval = 0;
	staticAttackChance = 95;
	health = healthMax = 100;
	baseSpeed = 200;

	race = RACE_BLOOD;
	skull = SKULL_NONE;
	partyShield = SHIELD_NONE;
	guildEmblem = GUILDEMBLEM_NONE;
	lootMessage = LOOTMSG_IGNORE;

	summonList.clear();
	scriptList.clear();
	voiceVector.clear();
	lootItems.clear();
	elementMap.clear();
}

void MonsterType::clearSpells()
{
	++spellRevision;
	for (auto& spell : spellAttackList)
	{
		if (spell.combatSpell && spell.spell)
		{
			delete spell.spell;
			spell.spell = nullptr;
		}
	}
	spellAttackList.clear();

	for (auto& spell : spellDefenseList)
	{
		if (spell.combatSpell && spell.spell)
		{
			delete spell.spell;
			spell.spell = nullptr;
		}
	}
	spellDefenseList.clear();
}

void Monsters::invalidateSpells()
{
	for (auto& entry : monsters)
		entry.second->clearSpells();
	for (MonsterType* type : retiredMonsterTypes)
		type->clearSpells();
}

namespace
{
static ItemList generateLootItemsHelper(const LootBlock& lootBlock, Player* owner);
static bool processChildLootHelper(
	Container* parent, const LootBlock& lootBlock, uint32_t* money, std::stringstream* str, Player* player, Player* owner);
static void finalizeLootMessageHelper(Container* corpse, Player* owner, uint32_t money, const std::stringstream& str,
	const std::string& nameDescription, LootMessage_t lootMessage);
static bool parseSpellGeneralHelper(pugi::xml_node node, spellBlock_t& sb, std::string& name, std::string& scriptName, bool& isScripted);
static bool parseScriptedSpellHelper(pugi::xml_node node, spellBlock_t& sb, const std::string& scriptName, bool& needTarget,
	bool& needDirection, const std::string& description);
static bool parseDamageTypeHelper(const std::string& tmpName, Combat* combat, spellBlock_t& sb, pugi::xml_node node, int32_t& intValue);
static bool parseSpecialConditionsHelper(const std::string& tmpName, pugi::xml_node node, Combat* combat, int32_t& intValue);
static bool parseSkillsAndAttributesHelper(pugi::xml_node node, Combat* combat, spellBlock_t& sb, int32_t& intValue);
static bool parseFieldsHelper(const std::string& tmpName, Combat* combat);
static void finalizeCombatSpellHelper(pugi::xml_node node, std::unique_ptr<Combat> combatPtr, CombatSpell*& combatSpell, spellBlock_t& sb,
	bool needTarget, bool needDirection, const std::string& description);

static inline bool isElementName(pugi::xml_node node, const char* name)
{
	return node && std::strcmp(node.name(), name) == 0;
}
}

ItemList MonsterType::createLoot(const LootBlock& lootBlock, Player* owner)
{
	if (lootBlock.ids.empty())
	{
		return ItemList();
	}

	return generateLootItemsHelper(lootBlock, owner);
}

bool MonsterType::createChildLootOld(Container* parent, const LootBlock& lootBlock)
{
	return processChildLootHelper(parent, lootBlock, nullptr, nullptr, nullptr, nullptr);
}

bool MonsterType::createChildLoot(Container* parent, const LootBlock& lootBlock, uint32_t& money, std::stringstream& str, Player* player)
{
	if (!g_config.getBool(ConfigManager::AUTOLOOT_ENABLE_SYSTEM))
	{
		createChildLootOld(parent, lootBlock);
		return true;
	}

	return processChildLootHelper(parent, lootBlock, &money, &str, player, player);
}

uint32_t Monsters::getLootRandom()
{
	const double rateLoot = std::max(1.0, g_config.getDouble(ConfigManager::RATE_LOOT));
	const int base = random_range(0, MAX_LOOTCHANCE);
	const double scaled = std::ceil(static_cast<double>(base) / rateLoot);

	if (scaled <= 0.0)
	{
		return 0;
	}

	return static_cast<uint32_t>(scaled);
}

void MonsterType::dropLootOld(Container* corpse)
{
	if (!corpse)
	{
		return;
	}

	const uint32_t lootOwnerId = corpse->getCorpseOwner();
	Player* lootOwner = lootOwnerId ? g_game.getPlayerByGuid(lootOwnerId) : nullptr;

	for (const auto& loot : lootItems)
	{
		if (corpse->full())
		{
			break;
		}

		ItemList items = createLoot(loot, lootOwner);
		if (items.empty())
		{
			continue;
		}

		for (Item* tmpItem : items)
		{
			if (!tmpItem)
			{
				continue;
			}

			if (Container* container = tmpItem->getContainer())
			{
				if (createChildLootOld(container, loot))
				{
					corpse->__internalAddThing(tmpItem);
				}
				else
				{
					delete container;
				}
			}
			else
			{
				corpse->__internalAddThing(tmpItem);
			}
		}
	}

	corpse->__startDecaying();

	const uint32_t ownerId = corpse->getCorpseOwner();
	if (!ownerId)
	{
		return;
	}

	Player* owner = g_game.getPlayerByGuid(ownerId);
	if (!owner)
	{
		return;
	}

	LootMessage_t message = lootMessage;
	if (message == LOOTMSG_IGNORE)
	{
		message = static_cast<LootMessage_t>(g_config.getNumber(ConfigManager::LOOT_MESSAGE));
	}

	if (message < LOOTMSG_PLAYER)
	{
		return;
	}

	std::stringstream ss;
	ss << "Loot of " << nameDescription << ": " << corpse->getContentDescription() << ".";

	if (owner->getParty() && message > LOOTMSG_PLAYER)
	{
		owner->getParty()->broadcastMessage(static_cast<MessageClasses>(g_config.getNumber(ConfigManager::LOOT_MESSAGE_TYPE)), ss.str());
	}
	else if (message == LOOTMSG_PLAYER || message == LOOTMSG_BOTH)
	{
		if (!owner->getLoot())
		{
			owner->sendTextMessage(static_cast<MessageClasses>(g_config.getNumber(ConfigManager::LOOT_MESSAGE_TYPE)), ss.str());
		}
		else
		{
			owner->sendChannelMessage("", ss.str(), MSG_CHANNEL_MANAGEMENT, CHANNEL_LOOT);
		}
	}
}

void MonsterType::dropLoot(Container* corpse)
{
	if (!corpse)
	{
		return;
	}

	if (!g_config.getBool(ConfigManager::AUTOLOOT_ENABLE_SYSTEM))
	{
		dropLootOld(corpse);
		return;
	}

	uint32_t money = 0;
	std::stringstream str;

	const uint32_t ownerId = corpse->getCorpseOwner();
	Player* owner = ownerId ? g_game.getPlayerByGuid(ownerId) : nullptr;

	for (const auto& loot : lootItems)
	{
		if (corpse->full())
		{
			break;
		}

		ItemList items = createLoot(loot, owner);
		if (items.empty())
		{
			continue;
		}

		for (Item* tmpItem : items)
		{
			if (!tmpItem)
			{
				continue;
			}

			if (Container* container = tmpItem->getContainer())
			{
				if (createChildLoot(container, loot, money, str, owner))
				{
					corpse->__internalAddThing(tmpItem);
				}
				else
				{
					delete container;
				}
				continue;
			}

			if (owner && owner->statusAutoLoot() == "On" && owner->checkAutoLoot(tmpItem->getID()))
			{
				if (owner->isMoneyAutoLoot(tmpItem, money))
				{
					delete tmpItem;
					continue;
				}

				const std::string description = tmpItem->getNameDescription();
				if (g_game.internalPlayerAddItem(nullptr, owner, tmpItem, false) == RET_NOERROR)
				{
					str << " " << description << ",";
					continue;
				}
			}

			corpse->__internalAddThing(tmpItem);
		}
	}

	corpse->__startDecaying();

	if (!ownerId || !owner)
	{
		return;
	}

	if (money != 0)
	{
		if (owner->statusAutoMoneyCollect() == "Bank")
		{
			owner->balance += money;
		}
		else
		{
			g_game.addMoney(owner, money);
		}
	}

	finalizeLootMessageHelper(corpse, owner, money, str, nameDescription, lootMessage);
}

bool Monsters::loadFromXml(bool reloading /*= false*/)
{
	loaded = false;
	bool loadOk = true;
	const std::string monsterBasePath = getFilePath(FILE_TYPE_OTHER, "monster/");

	std::function<void(const std::string&)> loadMonsterDirectory;
	loadMonsterDirectory = [&](const std::string& directory)
	{
		std::vector<otx::platform::DirectoryEntry> entries;
		if (!otx::platform::listDirectory(directory, entries))
		{
			std::clog << "[Warning - Monsters::loadFromXml] Cannot read monster directory: " << directory << ".\n";
			loadOk = false;
			return;
		}

		for (const auto& entry : entries)
		{
			if (entry.directory)
			{
				loadMonsterDirectory(entry.path);
				continue;
			}

			const std::string lowerName = asLowerCaseString(entry.name);
			if (lowerName.size() < 4 || lowerName.substr(lowerName.size() - 4) != ".xml")
				continue;

			pugi::xml_document monsterDoc;
			const pugi::xml_parse_result result = monsterDoc.load_file(entry.path.c_str());
			if (!result)
			{
				std::clog << "[Warning - Monsters::loadFromXml] Cannot load monster definition: " << entry.path << ".\n"
					<< result.description() << '\n';
				loadOk = false;
				continue;
			}

			pugi::xml_node monsterNode = monsterDoc.child("monster");
			std::string name;
			if (!monsterNode || !readXMLString(monsterNode, "name", name))
			{
				std::clog << "[Warning - Monsters::loadFromXml] Malformed monster definition: " << entry.path << ".\n";
				loadOk = false;
				continue;
			}

			std::string fileName = entry.name;
			fileName.resize(fileName.size() - 4);

			if (getIdByName(fileName) && !reloading)
				continue;

			if (!loadMonster(entry.path, fileName, reloading))
			{
				std::clog << "[Warning - Monsters::loadFromXml] Failed to load monster definition: " << entry.path << ".\n";
				loadOk = false;
			}
		};
	};

	loadMonsterDirectory(monsterBasePath);
	const std::string modMonsterPath = getFilePath(FILE_TYPE_MOD, "monster");
	if (otx::platform::pathExists(modMonsterPath))
		loadMonsterDirectory(modMonsterPath);

	loaded = loadOk;
	return loaded;
}

ConditionDamage* Monsters::getDamageCondition(
	ConditionType_t conditionType, int32_t maxDamage, int32_t minDamage, int32_t startDamage, uint32_t tickInterval)
{
	auto* condition = dynamic_cast<ConditionDamage*>(Condition::createCondition(CONDITIONID_COMBAT, conditionType, 0));

	if (!condition)
	{
		return nullptr;
	}

	condition->setParam(CONDITIONPARAM_TICKINTERVAL, tickInterval);
	condition->setParam(CONDITIONPARAM_MINVALUE, minDamage);
	condition->setParam(CONDITIONPARAM_MAXVALUE, maxDamage);
	condition->setParam(CONDITIONPARAM_STARTVALUE, startDamage);
	condition->setParam(CONDITIONPARAM_DELAYED, 1);
	return condition;
}

bool Monsters::deserializeSpell(pugi::xml_node node, spellBlock_t& sb, const std::string& description)
{
	std::string name;
	std::string scriptName;
	bool isScripted = false;

	if (!parseSpellGeneralHelper(node, sb, name, scriptName, isScripted))
	{
		return false;
	}
	const uint32_t configuredRange = sb.range;
	int32_t configuredRangeValue = 0;
	const bool hasConfiguredRange = readXMLInteger(node, "range", configuredRangeValue);
	int32_t hitChance = -1;
	ShootEffect_t hitShootEffect = SHOOT_EFFECT_NONE;
	if (node.attribute("hitChance"))
	{
		bool valid = std::strcmp(node.name(), "attack") == 0 && !isScripted && !node.attribute("script") && asLowerCaseString(name) == "physical" &&
			!g_spells->getSpellByName(name) && readXMLInteger(node, "hitChance", hitChance) && hitChance >= 0 && hitChance <= 100 &&
			hasConfiguredRange && configuredRangeValue > 1 && configuredRangeValue <= (Map::maxViewportX << 1) &&
			!node.attribute("length") && !node.attribute("spread") && !node.attribute("radius") &&
			!node.attribute("target") && !node.attribute("direction");
		int32_t minDamage = 0, maxDamage = 0;
		valid = valid && readXMLInteger(node, "min", minDamage) && readXMLInteger(node, "max", maxDamage) &&
			minDamage <= 0 && maxDamage <= 0 && (minDamage < 0 || maxDamage < 0);
		unsigned shootCount = 0;
		for (pugi::xml_node child = node.first_child(); child; child = child.next_sibling())
		{
			if (std::strcmp(child.name(), "attribute") != 0)
				continue;
			std::string key, value;
			if (readXMLString(child, "key", key) && asLowerCaseString(key) == "shooteffect")
			{
				++shootCount;
				if (readXMLString(child, "value", value))
					hitShootEffect = getShootType(value);
			}
		}
		valid = valid && shootCount == 1 && hitShootEffect != SHOOT_EFFECT_UNKNOWN &&
			hitShootEffect != SHOOT_EFFECT_NONE && hitShootEffect != SHOOT_EFFECT_WEAPONTYPE;
		if (!valid)
		{
			std::clog << "[Warning - Monsters::deserializeSpell] " << description
				<< " - hitChance requires 0..100 on an unregistered, non-scripted single-target physical attack, "
				<< "range 2..viewport, negative damage and one explicit valid shootEffect." << std::endl;
			return false;
		}
	}

	if (name == "melee")
	{
		sb.isMelee = true;
		sb.range = 1;
		sb.combatSpell = false;
		sb.spell = nullptr;
	}

	if (!name.empty() && g_spells->getSpellByName(name))
	{
		sb.registeredSpellName = name;
		return true;
	}

	CombatSpell* combatSpell = nullptr;
	bool needTarget = false;
	bool needDirection = false;

	if (isScripted)
	{
		return parseScriptedSpellHelper(node, sb, scriptName, needTarget, needDirection, description);
	}

	{
		auto combat = std::make_unique<Combat>();
		sb.combatSpell = true;

		int32_t intValue = 0;
		uint32_t areaRange = 0;
		if (readXMLInteger(node, "length", intValue))
		{
			const int32_t length = intValue;
			if (length > 0)
			{
				areaRange = static_cast<uint32_t>(std::min<int32_t>(length, Map::maxViewportX << 1));
				int32_t spread = 3;
				if (readXMLInteger(node, "spread", intValue))
				{
					spread = std::max(0, intValue);
				}
				auto area = std::make_unique<CombatArea>();
				area->setupArea(length, spread);
				combat->setArea(area.release());
				needDirection = true;
			}
		}

		if (readXMLInteger(node, "radius", intValue))
		{
			const int32_t radius = intValue;
			needDirection = false;
			if (readXMLInteger(node, "target", intValue))
			{
				needTarget = (intValue != 0);
			}
			areaRange = !needTarget && radius > 0 ? static_cast<uint32_t>(std::min<int32_t>(radius, Map::maxViewportX << 1)) : 0;
			auto area = std::make_unique<CombatArea>();
			area->setupArea(radius);
			combat->setArea(area.release());
		}

		const std::string tmpName = asLowerCaseString(name);

		if (!parseDamageTypeHelper(tmpName, combat.get(), sb, node, intValue) &&
			!parseSpecialConditionsHelper(tmpName, node, combat.get(), intValue) &&
			!parseSkillsAndAttributesHelper(node, combat.get(), sb, intValue) && !parseFieldsHelper(tmpName, combat.get()))
		{
			// Mod spells may be registered after the monster definition is loaded.
			sb.combatSpell = false;
			sb.registeredSpellName = name;
			std::clog << "[Warning - Monsters::deserializeSpell] Unresolved spell '" << name << "' for " << description << "."
				<< std::endl;
			return true;
		}

		if (tmpName == "melee" && combat->hasArea())
		{
			sb.isMelee = false;
			sb.range = hasConfiguredRange ? configuredRange : areaRange;
		}

		finalizeCombatSpellHelper(node, std::move(combat), combatSpell, sb, needTarget, needDirection, description);

		if (!combatSpell)
		{
			return false;
		}
		if (hitChance >= 0)
			combatSpell->setMonsterHitChance(static_cast<uint32_t>(hitChance), hitShootEffect);
	}

	sb.spell = combatSpell;
	return true;
}

#define SHOW_XML_WARNING(desc) std::clog << "[Warning - Monsters::loadMonster] " << desc << " (" << file << ")." << std::endl;
#define SHOW_XML_ERROR(desc) std::clog << "[Error - Monsters::loadMonster] " << desc << " (" << file << ")." << std::endl;

bool Monsters::loadMonster(const std::string& file, const std::string& monsterName, bool reloading /* = false */)
{
	if (getIdByName(monsterName) && !reloading)
	{
		std::clog << "[Warning - Monsters::loadMonster] Duplicate registered monster with name: " << monsterName << std::endl;
		return true;
	}

	pugi::xml_document doc;
	pugi::xml_parse_result result = doc.load_file(file.c_str(), pugi::parse_default);
	if (!result)
	{
		std::clog << "[Warning - Monsters::loadMonster] Cannot load monster (" << monsterName << ") file (" << file << ")." << std::endl;
		std::clog << result.description() << std::endl;
		return false;
	}

	pugi::xml_node root = doc.child("monster");
	if (!root)
	{
		std::clog << "[Error - Monsters::loadMonster] Malformed monster (" << monsterName << ") file (" << file << ")." << std::endl;
		return false;
	}

	std::string requiredName;
	if (!readXMLString(root, "name", requiredName))
	{
		SHOW_XML_ERROR("Missing monster name");
		return false;
	}

	for (pugi::xml_node child = root.first_child(); child; child = child.next_sibling())
	{
		if (child.type() == pugi::node_element && std::strcmp(child.name(), "health") == 0)
		{
			int32_t maximumHealth = 0;
			if (!readXMLInteger(child, "max", maximumHealth))
			{
				SHOW_XML_ERROR("Missing health.max");
				return false;
			}
		}
	}

	bool monsterLoad = true;
	bool new_mType = true;
	MonsterType* mType = nullptr;
	if (reloading)
	{
		const uint32_t id = getIdByName(monsterName);
		if (id != 0 && (mType = getMonsterType(id)))
		{
			new_mType = false;
			mType->reset();
		}
	}
	if (new_mType)
	{
		mType = new MonsterType();
	}

	int32_t intValue = 0;
	std::string strValue;

	if (readXMLString(root, "name", strValue))
	{
		mType->name = std::move(strValue);
	}
	else
	{
		monsterLoad = false;
	}

	mType->file = file;

	if (readXMLString(root, "nameDescription", strValue))
	{
		mType->nameDescription = std::move(strValue);
	}
	else
	{
		mType->nameDescription = "a " + mType->name;
		toLowerCaseString(mType->nameDescription);
	}

	if (readXMLString(root, "race", strValue))
	{
		const std::string tmpStrValue = asLowerCaseString(strValue);
		if (tmpStrValue == "venom")
		{
			mType->race = RACE_VENOM;
		}
		else if (tmpStrValue == "blood")
		{
			mType->race = RACE_BLOOD;
		}
		else if (tmpStrValue == "undead")
		{
			mType->race = RACE_UNDEAD;
		}
		else if (tmpStrValue == "fire")
		{
			mType->race = RACE_FIRE;
		}
		else if (tmpStrValue == "energy")
		{
			mType->race = RACE_ENERGY;
		}
		else
		{
			int32_t raceNum = 0;
			if (!parseInteger32(strValue, raceNum))
			{
				SHOW_XML_WARNING("Invalid race value " << strValue);
			}
			else if (raceNum < RACE_VENOM || raceNum > RACE_ENERGY)
			{
				SHOW_XML_WARNING("Unknown race type " << strValue);
			}
			else
			{
				mType->race = static_cast<RaceType_t>(raceNum);
			}
		}
	}

	if (readXMLInteger(root, "experience", intValue))
		mType->experience = intValue;
	if (readXMLInteger(root, "speed", intValue))
		mType->baseSpeed = intValue;
	if (readXMLInteger(root, "manacost", intValue))
		mType->manaCost = intValue;
	if (readXMLString(root, "skull", strValue))
		mType->skull = getSkulls(strValue);
	if (readXMLString(root, "shield", strValue))
		mType->partyShield = getShields(strValue);
	if (readXMLString(root, "emblem", strValue))
		mType->guildEmblem = getEmblems(strValue);

	for (pugi::xml_node p = root.first_child(); p; p = p.next_sibling())
	{
		if (p.type() != pugi::node_element)
		{
			continue;
		}

		if (p.name() == std::string("health"))
		{
			if (readXMLInteger(p, "min", intValue))
			{
				mType->healthMin = intValue;
			}

			if (!readXMLInteger(p, "max", intValue))
			{
				SHOW_XML_ERROR("Missing health.max");
				monsterLoad = false;
				break;
			}

			mType->healthMax = intValue;
			mType->health = readXMLInteger(p, "now", intValue) ? intValue : mType->healthMax;
		}
		else if (p.name() == std::string("flags"))
		{
			for (pugi::xml_node tmpNode = p.first_child(); tmpNode; tmpNode = tmpNode.next_sibling())
			{
				if (tmpNode.name() == std::string("flag"))
				{
					auto setFlag = [&](const char* key, bool& target)
					{
						if (readXMLString(tmpNode, key, strValue))
						{
							target = booleanString(strValue);
						}
					};
					setFlag("summonable", mType->isSummonable);
					setFlag("attackable", mType->isAttackable);
					setFlag("hostile", mType->isHostile);
					setFlag("passive", mType->isPassive);
					setFlag("illusionable", mType->isIllusionable);
					setFlag("convinceable", mType->isConvinceable);
					setFlag("pushable", mType->pushable);
					setFlag("canpushitems", mType->canPushItems);
					setFlag("canpushcreatures", mType->canPushCreatures);
					setFlag("hidename", mType->hideName);
					setFlag("hidehealth", mType->hideHealth);
					setFlag("lureable", mType->isLureable);
					setFlag("walkable", mType->isWalkable);
					setFlag("eliminable", mType->eliminable);
					setFlag("ignorespawnboost", mType->ignoreSpawnBoost);
					setFlag("canwalkonenergy", mType->canWalkOnEnergy);
					setFlag("canwalkonfire", mType->canWalkOnFire);
					setFlag("canwalkonpoison", mType->canWalkOnPoison);

					if (readXMLInteger(tmpNode, "lootmessage", intValue))
						mType->lootMessage = static_cast<LootMessage_t>(intValue);

					if (readXMLInteger(tmpNode, "staticattack", intValue))
					{
						if (intValue < 0 || intValue > 100)
						{
							SHOW_XML_WARNING("staticattack lower than 0 or greater than 100");
							intValue = 0;
						}
						mType->staticAttackChance = intValue;
					}

					if (tmpNode.attribute("minimumattackinterval"))
					{
						if (!readXMLInteger(tmpNode, "minimumattackinterval", intValue) || intValue < 0 || intValue > 600000)
						{
							SHOW_XML_WARNING("minimumattackinterval must be an integer from 0 to 600000 milliseconds");
							mType->minimumAttackInterval = 0;
						}
						else
							mType->minimumAttackInterval = static_cast<uint32_t>(intValue);
					}

					if (readXMLInteger(tmpNode, "lightlevel", intValue))
						mType->lightLevel = intValue;
					if (readXMLInteger(tmpNode, "lightcolor", intValue))
						mType->lightColor = intValue;

					if (readXMLInteger(tmpNode, "targetdistance", intValue))
					{
						if (intValue > Map::maxViewportX)
							SHOW_XML_WARNING("targetdistance greater than maxViewportX");
						mType->targetDistance = std::max(1, intValue);
					}

					if (readXMLInteger(tmpNode, "runonhealth", intValue))
					{
						mType->runAwayHealth = intValue;
					}

					if (readXMLString(tmpNode, "skull", strValue))
						mType->skull = getSkulls(strValue);
					if (readXMLString(tmpNode, "shield", strValue))
						mType->partyShield = getShields(strValue);
					if (readXMLString(tmpNode, "emblem", strValue))
						mType->guildEmblem = getEmblems(strValue);
				}
			}
			if (mType->canPushCreatures && mType->pushable)
			{
				mType->pushable = false;
			}
		}
		else if (p.name() == std::string("targetchange"))
		{
			if (readXMLInteger(p, "speed", intValue) || readXMLInteger(p, "interval", intValue))
			{
				mType->changeTargetSpeed = std::max(1, intValue);
			}
			else
			{
				SHOW_XML_WARNING("Missing targetchange.speed");
			}
			if (readXMLInteger(p, "chance", intValue))
			{
				mType->changeTargetChance = intValue;
			}
			else
			{
				SHOW_XML_WARNING("Missing targetchange.chance");
			}
		}
		else if (p.name() == std::string("strategy"))
		{
			// These values ​​are read but not used directly
			if (readXMLInteger(p, "attack", intValue))
			{
				// future: attack strategy
			}
			if (readXMLInteger(p, "defense", intValue))
			{
				// future: defense strategy
			}
		}
		else if (p.name() == std::string("look"))
		{
			if (readXMLInteger(p, "type", intValue))
			{
				mType->outfit.lookType = intValue;
				if (readXMLInteger(p, "head", intValue))
					mType->outfit.lookHead = intValue;
				if (readXMLInteger(p, "body", intValue))
					mType->outfit.lookBody = intValue;
				if (readXMLInteger(p, "legs", intValue))
					mType->outfit.lookLegs = intValue;
				if (readXMLInteger(p, "feet", intValue))
					mType->outfit.lookFeet = intValue;
				if (readXMLInteger(p, "addons", intValue))
					mType->outfit.lookAddons = intValue;
			}
			else if (readXMLInteger(p, "typeex", intValue))
			{
				mType->outfit.lookTypeEx = intValue;
			}
			else
			{
				SHOW_XML_WARNING("Missing look type/typeex");
			}

			if (readXMLInteger(p, "corpse", intValue))
				mType->lookCorpse = intValue;
			if (readXMLInteger(p, "corpseUniqueId", intValue) || readXMLInteger(p, "corpseUid", intValue))
				mType->corpseUnique = intValue;
			if (readXMLInteger(p, "corpseActionId", intValue) || readXMLInteger(p, "corpseAid", intValue))
				mType->corpseAction = intValue;
		}
		else if (p.name() == std::string("attacks"))
		{
			for (pugi::xml_node tmpNode = p.first_child(); tmpNode; tmpNode = tmpNode.next_sibling())
			{
				if (tmpNode.name() == std::string("attack"))
				{
					spellBlock_t sb;
					if (deserializeSpell(tmpNode, sb, monsterName))
					{
						mType->spellAttackList.emplace_back(std::move(sb));
					}
					else
					{
						SHOW_XML_WARNING("Cant load spell");
					}
				}
			}
		}
		else if (p.name() == std::string("defenses"))
		{
			if (readXMLInteger(p, "defense", intValue))
				mType->defense = intValue;
			if (readXMLInteger(p, "armor", intValue))
				mType->armor = intValue;

			for (pugi::xml_node tmpNode = p.first_child(); tmpNode; tmpNode = tmpNode.next_sibling())
			{
				if (tmpNode.name() == std::string("defense"))
				{
					spellBlock_t sb;
					if (deserializeSpell(tmpNode, sb, monsterName))
					{
						mType->spellDefenseList.emplace_back(std::move(sb));
					}
					else
					{
						SHOW_XML_WARNING("Cant load spell");
					}
				}
			}
		}
		else if (p.name() == std::string("immunities"))
		{
			static const std::unordered_map<std::string, std::pair<uint32_t, uint32_t>> immunityMap = {
				{"physical", {COMBAT_PHYSICALDAMAGE, CONDITION_BLEEDING}},
				{"energy", {COMBAT_ENERGYDAMAGE, CONDITION_ENERGY}},
				{"fire", {COMBAT_FIREDAMAGE, CONDITION_FIRE}},
				{"poison", {COMBAT_EARTHDAMAGE, CONDITION_POISON}},
				{"earth", {COMBAT_EARTHDAMAGE, CONDITION_POISON}},
				{"ice", {COMBAT_ICEDAMAGE, CONDITION_FREEZING}},
				{"holy", {COMBAT_HOLYDAMAGE, CONDITION_DAZZLED}},
				{"death", {COMBAT_DEATHDAMAGE, CONDITION_CURSED}},
				{"drown", {COMBAT_DROWNDAMAGE, CONDITION_DROWN}},
				{"lifedrain", {COMBAT_LIFEDRAIN, 0}},
				{"manadrain", {COMBAT_MANADRAIN, 0}},
				{"paralyze", {0, CONDITION_PARALYZE}},
				{"outfit", {0, CONDITION_OUTFIT}},
				{"drunk", {0, CONDITION_DRUNK}},
				{"invisible", {0, CONDITION_INVISIBLE}},
				{"bleed", {0, CONDITION_BLEEDING}}
			};

			for (pugi::xml_node tmpNode = p.first_child(); tmpNode; tmpNode = tmpNode.next_sibling())
			{
				if (tmpNode.name() == std::string("immunity"))
				{
					bool immunityLoaded = false;
					if (readXMLString(tmpNode, "name", strValue))
					{
						const std::string tmpStrValue = asLowerCaseString(strValue);
						auto it = immunityMap.find(tmpStrValue);
						if (it != immunityMap.end())
						{
							mType->damageImmunities |= it->second.first;
							mType->conditionImmunities |= it->second.second;
							immunityLoaded = true;
						}
					}

					if (!immunityLoaded)
					{
						for (const auto& immunity : immunityMap)
						{
							if (readXMLInteger(tmpNode, immunity.first.c_str(), intValue))
							{
								immunityLoaded = true;
								if (intValue != 0)
								{
									mType->damageImmunities |= immunity.second.first;
									mType->conditionImmunities |= immunity.second.second;
									break;
								}
							}
						}
					}

					if (!immunityLoaded)
						SHOW_XML_WARNING("Unknown or invalid immunity entry");
				}
			}
		}
		else if (p.name() == std::string("voices"))
		{
			if (readXMLInteger(p, "speed", intValue) || readXMLInteger(p, "interval", intValue))
				mType->yellSpeedTicks = intValue;
			else
				SHOW_XML_WARNING("Missing voices.speed");

			if (readXMLInteger(p, "chance", intValue))
				mType->yellChance = intValue;
			else
				SHOW_XML_WARNING("Missing voices.chance");

			for (pugi::xml_node tmpNode = p.first_child(); tmpNode; tmpNode = tmpNode.next_sibling())
			{
				if (tmpNode.name() == std::string("voice"))
				{
					voiceBlock_t vb;
					vb.text = "";
					vb.yellText = false;

					if (readXMLString(tmpNode, "sentence", strValue))
						vb.text = std::move(strValue);
					else
						SHOW_XML_WARNING("Missing voice.sentence");

					if (readXMLString(tmpNode, "yell", strValue))
						vb.yellText = booleanString(strValue);

					mType->voiceVector.emplace_back(std::move(vb));
				}
			}
		}
		else if (p.name() == std::string("loot"))
		{
			for (pugi::xml_node tmpNode = p.first_child(); tmpNode; tmpNode = tmpNode.next_sibling())
			{
				if (tmpNode.type() != pugi::node_element)
					continue;

				LootBlock rootBlock;
				if (loadLoot(tmpNode, rootBlock))
				{
					mType->lootItems.emplace_back(std::move(rootBlock));
				}
				else
				{
					SHOW_XML_WARNING("Failed to load loot entry");
				}
			}
		}
		else if (p.name() == std::string("elements"))
		{
			static const std::unordered_map<std::string, CombatType_t> elementMapLookup = {
				{"firePercent", COMBAT_FIREDAMAGE},
				{"energyPercent", COMBAT_ENERGYDAMAGE},
				{"icePercent", COMBAT_ICEDAMAGE},
				{"poisonPercent", COMBAT_EARTHDAMAGE},
				{"earthPercent", COMBAT_EARTHDAMAGE},
				{"holyPercent", COMBAT_HOLYDAMAGE},
				{"deathPercent", COMBAT_DEATHDAMAGE},
				{"drownPercent", COMBAT_DROWNDAMAGE},
				{"physicalPercent", COMBAT_PHYSICALDAMAGE},
				{"lifeDrainPercent", COMBAT_LIFEDRAIN},
				{"manaDrainPercent", COMBAT_MANADRAIN},
				{"healingPercent", COMBAT_HEALING},
				{"undefinedPercent", COMBAT_UNDEFINEDDAMAGE}
			};

			for (pugi::xml_node tmpNode = p.first_child(); tmpNode; tmpNode = tmpNode.next_sibling())
			{
				if (tmpNode.name() == std::string("element"))
				{
					for (const auto& kv : elementMapLookup)
					{
						if (readXMLInteger(tmpNode, kv.first.c_str(), intValue))
						{
							mType->elementMap[kv.second] = intValue;
							break;
						}
					}
				}
			}
		}
		else if (p.name() == std::string("summons"))
		{
			if (readXMLInteger(p, "maxSummons", intValue) || readXMLInteger(p, "max", intValue))
			{
				mType->maxSummons = intValue;
			}

			for (pugi::xml_node tmpNode = p.first_child(); tmpNode; tmpNode = tmpNode.next_sibling())
			{
				if (tmpNode.name() == std::string("summon"))
				{
					summonBlock_t sb;
					sb.interval = 1000;
					sb.chance = 100;
					sb.amount = 1;

					if (readXMLInteger(tmpNode, "speed", intValue) || readXMLInteger(tmpNode, "interval", intValue))
					{
						if (intValue <= 0)
						{
							SHOW_XML_WARNING("Invalid summon interval - " << intValue);
							sb.interval = 1;
						}
						else
						{
							sb.interval = static_cast<uint32_t>(intValue);
						}
					}
					if (readXMLInteger(tmpNode, "chance", intValue))
					{
						sb.chance = static_cast<uint32_t>(intValue);
					}
					if (readXMLInteger(tmpNode, "amount", intValue) || readXMLInteger(tmpNode, "max", intValue))
					{
						sb.amount = static_cast<uint32_t>(intValue);
					}

					if (readXMLString(tmpNode, "name", strValue))
					{
						sb.name = std::move(strValue);
						mType->summonList.emplace_back(std::move(sb));
					}
					else
					{
						SHOW_XML_WARNING("Missing summon.name");
					}
				}
			}
		}
		else if (p.name() == std::string("script"))
		{
			for (pugi::xml_node tmpNode = p.first_child(); tmpNode; tmpNode = tmpNode.next_sibling())
			{
				if (tmpNode.name() == std::string("event"))
				{
					if (readXMLString(tmpNode, "name", strValue))
					{
						mType->scriptList.emplace_back(std::move(strValue));
					}
					else
					{
						SHOW_XML_WARNING("Missing script.event name");
					}
				}
			}
		}
		else
		{
			SHOW_XML_WARNING("Unknown attribute type - " << p.name());
		}
	}

	if (!monsterLoad)
	{
		if (new_mType)
		{
			delete mType;
		}
		return false;
	}

	static uint32_t id = 0;
	if (new_mType)
	{
		++id;
		monsterNames.emplace(asLowerCaseString(monsterName), id);
		monsters.emplace(id, mType);
	}

	return true;
}

namespace
{
static ItemList generateLootItemsHelper(const LootBlock& lootBlock, Player* owner)
{
	if (lootBlock.ids.empty())
	{
		return ItemList();
	}

	uint16_t item = lootBlock.ids[0];
	uint32_t random = Monsters::getLootRandom();
	uint16_t count = 0;

	if (lootBlock.ids.size() > 1)
	{
		item = lootBlock.ids[random_range(static_cast<size_t>(0), lootBlock.ids.size() - 1)];
	}

	ItemList items;
	uint32_t chance = lootBlock.chance;
	if (owner && owner->isBroadcasting() && owner->getBonusMode() == CAST_BONUS_LOOT && owner->getStamina() > 0)
	{
		const double multiplier = owner->getOwnerLootMultiplier();
		chance = static_cast<uint32_t>(std::min<double>(MAX_LOOTCHANCE, chance * multiplier));
	}

	if (random < chance)
	{
		count = random % lootBlock.count + 1;
	}

	while (count > 0)
	{
		uint16_t n = 0;
		if (Item::items[item].stackable)
		{
			n = std::min(count, static_cast<uint16_t>(100));
		}

		Item* tmpItem = Item::CreateItem(item, n);
		if (!tmpItem)
			break;

		count -= (n == 0 ? 1 : n);

		if (lootBlock.subType != -1)
			tmpItem->setSubType(lootBlock.subType);
		if (lootBlock.actionId != -1)
			tmpItem->setActionId(lootBlock.actionId, false);
		if (lootBlock.uniqueId != -1)
			tmpItem->setUniqueId(lootBlock.uniqueId);
		if (!lootBlock.text.empty())
			tmpItem->setText(lootBlock.text);

		items.emplace_back(tmpItem);
	}

	return items;
}

static bool processChildLootHelper(
	Container* parent, const LootBlock& lootBlock, uint32_t* money, std::stringstream* str, Player* player, Player* owner)
{
	if (lootBlock.childLoot.empty())
	{
		return true;
	}

	for (const auto& child : lootBlock.childLoot)
	{
		if (parent->full())
			break;

		ItemList items = generateLootItemsHelper(child, owner);
		if (items.empty())
			continue;

		for (Item* tmpItem : items)
		{
			if (!tmpItem)
				continue;

			if (Container* container = tmpItem->getContainer())
			{
				if (processChildLootHelper(container, child, money, str, player, owner))
				{
					parent->__internalAddThing(tmpItem);
				}
				else
				{
					delete container;
				}
			}
			else
			{
				bool lootCatch = false;

				if (player && str && player->statusAutoLoot() == "On")
				{
					lootCatch = player->checkAutoLoot(tmpItem->getID());
				}

				if (lootCatch && player && str)
				{
					if (player->isMoneyAutoLoot(tmpItem, *money))
					{
						delete tmpItem;
						continue;
					}

					const std::string description = tmpItem->getNameDescription();
					if (g_game.internalPlayerAddItem(nullptr, player, tmpItem, false) == RET_NOERROR)
					{
						(*str) << " " << description << ",";
						continue;
					}
				}

				parent->__internalAddThing(tmpItem);
			}
		}
	}

	return !parent->empty();
}

static void finalizeLootMessageHelper(Container* corpse, Player* owner, uint32_t money, const std::stringstream& str,
	const std::string& nameDescription, LootMessage_t lootMessage)
{
	if (!corpse || !owner)
	{
		return;
	}

	LootMessage_t message = lootMessage;
	if (message == LOOTMSG_IGNORE)
	{
		message = static_cast<LootMessage_t>(g_config.getNumber(ConfigManager::LOOT_MESSAGE));
	}

	if (message < LOOTMSG_PLAYER)
	{
		return;
	}

	std::stringstream ss;
	ss << "Loot of " << nameDescription << ": " << corpse->getContentDescription();

	if (!str.str().empty())
	{
		ss << " (auto-looted:" << str.str() << ")";
	}

	if (money > 0)
	{
		ss << " [money: " << money << "]";
	}

	ss << ".";

	if (owner->getParty() && message > LOOTMSG_PLAYER)
	{
		owner->getParty()->broadcastMessage(static_cast<MessageClasses>(g_config.getNumber(ConfigManager::LOOT_MESSAGE_TYPE)), ss.str());
	}
	else if (message == LOOTMSG_PLAYER || message == LOOTMSG_BOTH)
	{
		if (!owner->getLoot())
		{
			owner->sendTextMessage(static_cast<MessageClasses>(g_config.getNumber(ConfigManager::LOOT_MESSAGE_TYPE)), ss.str());
		}
		else
		{
			owner->sendChannelMessage("", ss.str(), MSG_CHANNEL_MANAGEMENT, CHANNEL_LOOT);
		}
	}
}

static bool parseSpellGeneralHelper(pugi::xml_node node, spellBlock_t& sb, std::string& name, std::string& scriptName, bool& isScripted)
{
	sb.range = sb.minCombatValue = sb.maxCombatValue = 0;
	sb.combatSpell = sb.isMelee = false;
	sb.spell = nullptr;
	sb.registeredSpellName.clear();
	sb.chance = 100;
	sb.speed = 2000;

	isScripted = false;
	name.clear();
	scriptName.clear();

	if (readXMLString(node, "script", scriptName))
	{
		isScripted = true;
	}
	else if (!readXMLString(node, "name", name))
	{
		return false;
	}

	int32_t intValue = 0;

	if (readXMLInteger(node, "speed", intValue) || readXMLInteger(node, "interval", intValue))
	{
		sb.speed = std::max(1, intValue);
	}

	if (readXMLInteger(node, "chance", intValue))
	{
		if (intValue < 0 || intValue > 100)
		{
			intValue = 100;
		}
		sb.chance = intValue;
	}

	if (readXMLInteger(node, "range", intValue))
	{
		if (intValue < 0)
			intValue = 0;
		if (intValue > (Map::maxViewportX << 1))
			intValue = (Map::maxViewportX << 1);
		sb.range = intValue;
	}

	if (readXMLInteger(node, "min", intValue))
	{
		sb.minCombatValue = intValue;
	}
	if (readXMLInteger(node, "max", intValue))
	{
		sb.maxCombatValue = intValue;
	}

	if (std::abs(sb.minCombatValue) > std::abs(sb.maxCombatValue))
	{
		std::swap(sb.minCombatValue, sb.maxCombatValue);
	}

	return true;
}

static bool parseScriptedSpellHelper(pugi::xml_node node, spellBlock_t& sb, const std::string& scriptName, bool& needTarget,
	bool& needDirection, const std::string& /*description*/)
{
	std::string strValue;
	needTarget = false;
	needDirection = false;

	if (readXMLString(node, "direction", strValue))
	{
		needDirection = booleanString(strValue);
	}
	if (readXMLString(node, "target", strValue))
	{
		needTarget = booleanString(strValue);
	}

	auto combatSpell = std::make_unique<CombatSpell>(nullptr, needTarget, needDirection);

	if (!combatSpell->loadScript(getFilePath(FILE_TYPE_OTHER, g_spells->getScriptBaseName() + "/scripts/" + scriptName), true))
	{
		return false;
	}

	if (!combatSpell->loadScriptCombat())
	{
		return false;
	}

	Combat* combat = combatSpell->getCombat();
	if (!combat)
	{
		return false;
	}

	combat->setPlayerCombatValues(
		FORMULA_VALUE, static_cast<double>(sb.minCombatValue), 0.0, static_cast<double>(sb.maxCombatValue), 0.0, 0.0, 0.0, 0.0, 0.0, 0, 0);

	sb.spell = combatSpell.release();
	sb.combatSpell = true;
	return true;
}

static bool parseDamageTypeHelper(const std::string& tmpName, Combat* combat, spellBlock_t& sb, pugi::xml_node node, int32_t& intValue)
{
	if (!combat || !node)
	{
		return false;
	}

	if (tmpName == "melee" || tmpName == "distance")
	{
		int32_t attack = 0;
		int32_t skill = 0;

		if (readXMLInteger(node, "attack", attack) && readXMLInteger(node, "skill", skill))
		{
			sb.minCombatValue = 0;
			sb.maxCombatValue = -Equipment::getMaxMeleeDamage(skill, attack);
		}

		uint32_t tickInterval = 2000;
		ConditionType_t conditionType = CONDITION_NONE;

		if (readXMLInteger(node, "bleed", intValue) || readXMLInteger(node, "physical", intValue))
		{
			conditionType = CONDITION_BLEEDING;
			tickInterval = 5000;
		}
		else if (readXMLInteger(node, "fire", intValue))
		{
			conditionType = CONDITION_FIRE;
			tickInterval = 9000;
		}
		else if (readXMLInteger(node, "energy", intValue))
		{
			conditionType = CONDITION_ENERGY;
			tickInterval = 10000;
		}
		else if (readXMLInteger(node, "poison", intValue) || readXMLInteger(node, "earth", intValue))
		{
			conditionType = CONDITION_POISON;
			tickInterval = 5000;
		}
		else if (readXMLInteger(node, "freeze", intValue) || readXMLInteger(node, "ice", intValue))
		{
			conditionType = CONDITION_FREEZING;
			tickInterval = 8000;
		}
		else if (readXMLInteger(node, "dazzle", intValue) || readXMLInteger(node, "holy", intValue))
		{
			conditionType = CONDITION_DAZZLED;
			tickInterval = 10000;
		}
		else if (readXMLInteger(node, "curse", intValue) || readXMLInteger(node, "death", intValue))
		{
			conditionType = CONDITION_CURSED;
			tickInterval = 4000;
		}
		else if (readXMLInteger(node, "drown", intValue))
		{
			conditionType = CONDITION_DROWN;
			tickInterval = 5000;
		}

		uint32_t damage = std::abs(intValue);
		if (readXMLInteger(node, "tick", intValue) && intValue > 0)
		{
			tickInterval = intValue;
		}

		if (conditionType != CONDITION_NONE)
		{
			if (Condition* condition = g_monsters.getDamageCondition(conditionType, damage, damage, 0, tickInterval))
			{
				combat->setCondition(condition);
			}
		}

		sb.isMelee = true;
		sb.range = 1;

		combat->setParam(COMBATPARAM_COMBATTYPE, COMBAT_PHYSICALDAMAGE);
		combat->setParam(COMBATPARAM_BLOCKEDBYSHIELD, 1);
		combat->setParam(COMBATPARAM_BLOCKEDBYARMOR, 1);
		return true;
	}

	if (tmpName == "physical")
	{
		combat->setParam(COMBATPARAM_COMBATTYPE, COMBAT_PHYSICALDAMAGE);
		combat->setParam(COMBATPARAM_BLOCKEDBYARMOR, 1);
		return true;
	}
	if (tmpName == "bleed")
	{
		combat->setParam(COMBATPARAM_COMBATTYPE, COMBAT_PHYSICALDAMAGE);
		return true;
	}
	if (tmpName == "drown")
	{
		combat->setParam(COMBATPARAM_COMBATTYPE, COMBAT_DROWNDAMAGE);
		return true;
	}
	if (tmpName == "fire")
	{
		combat->setParam(COMBATPARAM_COMBATTYPE, COMBAT_FIREDAMAGE);
		return true;
	}
	if (tmpName == "energy")
	{
		combat->setParam(COMBATPARAM_COMBATTYPE, COMBAT_ENERGYDAMAGE);
		return true;
	}
	if (tmpName == "poison" || tmpName == "earth")
	{
		combat->setParam(COMBATPARAM_COMBATTYPE, COMBAT_EARTHDAMAGE);
		return true;
	}
	if (tmpName == "ice")
	{
		combat->setParam(COMBATPARAM_COMBATTYPE, COMBAT_ICEDAMAGE);
		return true;
	}
	if (tmpName == "holy")
	{
		combat->setParam(COMBATPARAM_COMBATTYPE, COMBAT_HOLYDAMAGE);
		return true;
	}
	if (tmpName == "death")
	{
		combat->setParam(COMBATPARAM_COMBATTYPE, COMBAT_DEATHDAMAGE);
		return true;
	}
	if (tmpName == "lifedrain")
	{
		combat->setParam(COMBATPARAM_COMBATTYPE, COMBAT_LIFEDRAIN);
		return true;
	}
	if (tmpName == "manadrain")
	{
		combat->setParam(COMBATPARAM_COMBATTYPE, COMBAT_MANADRAIN);
		return true;
	}
	if (tmpName == "healing")
	{
		bool aggressive = false;
		if (readXMLInteger(node, "self", intValue))
		{
			aggressive = (intValue != 0);
		}
		combat->setParam(COMBATPARAM_COMBATTYPE, COMBAT_HEALING);
		combat->setParam(COMBATPARAM_AGGRESSIVE, aggressive);
		return true;
	}
	if (tmpName == "undefined")
	{
		combat->setParam(COMBATPARAM_COMBATTYPE, COMBAT_UNDEFINEDDAMAGE);
		return true;
	}

	if (tmpName == "physicalcondition" || tmpName == "bleedcondition" || tmpName == "firecondition" || tmpName == "energycondition" ||
		tmpName == "earthcondition" || tmpName == "poisoncondition" || tmpName == "icecondition" || tmpName == "freezecondition" ||
		tmpName == "deathcondition" || tmpName == "cursecondition" || tmpName == "holycondition" || tmpName == "dazzlecondition" ||
		tmpName == "drowncondition")
	{
		ConditionType_t conditionType = CONDITION_NONE;
		uint32_t tickInterval = 2000;

		if (tmpName == "physicalcondition" || tmpName == "bleedcondition")
		{
			conditionType = CONDITION_BLEEDING;
			tickInterval = 5000;
		}
		else if (tmpName == "firecondition")
		{
			conditionType = CONDITION_FIRE;
			tickInterval = 9000;
		}
		else if (tmpName == "energycondition")
		{
			conditionType = CONDITION_ENERGY;
			tickInterval = 10000;
		}
		else if (tmpName == "earthcondition" || tmpName == "poisoncondition")
		{
			conditionType = CONDITION_POISON;
			tickInterval = 5000;
		}
		else if (tmpName == "icecondition" || tmpName == "freezecondition")
		{
			conditionType = CONDITION_FREEZING;
			tickInterval = 8000;
		}
		else if (tmpName == "deathcondition" || tmpName == "cursecondition")
		{
			conditionType = CONDITION_CURSED;
			tickInterval = 4000;
		}
		else if (tmpName == "holycondition" || tmpName == "dazzlecondition")
		{
			conditionType = CONDITION_DAZZLED;
			tickInterval = 10000;
		}
		else if (tmpName == "drowncondition")
		{
			conditionType = CONDITION_DROWN;
			tickInterval = 5000;
		}

		if (readXMLInteger(node, "tick", intValue) && intValue > 0)
		{
			tickInterval = intValue;
		}

		int32_t startDamage = 0;
		int32_t minDamage = std::abs(sb.minCombatValue);
		int32_t maxDamage = std::abs(sb.maxCombatValue);

		if (readXMLInteger(node, "start", intValue))
		{
			startDamage = std::max(std::abs(intValue), minDamage);
		}

		if (Condition* condition = g_monsters.getDamageCondition(conditionType, maxDamage, minDamage, startDamage, tickInterval))
		{
			combat->setCondition(condition);
		}

		return true;
	}

	return false;
}

static bool parseSpecialConditionsHelper(const std::string& tmpName, pugi::xml_node node, Combat* combat, int32_t& intValue)
{
	if (!combat || !node)
	{
		return false;
	}

	if (tmpName == "speed")
	{
		int32_t speedChange = 0;
		int32_t duration = 10000;

		if (readXMLInteger(node, "duration", intValue))
		{
			duration = intValue;
		}

		enum Aggressive
		{
			NO,
			YES,
			AUTO
		} aggressive = AUTO;

		if (readXMLInteger(node, "self", intValue))
		{
			aggressive = static_cast<Aggressive>(intValue);
		}

		if (readXMLInteger(node, "speedchange", intValue))
		{
			speedChange = std::max(-1000, intValue);
		}

		std::vector<Outfit_t> outfits;

		for (pugi::xml_node tmpNode = node.first_child(); tmpNode; tmpNode = tmpNode.next_sibling())
		{
			if (!isElementName(tmpNode, "outfit"))
			{
				continue;
			}

			int32_t tmpInt = 0;

			if (readXMLInteger(tmpNode, "type", tmpInt))
			{
				Outfit_t outfit;
				outfit.lookType = tmpInt;

				int32_t tmpVal = 0;

				if (readXMLInteger(tmpNode, "head", tmpVal))
					outfit.lookHead = static_cast<uint8_t>(tmpVal);
				if (readXMLInteger(tmpNode, "body", tmpVal))
					outfit.lookBody = static_cast<uint8_t>(tmpVal);
				if (readXMLInteger(tmpNode, "legs", tmpVal))
					outfit.lookLegs = static_cast<uint8_t>(tmpVal);
				if (readXMLInteger(tmpNode, "feet", tmpVal))
					outfit.lookFeet = static_cast<uint8_t>(tmpVal);
				if (readXMLInteger(tmpNode, "addons", tmpVal))
					outfit.lookAddons = static_cast<uint8_t>(tmpVal);

				outfits.push_back(outfit);
			}

			if (readXMLInteger(tmpNode, "typeex", tmpInt) || readXMLInteger(tmpNode, "item", tmpInt))
			{
				Outfit_t outfit;
				outfit.lookTypeEx = tmpInt;
				outfits.push_back(outfit);
			}

			std::string strValue;
			if (readXMLString(tmpNode, "monster", strValue))
			{
				if (MonsterType* mType = g_monsters.getMonsterType(strValue))
				{
					outfits.push_back(mType->outfit);
				}
			}
		}

		ConditionType_t conditionType = CONDITION_PARALYZE;

		if (speedChange > 0)
		{
			conditionType = CONDITION_HASTE;
			if (aggressive == AUTO)
				aggressive = NO;
		}
		else if (aggressive == AUTO)
		{
			aggressive = YES;
		}

		if (ConditionSpeed* condition =
			dynamic_cast<ConditionSpeed*>(Condition::createCondition(CONDITIONID_COMBAT, conditionType, duration)))
		{
			condition->setFormulaVars(speedChange / 1000.0, 0.0, speedChange / 1000.0, 0.0);

			if (!outfits.empty())
			{
				condition->setOutfits(outfits);
			}

			combat->setCondition(condition);
			combat->setParam(COMBATPARAM_AGGRESSIVE, aggressive);
		}

		return true;
	}

	if (tmpName == "outfit")
	{
		std::vector<Outfit_t> outfits;
		int32_t duration = 10000;
		int32_t tmpInt = 0;

		for (pugi::xml_node tmpNode = node.first_child(); tmpNode; tmpNode = tmpNode.next_sibling())
		{
			if (!isElementName(tmpNode, "outfit"))
				continue;

			if (readXMLInteger(tmpNode, "type", tmpInt))
			{
				Outfit_t outfit;
				outfit.lookType = tmpInt;

				int32_t tmpVal = 0;

				if (readXMLInteger(tmpNode, "head", tmpVal))
					outfit.lookHead = static_cast<uint8_t>(tmpVal);
				if (readXMLInteger(tmpNode, "body", tmpVal))
					outfit.lookBody = static_cast<uint8_t>(tmpVal);
				if (readXMLInteger(tmpNode, "legs", tmpVal))
					outfit.lookLegs = static_cast<uint8_t>(tmpVal);
				if (readXMLInteger(tmpNode, "feet", tmpVal))
					outfit.lookFeet = static_cast<uint8_t>(tmpVal);
				if (readXMLInteger(tmpNode, "addons", tmpVal))
					outfit.lookAddons = static_cast<uint8_t>(tmpVal);

				outfits.push_back(outfit);
			}

			if (readXMLInteger(tmpNode, "typeex", tmpInt) || readXMLInteger(tmpNode, "item", tmpInt))
			{
				Outfit_t outfit;
				outfit.lookTypeEx = tmpInt;
				outfits.push_back(outfit);
			}

			std::string strValue;
			if (readXMLString(tmpNode, "monster", strValue))
			{
				if (MonsterType* mType = g_monsters.getMonsterType(strValue))
				{
					outfits.push_back(mType->outfit);
				}
			}
		}

		if (outfits.empty())
		{
			if (readXMLInteger(node, "type", tmpInt))
			{
				Outfit_t outfit;
				outfit.lookType = tmpInt;

				int32_t tmpVal = 0;

				if (readXMLInteger(node, "head", tmpVal))
					outfit.lookHead = static_cast<uint8_t>(tmpVal);
				if (readXMLInteger(node, "body", tmpVal))
					outfit.lookBody = static_cast<uint8_t>(tmpVal);
				if (readXMLInteger(node, "legs", tmpVal))
					outfit.lookLegs = static_cast<uint8_t>(tmpVal);
				if (readXMLInteger(node, "feet", tmpVal))
					outfit.lookFeet = static_cast<uint8_t>(tmpVal);
				if (readXMLInteger(node, "addons", tmpVal))
					outfit.lookAddons = static_cast<uint8_t>(tmpVal);

				outfits.push_back(outfit);
			}

			if (readXMLInteger(node, "typeex", tmpInt) || readXMLInteger(node, "item", tmpInt))
			{
				Outfit_t outfit;
				outfit.lookTypeEx = tmpInt;
				outfits.push_back(outfit);
			}

			std::string strValue;
			if (readXMLString(node, "monster", strValue))
			{
				if (MonsterType* mType = g_monsters.getMonsterType(strValue))
				{
					outfits.push_back(mType->outfit);
				}
			}
		}

		if (!outfits.empty())
		{
			if (readXMLInteger(node, "duration", intValue))
			{
				duration = intValue;
			}

			bool aggressive = false;
			if (readXMLInteger(node, "self", intValue))
			{
				aggressive = (intValue != 0);
			}

			if (ConditionOutfit* condition =
				dynamic_cast<ConditionOutfit*>(Condition::createCondition(CONDITIONID_COMBAT, CONDITION_OUTFIT, duration)))
			{
				condition->setOutfits(outfits);
				combat->setCondition(condition);
				combat->setParam(COMBATPARAM_AGGRESSIVE, aggressive);
			}
		}

		return true;
	}

	if (tmpName == "invisible")
	{
		int32_t duration = 10000;

		if (readXMLInteger(node, "duration", intValue))
		{
			duration = intValue;
		}

		bool aggressive = false;
		if (readXMLInteger(node, "self", intValue))
		{
			aggressive = (intValue != 0);
		}

		if (Condition* condition = Condition::createCondition(CONDITIONID_COMBAT, CONDITION_INVISIBLE, duration))
		{
			combat->setParam(COMBATPARAM_AGGRESSIVE, aggressive);
			combat->setCondition(condition);
		}

		return true;
	}

	if (tmpName == "drunk")
	{
		int32_t duration = 10000;
		int32_t subId = 0;

		if (readXMLInteger(node, "duration", intValue))
		{
			duration = intValue;
		}
		if (readXMLInteger(node, "subid", intValue))
		{
			subId = intValue;
		}

		if (Condition* condition = Condition::createCondition(CONDITIONID_COMBAT, CONDITION_DRUNK, duration, 0, false, subId))
		{
			combat->setCondition(condition);
		}

		return true;
	}

	if (tmpName == "strength")
	{
		return true;
	}

	if (tmpName == "effect")
	{
		return true;
	}

	return false;
}

static bool parseSkillsAndAttributesHelper(pugi::xml_node node, Combat* combat, spellBlock_t& /*sb*/, int32_t& intValue)
{
	if (!combat || !node)
	{
		return false;
	}

	std::string tmpName;
	readXMLString(node, "name", tmpName);
	tmpName = asLowerCaseString(tmpName);

	if (tmpName != "skills" && tmpName != "attributes")
	{
		return false;
	}

	uint32_t duration = 10000;
	uint32_t subId = 0;

	if (readXMLInteger(node, "duration", intValue))
	{
		duration = intValue;
	}
	if (readXMLInteger(node, "subid", intValue))
	{
		subId = intValue;
	}

	intValue = 0;
	ConditionParam_t param = CONDITIONPARAM_BUFF;

	if (readXMLInteger(node, "melee", intValue))
		param = CONDITIONPARAM_SKILL_MELEE;
	else if (readXMLInteger(node, "fist", intValue))
		param = CONDITIONPARAM_SKILL_FIST;
	else if (readXMLInteger(node, "club", intValue))
		param = CONDITIONPARAM_SKILL_CLUB;
	else if (readXMLInteger(node, "axe", intValue))
		param = CONDITIONPARAM_SKILL_AXE;
	else if (readXMLInteger(node, "sword", intValue))
		param = CONDITIONPARAM_SKILL_SWORD;
	else if (readXMLInteger(node, "distance", intValue) || readXMLInteger(node, "dist", intValue))
		param = CONDITIONPARAM_SKILL_DISTANCE;
	else if (readXMLInteger(node, "shielding", intValue) || readXMLInteger(node, "shield", intValue))
		param = CONDITIONPARAM_SKILL_SHIELD;
	else if (readXMLInteger(node, "fishing", intValue) || readXMLInteger(node, "fish", intValue))
		param = CONDITIONPARAM_SKILL_FISHING;
	else if (readXMLInteger(node, "meleePercent", intValue))
		param = CONDITIONPARAM_SKILL_MELEEPERCENT;
	else if (readXMLInteger(node, "fistPercent", intValue))
		param = CONDITIONPARAM_SKILL_FISTPERCENT;
	else if (readXMLInteger(node, "clubPercent", intValue))
		param = CONDITIONPARAM_SKILL_CLUBPERCENT;
	else if (readXMLInteger(node, "axePercent", intValue))
		param = CONDITIONPARAM_SKILL_AXEPERCENT;
	else if (readXMLInteger(node, "swordPercent", intValue))
		param = CONDITIONPARAM_SKILL_SWORDPERCENT;
	else if (readXMLInteger(node, "distancePercent", intValue) || readXMLInteger(node, "distPercent", intValue))
		param = CONDITIONPARAM_SKILL_DISTANCEPERCENT;
	else if (readXMLInteger(node, "shieldingPercent", intValue) || readXMLInteger(node, "shieldPercent", intValue))
		param = CONDITIONPARAM_SKILL_SHIELDPERCENT;
	else if (readXMLInteger(node, "fishingPercent", intValue) || readXMLInteger(node, "fishPercent", intValue))
		param = CONDITIONPARAM_SKILL_FISHINGPERCENT;
	else if (readXMLInteger(node, "maxhealth", intValue))
		param = CONDITIONPARAM_STAT_MAXHEALTHPERCENT;
	else if (readXMLInteger(node, "maxmana", intValue))
		param = CONDITIONPARAM_STAT_MAXMANAPERCENT;
	else if (readXMLInteger(node, "soul", intValue))
		param = CONDITIONPARAM_STAT_SOULPERCENT;
	else if (readXMLInteger(node, "magiclevel", intValue) || readXMLInteger(node, "maglevel", intValue))
		param = CONDITIONPARAM_STAT_MAGICLEVELPERCENT;
	else if (readXMLInteger(node, "maxhealthPercent", intValue))
		param = CONDITIONPARAM_STAT_MAXHEALTHPERCENT;
	else if (readXMLInteger(node, "maxmanaPercent", intValue))
		param = CONDITIONPARAM_STAT_MAXMANAPERCENT;
	else if (readXMLInteger(node, "soulPercent", intValue))
		param = CONDITIONPARAM_STAT_SOULPERCENT;
	else if (readXMLInteger(node, "magiclevelPercent", intValue) || readXMLInteger(node, "maglevelPercent", intValue))
		param = CONDITIONPARAM_STAT_MAGICLEVELPERCENT;

	if (param == CONDITIONPARAM_BUFF)
	{
		return false;
	}

	if (ConditionAttributes* condition = dynamic_cast<ConditionAttributes*>(
		Condition::createCondition(CONDITIONID_COMBAT, CONDITION_ATTRIBUTES, duration, 0, false, subId)))
	{
		condition->setParam(param, intValue);
		combat->setCondition(condition);
		return true;
	}

	return false;
}

static bool parseFieldsHelper(const std::string& tmpName, Combat* combat)
{
	if (!combat)
	{
		return false;
	}

	if (tmpName == "firefield")
	{
		combat->setParam(COMBATPARAM_CREATEITEM, ITEM_FIREFIELD);
		return true;
	}
	if (tmpName == "poisonfield")
	{
		combat->setParam(COMBATPARAM_CREATEITEM, ITEM_POISONFIELD);
		return true;
	}
	if (tmpName == "energyfield")
	{
		combat->setParam(COMBATPARAM_CREATEITEM, ITEM_ENERGYFIELD);
		return true;
	}

	return false;
}

static void finalizeCombatSpellHelper(pugi::xml_node node, std::unique_ptr<Combat> combatPtr, CombatSpell*& combatSpell, spellBlock_t& sb,
	bool needTarget, bool needDirection, const std::string& description)
{
	Combat* combat = combatPtr.get();
	if (!combat)
	{
		std::clog << "[Error - Monsters::deserializeSpell] " << description << " - finalizeCombatSpellHelper received null Combat."
			<< std::endl;
		return;
	}

	combat->setPlayerCombatValues(
		FORMULA_VALUE, static_cast<double>(sb.minCombatValue), 0.0, static_cast<double>(sb.maxCombatValue), 0.0, 0.0, 0.0, 0.0, 0.0, 0, 0);

	for (pugi::xml_node attributeNode = node.first_child(); attributeNode; attributeNode = attributeNode.next_sibling())
	{
		if (std::strcmp(attributeNode.name(), "attribute") == 0)
		{

			std::string key;
			if (!readXMLString(attributeNode, "key", key))
			{
				continue;
			}

			std::string tmpStrValue = asLowerCaseString(key);
			std::string value;
			if (!readXMLString(attributeNode, "value", value))
			{
				continue;
			}

			if (tmpStrValue == "shooteffect")
			{
				const ShootEffect_t shoot = getShootType(value);
				if (shoot != SHOOT_EFFECT_UNKNOWN)
				{
					combat->setParam(COMBATPARAM_DISTANCEEFFECT, shoot);
				}
				else
				{
					std::clog << "[Warning - Monsters::deserializeSpell] " << description << " - Unknown shootEffect: " << value
						<< std::endl;
				}
			}
			else if (tmpStrValue == "areaeffect")
			{
				const MagicEffect_t effect = getMagicEffect(value);
				if (effect != MAGIC_EFFECT_UNKNOWN)
				{
					combat->setParam(COMBATPARAM_EFFECT, effect);
				}
				else
				{
					std::clog << "[Warning - Monsters::deserializeSpell] " << description << " - Unknown areaEffect: " << value
						<< std::endl;
				}
			}
		}
	}

	combatSpell = new CombatSpell(combatPtr.release(), needTarget, needDirection);
	if (!combatSpell)
	{
		std::clog << "[Error - Monsters::deserializeSpell] " << description << " - Failed to create CombatSpell." << std::endl;
		return;
	}
}
}

bool Monsters::loadLoot(pugi::xml_node node, LootBlock& lootBlock)
{
	if (!node)
		return false;

	bool hasContainer = false;
	std::string strValue;
	if (readXMLString(node, "id", strValue) || readXMLString(node, "ids", strValue))
	{
		IntegerVec idsVec;
		parseIntegerVec(strValue, idsVec);

		lootBlock.ids.reserve(idsVec.size());
		for (auto id : idsVec)
		{
			if (id <= 0 || id > std::numeric_limits<uint16_t>::max())
			{
				std::clog << "[Warning - Monsters::loadLoot] Invalid item ID " << id << "." << std::endl;
				return false;
			}
			lootBlock.ids.push_back(static_cast<uint16_t>(id));
			if (Item::items[id].isContainer())
				hasContainer = true;
		}
	}
	else if (readXMLString(node, "name", strValue) || readXMLString(node, "names", strValue))
	{
		StringVec names = explodeString(strValue, ";");
		lootBlock.ids.reserve(names.size());

		for (auto& name : names)
		{
			trimString(name);
			bool ambiguous = false;
			const int32_t tmp = Item::items.getItemIdByName(name, &ambiguous);
			if (tmp <= 0 || tmp > std::numeric_limits<uint16_t>::max())
			{
				std::clog << "[Warning - Monsters::loadLoot] Item name '" << name << "' "
					<< (ambiguous ? "matches multiple item IDs; use an explicit ID." : "was not found or has an invalid ID.")
					<< std::endl;
				return false;
			}

			lootBlock.ids.push_back(static_cast<uint16_t>(tmp));
			if (Item::items[tmp].isContainer())
				hasContainer = true;
		}
	}

	if (lootBlock.ids.empty())
		return false;

	if (hasContainer)
		loadChildLoot(node, lootBlock);

	int32_t intValue;
	if (readXMLInteger(node, "count", intValue) || readXMLInteger(node, "countmax", intValue))
	{
		if (intValue < 1 || intValue > std::numeric_limits<uint16_t>::max())
		{
			std::clog << "[Warning - Monsters::loadLoot] Invalid loot count " << intValue << "." << std::endl;
		}
		lootBlock.count =
			static_cast<uint16_t>(std::max(1, std::min(intValue, static_cast<int32_t>(std::numeric_limits<uint16_t>::max()))));
	}
	else
	{
		lootBlock.count = 1;
	}

	lootBlock.chance = (readXMLInteger(node, "chance", intValue) || readXMLInteger(node, "chance1", intValue))
		? std::min(MAX_LOOTCHANCE, std::abs(intValue))
		: MAX_LOOTCHANCE;

	if (readXMLInteger(node, "subtype", intValue) || readXMLInteger(node, "subType", intValue))
	{
		lootBlock.subType = intValue;
	}
	if (readXMLInteger(node, "actionId", intValue) || readXMLInteger(node, "actionid", intValue) || readXMLInteger(node, "aid", intValue))
	{
		lootBlock.actionId = intValue;
	}
	if (readXMLInteger(node, "uniqueId", intValue) || readXMLInteger(node, "uniqueid", intValue) || readXMLInteger(node, "uid", intValue))
	{
		lootBlock.uniqueId = intValue;
	}
	if (readXMLString(node, "text", strValue))
	{
		lootBlock.text = std::move(strValue);
	}

	return true;
}

bool Monsters::loadChildLoot(pugi::xml_node node, LootBlock& parentBlock)
{
	if (!node)
		return false;

	for (pugi::xml_node p = node.first_child(); p; p = p.next_sibling())
	{
		if (std::strcmp(p.name(), "inside") == 0)
		{
			LootBlock childBlock;
			if (loadLoot(p, childBlock))
			{
				parentBlock.childLoot.emplace_back(std::move(childBlock));
			}
			else
			{
				for (pugi::xml_node child = p.first_child(); child; child = child.next_sibling())
				{
					if (child.type() != pugi::node_element)
						continue;

					LootBlock entry;
					if (loadLoot(child, entry))
						parentBlock.childLoot.emplace_back(std::move(entry));
					else
						std::clog << "[Warning - Monsters::loadChildLoot] Failed to load nested loot entry." << std::endl;
				}
			}
		}
	}

	return true;
}

MonsterType* Monsters::getMonsterType(const std::string& name)
{
	uint32_t mid = getIdByName(name);
	if (mid != 0)
	{
		return getMonsterType(mid);
	}

	return nullptr;
}

MonsterType* Monsters::getMonsterType(uint32_t mid)
{
	auto it = monsters.find(mid);
	if (it != monsters.end())
	{
		return it->second;
	}

	return nullptr;
}

uint32_t Monsters::getIdByName(const std::string& name)
{
	const std::string lowered = asLowerCaseString(name);
	auto it = monsterNames.find(lowered);
	if (it != monsterNames.end())
	{
		return it->second;
	}

	return 0;
}

std::vector<std::string> Monsters::getMonsterNames() const
{
	std::vector<std::string> names;
	names.reserve(monsterNames.size());
	for (const auto& entry : monsterNames)
		names.push_back(entry.first);

	return names;
}

Monsters::~Monsters()
{
	loaded = false;
	for (auto& it : monsters)
	{
		delete it.second;
	}
	monsters.clear();
	for (MonsterType* type : retiredMonsterTypes)
		delete type;
}
