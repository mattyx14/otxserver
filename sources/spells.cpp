/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Spells: Handles instant spells, rune spells, conjure spells, exhaustion rules,
 * casting validation, vocation restrictions, and Lua spell execution.
 */

#include "otpch.h"
#include "const.h"

#include "spells.h"
#include "tools.h"

#include "house.h"
#include "housetile.h"
#include "combat.h"

#include "monsters.h"
#include "monster.h"
#include "configmanager.h"
#include "game.h"

extern Game g_game;
extern Spells* g_spells;
extern Monsters g_monsters;
extern ConfigManager g_config;

Spells::Spells() : m_interface("Spell Interface"), spellId(0)
{
	m_interface.initState();
}

bool Spells::reloadGlobal()
{
	if (LuaInterface::hasActiveEnv())
	{
		std::clog << "[Error - Spells::reloadGlobal] Cannot reload synchronously while a Lua callback is active." << std::endl;
		return false;
	}

	Spells* previous = g_spells;
	++previous->revision;
	auto replacement = std::make_unique<Spells>();
	g_spells = replacement.get();
	if (!replacement->loadFromXml())
	{
		g_spells = previous;
		return false;
	}

	g_monsters.invalidateSpells();
	g_spells = replacement.release();
	delete previous;
	return true;
}

ReturnValue Spells::onPlayerSay(Player* player, const std::string& words)
{
	if (!player)
	{
		return RET_NOTPOSSIBLE;
	}

	if (player->isRemoved())
	{
		return RET_NOTPOSSIBLE;
	}

	std::string reWords = words;
	trimString(reWords);

	InstantSpell* instantSpell = getInstantSpell(reWords);
	if (!instantSpell)
	{
		return RET_NOTPOSSIBLE;
	}

	const size_t size = instantSpell->getWords().length();
	std::string param;

	if (instantSpell->getHasParam() && reWords.size() > size)
	{
		if (reWords[size] == ' ')
		{
			if (size + 1 < reWords.size() && reWords[size + 1] == '"')
			{
				const size_t quote2 = reWords.find('"', size + 2);
				if (quote2 != std::string::npos && quote2 > size + 1)
				{
					param.assign(reWords, size + 2, quote2 - (size + 2));
				}
			}
			else
			{
				param.assign(reWords, size + 1, reWords.size() - (size + 1));
				trimString(param);
			}
		}
	}

	if (!instantSpell->castInstant(player, param))
	{
		return RET_NEEDEXCHANGE;
	}

	MessageClasses type = MSG_SPEAK_SAY;
	if (g_config.getBool(ConfigManager::EMOTE_SPELLS))
	{
		type = MSG_SPEAK_MONSTER_SAY;
	}

	if (!g_config.getBool(ConfigManager::SPELL_NAME_INSTEAD_WORDS))
	{
		if (g_config.getBool(ConfigManager::UNIFIED_SPELLS))
		{
			reWords = instantSpell->getWords();
			if (instantSpell->getHasParam() && !param.empty())
			{
				reWords += " \"" + param + "\"";
			}
		}

		return g_game.internalCreatureSay(player, type, reWords, player->isGhost(), nullptr, nullptr, 0, true) ? RET_NOERROR
			: RET_NOTPOSSIBLE;
	}

	const Position pos = player->getPosition();

	std::string ret = instantSpell->getName();
	if (!param.empty())
	{
		ret += ": " + param;
	}

	return g_game.internalCreatureSay(player, type, ret, player->isGhost(), nullptr, const_cast<Position*>(&pos), 0, true)
		? RET_NOERROR
		: RET_NOTPOSSIBLE;
}

void Spells::clear()
{
	clearEvents();
	m_interface.reInitState();
}

void Spells::clearEvents()
{
	++revision;
	for (auto& it : runes)
	{
		delete it.second;
	}

	runes.clear();

	for (auto& it : instants)
	{
		delete it.second;
	}

	instants.clear();

	instantsLookup.clear();
	instantsWithParam.clear();
	spellId = 0;
}

Event* Spells::getEvent(const std::string& nodeName)
{
	const std::string tmpNodeName = asLowerCaseString(nodeName);
	if (tmpNodeName == "rune")
	{
		return new RuneSpell(&m_interface);
	}

	if (tmpNodeName == "instant")
	{
		return new InstantSpell(&m_interface);
	}

	if (tmpNodeName == "conjure")
	{
		return new ConjureSpell(&m_interface);
	}

	return nullptr;
}

bool Spells::registerEvent(Event* event, pugi::xml_node, bool override)
{
	if (auto* instant = dynamic_cast<InstantSpell*>(event))
	{
		const std::string lowerWords = asLowerCaseString(instant->getWords());
		auto it = instants.find(lowerWords);
		instant->setId(spellId++);

		if (it == instants.end())
		{
			++revision;
			instants[lowerWords] = instant;
			instantsLookup[lowerWords] = instant;

			if (instant->getHasParam())
			{
				instantsWithParam[lowerWords] = instant;
			}

			return true;
		}

		if (override)
		{
			++revision;
			delete it->second;
			it->second = instant;
			instantsLookup[lowerWords] = instant;

			if (instant->getHasParam())
			{
				instantsWithParam[lowerWords] = instant;
			}
			else
			{
				instantsWithParam.erase(lowerWords);
			}

			return true;
		}

		std::clog << "[Warning - Spells::registerEvent] Duplicate registered instant spell with words: " << instant->getWords()
			<< std::endl;
		return false;
	}

	if (auto* rune = dynamic_cast<RuneSpell*>(event))
	{
		const uint32_t runeId = rune->getRuneItemId();
		auto it = runes.find(runeId);
		rune->setId(spellId++);

		if (it == runes.end())
		{
			++revision;
			runes[runeId] = rune;
			return true;
		}

		if (override)
		{
			++revision;
			delete it->second;
			it->second = rune;
			return true;
		}

		std::clog << "[Warning - Spells::registerEvent] Duplicate registered rune with id: " << runeId << std::endl;
		return false;
	}

	return false;
}

Spell* Spells::getSpellByName(const std::string& name)
{
	if (name.empty())
	{
		return nullptr;
	}

	if (auto* spell = getRuneSpellByName(name))
	{
		return spell;
	}
	if (auto* spell = getInstantSpellByName(name))
	{
		return spell;
	}
	return nullptr;
}

RuneSpell* Spells::getRuneSpell(uint32_t id)
{
	if (id == 0)
	{
		return nullptr;
	}

	auto it = runes.find(id);
	if (it != runes.end())
	{
		return it->second;
	}
	return nullptr;
}

RuneSpell* Spells::getRuneSpellByName(const std::string& name)
{
	if (name.empty())
	{
		return nullptr;
	}

	for (auto& it : runes)
	{
		if (!it.second)
		{
			continue;
		}
		if (iequals(it.second->getName(), name))
		{
			return it.second;
		}
	}
	return nullptr;
}

InstantSpell* Spells::getInstantSpell(const std::string& words)
{
	if (words.empty())
	{
		return nullptr;
	}

	std::string lower = words;
	lower = asLowerCaseString(lower);

	auto eit = instantsLookup.find(lower);
	if (eit != instantsLookup.end())
	{
		return eit->second;
	}

	InstantSpell* result = nullptr;
	for (auto& it : instantsWithParam)
	{
		const std::string& w = it.first;
		if (w.empty())
		{
			continue;
		}
		if (lower.size() < w.size())
		{
			continue;
		}
		if (strncasecmp(w.c_str(), lower.c_str(), w.size()) == 0)
		{
			if (!result || w.size() > result->getWords().length())
			{
				result = it.second;
			}
		}
	}

	if (result)
	{
		const size_t baseLen = result->getWords().length();
		if (lower.length() > baseLen)
		{
			const std::string param = words.substr(baseLen);
			if (param.empty() || param[0] != ' ')
			{
				return nullptr;
			}
		}
	}

	return result;
}

std::vector<const InstantSpell*> Spells::getInstantSpellsForVocation(uint32_t vocationId) const
{
	std::vector<const InstantSpell*> result;
	for (const auto& entry : instants)
	{
		const InstantSpell* spell = entry.second;
		if (spell && spell->isEnabled() && spell->isVocationAllowed(vocationId))
			result.push_back(spell);
	}
	return result;
}

uint32_t Spells::getInstantSpellCount(const Player* player)
{
	if (!player || player->isRemoved())
	{
		return 0;
	}

	uint32_t count = 0;
	for (auto& it : instants)
	{
		if (!it.second)
		{
			continue;
		}
		if (it.second->canCast(player))
		{
			++count;
		}
	}
	return count;
}

InstantSpell* Spells::getInstantSpellByIndex(const Player* player, uint32_t index)
{
	if (!player || player->isRemoved())
	{
		return nullptr;
	}

	uint32_t count = 0;
	for (auto& it : instants)
	{
		InstantSpell* instantSpell = it.second;
		if (!instantSpell)
		{
			continue;
		}
		if (!instantSpell->canCast(player))
		{
			continue;
		}

		if (count == index)
		{
			return instantSpell;
		}
		++count;
	}
	return nullptr;
}

InstantSpell* Spells::getInstantSpellByName(const std::string& name)
{
	if (name.empty())
	{
		return nullptr;
	}

	const char* cName = name.c_str();
	for (auto& it : instants)
	{
		if (!it.second)
		{
			continue;
		}
		if (strcasecmp(cName, it.second->getName().c_str()) == 0)
		{
			return it.second;
		}
	}
	return nullptr;
}

Position Spells::getCasterPosition(Creature* creature, Direction dir)
{
	if (!creature)
	{
		return Position();
	}
	return getNextPosition(dir, creature->getPosition());
}

bool BaseSpell::castSpell(Creature* creature)
{
	if (!creature)
	{
		return false;
	}

	Monster* monster = creature->getMonster();
	bool success = true;
	CreatureEventList castEvents = creature->getCreatureEvents(CREATURE_EVENT_CAST);
	for (auto* event : castEvents)
	{
		if (!event)
		{
			continue;
		}
		if (!event->executeCast(creature) && success)
		{
			success = false;
		}
		if (monster && !monster->validateDirectionalCast(this))
			return false;
	}
	return success;
}

bool BaseSpell::castSpell(Creature* creature, Creature* target)
{
	if (!creature || !target)
	{
		return false;
	}

	Monster* monster = creature->getMonster();
	bool success = true;
	CreatureEventList castEvents = creature->getCreatureEvents(CREATURE_EVENT_CAST);
	for (auto* event : castEvents)
	{
		if (!event)
		{
			continue;
		}
		if (!event->executeCast(creature, target) && success)
		{
			success = false;
		}
		if (monster && !monster->validateDirectionalCast(this))
			return false;
	}
	return success;
}

CombatSpell::CombatSpell(Combat* _combat, bool _needTarget, bool _needDirection)
	: Event(g_spells ? &g_spells->getInterface() : nullptr), needDirection(_needDirection), needTarget(_needTarget), combat(_combat)
{
}

bool CombatSpell::requiresTargetDirection() const
{
	return needDirection && !needTarget && combat && combat->hasArea();
}

DirectionalAreaMatch CombatSpell::getDirectionalAreaMatch(const Creature* creature, const Creature* target, Direction direction) const
{
	if (!creature || !target || !requiresTargetDirection() || isScripted())
		return DirectionalAreaMatch::Unknown;

	const Position& center = creature->getPosition();
	const Position anchor = getNextPosition(direction, center);
	bool inside = false;
	if (!combat->areaContains(center, anchor, target->getPosition(), inside))
		return DirectionalAreaMatch::Unknown;
	if (inside)
	{
		const Tile* tile = g_game.getTile(anchor);
		inside = anchor.z < MAP_MAX_LAYERS &&
			(!tile || (!tile->hasBlockingPropertyForCreature(BLOCKPROJECTILE, creature) && !tile->hasFlag(TILESTATE_FLOORCHANGE) &&
				!tile->getTeleportItem())) && g_game.isSightClear(anchor, target->getPosition(), true, creature);
	}
	return inside ? DirectionalAreaMatch::Inside : DirectionalAreaMatch::Outside;
}

CombatSpell::~CombatSpell()
{
	// Script combat objects are owned by the shared script environment registry.
	if (!isScripted())
		delete combat;
	combat = nullptr;
}

bool CombatSpell::loadScriptCombat()
{
	if (m_interface->reserveEnv())
	{
		ScriptEnviroment* env = m_interface->getEnv();
		if (env)
		{
			combat = env->getCombatObject(env->getLastCombatId());
			env->resetCallback();
		}
		m_interface->releaseEnv();
	}

	if (!combat)
	{
		std::clog << "[Error - CombatSpell::loadScriptCombat] Failed to load combat object." << std::endl;
	}
	return combat != nullptr;
}

bool CombatSpell::castSpell(Creature* creature)
{
	if (!creature)
	{
		return false;
	}

	if (!BaseSpell::castSpell(creature))
	{
		return false;
	}

	const Position pos = needDirection ? Spells::getCasterPosition(creature, creature->getDirection()) : creature->getPosition();

	if (isScripted())
	{
		LuaVariant var;
		var.type = VARIANT_POSITION;
		var.pos = pos;
		return executeCastSpell(creature, var);
	}

	if (!combat)
	{
		std::clog << "[Error - CombatSpell::castSpell] Combat object is null." << std::endl;
		return false;
	}

	combat->doCombat(creature, pos);
	return true;
}

bool CombatSpell::castSpell(Creature* creature, Creature* target)
{
	if (!creature || !target)
	{
		return false;
	}
	const int32_t hitChance = monsterHitChance;
	const ShootEffect_t shootEffect = monsterShootEffect;
	Monster* monster = hitChance >= 0 ? creature->getMonster() : nullptr;
	const bool targetedShot = monster && creature != target;
	MonsterType* monsterType = monster ? monster->getMonsterType() : nullptr;
	Spells* registry = g_spells;
	const uint64_t monsterRevision = monsterType ? monsterType->spellRevision : 0;
	const uint64_t registryRevision = registry ? registry->getRevision() : 0;
	const uint32_t casterId = creature->getID(), targetId = target->getID();
	const Position casterPosition = creature->getPosition(), targetPosition = target->getPosition();
	auto validShot = [&]()
	{
		return monster && g_game.getCreatureByID(casterId) == creature && g_game.getCreatureByID(targetId) == target &&
			!creature->isRemoved() && creature->getHealth() > 0 && !target->isRemoved() && target->getHealth() > 0 &&
			(!targetedShot || monster->getAttackedCreature() == target) && monster->getMonsterType() == monsterType && monsterType &&
			monsterType->spellRevision == monsterRevision && g_spells == registry && registry &&
			registry->getRevision() == registryRevision && creature->getPosition() == casterPosition &&
			target->getPosition() == targetPosition && (!targetedShot || g_game.isSightClear(casterPosition, targetPosition, true, creature));
	};

	if (!BaseSpell::castSpell(creature, target))
	{
		return false;
	}
	if (monster)
	{
		if (!validShot())
			return false;
		if (targetedShot && random_range(1, 100) > hitChance)
		{
			const bool allowed = Combat::canDoCombat(creature, target, true) == RET_NOERROR;
			if (!allowed || !validShot())
				return false;
			Combat::addDistanceEffect(creature, casterPosition, targetPosition, shootEffect);
			if (!creature->isGhost() || g_config.getBool(ConfigManager::GHOST_SPELL_EFFECTS))
				g_game.addMagicEffect(targetPosition, MAGIC_EFFECT_POFF);
			return true;
		}
	}

	if (!combat)
	{
		std::clog << "[Error - CombatSpell::castSpell] Combat object is null." << std::endl;
		return false;
	}

	if (isScripted())
	{
		LuaVariant var;

		if (combat->hasArea())
		{
			var.type = VARIANT_POSITION;

			if (needTarget)
			{
				var.pos = target->getPosition();
			}
			else
			{
				var.pos = needDirection ? Spells::getCasterPosition(creature, creature->getDirection()) : creature->getPosition();
			}
		}
		else
		{
			var.type = VARIANT_NUMBER;
			var.number = target->getID();
		}

		return executeCastSpell(creature, var);
	}

	if (combat->hasArea())
	{
		if (!needTarget)
		{
			return castSpell(creature);
		}

		combat->doCombat(creature, target->getPosition());
	}
	else
	{
		combat->doCombat(creature, target);
	}

	return true;
}

bool CombatSpell::executeCastSpell(Creature* creature, const LuaVariant& var)
{
	if (!creature)
	{
		return false;
	}

	if (!m_interface->reserveEnv())
	{
		std::clog << "[Error - CombatSpell::executeCastSpell] Call stack overflow." << std::endl;
		return false;
	}

	ScriptEnviroment* env = m_interface->getEnv();
	if (!env)
	{
		std::clog << "[Error - CombatSpell::executeCastSpell] Script environment is null." << std::endl;
		m_interface->releaseEnv();
		return false;
	}

	if (m_scripted == EVENT_SCRIPT_BUFFER)
	{
		env->setRealPos(creature->getPosition());

		std::ostringstream scriptstream;
		scriptstream << "local cid = " << env->addThing(creature) << '\n';
		env->streamVariant(scriptstream, "var", var);

		scriptstream << *m_scriptData;

		bool result = true;
		if (m_interface->loadBuffer(scriptstream.str()))
		{
			lua_State* L = m_interface->getState();
			result = m_interface->getGlobalBool(L, "_result", true);
		}

		m_interface->releaseEnv();
		return result;
	}

	env->setScriptId(m_scriptId, m_interface);
	env->setRealPos(creature->getPosition());

	lua_State* L = m_interface->getState();
	m_interface->pushFunction(m_scriptId);
	lua_pushinteger(L, env->addThing(creature));
	m_interface->pushVariant(L, var);

	const bool result = m_interface->callFunction(2);
	m_interface->releaseEnv();
	return result;
}

Spell::Spell()
	: spellId(0), level(0), magLevel(0), premium(false), learnable(false), enabled(true), scriptedMana(false), mana(0), manaPercent(0), soul(0), range(-1),
		exhaustion(1000), needTarget(false), needWeapon(false), blockingSolid(false), blockingCreature(false), selfTarget(false),
		isAggressive(true), groupExhaustions(), name()
{
	for (int32_t i = SKILL_FIRST; i <= SKILL_LAST; ++i)
	{
		skills[i] = 10;
	}
}

bool Spell::configureSpell(pugi::xml_node p)
{
	if (!p)
	{
		std::clog << "[Error - Spell::configureSpell] Null XML node." << std::endl;
		return false;
	}

	int32_t intValue = 0;
	std::string strValue;

	if (readXMLString(p, "name", strValue))
	{
		name = strValue;

		static const char* reservedList[] = {
			"melee",           "physical",       "poison",          "earth",         "fire",          "ice",
			"freeze",          "energy",         "drown",           "death",         "curse",         "holy",
			"lifedrain",       "manadrain",      "healing",         "speed",         "outfit",        "invisible",
			"drunk",           "firefield",      "poisonfield",     "energyfield",   "firecondition", "poisoncondition",
			"energycondition", "drowncondition", "freezecondition", "cursecondition"};

		for (const char* reserved : reservedList)
		{
			if (iequals(reserved, name))
			{
				std::clog << "[Error - Spell::configureSpell] Spell is using a reserved name: " << reserved << std::endl;
				return false;
			}
		}
	}
	else
	{
		std::clog << "[Error - Spell::configureSpell] Spell without name." << std::endl;
		return false;
	}

	if (readXMLInteger(p, "lvl", intValue) || readXMLInteger(p, "level", intValue))
	{
		level = intValue;
	}

	if (readXMLInteger(p, "maglv", intValue) || readXMLInteger(p, "magiclevel", intValue))
	{
		magLevel = intValue;
	}

	if (readXMLString(p, "skill", strValue) || readXMLString(p, "skills", strValue) || readXMLInteger(p, "skillpoints", intValue))
	{
		auto strVector = explodeString(strValue, ";");
		for (auto& entry : strVector)
		{
			auto tmpVector = explodeString(entry, ",");
			if (tmpVector.size() > 1)
			{
				int32_t skillId = std::atoi(tmpVector[0].c_str());
				int32_t skillValue = std::atoi(tmpVector[1].c_str());

				if (skillId == 0)
				{
					const skills_t resolvedId = getSkillId(tmpVector[0]);
					if (resolvedId >= SKILL_FIRST && resolvedId <= SKILL_LAST)
					{
						skills[resolvedId] = skillValue;
					}
				}
				else if (skillId >= SKILL_FIRST && skillId <= SKILL_LAST)
				{
					skills[skillId] = skillValue;
				}
			}
		}
	}

	if (readXMLInteger(p, "mana", intValue))
	{
		mana = intValue;
	}
	if (readXMLInteger(p, "manapercent", intValue))
	{
		manaPercent = intValue;
	}
	if (readXMLString(p, "scriptedmana", strValue))
	{
		scriptedMana = booleanString(strValue);
		if (scriptedMana && (!isInstant() || manaPercent != 0 || std::strcmp(p.attribute("event").as_string(), "script") != 0))
		{
			std::clog << "[Error - Spell::configureSpell] Scripted mana requires a scripted instant spell without manapercent: " << name << std::endl;
			return false;
		}
	}
	if (readXMLInteger(p, "soul", intValue))
	{
		soul = intValue;
	}
	if (readXMLInteger(p, "exhaustion", intValue))
	{
		exhaustion = intValue;
	}

	if (readXMLString(p, "enabled", strValue))
	{
		enabled = booleanString(strValue);
	}
	if (readXMLString(p, "prem", strValue) || readXMLString(p, "premium", strValue))
	{
		premium = booleanString(strValue);
	}
	if (readXMLString(p, "needtarget", strValue))
	{
		needTarget = booleanString(strValue);
	}
	if (readXMLString(p, "needweapon", strValue))
	{
		needWeapon = booleanString(strValue);
	}
	if (readXMLString(p, "selftarget", strValue))
	{
		selfTarget = booleanString(strValue);
	}
	if (readXMLString(p, "needlearn", strValue))
	{
		learnable = booleanString(strValue);
	}

	if (readXMLInteger(p, "range", intValue))
	{
		range = intValue;
	}

	if (readXMLString(p, "blocktype", strValue))
	{
		const std::string tmp = asLowerCaseString(strValue);

		if (tmp == "all")
		{
			blockingCreature = true;
			blockingSolid = true;
		}
		else if (tmp == "solid")
		{
			blockingSolid = true;
		}
		else if (tmp == "creature")
		{
			blockingCreature = true;
		}
		else
		{
			std::clog << "[Warning - Spell::configureSpell] Blocktype \"" << strValue << "\" does not exist." << std::endl;
		}
	}
	else if (readXMLString(p, "blocking", strValue))
	{
		const bool value = booleanString(strValue);
		blockingCreature = value;
		blockingSolid = value;
	}

	if (readXMLString(p, "aggressive", strValue))
	{
		isAggressive = booleanString(strValue);
	}

	std::string error;
	for (pugi::xml_node vocationNode = p.first_child(); vocationNode; vocationNode = vocationNode.next_sibling())
	{
		if (!parseVocationNode(vocationNode, vocSpellMap, vocStringVec, error))
		{
			std::clog << "[Warning - Spell::configureSpell] Spell: " << name << ", " << error << std::endl;
		}
	}

	return true;
}

bool Spell::checkSpell(Player* player) const
{
	if (!player)
	{
		return false;
	}

	if (player->hasFlag(PlayerFlag_CannotUseSpells))
		return false;

	if (player->hasFlag(PlayerFlag_IgnoreSpellCheck))
		return true;

	if (!isEnabled())
		return false;

	// Aggressive spell restrictions
	bool exhausted = false;
	if (isAggressive)
	{
		if (!player->hasFlag(PlayerFlag_IgnoreProtectionZone) && player->getZone() == ZONE_PROTECTION)
		{
			player->sendCancelMessage(RET_ACTIONNOTPERMITTEDINPROTECTIONZONE);
			return false;
		}

		if (player->checkLoginDelay())
		{
			player->sendCancelMessage(RET_YOUMAYNOTATTACKIMMEDIATELYAFTERLOGGINGIN);
			if (!player->isGhost())
			{
				player->sendMagicEffect(player->getPosition(), MAGIC_EFFECT_POFF);
				return false;
			}
		}

		if (player->hasCondition(CONDITION_EXHAUST, EXHAUST_COMBAT))
		{
			exhausted = true;
		}
	}
	else
	{
		if (player->hasCondition(CONDITION_EXHAUST, EXHAUST_HEALING))
			exhausted = true;
	}

	// Exhaustion checks
	if (exhausted && !player->hasFlag(PlayerFlag_HasNoExhaustion))
	{
		player->sendCancelMessage(RET_YOUAREEXHAUSTED);
		if (isInstant() && !player->isGhost())
		{
			player->sendMagicEffect(player->getPosition(), MAGIC_EFFECT_POFF);
			return false;
		}
	}

	// Premium check
	if (isPremium() && !player->isPremium())
	{
		player->sendCancelMessage(RET_YOUNEEDPREMIUMACCOUNT);
		if (!player->isGhost())
			player->sendMagicEffect(player->getPosition(), MAGIC_EFFECT_POFF);
		return false;
	}

	// Level / Magic level requirements
	if (g_config.getBool(ConfigManager::USE_RUNE_REQUIREMENTS))
	{
		if (player->getLevel() < static_cast<uint32_t>(level))
		{
			player->sendCancelMessage(RET_NOTENOUGHLEVEL);
			if (!player->isGhost())
				player->sendMagicEffect(player->getPosition(), MAGIC_EFFECT_POFF);
			return false;
		}

		if (player->getMagicLevel() < static_cast<uint32_t>(magLevel))
		{
			player->sendCancelMessage(RET_NOTENOUGHMAGICLEVEL);
			if (!player->isGhost())
				player->sendMagicEffect(player->getPosition(), MAGIC_EFFECT_POFF);
			return false;
		}
	}

	// Skill requirements
	for (int16_t i = SKILL_FIRST; i <= SKILL_LAST; ++i)
	{
		if (player->getSkill(static_cast<skills_t>(i), SKILL_LEVEL) < skills[i])
		{
			player->sendCancelMessage(RET_NOTENOUGHSKILL);
			if (!player->isGhost())
				player->sendMagicEffect(player->getPosition(), MAGIC_EFFECT_POFF);
			return false;
		}
	}

	// Mana requirement
	if (!scriptedMana && !player->hasFlag(PlayerFlag_HasInfiniteMana) && player->getMana() < getManaCost(player))
	{
		player->sendCancelMessage(RET_NOTENOUGHMANA);
		if (!player->isGhost())
			player->sendMagicEffect(player->getPosition(), MAGIC_EFFECT_POFF);
		return false;
	}

	// Soul requirement
	if (!player->hasFlag(PlayerFlag_HasInfiniteSoul) && player->getSoul() < soul)
	{
		player->sendCancelMessage(RET_NOTENOUGHSOUL);
		if (!player->isGhost())
			player->sendMagicEffect(player->getPosition(), MAGIC_EFFECT_POFF);
		return false;
	}

	// Learnable instant spell check
	if (isInstant() && isLearnable() && !player->hasLearnedInstantSpell(getName()))
	{
		player->sendCancelMessage(RET_YOUNEEDTOLEARNTHISSPELL);
		if (!player->isGhost())
			player->sendMagicEffect(player->getPosition(), MAGIC_EFFECT_POFF);
		return false;
	}

	// Vocation restriction
	if (!vocSpellMap.empty())
	{
		if (vocSpellMap.find(player->getVocationId()) == vocSpellMap.end())
		{
			player->sendCancelMessage(RET_YOURVOCATIONCANNOTUSETHISSPELL);
			if (!player->isGhost())
				player->sendMagicEffect(player->getPosition(), MAGIC_EFFECT_POFF);
			return false;
		}
	}

	// Weapon requirement
	if (needWeapon)
	{
		switch (player->getWeaponType())
		{
			case WEAPON_SWORD:
			case WEAPON_CLUB:
			case WEAPON_AXE:
			case WEAPON_FIST:
				break;

			default:
				player->sendCancelMessage(RET_YOUNEEDAWEAPONTOUSETHISSPELL);
				if (!player->isGhost())
					player->sendMagicEffect(player->getPosition(), MAGIC_EFFECT_POFF);
				return false;
		}
	}

	return true;
}

bool Spell::checkInstantSpell(Player* player, Creature* creature)
{
	if (!player || !creature)
		return false;

	if (player->isRemoved() || creature->isRemoved())
		return false;

	if (!checkSpell(player))
		return false;

	const Position toPos = creature->getPosition();
	const Position playerPos = player->getPosition();

	// Floor difference checks
	if (playerPos.z > toPos.z)
	{
		player->sendCancelMessage(RET_FIRSTGOUPSTAIRS);
		if (!player->isGhost())
			player->sendMagicEffect(playerPos, MAGIC_EFFECT_POFF);
		return false;
	}

	if (playerPos.z < toPos.z)
	{
		player->sendCancelMessage(RET_FIRSTGODOWNSTAIRS);
		if (!player->isGhost())
			player->sendMagicEffect(playerPos, MAGIC_EFFECT_POFF);
		return false;
	}

	Tile* tile = g_game.getTile(toPos);
	if (!tile)
	{
		tile = new StaticTile(toPos.x, toPos.y, toPos.z);
		if (!tile)
		{
			player->sendCancelMessage(RET_NOTPOSSIBLE);
			return false;
		}
		g_game.setTile(tile);
	}

	const ReturnValue ret = Combat::canDoCombat(player, tile, isAggressive, false);
	if (ret != RET_NOERROR)
	{
		player->sendCancelMessage(ret);
		if (!player->isGhost())
			player->sendMagicEffect(playerPos, MAGIC_EFFECT_POFF);
		return false;
	}

	// Blocking checks
	if (blockingCreature)
	{
		player->sendCancelMessage(RET_NOTENOUGHROOM);
		if (!player->isGhost())
			player->sendMagicEffect(playerPos, MAGIC_EFFECT_POFF);
		return false;
	}

	if (blockingSolid && tile->hasBlockingPropertyForCreature(BLOCKSOLID, player))
	{
		player->sendCancelMessage(RET_NOTENOUGHROOM);
		if (!player->isGhost())
			player->sendMagicEffect(playerPos, MAGIC_EFFECT_POFF);
		return false;
	}

	// Area spells without target
	if (!needTarget)
	{
		if (g_config.getBool(ConfigManager::USE_BLACK_SKULL))
		{
			if (!isAggressive || player->getSkull() != SKULL_BLACK)
				return true;
		}
		else
		{
			return true;
		}

		player->sendCancelMessage(RET_YOUMAYNOTCASTAREAONBLACKSKULL);
		if (!player->isGhost())
			player->sendMagicEffect(playerPos, MAGIC_EFFECT_POFF);
		return false;
	}

	// Target required but missing
	if (!creature || creature->isRemoved())
	{
		player->sendCancelMessage(RET_NOTPOSSIBLE);
		if (!player->isGhost())
			player->sendMagicEffect(playerPos, MAGIC_EFFECT_POFF);
		return false;
	}

	Player* targetPlayer = creature->getPlayer();
	if (targetPlayer && isAggressive && Combat::isProtected(player, targetPlayer))
	{
		player->sendCancelMessage(RET_YOUMAYNOTATTACKTHISPLAYER);
		if (!player->isGhost())
			player->sendMagicEffect(playerPos, MAGIC_EFFECT_POFF);
		return false;
	}

	if (targetPlayer && !isAggressive && player->isProtected() != targetPlayer->isProtected() &&
		(!player->isProtected() || targetPlayer->isPzLocked()))
	{
		player->sendCancelMessage(RET_YOUMAYNOTATTACKTHISPLAYER);
		if (!player->isGhost())
			player->sendMagicEffect(playerPos, MAGIC_EFFECT_POFF);
		return false;
	}

	// Non-aggressive or allowed PvP
	if (!isAggressive || !targetPlayer || Combat::isInPvpZone(player, targetPlayer) || player->getSkullType(targetPlayer) != SKULL_NONE)
	{
		return true;
	}

	// Secure mode
	if (player->getSecureMode() == SECUREMODE_ON)
	{
		player->sendCancelMessage(RET_TURNSECUREMODETOATTACKUNMARKEDPLAYERS);
		if (!player->isGhost())
			player->sendMagicEffect(playerPos, MAGIC_EFFECT_POFF);
		return false;
	}

	// Black skull restriction
	if (g_config.getBool(ConfigManager::USE_BLACK_SKULL))
	{
		if (player->getSkull() == SKULL_BLACK)
		{
			player->sendCancelMessage(RET_YOUMAYNOTATTACKTHISPLAYER);
			if (!player->isGhost())
				player->sendMagicEffect(playerPos, MAGIC_EFFECT_POFF);
			return false;
		}
	}

	return true;
}

bool Spell::checkInstantSpell(Player* player, const Position& toPos)
{
	if (!player)
		return false;

	if (player->isRemoved())
		return false;

	if (!checkSpell(player))
		return false;

	if (toPos.x == 0xFFFF)
		return true;

	const Position playerPos = player->getPosition();

	// Floor difference checks
	if (playerPos.z > toPos.z)
	{
		player->sendCancelMessage(RET_FIRSTGOUPSTAIRS);
		if (!player->isGhost())
			player->sendMagicEffect(playerPos, MAGIC_EFFECT_POFF);
		return false;
	}

	if (playerPos.z < toPos.z)
	{
		player->sendCancelMessage(RET_FIRSTGODOWNSTAIRS);
		if (!player->isGhost())
			player->sendMagicEffect(playerPos, MAGIC_EFFECT_POFF);
		return false;
	}

	Tile* tile = g_game.getTile(toPos);
	if (!tile)
	{
		tile = new StaticTile(toPos.x, toPos.y, toPos.z);
		if (!tile)
		{
			player->sendCancelMessage(RET_NOTPOSSIBLE);
			return false;
		}
		g_game.setTile(tile);
	}

	const ReturnValue ret = Combat::canDoCombat(player, tile, isAggressive, false);
	if (ret != RET_NOERROR)
	{
		player->sendCancelMessage(ret);
		if (!player->isGhost())
			player->sendMagicEffect(playerPos, MAGIC_EFFECT_POFF);
		return false;
	}

	if (blockingCreature && tile->getTopVisibleCreature(player))
	{
		player->sendCancelMessage(RET_NOTENOUGHROOM);
		if (!player->isGhost())
			player->sendMagicEffect(playerPos, MAGIC_EFFECT_POFF);
		return false;
	}

	if (blockingSolid && tile->hasBlockingPropertyForCreature(BLOCKSOLID, player))
	{
		player->sendCancelMessage(RET_NOTENOUGHROOM);
		if (!player->isGhost())
			player->sendMagicEffect(playerPos, MAGIC_EFFECT_POFF);
		return false;
	}

	if (g_config.getBool(ConfigManager::USE_BLACK_SKULL))
	{
		if (player->getSkull() == SKULL_BLACK && isAggressive && range == -1)
		{
			player->sendCancelMessage(RET_YOUMAYNOTCASTAREAONBLACKSKULL);
			if (!player->isGhost())
				player->sendMagicEffect(playerPos, MAGIC_EFFECT_POFF);
			return false;
		}
	}

	return true;
}

bool Spell::checkRuneSpell(Player* player, const Position& toPos, bool allowWallStack)
{
	if (!player)
		return false;

	if (player->isRemoved())
		return false;

	if (!checkSpell(player))
		return false;

	if (toPos.x == 0xFFFF)
		return true;

	const Position playerPos = player->getPosition();

	if (playerPos.z > toPos.z)
	{
		player->sendCancelMessage(RET_FIRSTGOUPSTAIRS);
		if (!player->isGhost())
			player->sendMagicEffect(playerPos, MAGIC_EFFECT_POFF);
		return false;
	}

	if (playerPos.z < toPos.z)
	{
		player->sendCancelMessage(RET_FIRSTGODOWNSTAIRS);
		if (!player->isGhost())
			player->sendMagicEffect(playerPos, MAGIC_EFFECT_POFF);
		return false;
	}

	Tile* tile = g_game.getTile(toPos);
	if (!tile)
	{
		player->sendCancelMessage(RET_NOTPOSSIBLE);
		if (!player->isGhost())
			player->sendMagicEffect(playerPos, MAGIC_EFFECT_POFF);
		return false;
	}

	const bool stackWall = allowWallStack && tile->canStackPlayerWall(player);
	if (range != -1 && !g_game.canThrowObjectTo(playerPos, toPos, true, range, range, player))
	{
		player->sendCancelMessage(RET_DESTINATIONOUTOFREACH);
		if (!player->isGhost())
			player->sendMagicEffect(playerPos, MAGIC_EFFECT_POFF);
		return false;
	}

	const ReturnValue ret = Combat::canDoCombat(player, tile, isAggressive, false, stackWall);
	if (ret != RET_NOERROR)
	{
		player->sendCancelMessage(ret);
		if (!player->isGhost())
			player->sendMagicEffect(playerPos, MAGIC_EFFECT_POFF);
		return false;
	}

	Creature* targetCreature = tile->getTopVisibleCreature(player);

	if (needTarget && targetCreature == player && isAggressive)
	{
		player->sendCancelMessage(RET_NOTPOSSIBLE);
		if (!player->isGhost())
			player->sendMagicEffect(playerPos, MAGIC_EFFECT_POFF);
		return false;
	}

	if (blockingCreature && targetCreature && isAggressive)
	{
		player->sendCancelMessage(RET_NOTENOUGHROOM);
		if (!player->isGhost())
			player->sendMagicEffect(playerPos, MAGIC_EFFECT_POFF);
		return false;
	}

	if (blockingSolid && tile->hasBlockingPropertyForCreature(BLOCKSOLID, player) && !stackWall)
	{
		player->sendCancelMessage(RET_NOTENOUGHROOM);
		if (!player->isGhost())
			player->sendMagicEffect(playerPos, MAGIC_EFFECT_POFF);
		return false;
	}

	if (!needTarget)
	{
		if (g_config.getBool(ConfigManager::USE_BLACK_SKULL))
		{
			if (!isAggressive || player->getSkull() != SKULL_BLACK)
				return true;
		}
		else
		{
			return true;
		}

		player->sendCancelMessage(RET_YOUMAYNOTCASTAREAONBLACKSKULL);
		if (!player->isGhost())
			player->sendMagicEffect(playerPos, MAGIC_EFFECT_POFF);
		return false;
	}

	if (!targetCreature || targetCreature->isRemoved())
	{
		player->sendCancelMessage(RET_CANONLYUSETHISRUNEONCREATURES);
		if (!player->isGhost())
			player->sendMagicEffect(playerPos, MAGIC_EFFECT_POFF);
		return false;
	}

	Player* targetPlayer = targetCreature->getPlayer();

	if (!isAggressive || !targetPlayer || Combat::isInPvpZone(player, targetPlayer) || player->getSkullType(targetPlayer) != SKULL_NONE)
	{
		return true;
	}

	if (player->getSecureMode() == SECUREMODE_ON)
	{
		player->sendCancelMessage(RET_TURNSECUREMODETOATTACKUNMARKEDPLAYERS);
		if (!player->isGhost())
			player->sendMagicEffect(playerPos, MAGIC_EFFECT_POFF);
		return false;
	}

	if (g_config.getBool(ConfigManager::USE_BLACK_SKULL) && player->getSkull() == SKULL_BLACK)
	{
		player->sendCancelMessage(RET_YOUMAYNOTATTACKTHISPLAYER);
		if (!player->isGhost())
			player->sendMagicEffect(playerPos, MAGIC_EFFECT_POFF);
		return false;
	}
	return true;
}

void Spell::postSpell(Player* player) const
{
	if (!player || player->isRemoved())
		return;

	if (!player->hasFlag(PlayerFlag_HasNoExhaustion) && exhaustion > 0)
	{
		player->addExhaust(exhaustion, isAggressive ? EXHAUST_COMBAT : EXHAUST_HEALING);
	}

	if (isAggressive && !player->hasFlag(PlayerFlag_NotGainInFight))
		player->addInFightTicks(false);

	postSpell(player, scriptedMana ? 0 : static_cast<uint32_t>(getManaCost(player)), static_cast<uint32_t>(getSoulCost()));
}

void Spell::postSpell(Player* player, uint32_t manaCost, uint32_t soulCost) const
{
	if (!player || player->isRemoved())
		return;

	if (manaCost > 0)
	{
		player->changeMana(-static_cast<int32_t>(manaCost));

		if (!player->hasFlag(PlayerFlag_NotGainMana) &&
			(player->getZone() != ZONE_HARDCORE || g_config.getBool(ConfigManager::PVPZONE_ADDMANASPENT)))
		{
			player->addManaSpent(manaCost);
		}
	}

	if (soulCost > 0)
		player->changeSoul(-static_cast<int32_t>(soulCost));
}

int32_t Spell::getManaCost(const Player* player) const
{
	if (player && manaPercent)
		return static_cast<int32_t>(std::floor(static_cast<double>(player->getMaxMana() * manaPercent) / 100.0));

	return mana;
}

ReturnValue Spell::CreateIllusion(Creature* creature, const Outfit_t& outfit, int32_t time)
{
	if (!creature || creature->isRemoved())
		return RET_NOTPOSSIBLE;

	auto* outfitCondition = new ConditionOutfit(CONDITIONID_COMBAT, CONDITION_OUTFIT, time, false, 0);
	if (!outfitCondition)
		return RET_NOTPOSSIBLE;

	outfitCondition->addOutfit(outfit);
	creature->addCondition(outfitCondition);
	return RET_NOERROR;
}

ReturnValue Spell::CreateIllusion(Creature* creature, const std::string& name, int32_t time)
{
	if (!creature || creature->isRemoved())
		return RET_NOTPOSSIBLE;

	const uint32_t mId = g_monsters.getIdByName(name);
	if (!mId)
		return RET_CREATUREDOESNOTEXIST;

	const MonsterType* mType = g_monsters.getMonsterType(mId);
	if (!mType)
		return RET_CREATUREDOESNOTEXIST;

	if (Player* player = creature->getPlayer())
	{
		if (!player->hasFlag(PlayerFlag_CanIllusionAll) && !mType->isIllusionable)
			return RET_NOTPOSSIBLE;
	}

	return CreateIllusion(creature, mType->outfit, time);
}

ReturnValue Spell::CreateIllusion(Creature* creature, uint32_t itemId, int32_t time)
{
	if (!creature || creature->isRemoved())
		return RET_NOTPOSSIBLE;

	const ItemType& it = Item::items[itemId];
	if (!it.id)
		return RET_NOTPOSSIBLE;

	Outfit_t outfit;
	outfit.lookTypeEx = itemId;
	return CreateIllusion(creature, outfit, time);
}

InstantSpell::InstantSpell(LuaInterface* _interface)
	: TalkAction(_interface), needDirection(false), hasParam(false), checkLineOfSight(true), casterTargetOrDirection(false), limitRange(0),
		function(nullptr)
{
}

bool InstantSpell::configureEvent(pugi::xml_node p)
{
	if (!Spell::configureSpell(p))
		return false;

	if (!TalkAction::configureEvent(p))
		return false;

	std::string strValue;

	if (readXMLString(p, "param", strValue) || readXMLString(p, "params", strValue))
		hasParam = booleanString(strValue);

	if (readXMLString(p, "direction", strValue))
		needDirection = booleanString(strValue);

	if (readXMLString(p, "casterTargetOrDirection", strValue))
		casterTargetOrDirection = booleanString(strValue);

	if (readXMLString(p, "blockwalls", strValue))
		checkLineOfSight = booleanString(strValue);

	int32_t intValue = 0;
	if (readXMLInteger(p, "limitRange", intValue))
		limitRange = intValue;

	return true;
}

bool InstantSpell::loadFunction(const std::string& functionName)
{
	if (functionName.empty())
		return false;

	std::string tmpFunctionName = asLowerCaseString(functionName);

	if (tmpFunctionName == "summonmonster")
	{
		function = SummonMonster;
	}
	else if (tmpFunctionName == "searchplayer")
	{
		isAggressive = false;
		function = SearchPlayer;
	}
	else if (tmpFunctionName == "levitate")
	{
		isAggressive = false;
		function = Levitate;
	}
	else if (tmpFunctionName == "illusion")
	{
		isAggressive = false;
		function = Illusion;
	}
	else
	{
		std::clog << "[Warning - InstantSpell::loadFunction] Function \"" << functionName << "\" does not exist." << std::endl;
		return false;
	}

	m_scripted = EVENT_SCRIPT_FALSE;
	return true;
}

bool InstantSpell::castInstant(Player* player, const std::string& param)
{
	if (!player || player->isRemoved())
		return false;

	LuaVariant var;
	const Position playerPos = player->getPosition();

	if (selfTarget)
	{
		var.type = VARIANT_NUMBER;
		var.number = player->getID();

		if (!checkInstantSpell(player, player))
			return false;
	}
	else if (needTarget || casterTargetOrDirection)
	{
		Creature* target = nullptr;

		if (hasParam)
		{
			Player* targetPlayer = nullptr;
			ReturnValue ret = g_game.getPlayerByNameWildcard(param, targetPlayer);
			target = targetPlayer;

			if (limitRange && target && !Position::areInRange(Position(limitRange, limitRange, 0), target->getPosition(), playerPos))
			{
				target = nullptr;
			}

			if ((!target || target->isRemoved() || target->getHealth() <= 0) && !casterTargetOrDirection)
			{
				player->sendCancelMessage(ret);
				if (!player->isGhost())
					player->sendMagicEffect(playerPos, MAGIC_EFFECT_POFF);
				return false;
			}
		}
		else
		{
			target = player->getAttackedCreature();

			if (limitRange && target && !Position::areInRange(Position(limitRange, limitRange, 0), target->getPosition(), playerPos))
			{
				target = nullptr;
			}

			if ((!target || target->isRemoved() || target->getHealth() <= 0) && !casterTargetOrDirection)
			{
				player->sendCancelMessage(RET_YOUCANONLYUSEITONCREATURES);
				if (!player->isGhost())
					player->sendMagicEffect(playerPos, MAGIC_EFFECT_POFF);
				return false;
			}
		}

		if (target)
		{
			if (!player->canSeeCreature(target) || !canThrowSpell(player, target))
			{
				player->sendCancelMessage(RET_CREATUREISNOTREACHABLE);
				if (!player->isGhost())
					player->sendMagicEffect(playerPos, MAGIC_EFFECT_POFF);
				return false;
			}

			var.type = VARIANT_NUMBER;
			var.number = target->getID();

			if (!checkInstantSpell(player, target))
				return false;
		}
		else
		{
			var.type = VARIANT_POSITION;
			var.pos = Spells::getCasterPosition(player, player->getDirection());

			if (!checkInstantSpell(player, var.pos))
				return false;
		}
	}
	else if (hasParam)
	{
		var.type = VARIANT_STRING;
		var.text = param;

		if (!checkSpell(player))
			return false;
	}
	else
	{
		var.type = VARIANT_POSITION;
		var.pos = needDirection ? Spells::getCasterPosition(player, player->getDirection()) : playerPos;

		if (!checkInstantSpell(player, var.pos))
			return false;
	}

	if (!BaseSpell::castSpell(player))
	{
		player->sendCancelMessage(RET_NOTPOSSIBLE);
		if (!player->isGhost())
			player->sendMagicEffect(playerPos, MAGIC_EFFECT_POFF);
		return false;
	}

	if (!internalCastSpell(player, var))
		return false;

	Spell::postSpell(player);
	return true;
}

bool InstantSpell::canThrowSpell(const Creature* creature, const Creature* target) const
{
	if (!creature || !target || creature->isRemoved() || target->isRemoved())
		return false;

	const Position& fromPos = creature->getPosition();
	const Position& toPos = target->getPosition();

	if (fromPos.z != toPos.z)
		return false;

	if (range == -1)
		return g_game.canThrowObjectTo(fromPos, toPos, checkLineOfSight, Map::maxClientViewportX, Map::maxClientViewportY, creature);

	return g_game.canThrowObjectTo(fromPos, toPos, checkLineOfSight, range, range, creature);
}

bool InstantSpell::castSpell(Creature* creature)
{
	if (!creature || creature->isRemoved())
		return false;

	if (!BaseSpell::castSpell(creature))
		return false;

	LuaVariant var;

	if (casterTargetOrDirection)
	{
		Creature* target = creature->getAttackedCreature();

		if (target && !target->isRemoved() && target->getHealth() > 0)
		{
			if (!creature->canSeeCreature(target) || !canThrowSpell(creature, target))
				return false;

			var.type = VARIANT_NUMBER;
			var.number = target->getID();
			return internalCastSpell(creature, var);
		}

		return false;
	}

	var.type = VARIANT_POSITION;
	var.pos = needDirection ? Spells::getCasterPosition(creature, creature->getDirection()) : creature->getPosition();

	return internalCastSpell(creature, var);
}

bool InstantSpell::castSpell(Creature* creature, Creature* target)
{
	if (!creature || !target || creature->isRemoved() || target->isRemoved())
		return false;

	if (!BaseSpell::castSpell(creature, target))
		return false;

	if (!needTarget)
		return castSpell(creature);

	LuaVariant var;
	var.type = VARIANT_NUMBER;
	var.number = target->getID();

	return internalCastSpell(creature, var);
}

bool InstantSpell::internalCastSpell(Creature* creature, const LuaVariant& var)
{
	if (isScripted())
		return executeCastSpell(creature, var);

	return function ? function(this, creature, var.text) : false;
}

bool InstantSpell::executeCastSpell(Creature* creature, const LuaVariant& var)
{
	if (!creature || creature->isRemoved())
		return false;

	if (!m_interface || !m_interface->reserveEnv())
	{
		std::clog << "[Error - InstantSpell::executeCastSpell] Call stack overflow or null interface." << std::endl;
		return false;
	}

	ScriptEnviroment* env = m_interface->getEnv();
	if (!env)
	{
		m_interface->releaseEnv();
		return false;
	}

	if (m_scripted == EVENT_SCRIPT_BUFFER)
	{
		env->setRealPos(creature->getPosition());

		std::ostringstream scriptstream;
		scriptstream << "local cid = " << env->addThing(creature) << '\n';
		env->streamVariant(scriptstream, "var", var);

		scriptstream << *m_scriptData;

		bool result = true;

		if (m_interface->loadBuffer(scriptstream.str()))
		{
			lua_State* L = m_interface->getState();
			result = m_interface->getGlobalBool(L, "_result", true);
		}

		m_interface->releaseEnv();
		return result;
	}

	env->setScriptId(m_scriptId, m_interface);
	env->setRealPos(creature->getPosition());

	lua_State* L = m_interface->getState();
	m_interface->pushFunction(m_scriptId);

	lua_pushinteger(L, env->addThing(creature));
	m_interface->pushVariant(L, var);

	const bool result = m_interface->callFunction(2);
	m_interface->releaseEnv();

	return result;
}

bool InstantSpell::SearchPlayer(const InstantSpell*, Creature* creature, const std::string& param)
{
	if (!creature || creature->isRemoved())
		return false;

	Player* player = creature->getPlayer();
	if (!player || player->isRemoved())
		return false;

	Player* targetPlayer = nullptr;
	ReturnValue ret = g_game.getPlayerByNameWildcard(param, targetPlayer);

	if (ret != RET_NOERROR || !targetPlayer || targetPlayer->isRemoved())
	{
		player->sendCancelMessage(ret);
		if (!player->isGhost())
			player->sendMagicEffect(player->getPosition(), MAGIC_EFFECT_POFF);
		return false;
	}

	if (targetPlayer->hasCustomFlag(PlayerCustomFlag_NotSearchable) && !player->hasCustomFlag(PlayerCustomFlag_GamemasterPrivileges))
	{
		player->sendCancelMessage(RET_PLAYERWITHTHISNAMEISNOTONLINE);
		if (!player->isGhost())
			player->sendMagicEffect(player->getPosition(), MAGIC_EFFECT_POFF);
		return false;
	}

	std::ostringstream ss;
	ss << targetPlayer->getName() << " " << g_game.getSearchString(player->getPosition(), targetPlayer->getPosition(), true, true) << ".";

	player->sendTextMessage(MSG_INFO_DESCR, ss.str());
	player->sendMagicEffect(player->getPosition(), MAGIC_EFFECT_WRAPS_BLUE);

	return true;
}

bool InstantSpell::SummonMonster(const InstantSpell* spell, Creature* creature, const std::string& param)
{
	if (!spell || !creature)
		return false;

	Player* player = creature->getPlayer();
	if (!player)
		return false;

	MonsterType* mType = g_monsters.getMonsterType(param);
	if (!mType)
	{
		player->sendCancelMessage(RET_NOTPOSSIBLE);
		if (!player->isGhost())
			player->sendMagicEffect(player->getPosition(), MAGIC_EFFECT_POFF);
		return false;
	}

	const int32_t manaCost = static_cast<int32_t>(mType->manaCost * g_config.getDouble(ConfigManager::RATE_MONSTER_MANA));

	if (!player->hasFlag(PlayerFlag_CanSummonAll))
	{
		if (g_config.getBool(ConfigManager::USE_BLACK_SKULL) && player->getSkull() == SKULL_BLACK)
		{
			player->sendCancelMessage(RET_NOTPOSSIBLE);
			if (!player->isGhost())
				player->sendMagicEffect(player->getPosition(), MAGIC_EFFECT_POFF);
			return false;
		}

		if (!mType->isSummonable)
		{
			player->sendCancelMessage(RET_NOTPOSSIBLE);
			if (!player->isGhost())
				player->sendMagicEffect(player->getPosition(), MAGIC_EFFECT_POFF);
			return false;
		}

		if (player->getMana() < manaCost)
		{
			player->sendCancelMessage(RET_NOTENOUGHMANA);
			if (!player->isGhost())
				player->sendMagicEffect(player->getPosition(), MAGIC_EFFECT_POFF);
			return false;
		}

		if (player->getSummonCount() >= g_config.getNumber(ConfigManager::MAX_PLAYER_SUMMONS))
		{
			player->sendCancel("You cannot summon more creatures.");
			if (!player->isGhost())
				player->sendMagicEffect(player->getPosition(), MAGIC_EFFECT_POFF);
			return false;
		}
	}

	const ReturnValue ret = g_game.placeSummon(creature, param);
	if (ret == RET_NOERROR)
	{
		spell->postSpell(player, static_cast<uint32_t>(manaCost), static_cast<uint32_t>(spell->getSoulCost()));
		player->sendMagicEffect(player->getPosition(), MAGIC_EFFECT_WRAPS_BLUE);
		return true;
	}

	player->sendCancelMessage(ret);
	if (!player->isGhost())
		player->sendMagicEffect(player->getPosition(), MAGIC_EFFECT_POFF);

	return false;
}

bool InstantSpell::Levitate(const InstantSpell*, Creature* creature, const std::string& param)
{
	if (!creature)
		return false;

	Player* player = creature->getPlayer();
	if (!player)
		return false;

	uint16_t floor = 7;
	ReturnValue ret = RET_NOERROR;

	const Position& position = creature->getPosition();
	Position destination = Spells::getCasterPosition(creature, creature->getDirection());

	const std::string tmpParam = asLowerCaseString(param);
	if (tmpParam == "up")
		floor = 8;
	else if (tmpParam != "down")
		ret = RET_NOTPOSSIBLE;

	if (ret == RET_NOERROR)
	{
		ret = RET_NOTPOSSIBLE;

		if (position.z != floor)
		{
			Tile* tmpTile = nullptr;

			if (floor != 7)
			{
				tmpTile = g_game.getTile(position.x, position.y, position.z - 1);
				destination.z--;
			}
			else
			{
				tmpTile = g_game.getTile(destination);
				destination.z++;
			}

			if (!tmpTile || (!tmpTile->ground && !tmpTile->hasProperty(IMMOVABLEBLOCKSOLID)))
			{
				Tile* tile = player->getTile();
				tmpTile = g_game.getTile(destination);

				if (tile && tmpTile && tmpTile->ground && !tmpTile->hasProperty(IMMOVABLEBLOCKSOLID) && !tmpTile->floorChange() &&
					tile->hasFlag(TILESTATE_HOUSE) == tmpTile->hasFlag(TILESTATE_HOUSE) &&
					tile->hasFlag(TILESTATE_PROTECTIONZONE) == tmpTile->hasFlag(TILESTATE_PROTECTIONZONE))
				{
					ret = g_game.internalMoveCreature(nullptr, player, tile, tmpTile, FLAG_IGNOREBLOCKITEM | FLAG_IGNOREBLOCKCREATURE);
				}
			}
		}
	}

	if (ret == RET_NOERROR)
	{
		g_game.addMagicEffect(player->getPosition(), MAGIC_EFFECT_TELEPORT, player->isGhost());
		return true;
	}

	player->sendCancelMessage(ret);
	g_game.addMagicEffect(player->getPosition(), MAGIC_EFFECT_POFF, player->isGhost());
	return false;
}

bool InstantSpell::Illusion(const InstantSpell*, Creature* creature, const std::string& param)
{
	if (!creature)
		return false;

	Player* player = creature->getPlayer();
	if (!player)
		return false;

	const ReturnValue ret = CreateIllusion(creature, param, 60000);
	if (ret == RET_NOERROR)
	{
		g_game.addMagicEffect(player->getPosition(), MAGIC_EFFECT_WRAPS_RED);
		return true;
	}

	player->sendCancelMessage(ret);
	if (!player->isGhost())
		player->sendMagicEffect(player->getPosition(), MAGIC_EFFECT_POFF);

	return false;
}

bool InstantSpell::canCast(const Player* player) const
{
	if (!player)
		return false;

	if (player->hasFlag(PlayerFlag_CannotUseSpells))
		return false;

	if (player->hasFlag(PlayerFlag_IgnoreSpellCheck))
		return true;

	if (!isLearnable() && (vocSpellMap.empty() || vocSpellMap.find(player->getVocationId()) != vocSpellMap.end()))
	{
		return true;
	}

	return player->hasLearnedInstantSpell(getName());
}

ConjureSpell::ConjureSpell(LuaInterface* _interface) : InstantSpell(_interface), conjureId(0), conjureCount(1), conjureReagentId(0)
{
	isAggressive = false;
}

bool ConjureSpell::configureEvent(pugi::xml_node p)
{
	if (!InstantSpell::configureEvent(p))
		return false;

	int32_t intValue = 0;

	if (readXMLInteger(p, "conjureId", intValue))
		conjureId = intValue;

	if (readXMLInteger(p, "conjureCount", intValue))
		conjureCount = intValue;
	else if (conjureId != 0)
	{
		const ItemType& it = Item::items[conjureId];
		if (it.charges != 0)
			conjureCount = it.charges;
	}

	if (readXMLInteger(p, "reagentId", intValue))
		conjureReagentId = intValue;

	return true;
}

bool ConjureSpell::loadFunction(const std::string& functionName)
{
	const std::string tmpFunctionName = asLowerCaseString(functionName);

	if (tmpFunctionName == "conjureitem" || tmpFunctionName == "conjurerune")
	{
		function = ConjureItem;
	}
	else
	{
		std::clog << "[Warning - ConjureSpell::loadFunction] Function \"" << functionName << "\" does not exist." << std::endl;
		return false;
	}

	m_scripted = EVENT_SCRIPT_FALSE;
	return true;
}

ReturnValue ConjureSpell::internalConjureItem(Player* player, uint32_t conjureId, uint32_t conjureCount, bool transform, uint32_t reagentId)
{
	if (!player)
		return RET_NOTPOSSIBLE;

	if (!transform)
	{
		Item* newItem = Item::CreateItem(conjureId, conjureCount);
		if (!newItem)
			return RET_NOTPOSSIBLE;

		const ReturnValue ret = g_game.internalPlayerAddItem(player, player, newItem, true);
		if (ret != RET_NOERROR)
			delete newItem;
		else
			g_game.startDecay(newItem);

		return ret;
	}

	if (!reagentId)
		return RET_NOTPOSSIBLE;

	std::list<Container*> containers;
	Item* item = nullptr;
	Item* fromItem = nullptr;

	for (int32_t i = SLOT_FIRST; i < SLOT_LAST; ++i)
	{
		item = player->getInventoryItem(static_cast<slots_t>(i));
		if (!item)
			continue;

		if (!fromItem && item->getID() == reagentId)
			fromItem = item;
		else if (Container* container = item->getContainer())
			containers.push_back(container);
	}

	if (!fromItem)
	{
		for (auto* container : containers)
		{
			for (auto it = container->getReversedItems(); it != container->getReversedEnd(); ++it)
			{
				if ((*it)->getID() == reagentId)
				{
					fromItem = *it;
					break;
				}

				if (Container* tmp = (*it)->getContainer())
					containers.push_back(tmp);
			}
		}
	}

	if (!fromItem)
		return RET_YOUNEEDAMAGICITEMTOCASTSPELL;

	const uint16_t availableAmount = fromItem->isStackable() ? fromItem->getItemCount() : fromItem->getCharges();

	if ((fromItem->isStackable() || fromItem->hasCharges()) && availableAmount > 1)
	{
		item = Item::CreateItem(conjureId, conjureCount);
		if (!item)
			return RET_NOTPOSSIBLE;

		const ReturnValue ret = g_game.internalPlayerAddItem(nullptr, player, item, false);
		if (ret != RET_NOERROR)
			return ret;

		if (fromItem->isStackable())
			g_game.transformStackCount(fromItem, availableAmount - 1);
		else
			g_game.transformItem(fromItem, reagentId, static_cast<int32_t>(availableAmount - 1));
		g_game.startDecay(item);
		return RET_NOERROR;
	}

	g_game.transformItem(fromItem, conjureId, conjureCount);

	item = fromItem;
	g_game.startDecay(item);
	return RET_NOERROR;
}

bool ConjureSpell::ConjureItem(const ConjureSpell* spell, Creature* creature, const std::string&)
{
	if (!spell || !creature)
		return false;

	Player* player = creature->getPlayer();
	if (!player)
		return false;

	const Position& playerPos = player->getPosition();

	if (!player->hasFlag(PlayerFlag_IgnoreSpellCheck) && player->getZone() == ZONE_HARDCORE)
	{
		player->sendCancelMessage(RET_CANNOTCONJUREITEMHERE);
		if (!player->isGhost())
			player->sendMagicEffect(playerPos, MAGIC_EFFECT_POFF);
		return false;
	}

	ReturnValue result = RET_NOTPOSSIBLE;

	if (spell->getReagentId() != 0)
	{
		result = internalConjureItem(player, spell->getConjureId(), spell->getConjureCount(), true, spell->getReagentId());
		if (result == RET_NOERROR)
		{
			spell->postSpell(player);
			g_game.addMagicEffect(playerPos, MAGIC_EFFECT_WRAPS_RED);
			return true;
		}
	}
	else
	{
		result = internalConjureItem(player, spell->getConjureId(), spell->getConjureCount());
		if (result == RET_NOERROR)
		{
			spell->postSpell(player);
			g_game.addMagicEffect(playerPos, MAGIC_EFFECT_WRAPS_RED);
			return true;
		}
	}

	player->sendCancelMessage(result);
	if (!player->isGhost())
		player->sendMagicEffect(playerPos, MAGIC_EFFECT_POFF);

	return false;
}

bool ConjureSpell::castInstant(Player* player, const std::string& param)
{
	if (!player)
		return false;

	if (!checkSpell(player))
		return false;

	if (!isScripted())
		return function ? function(this, player, param) : false;

	LuaVariant var;
	var.type = VARIANT_STRING;
	var.text = param;
	return executeCastSpell(player, var);
}

RuneSpell::RuneSpell(LuaInterface* _interface) : Action(_interface), hasCharges(true), allowWallStack(false), runeId(0), function(nullptr)
{
}

bool RuneSpell::configureEvent(pugi::xml_node p)
{
	if (!Spell::configureSpell(p))
		return false;

	if (!Action::configureEvent(p))
		return false;

	int32_t intValue = 0;

	if (readXMLInteger(p, "id", intValue))
		runeId = intValue;
	else
	{
		std::clog << "Error: [RuneSpell::configureSpell] Rune spell without id." << std::endl;
		return false;
	}

	std::string strValue;
	if (readXMLString(p, "allowwallstack", strValue))
		allowWallStack = booleanString(strValue);
	if (readXMLString(p, "charges", strValue))
		hasCharges = booleanString(strValue);

	ItemType& it = Item::items.getItemType(runeId);

	if (g_config.getBool(ConfigManager::USE_RUNE_REQUIREMENTS))
	{
		if (level && level != it.runeLevel)
			it.runeLevel = level;

		if (magLevel && magLevel != it.runeMagLevel)
			it.runeMagLevel = magLevel;
	}

	it.vocationString = parseVocationString(vocStringVec);
	return true;
}

bool RuneSpell::loadFunction(const std::string& functionName)
{
	std::string tmpFunctionName = asLowerCaseString(functionName);

	if (tmpFunctionName == "chameleon")
		function = Illusion;
	else if (tmpFunctionName == "convince")
		function = Convince;
	else if (tmpFunctionName == "soulfire")
		function = Soulfire;
	else
	{
		std::clog << "[Warning - RuneSpell::loadFunction] Function \"" << functionName << "\" does not exist." << std::endl;
		return false;
	}

	m_scripted = EVENT_SCRIPT_FALSE;
	return true;
}

bool RuneSpell::Illusion(const RuneSpell*, Creature* creature, Item*, const Position&, const Position& posTo)
{
	if (!creature)
		return false;

	Player* player = creature->getPlayer();
	if (!player)
		return false;

	const Position& playerPos = player->getPosition();

	Thing* thing = g_game.internalGetThing(player, posTo, 0, 0, STACKPOS_MOVE);
	if (!thing)
	{
		player->sendCancelMessage(RET_NOTPOSSIBLE);
		if (!player->isGhost())
			player->sendMagicEffect(playerPos, MAGIC_EFFECT_POFF);
		return false;
	}

	Item* illusionItem = thing->getItem();
	if (!illusionItem || !illusionItem->isMovable())
	{
		player->sendCancelMessage(RET_NOTPOSSIBLE);
		if (!player->isGhost())
			player->sendMagicEffect(playerPos, MAGIC_EFFECT_POFF);
		return false;
	}

	ReturnValue ret = CreateIllusion(creature, illusionItem->getID(), 60000);
	if (ret == RET_NOERROR)
	{
		g_game.addMagicEffect(playerPos, MAGIC_EFFECT_WRAPS_RED, player->isGhost());
		return true;
	}

	player->sendCancelMessage(ret);
	if (!player->isGhost())
		player->sendMagicEffect(playerPos, MAGIC_EFFECT_POFF);

	return false;
}

bool RuneSpell::Convince(const RuneSpell* spell, Creature* creature, Item*, const Position&, const Position& posTo)
{
	if (!spell || !creature)
		return false;

	Player* player = creature->getPlayer();
	if (!player)
		return false;

	const Position& playerPos = player->getPosition();

	if (!player->hasFlag(PlayerFlag_CanConvinceAll))
	{
		if (g_config.getBool(ConfigManager::USE_BLACK_SKULL) && player->getSkull() == SKULL_BLACK)
		{
			player->sendCancelMessage(RET_NOTPOSSIBLE);
			if (!player->isGhost())
				player->sendMagicEffect(playerPos, MAGIC_EFFECT_POFF);
			return false;
		}

		if (player->getSummonCount() >= g_config.getNumber(ConfigManager::MAX_PLAYER_SUMMONS))
		{
			player->sendCancelMessage(RET_NOTPOSSIBLE);
			if (!player->isGhost())
				player->sendMagicEffect(playerPos, MAGIC_EFFECT_POFF);
			return false;
		}
	}

	Thing* thing = g_game.internalGetThing(player, posTo, 0, 0, STACKPOS_LOOK);
	if (!thing)
	{
		player->sendCancelMessage(RET_NOTPOSSIBLE);
		if (!player->isGhost())
			player->sendMagicEffect(playerPos, MAGIC_EFFECT_POFF);
		return false;
	}

	Creature* convinceCreature = thing->getCreature();
	if (!convinceCreature)
	{
		player->sendCancelMessage(RET_NOTPOSSIBLE);
		if (!player->isGhost())
			player->sendMagicEffect(playerPos, MAGIC_EFFECT_POFF);
		return false;
	}

	if (!player->hasFlag(PlayerFlag_CanConvinceAll) && convinceCreature->getPlayerMaster())
	{
		player->sendCancelMessage(RET_NOTPOSSIBLE);
		if (!player->isGhost())
			player->sendMagicEffect(playerPos, MAGIC_EFFECT_POFF);
		return false;
	}

	int32_t manaCost = 0;
	if (Monster* monster = convinceCreature->getMonster())
		manaCost = static_cast<int32_t>(monster->getManaCost() * g_config.getDouble(ConfigManager::RATE_MONSTER_MANA));

	if (!player->hasFlag(PlayerFlag_HasInfiniteMana) && player->getMana() < manaCost)
	{
		player->sendCancelMessage(RET_NOTENOUGHMANA);
		if (!player->isGhost())
			player->sendMagicEffect(playerPos, MAGIC_EFFECT_POFF);
		return false;
	}

	if (!convinceCreature->convinceCreature(creature))
	{
		player->sendCancelMessage(RET_NOTPOSSIBLE);
		if (!player->isGhost())
			player->sendMagicEffect(playerPos, MAGIC_EFFECT_POFF);
		return false;
	}

	spell->postSpell(player, static_cast<uint32_t>(manaCost), static_cast<uint32_t>(spell->getSoulCost()));
	g_game.addMagicEffect(playerPos, MAGIC_EFFECT_WRAPS_RED);
	return true;
}

bool RuneSpell::Soulfire(const RuneSpell* spell, Creature* creature, Item*, const Position&, const Position& posTo)
{
	if (!spell || !creature)
		return false;

	Player* player = creature->getPlayer();
	if (!player)
		return false;

	const Position& playerPos = player->getPosition();

	Thing* thing = g_game.internalGetThing(player, posTo, 0, 0, STACKPOS_LOOK);
	if (!thing)
	{
		player->sendCancelMessage(RET_NOTPOSSIBLE);
		if (!player->isGhost())
			player->sendMagicEffect(playerPos, MAGIC_EFFECT_POFF);
		return false;
	}

	Creature* target = thing->getCreature();
	if (!target || !target->getPlayer())
	{
		player->sendCancelMessage(RET_NOTPOSSIBLE);
		if (!player->isGhost())
			player->sendMagicEffect(playerPos, MAGIC_EFFECT_POFF);
		return false;
	}

	auto* soulfireCondition = new ConditionDamage(CONDITIONID_COMBAT, CONDITION_FIRE, false, 0);
	soulfireCondition->setParam(CONDITIONPARAM_SUBID, 1);
	soulfireCondition->setParam(CONDITIONPARAM_OWNER, player->getID());
	soulfireCondition->addDamage(std::ceil((player->getLevel() + player->getMagicLevel()) / 3.0), 9000, -10);

	if (!target->addCondition(soulfireCondition))
	{
		delete soulfireCondition;
		player->sendCancelMessage(RET_NOTPOSSIBLE);
		if (!player->isGhost())
			player->sendMagicEffect(playerPos, MAGIC_EFFECT_POFF);
		return false;
	}

	g_game.addDistanceEffect(playerPos, posTo, SHOOT_EFFECT_FIRE);
	spell->postSpell(player);
	return true;
}

ReturnValue RuneSpell::canExecuteAction(const Player* player, const Position& toPos)
{
	if (!player)
		return RET_CANNOTUSETHISOBJECT;

	if (player->hasFlag(PlayerFlag_CannotUseSpells))
		return RET_CANNOTUSETHISOBJECT;

	const ReturnValue ret = Action::canExecuteAction(player, toPos);
	if (ret != RET_NOERROR)
		return ret;

	if (toPos.x == 0xFFFF)
	{
		if (needTarget)
			return RET_CANONLYUSETHISRUNEONCREATURES;

		if (!selfTarget)
			return RET_NOTENOUGHROOM;
	}

	return RET_NOERROR;
}

bool RuneSpell::executeUse(Player* player, Item* item, const PositionEx& posFrom, const PositionEx& posTo, bool, uint32_t creatureId)
{
	if (!player || !item)
		return false;

	if (!checkRuneSpell(player, posTo, allowWallStack))
		return false;

	bool result = false;

	if (isScripted())
	{
		LuaVariant var;

		if (needTarget)
		{
			if (!creatureId)
			{
				if (Tile* tileTo = g_game.getTile(posTo))
				{
					if (const Creature* creature = tileTo->getTopVisibleCreature(player))
						creatureId = creature->getID();
				}
			}

			var.type = VARIANT_NUMBER;
			var.number = creatureId;
		}
		else
		{
			var.type = VARIANT_POSITION;
			var.pos = posTo;
		}

		result = internalCastSpell(player, var);
	}
	else if (function)
	{
		result = function(this, player, item, posFrom, posTo);
	}

	if (result)
	{
		Spell::postSpell(player);

		if (item && item->isStackable() && g_config.getBool(ConfigManager::REMOVE_RUNES_ON_USE))
			g_game.transformItem(item, item->getID(), std::max<int32_t>(0, static_cast<int32_t>(item->getItemCount()) - 1));
	}

	return result;
}

bool RuneSpell::castSpell(Creature* creature)
{
	if (!creature)
		return false;

	if (!BaseSpell::castSpell(creature))
		return false;

	LuaVariant var;
	var.type = VARIANT_NUMBER;
	var.number = creature->getID();

	return internalCastSpell(creature, var);
}

bool RuneSpell::castSpell(Creature* creature, Creature* target)
{
	if (!creature || !target)
		return false;

	if (!BaseSpell::castSpell(creature, target))
		return false;

	LuaVariant var;
	var.type = VARIANT_NUMBER;
	var.number = target->getID();

	return internalCastSpell(creature, var);
}

bool RuneSpell::internalCastSpell(Creature* creature, const LuaVariant& var)
{
	if (!creature)
		return false;

	return isScripted() ? executeCastSpell(creature, var) : false;
}

bool RuneSpell::executeCastSpell(Creature* creature, const LuaVariant& var)
{
	if (!creature)
		return false;

	if (!m_interface->reserveEnv())
	{
		std::clog << "[Error - RuneSpell::executeCastSpell] Call stack overflow." << std::endl;
		return false;
	}

	ScriptEnviroment* env = m_interface->getEnv();
	if (!env)
	{
		m_interface->releaseEnv();
		return false;
	}

	if (m_scripted == EVENT_SCRIPT_BUFFER)
	{
		env->setRealPos(creature->getPosition());

		std::ostringstream scriptstream;
		scriptstream << "local cid = " << env->addThing(creature) << '\n';
		env->streamVariant(scriptstream, "var", var);

		scriptstream << *m_scriptData;

		bool result = true;

		if (m_interface->loadBuffer(scriptstream.str()))
		{
			lua_State* L = m_interface->getState();
			result = m_interface->getGlobalBool(L, "_result", true);
		}

		m_interface->releaseEnv();
		return result;
	}

	env->setScriptId(m_scriptId, m_interface);
	env->setRealPos(creature->getPosition());

	lua_State* L = m_interface->getState();
	m_interface->pushFunction(m_scriptId);

	lua_pushinteger(L, env->addThing(creature));
	m_interface->pushVariant(L, var);

	const bool result = m_interface->callFunction(2);
	m_interface->releaseEnv();

	return result;
}
