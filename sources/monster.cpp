/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Monster system: Core AI and behavior logic for non-player creatures.
 * Responsible for monster lifecycle management, target selection, combat
 * decision-making, movement, pathfinding integration, spell execution,
 * summoning logic, and interaction with the map and game subsystems.
 */

#include "otpch.h"

#include "monster.h"
#include "spawn.h"
#include "monsters.h"

#include "spells.h"
#include "combat.h"

#include "configmanager.h"
#include "game.h"
#include "creatureevent.h"
#include "textlogger.h"

#include <algorithm> // std::find
#include <cmath> // std::ceil
#include <iterator>
#include <limits>
#include <random>

extern Game g_game;
extern ConfigManager g_config;
extern Monsters g_monsters;
extern Spells* g_spells;
extern CreatureEvents* g_creatureEvents;

uint32_t Monster::monsterAutoID = 0x40000000;
AutoList<Monster> Monster::autoList;

#define MONSTER_LOOK_INTERVAL 1500
static constexpr uint32_t MONSTER_LOOK_DELAY = 150;
static constexpr uint32_t MONSTER_FORCED_LOOK_DELAY = 125;
static constexpr uint32_t MONSTER_STEP_LOOK_INTERVAL = 500;
static constexpr uint32_t MONSTER_CLOSE_REACTION_DELAY = 250;
static constexpr uint32_t MONSTER_LOOK_AFTER_ATTACK_DELAY = 500;
static constexpr uint32_t MONSTER_RANGED_ATTACK_CADENCE = 500;
static constexpr uint32_t MONSTER_MIN_WALK_INTERVAL = 250;
static constexpr uint32_t MONSTER_AUTONOMOUS_INTERVAL = 1000;
static constexpr uint32_t MONSTER_FIELD_REPOSITION_INTERVAL = 800;

#ifdef __ENABLE_SERVER_DIAGNOSTIC__
uint32_t Monster::monsterCount = 0;
#endif

Monster* Monster::createMonster(MonsterType* mType)
{
	return new Monster(mType);
}

bool Monster::canSeeCreature(const Creature* creature) const
{
	const Player* player = creature ? creature->getPlayer() : nullptr;
	return creature && (!player || !player->isHiddenFromMonsters() || (isSummon() && getPlayerMaster())) &&
		Creature::canSeeCreature(creature);
}

void Monster::onCreatureVisible(Creature* creature)
{
	if (creature && creature != this && creature->getPosition().z == getPosition().z && canSee(creature->getPosition()))
		onCreatureFound(creature);
	else if (creature && creature->getPlayer() && !isSummon())
		updateIdleStatus();
}

void Monster::onCreatureInvisible(Creature* creature)
{
	if (!creature || creature == this || creature == master || canSeeCreature(creature))
		return;

	internalCreatureDisappear(creature, false);
	onCreatureLeave(creature);
	updateIdleStatus();
	if (!isIdle)
		addEventWalk();
}

void Monster::onXLogVisibilityChanged(Player* player)
{
	if (player->isHiddenFromMonsters() && !canSeeCreature(player))
	{
		internalCreatureDisappear(player, false);
		onCreatureLeave(player);
		startWalkBack();
		updateIdleStatus();
		if (!isIdle)
			addEventWalk();
	}
	else if (canSee(player->getPosition()) && canSeeCreature(player))
	{
		onCreatureFound(player);
	}
	else if (!isSummon())
	{
		updateIdleStatus();
	}
}

Monster* Monster::createMonster(const std::string& name)
{
	MonsterType* mType = g_monsters.getMonsterType(name);
	if (!mType)
		return nullptr;

	return new Monster(mType);
}

Monster::Monster(MonsterType* _mType) : Creature()
{
#ifdef __ENABLE_SERVER_DIAGNOSTIC__
	monsterCount++;
#endif

	mType = _mType;
	attackSpellRevision = mType->spellRevision;
	attackSpellLastCast.resize(mType->spellAttackList.size());
	attackSpellLastTriggered.resize(mType->spellAttackList.size());
	idleSpellLastCast.resize(mType->spellAttackList.size());

	isIdle = true;
	isMasterInRange = false;
	teleportToMaster = false;
	randomStepping = false;
	ignoreFieldDamage = false;
	resetTicks = false;
	extraMeleeAttack = false;
	isWalkingBack = false;
	isDying = false;

	spawn = nullptr;
	raid = nullptr;
	defaultOutfit = mType->outfit;
	currentOutfit = mType->outfit;

	double multiplier = g_config.getDouble(ConfigManager::RATE_MONSTER_HEALTH);
	health = static_cast<int32_t>(mType->health * multiplier);
	healthMin = mType->healthMin;
	healthMax = mType->healthMax;
	if (healthMin > 0)
		healthMax = random_range(healthMin, healthMax);
	healthMax = static_cast<int32_t>(healthMax * multiplier);
	baseSpeed = mType->baseSpeed;
	internalLight.level = mType->lightLevel;
	internalLight.color = mType->lightColor;
	setSkull(mType->skull);
	setShield(mType->partyShield);
	setEmblem(mType->guildEmblem);
	hideName = mType->hideName;
	hideHealth = mType->hideHealth;

	minCombatValue = 0;
	maxCombatValue = 0;
	lastDamage = 0;
	lastFailedWalkBack = 0;
	targetTicks = 0;
	targetChangeTicks = 0;
	m_targetChangeCooldown = 0;
	challengeFocusDuration = 0;
	attackTicks = 0;
	defenseTicks = 0;
	yellTicks = 0;
	idleTicks = 0;
	masterRadius = -1;
	lastLookUpdate = 0;
	lastMoveTime = 0;
	combatRepositionTargetId = 0;
	combatRepositionTimerTargetId = 0;
	fieldRetreatTargetId = 0;
	rangedRetreatTargetId = 0;
	combatRepositionSteps = 0;
	nextCombatRepositionTime = 0;
	nextFieldCombatRepositionTime = 0;
	pendingWalkRetryDelay = 0;
	movementRandom.seed(static_cast<std::minstd_rand::result_type>(random_range(1, INT32_MAX)));
	lastAttackAction = 0;
	pendingLookTargetId = 0;
	pendingLook = false;

	// register creature events
	for (const auto& scriptName : mType->scriptList)
	{
		if (!registerCreatureEvent(scriptName))
		{
			Logger::getInstance()->log(__FUNCTION__, LOGTYPE_WARNING, std::string("[Monster::Monster] Unknown event name - ") + scriptName,
				"", true);
		}
	}
}

Monster::~Monster()
{
	clearTargetList();
	clearFriendList();

#ifdef __ENABLE_SERVER_DIAGNOSTIC__
	monsterCount--;
#endif

	if (raid)
	{
		raid->unRef();
		raid = nullptr;
	}
}

void Monster::synchronizeAttackSpellCooldowns()
{
	if (attackSpellRevision != mType->spellRevision || attackSpellLastCast.size() != mType->spellAttackList.size())
	{
		cancelPendingAttack();
		attackSpellRevision = mType->spellRevision;
		attackSpellLastCast.assign(mType->spellAttackList.size(), 0);
		attackSpellLastTriggered.assign(mType->spellAttackList.size(), 0);
		idleSpellLastCast.assign(mType->spellAttackList.size(), 0);
	}
}

void Monster::doIdleSpells(uint32_t interval)
{
	if (!mType)
		return;

	synchronizeAttackSpellCooldowns();
	idleTicks += interval;

	size_t spellIndex = 0;
	for (const auto& sb : mType->spellAttackList)
	{
		uint32_t& lastCast = idleSpellLastCast[spellIndex++];
		// Only distance/caster spells, no melee
		if (sb.isMelee)
			continue;

		// Base cooldown for idle
		const uint32_t idleCooldown = std::max<uint32_t>(sb.speed, 100);

		uint32_t elapsed = idleTicks - lastCast;
		if (elapsed < idleCooldown)
			continue;

		// Each configured interval is one chance to cast. A failed chance must
		// not be retried on every think tick.
		lastCast = idleTicks;

		// Spell chance
		if (sb.chance < static_cast<uint32_t>(random_range(1, 100)))
			continue;

		minCombatValue = sb.minCombatValue;
		maxCombatValue = sb.maxCombatValue;

		// If there is no target, it is cast on self (animation)
		Creature* target = attackedCreature ? attackedCreature : this;

		if (BaseSpell* spell = sb.getSpell())
			spell->castSpell(this, target);

		break;
	}
}

void Monster::addSummon(Creature* creature)
{
	if (!creature)
	{
		return;
	}

	// Already assigned to this master – nothing to be done
	if (creature->getMaster() == this)
	{
		return;
	}

	// Basic summon configuration
	creature->setDropLoot(LOOT_DROP_NONE);
	creature->setLossSkill(false);
	creature->setMaster(this);
	creature->addRef();

	// Generic list of Creature (inherited)
	this->Creature::summons.push_back(creature);

	// If it's also a Monster, we store it with its type.
	if (Monster* m = creature->getMonster())
	{
		if (std::find(summons.begin(), summons.end(), m) == summons.end())
		{
			summons.push_back(m);
		}
	}
}

void Monster::removeSummon(const Creature* creature)
{
	if (!creature)
	{
		return;
	}

	auto it = std::find(this->Creature::summons.begin(), this->Creature::summons.end(), creature);
	if (const Monster* m = creature->getMonster())
	{
		auto vit = std::find(summons.begin(), summons.end(), m);
		if (vit != summons.end())
		{
			summons.erase(vit);
		}
	}

	if (it != this->Creature::summons.end())
	{
		Creature* summon = *it;
		this->Creature::summons.erase(it);
		summon->setMaster(nullptr);
		summon->unRef();
	}
}

void Monster::destroySummons()
{
	// First, the generic summons (Creature::summons)
	for (Creature* s : this->Creature::summons)
	{
		if (!s)
		{
			continue;
		}

		s->setAttackedCreature(nullptr);
		s->changeHealth(-s->getHealth());
		s->setMaster(nullptr);
		s->unRef();
	}

	this->Creature::summons.clear();

	// Then, the typed list of Monsters
	summons.clear();
}

void Monster::onTarget(Creature* target)
{
	if (rangedRetreatTargetId && (!target || target->getID() != rangedRetreatTargetId))
	{
		rangedRetreatTargetId = 0;
		listWalkDir.clear();
	}
	if (!target || target->getID() != combatRepositionTargetId)
	{
		combatRepositionTargetId = 0;
		combatRepositionSteps = 0;
		if (mType->targetDistance > 1)
			nextCombatRepositionTime = 0;
	}
	if (!target || target->getID() != combatRepositionTimerTargetId)
	{
		resetCombatRepositionTimer();
		combatRepositionTimerTargetId = target ? target->getID() : 0;
	}
	if (pendingLook && target && target->getID() != pendingLookTargetId)
		pendingLook = false;

	Creature::onTarget(target);
	if (isSummon())
		master->onSummonTarget(this, target);
}

void Monster::resetCombatRepositionTimer()
{
	if (nextFieldCombatRepositionTime && pendingWalkRetryDelay > 0)
	{
		stopEventWalk();
		pendingWalkRetryDelay = 0;
		pendingWalkRetryIsThrottle = false;
	}
	combatRepositionTimerTargetId = 0;
	nextCombatRepositionTime = 0;
	nextFieldCombatRepositionTime = 0;
}

void Monster::onTargetDisappear(bool)
{
	combatRepositionTargetId = 0;
	resetCombatRepositionTimer();
	fieldRetreatTargetId = 0;
	if (rangedRetreatTargetId)
		listWalkDir.clear();
	rangedRetreatTargetId = 0;
	combatRepositionSteps = 0;
	pendingWalkRetryDelay = 0;
	pendingWalkRetryIsThrottle = false;
	pendingLook = false;
	attackTicks = 0;
	extraMeleeAttack = true;
}

void Monster::onFollowCreatureDisappear(bool isLogout)
{
	if (isLogout || isSummon())
		return;

	updateTargetList();
	startWalkBack();
}

void Monster::onTargetDrain(Creature* target, int32_t points)
{
	Creature::onTargetDrain(target, points);
	if (isSummon())
		master->onSummonTargetDrain(this, target, points);
}

void Monster::onCreatureAppear(const Creature* creature)
{
	Creature::onCreatureAppear(creature);

	if (creature == this)
	{
		auto spawnEvents = getCreatureEvents(CREATURE_EVENT_SPAWN_SINGLE);
		for (auto* event : spawnEvents)
			event->executeSpawn(this);

		g_creatureEvents->monsterSpawn(this);

		if (isSummon())
			isMasterInRange = canSee(master->getPosition());

		updateTargetList();
		updateIdleStatus();
	}
	else
	{
		onCreatureEnter(const_cast<Creature*>(creature));
	}
}

void Monster::onCreatureDisappear(const Creature* creature, bool isLogout)
{
	Creature::onCreatureDisappear(creature, isLogout);

	if (creature == this)
	{
		if (spawn)
			spawn->startEvent(mType);

		setIdle(true);
	}
	else
	{
		onCreatureLeave(const_cast<Creature*>(creature));
	}
}

void Monster::onCreatureMove(
	const Creature* creature, const Tile* newTile, const Position& newPos, const Tile* oldTile, const Position& oldPos, bool teleport)
{
	if (creature == this || creature == attackedCreature)
		++attackContextRevision;
	if (creature == this && teleport && pendingAttack)
		cancelPendingAttack();
	if (creature == attackedCreature)
	{
		combatRepositionTargetId = 0;
		const Position& pos = getPosition();
		const int32_t oldDx = static_cast<int32_t>(oldPos.x) - static_cast<int32_t>(pos.x);
		const int32_t oldDy = static_cast<int32_t>(oldPos.y) - static_cast<int32_t>(pos.y);
		const int32_t newDx = static_cast<int32_t>(newPos.x) - static_cast<int32_t>(pos.x);
		const int32_t newDy = static_cast<int32_t>(newPos.y) - static_cast<int32_t>(pos.y);
		if (oldPos.z == pos.z && newPos.z == pos.z && newTile->getZone() != ZONE_PROTECTION &&
			((std::abs(oldDx) == 1 && oldDy == 0) || (oldDx == 0 && std::abs(oldDy) == 1)) &&
			std::abs(newDx) == 1 && std::abs(newDy) == 1 &&
			(closeReactionTargetId != creature->getID() || OTSYS_TIME() >= closeReactionUntil))
		{
			closeReactionTargetId = creature->getID();
			closeReactionUntil = OTSYS_TIME() + MONSTER_CLOSE_REACTION_DELAY;
			pendingLook = false;
		}
		else if (newPos.z != pos.z || std::max(std::abs(newDx), std::abs(newDy)) > 1)
			closeReactionTargetId = 0;
	}

	const bool targetChangedFloor =
		!isSummon() && creature && newPos.z != oldPos.z && (creature == attackedCreature || creature == followCreature);
	const bool targetEnteredProtection = !isSummon() && creature && newTile->getZone() == ZONE_PROTECTION &&
		(creature == attackedCreature || creature == followCreature);

	if (targetChangedFloor || targetEnteredProtection)
	{
		stopEventWalk();
		listWalkDir.clear();
		hasFollowPath = false;
		forceUpdateFollowPath = false;
		isUpdatingPath = false;
		setAttackedCreature(nullptr);
		setFollowCreature(nullptr);
	}

	Creature::onCreatureMove(creature, newTile, newPos, oldTile, oldPos, teleport);

	if (creature == this)
	{
		if (isSummon())
			isMasterInRange = canSee(master->getPosition());

		updateTargetList();
		updateIdleStatus();
		if (!teleport && attackedCreature && followCreature == attackedCreature && mType->targetDistance <= 1 && !isFleeing())
		{
			const Position& targetPos = attackedCreature->getPosition();
			const int32_t dx = static_cast<int32_t>(targetPos.x) - static_cast<int32_t>(newPos.x);
			const int32_t dy = static_cast<int32_t>(targetPos.y) - static_cast<int32_t>(newPos.y);
			if (targetPos.z == newPos.z && std::abs(dx) + std::abs(dy) == 1)
				updateLookDirection(true);
		}
	}
	else
	{
		bool canSeeNewPos = canSee(newPos);
		bool canSeeOldPos = canSee(oldPos);

		if (canSeeNewPos && !canSeeOldPos)
			onCreatureEnter(const_cast<Creature*>(creature));
		else if (!canSeeNewPos && canSeeOldPos)
			onCreatureLeave(const_cast<Creature*>(creature));

		if (isSummon() && master == creature && canSeeNewPos)
			isMasterInRange = true;

		if (targetChangedFloor || targetEnteredProtection)
		{
			updateTargetList();
			startWalkBack();
			updateIdleStatus();
			return;
		}

		updateIdleStatus();

		if (isOpponent(creature) && isTarget(const_cast<Creature*>(creature)))
		{
			Creature* target = const_cast<Creature*>(creature);
			if (std::find(targetList.begin(), targetList.end(), target) == targetList.end())
				onCreatureFound(target, true);
			if (!followCreature && !isSummon())
				selectTarget(target);
		}
	}
}

void Monster::updateTargetList()
{
	// Clean friendList
	for (auto it = friendList.begin(); it != friendList.end();)
	{
		Creature* friendCreature = it->second;

		if (!friendCreature || friendCreature->getHealth() <= 0 || !canSee(friendCreature->getPosition()))
		{
			if (friendCreature)
				friendCreature->unRef();
			it = friendList.erase(it);
		}
		else
		{
			++it;
		}
	}

	// Clean targetList
	for (auto it = targetList.begin(); it != targetList.end();)
	{
		Creature* target = *it;

		if (!target || target->getHealth() <= 0 || !isTarget(target))
		{
			if (target && attackedCreature == target)
				setAttackedCreature(nullptr);
			if (target)
				target->unRef();
			it = targetList.erase(it);
		}
		else
		{
			++it;
		}
	}

	// Add new spectators
	const auto& spectators = g_game.getSpectators(getPosition());
	for (const auto* spectator : spectators)
	{
		if (spectator != this && canSee(spectator->getPosition()))
			onCreatureFound(const_cast<Creature*>(spectator));
	}
}

void Monster::clearTargetList()
{
	for (auto* creature : targetList)
		creature->unRef();

	targetList.clear();
}

void Monster::clearFriendList()
{
	for (auto& element : friendList)
		element.second->unRef();

	friendList.clear();
}

void Monster::onCreatureFound(Creature* creature, bool pushFront /*= false*/)
{
	if (creature && !canSeeCreature(creature))
		return;

	if (creature && creature->getPlayer() &&
		(creature->getPlayer()->hasFlag(PlayerFlag_IgnoredByMonsters) || creature->getPlayer()->getAccess() >= 3))
	{
		return;
	}

	if (isFriend(creature))
	{
		assert(creature != this);

		auto search = friendList.find(creature->getID());
		if (search == friendList.end()) // only add if not present
		{
			creature->addRef();
			friendList.emplace(creature->getID(), creature);
		}
	}

	if (isOpponent(creature) && isTarget(creature))
	{
		assert(creature != this);

		if (std::find(targetList.begin(), targetList.end(), creature) == targetList.end())
		{
			creature->addRef();

			if (pushFront)
				targetList.push_front(creature);
			else
				targetList.push_back(creature);
		}
	}

	updateIdleStatus();
}

void Monster::onCreatureEnter(Creature* creature)
{
	if (master == creature) // Turn the summon on again
	{
		isMasterInRange = true;
		updateIdleStatus();
	}

	onCreatureFound(creature, true);
	if (isIdle && !isSummon() && creature && creature->getPlayer() && creature->isInvisible() && !canSeeCreature(creature))
		updateIdleStatus();
}

bool Monster::isFriend(const Creature* creature)
{
	if (!isSummon() || !master->getPlayer())
		return creature->getMonster() && !creature->isSummon();

	const Player* tmpPlayer = nullptr;

	if (creature->getPlayer())
		tmpPlayer = creature->getPlayer();
	else if (creature->getPlayerMaster())
		tmpPlayer = creature->getPlayerMaster();

	const Player* masterPlayer = master->getPlayer();

	return tmpPlayer && (tmpPlayer == masterPlayer || masterPlayer->isPartner(tmpPlayer) || masterPlayer->isAlly(tmpPlayer));
}

bool Monster::isOpponent(const Creature* creature)
{
	if (creature && creature->getPlayer() &&
		(creature->getPlayer()->hasFlag(PlayerFlag_IgnoredByMonsters) || creature->getPlayer()->getAccess() >= 3))
	{
		return false;
	}

	return (isSummon() && master->getPlayer() && creature != master) ||
		((creature->getPlayer() && !creature->getPlayer()->hasFlag(PlayerFlag_IgnoredByMonsters)) || creature->getPlayerMaster());
}

bool Monster::doTeleportToMaster()
{
	const Position& tmp = getPosition();

	if (g_game.internalTeleport(this, g_game.getClosestFreeTile(this, master->getPosition(), true), true) != RET_NOERROR)
	{
		return false;
	}

	g_game.addMagicEffect(tmp, MAGIC_EFFECT_POFF);
	g_game.addMagicEffect(getPosition(), MAGIC_EFFECT_TELEPORT);
	return true;
}

void Monster::onCreatureLeave(Creature* creature)
{
	if (isSummon() && master == creature)
	{
		if (!g_config.getBool(ConfigManager::TELEPORT_SUMMONS) &&
			(!master->getPlayer() || !g_config.getBool(ConfigManager::TELEPORT_PLAYER_SUMMONS)))
		{
			// Turn the monster off until its master comes back
			isMasterInRange = false;
			updateIdleStatus();
		}
		else if (!doTeleportToMaster())
		{
			teleportToMaster = true;
		}
	}

	// update friendList
	if (isFriend(creature))
	{
		auto it = friendList.find(creature->getID());
		if (it != friendList.end())
		{
			it->second->unRef();
			friendList.erase(it);
		}
	}

	// update targetList
	if (isOpponent(creature))
	{
		auto it = std::find(targetList.begin(), targetList.end(), creature);
		if (it != targetList.end())
		{
			(*it)->unRef();
			targetList.erase(it);

			if (targetList.empty())
				updateIdleStatus();
		}
	}
}

bool MonsterType::hasStrategyWeights() const
{
	return false; // default: no per-monster weights defined
}

int MonsterType::getStrategyNearest() const
{
	return 30; // default: nearest 30%
}

int MonsterType::getStrategyHp() const
{
	return 10; // default: hp 10%
}

int MonsterType::getStrategyDamage() const
{
	return 10; // default: damage 10%
}

bool Monster::searchTarget(TargetSearchType_t searchType /*= TARGETSEARCH_DEFAULT*/)
{
	const Position& myPos = getPosition();

	// Determine strategy
	if (searchType == TARGETSEARCH_DEFAULT)
	{
		int32_t rnd = random_range(1, 100);

		int32_t wNearest = 30;
		int32_t wHp = 10;
		int32_t wDamage = 10;

		if (mType)
		{
			wNearest = mType->getStrategyNearest();
			wHp = mType->getStrategyHp();
			wDamage = mType->getStrategyDamage();
		}

		int32_t sum = wNearest;
		searchType = TARGETSEARCH_NEAREST;
		if (rnd > sum)
		{
			searchType = TARGETSEARCH_HP;
			sum += wHp;
			if (rnd > sum)
			{
				searchType = TARGETSEARCH_DAMAGE;
				sum += wDamage;
				if (rnd > sum)
				{
					searchType = TARGETSEARCH_RANDOM;
				}
			}
		}
	}

	// Build list of candidates
	std::vector<Creature*> resultList;
	resultList.reserve(targetList.size());

	// If the current target is melee and unreachable, skip it.
	Creature* currentAttacked = getAttackedCreature();
	bool skipCurrentUnreachable = false;
	if (currentAttacked && mType && mType->targetDistance <= 1 && !hasFollowPath)
	{
		skipCurrentUnreachable = true;
	}

	for (Creature* creature : targetList)
	{
		if (!creature)
			continue;
		if (creature == followCreature)
			continue;
		if (!isTarget(creature))
			continue;

		if (skipCurrentUnreachable && creature == currentAttacked)
			continue;

		// For RANDOM, we accept any target; for others, we check attack range.
		if (searchType == TARGETSEARCH_RANDOM || canUseAttack(myPos, creature))
		{
			resultList.push_back(creature);
		}
	}

	// If there are no candidates and ATTACKRANGE was requested, fail fast.
	if (resultList.empty() && searchType == TARGETSEARCH_ATTACKRANGE)
		return false;

	// Distance metric (Chebyshev-like)
	auto distanceMetric = [&](Creature* c) -> int32_t
	{
		const Position& pos = c->getPosition();
		int32_t dx = std::abs(myPos.x - pos.x);
		int32_t dy = std::abs(myPos.y - pos.y);
		return (dx > dy ? dx : dy);
	};

	// Selection based on strategy
	switch (searchType)
	{
		case TARGETSEARCH_NEAREST:
		{
			if (!resultList.empty())
			{
				Creature* best = nullptr;
				int32_t bestDist = INT32_MAX;
				for (Creature* c : resultList)
				{
					int32_t d = distanceMetric(c);
					if (d < bestDist)
					{
						bestDist = d;
						best = c;
					}
				}
				if (best && selectTarget(best))
					return true;
			}
			break;
		}

		case TARGETSEARCH_HP:
		{
			if (!resultList.empty())
			{
				Creature* best = nullptr;
				int32_t bestHp = INT32_MAX;
				for (Creature* c : resultList)
				{
					int32_t hp = c->getHealth();
					if (hp < bestHp)
					{
						bestHp = hp;
						best = c;
					}
				}
				if (best && selectTarget(best))
					return true;
			}
			break;
		}

		case TARGETSEARCH_DAMAGE:
		{
			if (!resultList.empty())
			{
				Creature* best = nullptr;
				int32_t mostDamage = -1;
				for (Creature* c : resultList)
				{
					auto it = damageMap.find(c->getID());
					int32_t dmg = (it != damageMap.end()) ? static_cast<int32_t>(it->second.total) : 0;
					if (dmg > mostDamage)
					{
						mostDamage = dmg;
						best = c;
					}
				}
				if (best && selectTarget(best))
					return true;
			}
			break;
		}

		case TARGETSEARCH_RANDOM:
		default:
		{
			if (!resultList.empty())
			{
				size_t idx = static_cast<size_t>(random_range(0, static_cast<int32_t>(resultList.size() - 1)));
				return selectTarget(resultList[idx]);
			}
			break;
		}
	}

	// Classic fallback: choose the closest one from the complete targetList
	Creature* best = nullptr;
	int32_t bestDist = INT32_MAX;
	for (Creature* creature : targetList)
	{
		if (!creature)
			continue;

		if (!isTarget(creature))
			continue;

		int32_t d = distanceMetric(creature);
		if (d < bestDist)
		{
			bestDist = d;
			best = creature;
		}
	}

	if (best)
		return selectTarget(best);

	return false;
}

void Monster::onFollowCreatureComplete(const Creature* creature)
{
	if (!creature)
		return;

	auto it = std::find(targetList.begin(), targetList.end(), creature);
	if (it != targetList.end())
	{
		Creature* target = *it;
		targetList.erase(it);

		if (hasFollowPath)
		{
			targetList.push_front(target);
		}
		else if (!isSummon())
		{
			targetList.push_back(target);
		}
		else
		{
			target->unRef();
		}
	}
}

BlockType_t Monster::blockHit(Creature* attacker, CombatType_t combatType, int32_t& damage, bool checkDefense /*= false*/,
	bool checkArmor /*= false*/, bool /*reflect = true*/, bool /*field = false*/, bool /*element = false*/)
{
	BlockType_t blockType = Creature::blockHit(attacker, combatType, damage, checkDefense, checkArmor);
	if (!damage)
		return blockType;

	int32_t elementMod = 0;
	auto it = mType->elementMap.find(combatType);
	if (it != mType->elementMap.end())
		elementMod = it->second;

	if (!elementMod)
		return blockType;

	damage = static_cast<int32_t>(std::round(damage * (static_cast<float>(100 - elementMod) / 100)));
	if (damage > 0)
		return blockType;

	damage = 0;
	return BLOCK_DEFENSE;
}

bool Monster::isTarget(Creature* creature)
{
	if (!creature)
		return false;

	if (const Player* player = creature->getPlayer())
	{
		if (player->hasFlag(PlayerFlag_IgnoredByMonsters) || player->getAccess() >= 3)
			return false;
	}

	return (!creature->isRemoved() && creature->isAttackable() && creature->getZone() != ZONE_PROTECTION &&
		canSee(creature->getPosition()) && canSeeCreature(creature) && creature->getPosition().z == getPosition().z);
}

bool Monster::selectTarget(Creature* creature)
{
	if (!isTarget(creature))
		return false;

	if (std::find(targetList.begin(), targetList.end(), creature) == targetList.end())
		return false;

	if (isPassive() && !hasBeenAttacked(creature->getID()))
		return false;

	// Cancel walkback only after a valid target has been selected.
	isWalkingBack = false;

	if ((isHostile() || isSummon()) && setAttackedCreature(creature) && !isSummon())
	{
		const uint32_t monsterId = getID();
		auto checkAttack = [monsterId]()
		{
			g_game.checkCreatureAttack(monsterId);
		};
		g_dispatcher.addTask(createTask(std::move(checkAttack)));
	}

	return setFollowCreature(creature, true);
}

void Monster::setIdle(bool _idle)
{
	if (isRemoved() || getHealth() <= 0)
		return;

	isIdle = _idle;

	if (isIdle)
	{
		onIdleStatus();
		clearTargetList();
		clearFriendList();
		g_game.removeCreatureCheck(this);
	}
	else
	{
		g_game.addCreatureCheck(this);
	}
}

bool Monster::hasInvisiblePlayerInRange() const
{
	for (Creature* spectator : g_game.getSpectators(getPosition()))
	{
		const Player* player = spectator->getPlayer();
		if (player && player->isInvisible() && !player->isGhost() && !player->hasFlag(PlayerFlag_IgnoredByMonsters) &&
			player->getAccess() < 3 && player->getPosition().z == getPosition().z && canSee(player->getPosition()))
			return true;
	}
	return false;
}

bool Monster::hasProtectedPlayerInRange() const
{
	for (Creature* spectator : g_game.getSpectators(getPosition()))
	{
		const Player* player = spectator->getPlayer();
		if (player && !player->isRemoved() && player->getHealth() > 0 && player->isAttackable() &&
			player->getZone() == ZONE_PROTECTION && !player->hasFlag(PlayerFlag_IgnoredByMonsters) && player->getAccess() < 3 &&
			player->getPosition().z == getPosition().z && canSee(player->getPosition()) &&
			(canSeeCreature(player) || (player->isInvisible() && !player->isGhost())))
			return true;
	}
	return false;
}

Creature* Monster::getOtherFloorTarget() const
{
	if (isSummon())
		return nullptr;

	const Position& pos = getPosition();
	Creature* nearest = nullptr;
	int32_t nearestDistance = std::numeric_limits<int32_t>::max();
	for (Creature* spectator : g_game.getSpectators(pos))
	{
		const Player* player = spectator->getPlayer();
		if (!player || player->isRemoved() || player->getHealth() <= 0 || !player->isAttackable() ||
			player->hasFlag(PlayerFlag_IgnoredByMonsters) || player->getAccess() >= 3 || !canSeeCreature(player))
			continue;

		const Position& targetPos = player->getPosition();
		const int32_t floorOffset = static_cast<int32_t>(pos.z) - static_cast<int32_t>(targetPos.z);
		if (floorOffset == 0 || std::abs(floorOffset) > 2)
			continue;

		const int32_t dx = static_cast<int32_t>(targetPos.x) - static_cast<int32_t>(pos.x) - floorOffset;
		const int32_t dy = static_cast<int32_t>(targetPos.y) - static_cast<int32_t>(pos.y) - floorOffset;
		if (std::abs(dx) > Map::maxViewportX || std::abs(dy) > Map::maxViewportY)
			continue;

		const int32_t distance = std::max(std::abs(dx), std::abs(dy));
		if (!nearest || distance < nearestDistance || (distance == nearestDistance && spectator->getID() < nearest->getID()))
		{
			nearest = spectator;
			nearestDistance = distance;
		}
	}
	return nearest;
}

void Monster::updateIdleStatus()
{
	bool idle = false;
	const bool protectedPlayerInRange = !isSummon() && targetList.empty() && !attackedCreature && !followCreature &&
		hasProtectedPlayerInRange();
	const bool invisiblePlayerInRange = !isSummon() && targetList.empty() && !attackedCreature && !followCreature &&
		(!spawn || isInSpawnRange(getPosition())) && hasInvisiblePlayerInRange();
	const bool otherFloorTarget = !isSummon() && targetList.empty() && !attackedCreature && !followCreature && getOtherFloorTarget();
	if ((protectedPlayerInRange || invisiblePlayerInRange || otherFloorTarget) && isWalkingBack)
	{
		isWalkingBack = false;
		listWalkDir.clear();
		hasFollowPath = false;
	}

	if (conditions.empty())
	{
		if (isSummon())
		{
			if ((!isMasterInRange && !teleportToMaster) || (master->getMonster() && master->getMonster()->getIdleStatus()))
			{
				idle = true;
			}
		}
		else if (!isSummon() && spawn && g_config.getBool(ConfigManager::MONSTER_SPAWN_WALKBACK) && targetList.empty() &&
			!attackedCreature && !followCreature && !protectedPlayerInRange && !invisiblePlayerInRange && !otherFloorTarget &&
			(getPosition().z != masterPosition.z || getPosition() != masterPosition))
		{
			isWalkingBack = true;
		}
		else if (targetList.empty())
		{
			idle = !isWalkingBack && !protectedPlayerInRange && !invisiblePlayerInRange && !otherFloorTarget;
			if (idle && !isSummon())
			{
				for (Creature* spectator : g_game.getSpectators(getPosition()))
				{
					const Player* player = spectator->getPlayer();
					if (player && player->isHiddenFromMonsters() && player->getPosition().z == getPosition().z &&
						canSee(player->getPosition()))
					{
						idle = false;
						break;
					}
				}
			}
		}
	}

	setIdle(idle);
}

void Monster::startWalkBack()
{
	if (isSummon() || !g_config.getBool(ConfigManager::MONSTER_SPAWN_WALKBACK) || !spawn || !targetList.empty() || attackedCreature ||
		followCreature || hasProtectedPlayerInRange() || (isInSpawnRange(getPosition()) && hasInvisiblePlayerInRange()) ||
		getOtherFloorTarget() || getPosition() == masterPosition)
	{
		return;
	}

	if (!isWalkingBack)
	{
		listWalkDir.clear();
		hasFollowPath = false;
		lastFailedWalkBack = 0;
	}

	isWalkingBack = true;
	updateIdleStatus();
	addEventWalk();
}

void Monster::onWalkComplete()
{
	if (isWalkingBack && getPosition().z == masterPosition.z && getPosition() == masterPosition)
	{
		isWalkingBack = false;
		updateIdleStatus();
	}
}

void Monster::onAddCondition(ConditionType_t type, bool hadCondition)
{
	Creature::onAddCondition(type, hadCondition);
	updateMapCache();
	updateIdleStatus();
}

void Monster::onEndCondition(ConditionType_t type, ConditionId_t conditionId)
{
	Creature::onEndCondition(type, conditionId);
	updateMapCache();
	updateIdleStatus();
}

void Monster::onThink(uint32_t interval)
{
	Creature::onThink(interval);
	if (isRemoved())
		return;

	if (attackedCreature && !isTarget(attackedCreature))
		setAttackedCreature(nullptr);

	if (followCreature && followCreature != master && !isTarget(followCreature))
		setFollowCreature(nullptr);

	updateTargetList();

	if (isWalkingBack || !spawn || !targetList.empty() || attackedCreature || followCreature || !isInSpawnRange(getPosition()) ||
		!hasProtectedPlayerInRange())
		startWalkBack();

	if (despawn())
	{
		g_game.removeCreature(this, true);
		setIdle(true);
		return;
	}

	updateIdleStatus();
	if (isIdle)
		return;

	if (teleportToMaster && doTeleportToMaster())
		teleportToMaster = false;

	addEventWalk();

	// SUMMON LOGIC
	if (isSummon() && master)
	{
		// PLAYER SUMMON - NEVER AUTONOMOUS
		if (master->getPlayer())
		{
			if (!attackedCreature)
			{
				if (master->getAttackedCreature())
					selectTarget(master->getAttackedCreature());
				else if (master != followCreature)
					setFollowCreature(master);
			}
			else if (attackedCreature == this)
			{
				setFollowCreature(nullptr);
			}
			else if (followCreature != attackedCreature)
			{
				setFollowCreature(attackedCreature);
			}

			return;
		}

		// MONSTER SUMMON - PASSIVE AUTONOMY
		if (master->getMonster())
		{
			// If the master died - remove summon
			if (master->isRemoved() || master->getHealth() <= 0)
			{
				g_game.removeCreature(this, true);
				return;
			}

			Creature* masterTarget = master->getAttackedCreature();

			bool masterHasValidTarget = masterTarget && !masterTarget->isRemoved() && master->canSeeCreature(masterTarget) &&
				masterTarget->getPosition().z == master->getPosition().z;

			// AUTONOMY ONLY IF THE MASTER CANNOT ATTACK
			if (!masterHasValidTarget)
			{
				// Passive mode: NO combat, NO follow, NO searchTarget
				attackedCreature = nullptr;
				followCreature = nullptr;

				// NO offensive idle spells
				clearTargetList();

				// If it moves too far away – destroy
				if (!isMasterInRange)
				{
					g_game.removeCreature(this, true);
					return;
				}

				return;
			}
			else
			{
				// The Master can indeed attack – the summon enters normal combat.
				attackedCreature = masterTarget;
				setFollowCreature(masterTarget);
			}

			return;
		}
	}

	// NORMAL MONSTER (NO SUMMON)
	if (!targetList.empty())
	{
		if (!followCreature || !hasFollowPath)
			searchTarget();
		else if (isFleeing() && attackedCreature && !canUseAttack(getPosition(), attackedCreature))
			searchTarget(TARGETSEARCH_ATTACKRANGE);
	}

	onThinkTarget(interval);
	onThinkYell(interval);

	if (attackedCreature && !attackedCreature->isRemoved() && !hasFollowPath)
	{
		const Position& myPos = getPosition();
		const Position& targetPos = attackedCreature->getPosition();
		const bool sameFloor = myPos.z == targetPos.z;
		const bool canAttack = sameFloor && canUseAttack(myPos, attackedCreature);

		if (!canAttack)
		{
			if (targetList.size() > 1 && m_targetChangeCooldown <= 0)
			{
				if (searchTarget(TARGETSEARCH_RANDOM))
					m_targetChangeCooldown = 1000;
			}
		}
	}

	if (g_config.getBool(ConfigManager::MONSTER_IDLE_SPELLS))
	{
		if (!attackedCreature && (!targetList.empty() || getOtherFloorTarget()))
			doIdleSpells(interval);
	}
}

void Monster::onAttacking(uint32_t interval)
{
	Creature::onAttacking(interval);
	if (!isRemoved())
		doHealing(interval);
}

bool Monster::canWalkOnFieldType(CombatType_t combatType) const
{
	switch (combatType)
	{
		case COMBAT_ENERGYDAMAGE:
			return mType->canWalkOnEnergy;
		case COMBAT_FIREDAMAGE:
			return mType->canWalkOnFire;
		case COMBAT_EARTHDAMAGE:
			return mType->canWalkOnPoison;
		default:
			return true;
	}
}

bool Monster::canIgnoreFieldDamage() const
{
	if (!attackedCreature || attackedCreature->isRemoved())
		return false;

	auto it = damageMap.find(attackedCreature->getID());
	return it != damageMap.end() && it->second.total > 0;
}

void Monster::updateFieldWalkPolicy(bool previouslyIgnoring)
{
	if (previouslyIgnoring != canIgnoreFieldDamage())
	{
		if (isMapLoaded)
			updateMapCache();
		forceUpdateFollowPath = true;
	}
}

bool Monster::setAttackedCreature(Creature* creature)
{
	const bool previouslyIgnoring = canIgnoreFieldDamage();
	const bool hadTarget = attackedCreature != nullptr;
	Creature* previousTarget = attackedCreature;
	const bool result = Creature::setAttackedCreature(creature);
	if (previousTarget != attackedCreature)
	{
		pendingLook = false;
		closeReactionTargetId = 0;
		++attackContextRevision;
		cancelPendingAttack();
	}
	if (hadTarget && !attackedCreature)
		resetCombatRepositionTimer();
	updateFieldWalkPolicy(previouslyIgnoring);
	return result;
}

bool Monster::canEnterField(const MagicField* field) const
{
	if (field->isBlocking(this))
		return false;

	if (canIgnoreFieldDamage())
		return true;

	const CombatType_t combatType = field->getCombatType();
	const ConditionDamage* condition = dynamic_cast<const ConditionDamage*>(Item::items[field->getID()].condition);

	if (isImmune(combatType) || !condition || condition->getTotalDamage() <= 0)
		return true;

	if (!canWalkOnFieldType(combatType))
		return false;

	return g_config.getBool(ConfigManager::MONSTER_CAN_WALK_FIELDS) || hasCondition(Combat::DamageToConditionType(combatType), -1, false) ||
		(canPushItems() && hasRecentBattle());
}

bool Monster::isHarmfulField(Tile* tile) const
{
	if (!tile)
		return false;

	auto isHarmful = [&](const MagicField* field)
	{
		const CombatType_t type = field->getCombatType();
		const ConditionDamage* condition = dynamic_cast<const ConditionDamage*>(Item::items[field->getID()].condition);
		return condition && condition->getTotalDamage() > 0 && !isImmune(type) && !canIgnoreFieldDamage() &&
			!canWalkOnFieldType(type);
	};
	if (tile->hasFieldMatching(std::move(isHarmful)))
		return true;

	Item* ground = tile->ground;
	if (!ground)
		return false;

	uint16_t groundId = ground->getID();

	// Fire / Lava
	if (!isImmune(COMBAT_FIREDAMAGE) && !canWalkOnFieldType(COMBAT_FIREDAMAGE))
	{
		for (uint16_t fireId : FIRE_FIELDS)
			if (groundId == fireId)
				return true;

		for (uint16_t lavaId : LAVA_FIELDS)
			if (groundId == lavaId)
				return true;
	}

	// Poison
	if (!isImmune(COMBAT_EARTHDAMAGE) && !canWalkOnFieldType(COMBAT_EARTHDAMAGE))
	{
		for (uint16_t poisonId : POISON_FIELDS)
			if (groundId == poisonId)
				return true;
	}

	// Energy
	if (!isImmune(COMBAT_ENERGYDAMAGE) && !canWalkOnFieldType(COMBAT_ENERGYDAMAGE))
	{
		for (uint16_t energyId : ENERGY_FIELDS)
			if (groundId == energyId)
				return true;
	}

	return false;
}

void Monster::doAttacking(uint32_t interval)
{
	if (!attackedCreature || attackedCreature->getHealth() <= 0 || !isTarget(attackedCreature) || (isSummon() && attackedCreature == this))
	{
		cancelPendingAttack();
		return;
	}

	synchronizeAttackSpellCooldowns();
	const Position& myPos = getPosition();
	const uint32_t now = OTSYS_TIME();
	const uint32_t minimumAttackInterval = mType->minimumAttackInterval ? mType->minimumAttackInterval :
		(mType->targetDistance > 1 ? MONSTER_RANGED_ATTACK_CADENCE : 0);
	if (minimumAttackInterval && (pendingAttack || now - lastAttackAction < minimumAttackInterval))
		return;

	resetTicks = (interval != 0);
	attackTicks += interval;

	bool didLookUpdate = false;
	const Position& targetPos = attackedCreature->getPosition();
	const int32_t distance = std::max(std::abs(myPos.x - targetPos.x), std::abs(myPos.y - targetPos.y));
	const bool preferMelee = distance <= 1 && mType->targetDistance <= 1;
	bool attackCast = false;
	bool checkedFieldEnclosure = false;
	bool fieldEnclosure = false;

	for (uint8_t pass = 0; pass < 3 && !attackCast; ++pass)
	{
		const bool meleePass = pass == 1 ? preferMelee : !preferMelee;
		size_t index = 0;
		for (const spellBlock_t& sb : mType->spellAttackList)
		{
			const size_t spellIndex = index++;
			uint32_t& lastCast = attackSpellLastCast[spellIndex];
			uint32_t& lastTriggered = attackSpellLastTriggered[spellIndex];
			BaseSpell* spell = sb.getSpell();
			if (!spell)
				continue;
			const bool directional = spell->requiresTargetDirection();
			if (directional && pendingAttack && spellIndex == pendingAttackIndex)
				continue;
			const bool directionalPriority = directional && canHitTargetFromDirection(spell, attackedCreature, getDirection());
			if (pass == 0 ? !directionalPriority : (directionalPriority || sb.isMelee != meleePass))
				continue;
			Direction attackDirection;
			if (directional && !getTargetAttackDirection(spell, attackedCreature, attackDirection))
				continue;
			const bool needsTurn = directional && attackDirection != getDirection();
			if (needsTurn && (pendingAttack || isCloseTargetReactionPending()))
				continue;
			bool inRange = false;
			if (sb.isMelee && isFleeing())
			{
				int32_t meleeRange = sb.range ? static_cast<int32_t>(sb.range) : 1;
				if (distance > meleeRange)
				{
					extraMeleeAttack = true;
					continue;
				}
			}

			const uint32_t spellInterval = std::max<uint32_t>(sb.speed, 100);
			if (!canUseSpell(myPos, targetPos, sb, inRange))
				continue;

			bool retryAttack = false;
			// Only failed rolls may retry; selected spells keep their interval.
			if (!sb.isMelee && now - lastTriggered >= spellInterval && now - lastCast >= 500)
			{
				if (!directional && mType->targetDistance <= 1 && distance <= 1)
					retryAttack = true;
				else if (sb.range > 1 && distance > 1 && !hasFollowPath)
				{
					if (!checkedFieldEnclosure)
					{
						fieldEnclosure = isTargetEnclosedByFields();
						checkedFieldEnclosure = true;
					}
					retryAttack = fieldEnclosure;
				}
			}
			if (!retryAttack && now - lastCast < spellInterval)
				continue;

			lastCast = now;
			if (sb.chance >= static_cast<uint32_t>(random_range(1, 100)))
			{
				if (needsTurn)
				{
					pendingLook = false;
					pendingAttack = true;
					pendingAttackIndex = spellIndex;
					pendingAttackTargetId = attackedCreature->getID();
					pendingAttackDirection = attackDirection;
					pendingAttackPosition = getPosition();
					pendingAttackRevision = mType->spellRevision;
					pendingAttackRegistryRevision = g_spells->getRevision();
					const uint64_t token = ++pendingAttackToken;
					const uint32_t monsterId = getID();
					auto finish = [monsterId, token]()
					{
						if (Creature* creature = g_game.getCreatureByID(monsterId))
							if (Monster* monster = creature->getMonster())
								monster->finishPendingAttack(token);
					};
					if (!g_scheduler.addEvent(createSchedulerTask(MONSTER_LOOK_DELAY, std::move(finish))))
					{
						std::clog << "[Error - Monster::doAttacking] Failed to schedule directional attack for monster " << getID() << "." << std::endl;
						cancelPendingAttack();
					}
					attackCast = true;
					break;
				}

				if (!didLookUpdate)
				{
					updateLookDirection();
					didLookUpdate = true;
				}

				minCombatValue = sb.minCombatValue;
				maxCombatValue = sb.maxCombatValue;
				const bool isMeleeSpell = sb.isMelee;
				lastTriggered = now;
				lastAttackAction = now;
				attackCast = true;

				if (isMeleeSpell)
					extraMeleeAttack = false;
				Creature* target = attackedCreature;
				const uint64_t monsterRevision = mType->spellRevision;
				const uint64_t registryRevision = g_spells->getRevision();
				const uint64_t contextRevision = attackContextRevision;
				castAttackSpell(spell, target, spellIndex);
				if (isRemoved() || getHealth() <= 0 || mType->spellRevision != monsterRevision ||
					g_spells->getRevision() != registryRevision || attackContextRevision != contextRevision ||
					attackedCreature != target || target->isRemoved() || target->getHealth() <= 0 || !isTarget(target))
					return;
				break;
			}
		}
	}

	if (now - lastAttackAction >= MONSTER_LOOK_AFTER_ATTACK_DELAY && !attackCast && !didLookUpdate && attackedCreature && !attackedCreature->isRemoved() &&
		canUseAttack(myPos, attackedCreature) &&
		getTimeSinceLastMove() >= std::max<int64_t>(MONSTER_LOOK_INTERVAL, getStepDuration() + 500))
		updateLookDirection();

	if (resetTicks)
		attackTicks = 0;
}

bool Monster::canUseAttack(const Position& pos, const Creature* target) const
{
	if (!isHostile())
		return true;

	const Position& targetPos = target->getPosition();

	for (const auto& sb : mType->spellAttackList)
	{
		if (sb.range != 0 && std::max(std::abs(pos.x - targetPos.x), std::abs(pos.y - targetPos.y)) <= static_cast<int32_t>(sb.range))
		{
			return g_game.isSightClear(pos, targetPos, true);
		}
	}

	return false;
}

bool Monster::isTargetEnclosedByFields() const
{
	if (!attackedCreature || attackedCreature->isRemoved())
		return false;

	const Position& targetPos = attackedCreature->getPosition();
	bool blockedByField = false;
	for (int32_t dx = -1; dx <= 1; ++dx)
	{
		for (int32_t dy = -1; dy <= 1; ++dy)
		{
			if (dx == 0 && dy == 0)
				continue;

			const int32_t x = static_cast<int32_t>(targetPos.x) + dx;
			const int32_t y = static_cast<int32_t>(targetPos.y) + dy;

			if (x < 0 || y < 0 || x > 0xFFFF || y > 0xFFFF)
				continue;

			Tile* tile = g_game.getTile(Position(static_cast<uint16_t>(x), static_cast<uint16_t>(y), targetPos.z));

			if (!tile)
				continue;

			if (tile->__queryAdd(0, this, 1, FLAG_PATHFINDING) == RET_NOERROR)
				return false;

			auto isBlockingOrHarmful = [&](const MagicField* field)
			{
				const ConditionDamage* condition = dynamic_cast<const ConditionDamage*>(Item::items[field->getID()].condition);
				return field->isBlocking(this) ||
					(condition && condition->getTotalDamage() > 0 && !isImmune(field->getCombatType()));
			};
			if (tile->hasFieldMatching(std::move(isBlockingOrHarmful)))
				blockedByField = true;
		}
	}

	return blockedByField;
}

bool Monster::canUseSpell(const Position& pos, const Position& targetPos, const spellBlock_t& sb, bool& inRange)
{
	inRange = true;

	if (!sb.range || std::max(std::abs(pos.x - targetPos.x), std::abs(pos.y - targetPos.y)) <= static_cast<int32_t>(sb.range))
	{
		return true;
	}

	inRange = false;
	return false;
}

void Monster::onThinkTarget(uint32_t interval)
{
	if (isSummon() || mType->changeTargetSpeed <= 0)
		return;

	bool canChangeTarget = true;

	if (challengeFocusDuration > 0)
	{
		challengeFocusDuration -= interval;
		canChangeTarget = false;
		if (challengeFocusDuration <= 0)
			challengeFocusDuration = 0;
	}

	if (m_targetChangeCooldown > 0)
	{
		m_targetChangeCooldown -= interval;
		if (m_targetChangeCooldown <= 0)
		{
			m_targetChangeCooldown = 0;
			targetChangeTicks = mType->changeTargetSpeed;
		}
		else
		{
			canChangeTarget = false;
		}
	}

	if (!canChangeTarget)
		return;

	if (attackedCreature && targetList.size() > 1 && !hasFollowPath && m_targetChangeCooldown <= 0)
	{
		if (searchTarget(TARGETSEARCH_RANDOM))
			m_targetChangeCooldown = 1000;
	}

	targetChangeTicks += interval;

	if (targetChangeTicks < static_cast<uint32_t>(mType->changeTargetSpeed))
		return;

	targetChangeTicks = 0;
	m_targetChangeCooldown = mType->changeTargetSpeed;

	if (mType->changeTargetChance < random_range(1, 100))
		return;

	if (mType->targetDistance <= 1)
		searchTarget(TARGETSEARCH_RANDOM);
	else
		searchTarget(TARGETSEARCH_NEAREST);
}

void Monster::doHealing(uint32_t interval)
{
	resetTicks = true;
	defenseTicks += interval;
	const uint64_t spellRevision = mType->spellRevision;

	for (auto& sb : mType->spellDefenseList)
	{
		const uint32_t spellInterval = std::max(sb.speed, interval);

		if (spellInterval > defenseTicks)
		{
			if (resetTicks)
				resetTicks = false;

			continue;
		}

		if (defenseTicks % spellInterval >= interval)
			continue;

		if (sb.minCombatValue > 0 && sb.maxCombatValue > 0)
		{
			if (health >= healthMax)
				continue;
		}

		if (sb.chance >= static_cast<uint32_t>(random_range(1, 100)))
		{
			minCombatValue = sb.minCombatValue;
			maxCombatValue = sb.maxCombatValue;
			if (BaseSpell* spell = sb.getSpell())
				spell->castSpell(this, this);
			if (isRemoved() || spellRevision != mType->spellRevision)
				return;
		}
	}

	if (!isSummon())
	{
		if (mType->maxSummons < 0 || static_cast<int32_t>(summons.size()) < mType->maxSummons)
		{
			for (auto& summonBlock : mType->summonList)
			{
				if (mType->maxSummons >= 0 && static_cast<int32_t>(summons.size()) >= mType->maxSummons)
					break;

				if (summonBlock.interval > defenseTicks)
				{
					if (resetTicks)
						resetTicks = false;

					continue;
				}

				if (defenseTicks % summonBlock.interval >= interval)
					continue;

				uint32_t typeCount = 0;
				MonsterType* summonType = g_monsters.getMonsterType(summonBlock.name);

				for (auto* summoned : summons)
				{
					if (!summoned->isRemoved())
					{
						Monster* monster = summoned->getMonster();
						if (monster && summonType && monster->getMonsterType() == summonType)
							++typeCount;
					}
				}

				if (typeCount >= summonBlock.amount)
					continue;

				if (summonBlock.chance >= static_cast<uint32_t>(random_range(1, 100)))
				{
					if (Monster* summon = Monster::createMonster(summonBlock.name))
					{
						addSummon(summon);

						if (g_game.placeCreature(summon, getPosition()))
						{
							g_game.addMagicEffect(getPosition(), MAGIC_EFFECT_WRAPS_BLUE);
							g_game.addMagicEffect(summon->getPosition(), MAGIC_EFFECT_TELEPORT);
						}
						else
						{
							removeSummon(summon);
						}
					}
				}
			}
		}
	}

	if (resetTicks)
		defenseTicks = 0;
}

void Monster::onThinkYell(uint32_t interval)
{
	if (mType->yellSpeedTicks <= 0)
		return;

	yellTicks += interval;

	if (yellTicks < mType->yellSpeedTicks)
		return;

	yellTicks = 0;

	if (mType->voiceVector.empty() || mType->yellChance < static_cast<uint32_t>(random_range(1, 100)))
	{
		return;
	}

	const voiceBlock_t& vb = mType->voiceVector[random_range(0, mType->voiceVector.size() - 1)];

	if (vb.yellText)
		g_game.internalCreatureSay(this, MSG_SPEAK_MONSTER_YELL, vb.text, false);
	else
		g_game.internalCreatureSay(this, MSG_SPEAK_MONSTER_SAY, vb.text, false);
}

bool Monster::pushItem(Item* item, int32_t radius)
{
	const Position& centerPos = item->getPosition();
	PairVector pairVector = {
		PositionPair(-1, -1), PositionPair(-1, 0), PositionPair(-1, 1), PositionPair(0, -1),
		PositionPair(0, 1), PositionPair(1, -1), PositionPair(1, 0), PositionPair(1, 1)
	};

	static std::mt19937 rng(std::random_device{}());
	std::shuffle(pairVector.begin(), pairVector.end(), rng);

	Position tryPos;

	for (int32_t n = 1; n <= radius; ++n)
	{
		for (const auto& offset : pairVector)
		{
			tryPos = centerPos;
			tryPos.x += offset.first * n;
			tryPos.y += offset.second * n;

			Tile* tile = g_game.getTile(tryPos);

			if (tile && g_game.canThrowObjectTo(centerPos, tryPos) &&
				g_game.internalMoveItem(this, item->getParent(), tile, INDEX_WHEREEVER, item, item->getItemCount(), nullptr) == RET_NOERROR)
			{
				return true;
			}
		}
	}

	return false;
}

void Monster::pushItems(Tile* tile)
{
	TileItemVector* items = tile->getItemList();
	if (!items)
		return;

	int32_t moveCount = 0;
	int32_t removeCount = 0;
	int32_t downItemsSize = items->getDownItemCount();

	Item* item = nullptr;

	for (int32_t i = downItemsSize - 1; i >= 0; --i)
	{
		assert(i >= 0 && i < downItemsSize);

		item = items->at(i);

		if (item && item->hasProperty(MOVABLE) && (item->hasProperty(BLOCKPATH) || item->hasProperty(BLOCKSOLID)))
		{
			if (moveCount < 20 && pushItem(item, 1))
			{
				moveCount++;
			}
			else if (g_game.internalRemoveItem(this, item) == RET_NOERROR)
			{
				removeCount++;
			}
		}
	}

	if (removeCount > 0)
		g_game.addMagicEffect(tile->getPosition(), MAGIC_EFFECT_POFF);
}

bool Monster::pushCreature(Creature* creature)
{
	DirVector dirVector = {NORTH, SOUTH, WEST, EAST};

	static std::mt19937 rng(std::random_device{}());
	std::shuffle(dirVector.begin(), dirVector.end(), rng);

	Tile* tile = nullptr;

	for (Direction d : dirVector)
	{
		tile = g_game.getTile(Spells::getCasterPosition(creature, d));

		if (tile && !tile->hasProperty(BLOCKPATH) && g_game.internalMoveCreature(creature, d) == RET_NOERROR)
		{
			return true;
		}
	}

	return false;
}

void Monster::pushCreatures(Tile* tile)
{
	if (CreatureVector* creatures = tile->getCreatures())
	{
		uint32_t removeCount = 0;

		for (size_t i = 0; i < creatures->size();)
		{
			Monster* monster = creatures->at(i)->getMonster();

			if (monster && monster->isPushable())
			{
				if (pushCreature(monster))
					continue;
				if (g_game.removeCreature(monster, true))
				{
					removeCount++;
					continue;
				}
			}
			++i;
		}

		if (removeCount > 0)
			g_game.addMagicEffect(tile->getPosition(), MAGIC_EFFECT_POFF);
	}
}

void Monster::doRandomStep(Direction& nextDirection, bool& result)
{
	if (getTimeSinceLastMove() >= MONSTER_AUTONOMOUS_INTERVAL)
	{
		randomStepping = true;
		result = getRandomStep(getPosition(), nextDirection);
	}
}

bool Monster::isCloseTargetReactionPending() const
{
	if (!attackedCreature || attackedCreature->isRemoved() || attackedCreature->getID() != closeReactionTargetId ||
		OTSYS_TIME() >= closeReactionUntil)
		return false;
	const Position& pos = getPosition();
	const Position& targetPos = attackedCreature->getPosition();
	return pos.z == targetPos.z && std::max(std::abs(pos.x - targetPos.x), std::abs(pos.y - targetPos.y)) <= 1;
}

void Monster::doFollowCreature(uint32_t& flags, Direction& nextDirection, bool& result)
{
	randomStepping = false;
	if (mType->targetDistance <= 1 && followCreature && followCreature == attackedCreature && !followCreature->isRemoved() &&
		!isFleeing() && getPosition().z == followCreature->getPosition().z)
	{
		const Position& pos = getPosition();
		const Position& targetPos = followCreature->getPosition();
		const int32_t dx = static_cast<int32_t>(targetPos.x) - static_cast<int32_t>(pos.x);
		const int32_t dy = static_cast<int32_t>(targetPos.y) - static_cast<int32_t>(pos.y);
		if (std::abs(dx) <= 1 && std::abs(dy) <= 1 && (dx || dy))
		{
			const bool sightClear = g_game.isSightClear(pos, targetPos, true, this);
			if (sightClear)
				listWalkDir.clear();
			if (isCloseTargetReactionPending())
				return;
			if (sightClear && (pendingLook || pendingAttack))
			{
				pendingWalkRetryDelay = MONSTER_LOOK_DELAY;
				return;
			}
		}
		if (!listWalkDir.empty())
		{
			const Direction queued = listWalkDir.front();
			if (queued == NORTHWEST || queued == NORTHEAST || queued == SOUTHWEST || queued == SOUTHEAST)
			{
				FindPathParams fpp;
				getPathSearchParams(followCreature, fpp);
				fpp.allowDiagonal = false;
				std::list<Direction> cardinalPath;
				if (g_game.getPathToEx(this, followCreature->getPosition(), cardinalPath, fpp))
					listWalkDir.swap(cardinalPath);
			}
		}
	}

	// if under challenge, must NOT dance or flee
	if (challengeFocusDuration > 0)
	{
		// standard follow behavior
		result = Creature::getNextStep(nextDirection, flags);
		if (result)
		{
			flags |= FLAG_PATHFINDING;
		}

		return;
	}

	result = Creature::getNextStep(nextDirection, flags);
	if (result)
	{
		flags |= FLAG_PATHFINDING;
		return;
	}

	if (ignoreFieldDamage)
	{
		ignoreFieldDamage = false;
		updateMapCache();
	}

	if (attackedCreature && !attackedCreature->isRemoved() && attackedCreature == followCreature)
	{
		const Position& targetPos = attackedCreature->getPosition();
		const int32_t distance = std::max(std::abs(getPosition().x - targetPos.x), std::abs(getPosition().y - targetPos.y));
		const bool enclosed = distance > 1 && isTargetEnclosedByFields();
		if (enclosed)
			result = tryCombatReposition(nextDirection);
		else if (getTimeSinceLastMove() >= std::max<int64_t>(MONSTER_AUTONOMOUS_INTERVAL, getStepDuration()) &&
			mType->staticAttackChance < static_cast<uint32_t>(movementRandomRange(1, 100)))
			result = getDanceStep(getPosition(), nextDirection);
	}
}

void Monster::doWalkBack(uint32_t& flags, Direction& nextDirection, bool& result)
{
	if (!targetList.empty() || attackedCreature || followCreature)
	{
		isWalkingBack = false;
		return;
	}

	result = Creature::getNextStep(nextDirection, flags);
	if (result)
	{
		flags |= FLAG_PATHFINDING;
		return;
	}

	if (ignoreFieldDamage)
	{
		ignoreFieldDamage = false;
		updateMapCache();
	}

	const int32_t distance = std::max(std::abs(getPosition().x - masterPosition.x), std::abs(getPosition().y - masterPosition.y));

	if (getPosition().z == masterPosition.z && distance == 0)
	{
		isWalkingBack = false;
		return;
	}

	const uint64_t now = OTSYS_TIME();
	if (lastFailedWalkBack && now - lastFailedWalkBack < 2000)
		return;

	FindPathParams fpp;
	fpp.fullPathSearch = true;
	fpp.clearSight = false;
	fpp.maxSearchDist = std::max<int32_t>(12, distance + 4);
	fpp.minTargetDist = 0;
	fpp.maxTargetDist = 0;

	if (!g_game.getPathToEx(this, masterPosition, listWalkDir, fpp))
	{
		lastFailedWalkBack = now;
		return;
	}

	lastFailedWalkBack = 0;
	hasFollowPath = true;

	if (!listWalkDir.empty())
	{
		nextDirection = listWalkDir.front();
		listWalkDir.pop_front();
		flags |= FLAG_PATHFINDING;
		result = true;
	}
}

bool Monster::getNextStep(Direction& dir, uint32_t& flags)
{
	pendingWalkRetryDelay = 0;
	pendingWalkRetryIsThrottle = false;
	if (isIdle || getHealth() <= 0 || cannotMove)
	{
		eventWalk = 0;
		return false;
	}

	if (isTrappedByTarget())
	{
		listWalkDir.clear();
		rangedRetreatTargetId = 0;
		randomStepping = false;
		hasFollowPath = true;
		return false;
	}

	const int64_t now = OTSYS_TIME();
	const uint32_t elapsed = static_cast<uint32_t>(now) - lastMoveTime;
	if (elapsed < MONSTER_MIN_WALK_INTERVAL)
	{
		pendingWalkRetryDelay = MONSTER_MIN_WALK_INTERVAL - elapsed;
		pendingWalkRetryIsThrottle = true;
		if (nextFieldCombatRepositionTime && attackedCreature && !attackedCreature->isRemoved() && followCreature == attackedCreature &&
			!isFleeing() && isTargetEnclosedByFields())
		{
			const int64_t fieldDelay = nextFieldCombatRepositionTime - now;
			// Field-dominated waits retain the normal scheduler minimum.
			if (fieldDelay >= pendingWalkRetryDelay)
			{
				pendingWalkRetryDelay = fieldDelay;
				pendingWalkRetryIsThrottle = false;
			}
		}
		return false;
	}

	const bool rangedRetreat = hasRangedRetreatPath();
	const bool atRangedAttackPosition = isAtRangedAttackPosition();
	bool result = false;
	if (atRangedAttackPosition)
	{
		listWalkDir.clear();
		randomStepping = false;
		if (ignoreFieldDamage)
		{
			ignoreFieldDamage = false;
			updateMapCache();
		}
		if (isTargetEnclosedByFields())
		{
			result = tryCombatReposition(dir);
		}
		else
		{
			result = (getTimeSinceLastMove() >= std::max<int64_t>(MONSTER_AUTONOMOUS_INTERVAL, getStepDuration()) &&
				mType->staticAttackChance < static_cast<uint32_t>(movementRandomRange(1, 100)) && getDanceStep(getPosition(), dir)) ||
				getRangedDiagonalEscapeStep(dir);
		}
	}
	else if (isFleeing() && attackedCreature && !attackedCreature->isRemoved())
	{
		hasFollowPath = false;
		listWalkDir.clear();
		result = getDistanceStep(attackedCreature->getPosition(), dir, true);
		if (result)
		{
			randomStepping = false;
			flags |= FLAG_PATHFINDING;
		}
		else
			doRandomStep(dir, result);
	}
	else if (rangedRetreat)
	{
		if (canWalkTo(getPosition(), listWalkDir.front()))
		{
			result = Creature::getNextStep(dir, flags);
			flags |= FLAG_PATHFINDING;
			if (listWalkDir.empty())
				rangedRetreatTargetId = 0;
		}
		else
		{
			listWalkDir.clear();
			rangedRetreatTargetId = 0;
			hasFollowPath = false;
			forceUpdateFollowPath = true;
		}
	}
	else if (!isSummon() && followCreature && followCreature == attackedCreature && getDistanceStep(followCreature->getPosition(), dir))
	{
		listWalkDir.clear();
		randomStepping = false;
		flags |= FLAG_PATHFINDING;
		result = true;
	}
	else if (followCreature && hasFollowPath)
	{
		doFollowCreature(flags, dir, result);
	}
	else if (isWalkingBack)
	{
		doWalkBack(flags, dir, result);
		if (!isWalkingBack && !result)
		{
			updateIdleStatus();
			return false;
		}
	}
	else if (challengeFocusDuration > 0)
	{
		// if under challenge, it must NOT flee
		// use normal behavior (follow / random)
		if (followCreature && hasFollowPath)
		{
			doFollowCreature(flags, dir, result);
		}
	}
	else if (!isSummon() && (!followCreature || !hasFollowPath))
	{
		if (attackedCreature && !attackedCreature->isRemoved() &&
			(canUseAttack(getPosition(), attackedCreature) ||
				(mType->targetDistance <= 1 && followCreature == attackedCreature && countNearbyHarmfulFields(getPosition()) > 0 &&
					isTargetEnclosedByFields())))
		{
			const Position& targetPos = attackedCreature->getPosition();
			const int32_t distance = std::max(std::abs(getPosition().x - targetPos.x), std::abs(getPosition().y - targetPos.y));
			if (distance > 1)
				result = tryCombatReposition(dir);
		}
		else
		{
			doRandomStep(dir, result);
		}
	}

	if (!result && !atRangedAttackPosition)
	{
		if (followCreature && hasFollowPath)
		{
			doFollowCreature(flags, dir, result);
		}
		else if (isWalkingBack)
		{
			doWalkBack(flags, dir, result);
		}
		else if (!followCreature && !attackedCreature)
		{
			doRandomStep(dir, result);
		}
	}

	if (result && (canPushItems() || canPushCreatures()))
	{
		Tile* tile = g_game.getTile(Spells::getCasterPosition(this, dir));

		if (tile)
		{
			if (canPushItems())
				pushItems(tile);

			if (canPushCreatures())
				pushCreatures(tile);
		}
	}

	if (result)
	{
		lastMoveTime = static_cast<uint32_t>(now);
	}

	return result;
}

int64_t Monster::getWalkThrottleDelay() const
{
	const uint32_t elapsed = static_cast<uint32_t>(OTSYS_TIME()) - lastMoveTime;
	return elapsed < MONSTER_MIN_WALK_INTERVAL ? MONSTER_MIN_WALK_INTERVAL - elapsed : 0;
}

bool Monster::hasRangedRetreatPath()
{
	if (!rangedRetreatTargetId)
		return false;

	if (!isSummon() && !isFleeing() && challengeFocusDuration <= 0 && mType->targetDistance > 1 && attackedCreature &&
		!attackedCreature->isRemoved() && followCreature == attackedCreature && attackedCreature->getID() == rangedRetreatTargetId &&
		attackedCreature->getPosition() == rangedRetreatTargetPosition && getPosition().z == rangedRetreatTargetPosition.z &&
		!listWalkDir.empty())
		return true;

	rangedRetreatTargetId = 0;
	listWalkDir.clear();
	return false;
}

void Monster::rememberRangedRetreatPath(const Creature* target)
{
	rangedRetreatTargetId = 0;
	if (isSummon() || isFleeing() || challengeFocusDuration > 0 || mType->targetDistance <= 1 || !target || target != attackedCreature ||
		target->isRemoved() || listWalkDir.empty())
		return;

	const Position& targetPos = target->getPosition();
	const Position& pos = getPosition();
	const int32_t distance = std::max(std::abs(pos.x - targetPos.x), std::abs(pos.y - targetPos.y));
	if (pos.z == targetPos.z && distance < mType->targetDistance)
	{
		rangedRetreatTargetId = target->getID();
		rangedRetreatTargetPosition = targetPos;
	}
}

bool Monster::getPreferredFollowPath(const Creature* target, std::list<Direction>& path, FindPathParams fpp)
{
	if (fpp.allowDiagonal && mType->targetDistance <= 1 && target == attackedCreature && !isFleeing())
	{
		fpp.allowDiagonal = false;
		if (g_game.getPathToEx(this, target->getPosition(), path, fpp))
			return true;
		fpp.allowDiagonal = true;
	}
	return g_game.getPathToEx(this, target->getPosition(), path, fpp);
}

bool Monster::getCloserFollowPath(const Creature* target, std::list<Direction>& path)
{
	if (isSummon() || isFleeing() || challengeFocusDuration > 0 || !target || target != attackedCreature || target->isRemoved())
		return false;

	const Position& targetPos = target->getPosition();
	const int32_t distance = std::max(std::abs(getPosition().x - targetPos.x), std::abs(getPosition().y - targetPos.y));
	if (distance <= 2)
		return false;

	if (mType->targetDistance <= 1 && isTargetEnclosedByFields() &&
		(countNearbyHarmfulFields(getPosition()) > 0 ||
			(fieldRetreatTargetId == target->getID() && fieldRetreatTargetPosition == targetPos)))
		return false;

	FindPathParams fpp;
	Creature::getPathSearchParams(target, fpp);
	fpp.fullPathSearch = true;
	fpp.minTargetDist = std::max<int32_t>(1, mType->targetDistance - 1);
	fpp.maxTargetDist = distance - 1;
	if (fpp.minTargetDist > fpp.maxTargetDist)
		return false;

	return getPreferredFollowPath(target, path, fpp) && !path.empty();
}

bool Monster::isAtRangedAttackPosition() const
{
	if (isSummon() || isFleeing() || challengeFocusDuration > 0 || mType->targetDistance <= 1 || !attackedCreature ||
		attackedCreature->isRemoved() || followCreature != attackedCreature)
		return false;

	const Position& targetPos = attackedCreature->getPosition();
	const Position& pos = getPosition();
	return pos.z == targetPos.z && std::max(std::abs(pos.x - targetPos.x), std::abs(pos.y - targetPos.y)) == mType->targetDistance &&
		canUseAttack(pos, attackedCreature);
}

bool Monster::isTrappedByTarget()
{
	if (isSummon() || challengeFocusDuration > 0 || mType->targetDistance <= 1 || !attackedCreature || attackedCreature->isRemoved() ||
		followCreature != attackedCreature)
		return false;

	const Position& pos = getPosition();
	const Position& targetPos = attackedCreature->getPosition();
	const int32_t dx = static_cast<int32_t>(targetPos.x) - static_cast<int32_t>(pos.x);
	const int32_t dy = static_cast<int32_t>(targetPos.y) - static_cast<int32_t>(pos.y);
	if (pos.z != targetPos.z || std::abs(dx) > 1 || std::abs(dy) > 1 || (!dx && !dy))
		return false;

	if (!dx)
		return !canWalkTo(pos, dy > 0 ? NORTH : SOUTH) && !canWalkTo(pos, WEST) && !canWalkTo(pos, EAST);
	if (!dy)
		return !canWalkTo(pos, dx > 0 ? WEST : EAST) && !canWalkTo(pos, NORTH) && !canWalkTo(pos, SOUTH);

	return !canWalkTo(pos, dx > 0 ? WEST : EAST) && !canWalkTo(pos, dy > 0 ? NORTH : SOUTH);
}

bool Monster::getRangedDiagonalEscapeStep(Direction& dir)
{
	if (isSummon() || isFleeing() || challengeFocusDuration > 0 || mType->targetDistance <= 1 || !attackedCreature ||
		attackedCreature->isRemoved() || followCreature != attackedCreature)
		return false;

	const Position& pos = getPosition();
	const Position& targetPos = attackedCreature->getPosition();
	const int32_t distance = std::max(std::abs(pos.x - targetPos.x), std::abs(pos.y - targetPos.y));
	if (pos.z != targetPos.z || distance <= 1 || !canUseAttack(pos, attackedCreature))
		return false;

	for (Direction candidate : {NORTH, SOUTH, WEST, EAST})
	{
		if (!canWalkTo(pos, candidate))
			continue;

		const Position next = getNextPosition(candidate, pos);
		const int32_t nextDistance = std::max(std::abs(next.x - targetPos.x), std::abs(next.y - targetPos.y));
		if (nextDistance >= distance)
			return false;
	}

	DirVector candidates;
	int32_t bestDifference = std::numeric_limits<int32_t>::max();
	int32_t bestDistance = 0;
	for (Direction candidate : {NORTHWEST, NORTHEAST, SOUTHWEST, SOUTHEAST})
	{
		if (!canWalkTo(pos, candidate))
			continue;

		const Position next = getNextPosition(candidate, pos);
		const int32_t nextDistance = std::max(std::abs(next.x - targetPos.x), std::abs(next.y - targetPos.y));
		if (nextDistance <= 1 || !canUseAttack(next, attackedCreature))
			continue;

		const int32_t difference = std::abs(nextDistance - static_cast<int32_t>(mType->targetDistance));
		if (difference < bestDifference || (difference == bestDifference && nextDistance > bestDistance))
		{
			bestDifference = difference;
			bestDistance = nextDistance;
			candidates.clear();
		}
		if (difference == bestDifference && nextDistance == bestDistance)
			candidates.push_back(candidate);
	}
	if (candidates.empty())
		return false;

	dir = candidates[movementRandomRange(0, static_cast<int32_t>(candidates.size() - 1))];
	return true;
}

bool Monster::getRandomStep(const Position& creaturePos, Direction& dir)
{
	// if under challenge, it must NOT move randomly.
	if (challengeFocusDuration > 0)
		return false;

	DirVector dirVector = {NORTH, SOUTH, WEST, EAST};
	const bool restrictToSpawn = spawn && !isSummon() && !attackedCreature && !followCreature &&
		(spawn->isInSpawnWalkZone(creaturePos) || !getOtherFloorTarget());

	std::shuffle(dirVector.begin(), dirVector.end(), movementRandom);

	for (Direction d : dirVector)
	{
		if (restrictToSpawn && !spawn->isInSpawnWalkZone(getNextPosition(d, creaturePos)))
			continue;
		if (!canWalkTo(creaturePos, d))
			continue;

		dir = d;
		return true;
	}

	return false;
}

bool Monster::getDistanceStep(const Position& targetPos, Direction& dir, bool flee)
{
	const Position& pos = getPosition();
	if (pos.z != targetPos.z ||
		(!flee && (challengeFocusDuration > 0 || !attackedCreature || attackedCreature->isRemoved() || mType->targetDistance <= 1)))
		return false;

	const int32_t distance = std::max(std::abs(pos.x - targetPos.x), std::abs(pos.y - targetPos.y));
	if (!flee && (distance >= static_cast<int32_t>(mType->targetDistance) || !g_game.isSightClear(pos, targetPos, true)))
		return false;

	const bool preserveAttack = !flee && canUseAttack(pos, attackedCreature);
	DirVector farther, diagonalFarther, lateral, diagonalLateral, previous, diagonalPrevious;
	DirVector fartherWithoutAttack, lateralWithoutAttack, previousWithoutAttack;
	DirVector diagonalFartherWithoutAttack, diagonalLateralWithoutAttack, diagonalPreviousWithoutAttack;
	for (Direction candidate : {NORTH, SOUTH, WEST, EAST, NORTHWEST, NORTHEAST, SOUTHWEST, SOUTHEAST})
	{
		if (!canWalkTo(pos, candidate))
			continue;

		const Position nextPos = getNextPosition(candidate, pos);
		const int32_t nextDistance = std::max(std::abs(nextPos.x - targetPos.x), std::abs(nextPos.y - targetPos.y));

		if (nextDistance < distance)
			continue;

		const bool diagonal = candidate == NORTHWEST || candidate == NORTHEAST || candidate == SOUTHWEST || candidate == SOUTHEAST;

		if (preserveAttack && !canUseAttack(nextPos, attackedCreature))
		{
			if (nextPos == getLastPosition())
				(diagonal ? diagonalPreviousWithoutAttack : previousWithoutAttack).push_back(candidate);
			else if (nextDistance > distance)
				(diagonal ? diagonalFartherWithoutAttack : fartherWithoutAttack).push_back(candidate);
			else
				(diagonal ? diagonalLateralWithoutAttack : lateralWithoutAttack).push_back(candidate);

			continue;
		}

		if (nextPos == getLastPosition())
		{
			(diagonal ? diagonalPrevious : previous).push_back(candidate);
			continue;
		}

		if (nextDistance > distance)
			(diagonal ? diagonalFarther : farther).push_back(candidate);
		else
			(diagonal ? diagonalLateral : lateral).push_back(candidate);
	}

	for (const DirVector* candidates : {&farther, &lateral, &previous, &fartherWithoutAttack, &lateralWithoutAttack, &previousWithoutAttack,
		&diagonalFarther, &diagonalLateral, &diagonalPrevious, &diagonalFartherWithoutAttack,
		&diagonalLateralWithoutAttack, &diagonalPreviousWithoutAttack})
	{
		if (!candidates->empty())
		{
			dir = (*candidates)[movementRandomRange(0, static_cast<int32_t>(candidates->size() - 1))];
			return true;
		}
	}

	return false;
}

int32_t Monster::movementRandomRange(int32_t min, int32_t max)
{
	return std::uniform_int_distribution<int32_t>(min, max)(movementRandom);
}

uint32_t Monster::countNearbyHarmfulFields(const Position& pos) const
{
	uint32_t fieldCount = 0;
	for (int32_t dx = -1; dx <= 1; ++dx)
	{
		for (int32_t dy = -1; dy <= 1; ++dy)
		{
			const int32_t x = static_cast<int32_t>(pos.x) + dx;
			const int32_t y = static_cast<int32_t>(pos.y) + dy;
			if (x < 0 || y < 0 || x > 0xFFFF || y > 0xFFFF)
				continue;

			if (isHarmfulField(g_game.getTile(Position(static_cast<uint16_t>(x), static_cast<uint16_t>(y), pos.z))))
				++fieldCount;
		}
	}
	return fieldCount;
}

bool Monster::getFieldRetreatStep(const Position& creaturePos, Direction& dir)
{
	const Position& targetPos = attackedCreature->getPosition();
	const uint32_t currentCount = countNearbyHarmfulFields(creaturePos);
	uint32_t bestAttackCount = currentCount, bestOtherCount = currentCount;
	DirVector attackCandidates, otherCandidates;
	for (Direction candidate : {NORTH, SOUTH, EAST, WEST})
	{
		if (!canWalkTo(creaturePos, candidate))
			continue;

		const Position nextPos = getNextPosition(candidate, creaturePos);
		const uint32_t fieldCount = countNearbyHarmfulFields(nextPos);
		if (fieldCount >= currentCount)
			continue;

		const bool preservesAttack = canUseAttack(nextPos, attackedCreature);
		uint32_t& bestCount = preservesAttack ? bestAttackCount : bestOtherCount;
		DirVector& candidates = preservesAttack ? attackCandidates : otherCandidates;
		if (fieldCount < bestCount)
		{
			bestCount = fieldCount;
			candidates.clear();
			candidates.push_back(candidate);
		}
		else if (fieldCount == bestCount && !candidates.empty())
		{
			candidates.push_back(candidate);
		}
	}
	const DirVector& candidates = attackCandidates.empty() ? otherCandidates : attackCandidates;
	if (candidates.empty())
		return false;

	dir = candidates[movementRandomRange(0, static_cast<int32_t>(candidates.size() - 1))];
	fieldRetreatTargetId = attackedCreature->getID();
	fieldRetreatTargetPosition = targetPos;
	return true;
}

bool Monster::tryCombatReposition(Direction& dir)
{
	if (!isSummon() && !isFleeing() && attackedCreature && !attackedCreature->isRemoved() && followCreature == attackedCreature &&
		isTargetEnclosedByFields())
	{
		const int64_t now = OTSYS_TIME();
		if (!nextFieldCombatRepositionTime)
			nextFieldCombatRepositionTime = now + movementRandomRange(0, 200);
		const int64_t stepTime = std::max<int64_t>(MONSTER_FIELD_REPOSITION_INTERVAL, getStepDuration());
		const int64_t wait = std::max(nextFieldCombatRepositionTime - now, stepTime - getTimeSinceLastMove());
		if (wait > 0)
		{
			pendingWalkRetryDelay = wait;
			pendingWalkRetryIsThrottle = false;
			return false;
		}
		if (!getCombatRepositionStep(getPosition(), dir))
			return false;
		nextFieldCombatRepositionTime = now + stepTime + movementRandomRange(0, 200);
		return true;
	}
	if (getTimeSinceLastMove() < std::max<int64_t>(1000, getStepDuration()))
		return false;
	const int64_t now = OTSYS_TIME();
	if (!nextCombatRepositionTime)
		nextCombatRepositionTime = now + movementRandomRange(0, 1200);
	if (now < nextCombatRepositionTime || !getCombatRepositionStep(getPosition(), dir))
		return false;
	nextCombatRepositionTime = now + movementRandomRange(1000, 2500);
	return true;
}

bool Monster::getCombatRepositionStep(const Position& creaturePos, Direction& dir)
{
	if (!attackedCreature || attackedCreature->isRemoved())
		return false;

	const Position& targetPos = attackedCreature->getPosition();
	const int32_t distance = std::max(std::abs(creaturePos.x - targetPos.x), std::abs(creaturePos.y - targetPos.y));
	const bool blockedHybrid = !isSummon() && mType->targetDistance <= 1 && !hasFollowPath && followCreature == attackedCreature &&
		distance > 1 && isTargetEnclosedByFields();
	const int32_t maxDistance = mType->targetDistance > 1 ? std::max(distance, mType->targetDistance) : (blockedHybrid ? distance : 0);
	bool result = blockedHybrid && getFieldRetreatStep(creaturePos, dir);
	result = result ||
		(combatRepositionSteps >= 2 && movementRandomRange(1, 3) == 1 &&
			getDanceStep(creaturePos, dir, true, true, false, maxDistance, true));
	result = result || getDanceStep(creaturePos, dir, true, true, true, maxDistance);
	if (mType->targetDistance > 1)
	{
		result = result || getDanceStep(creaturePos, dir, true, true, false, maxDistance) ||
			getDanceStep(creaturePos, dir, true, false, true, maxDistance) ||
			getDanceStep(creaturePos, dir, true, false, false, maxDistance) || getRangedDiagonalEscapeStep(dir);
	}
	else
	{
		result = result || getDanceStep(creaturePos, dir, true, false, true, maxDistance) ||
			getDanceStep(creaturePos, dir, true, true, false, maxDistance) ||
			getDanceStep(creaturePos, dir, true, false, false, maxDistance);
	}
	if (result)
	{
		if (getNextPosition(dir, creaturePos) == getLastPosition())
			combatRepositionSteps = 0;
		else if (combatRepositionSteps < 3)
			++combatRepositionSteps;
		combatRepositionTargetId = attackedCreature->getID();
		combatRepositionTargetPosition = attackedCreature->getPosition();
	}
	return result;
}

bool Monster::getDanceStep(const Position& creaturePos, Direction& dir, bool keepAttack /*= true*/, bool keepDistance /*= true*/,
	bool avoidLastPosition /*= false*/, int32_t maxDistance /*= 0*/, bool preferLastPosition /*= false*/)
{
	if (challengeFocusDuration > 0 || !attackedCreature || attackedCreature->isRemoved())
		return false;

	const bool canDoAttackNow = canUseAttack(creaturePos, attackedCreature);
	const Position& centerPos = attackedCreature->getPosition();
	const int32_t centerToDist = std::max(std::abs(creaturePos.x - centerPos.x), std::abs(creaturePos.y - centerPos.y));
	DirVector dirVector;
	for (Direction candidate : {NORTH, SOUTH, EAST, WEST})
	{
		if (!canWalkTo(creaturePos, candidate))
			continue;

		Position newPos = creaturePos;
		switch (candidate)
		{
			case NORTH:
				--newPos.y;
				break;
			case SOUTH:
				++newPos.y;
				break;
			case EAST:
				++newPos.x;
				break;
			case WEST:
				--newPos.x;
				break;
			default:
				break;
		}
		const int32_t distance = std::max(std::abs(newPos.x - centerPos.x), std::abs(newPos.y - centerPos.y));
		if (maxDistance && distance > maxDistance)
			continue;
		if (avoidLastPosition && newPos == getLastPosition())
			continue;
		if (preferLastPosition && !(newPos == getLastPosition()))
			continue;
		if (keepDistance && distance != centerToDist)
			continue;
		if (mType->targetDistance > 1 && centerToDist <= mType->targetDistance && distance < centerToDist)
			continue;
		if (keepAttack && canDoAttackNow && !canUseAttack(newPos, attackedCreature))
			continue;
		dirVector.push_back(candidate);
	}

	if (dirVector.empty())
		return false;

	dir = dirVector[movementRandomRange(0, static_cast<int32_t>(dirVector.size() - 1))];
	return true;
}

bool Monster::isInSpawnRange(const Position& toPos)
{
	return masterRadius == -1 || !inDespawnRange(toPos);
}

bool Monster::canWalkTo(Position pos, Direction dir)
{
	pos = getNextPosition(dir, pos);

	if (!isInSpawnRange(pos) || !getWalkCache(pos))
		return false;

	Tile* tile = g_game.getTile(pos);

	if (!tile || g_game.isSwimmingPool(nullptr, getTile(), false) != g_game.isSwimmingPool(nullptr, tile, false))
	{
		return false;
	}

	if (isHarmfulField(tile))
		return false;

	return !tile->getTopVisibleCreature(this) && tile->__queryAdd(0, this, 1, FLAG_PATHFINDING) == RET_NOERROR;
}

bool Monster::onDeath()
{
	if (!Creature::onDeath())
		return false;

	if (isDying)
		return true;

	isDying = true;

	setAttackedCreature(nullptr);
	setFollowCreature(nullptr);

	destroySummons();

	clearTargetList();
	clearFriendList();
	onIdleStatus();

	if (raid)
	{
		raid->unRef();
		raid = nullptr;
	}

	const uint32_t monsterId = getID();
	auto removeMonster = [monsterId]()
	{
		if (Creature* creature = g_game.getCreatureByID(monsterId))
			g_game.removeCreature(creature, true);
	};
	g_dispatcher.addTask(createTask(std::move(removeMonster)));

	return true;
}

Item* Monster::createCorpse(DeathList deathList)
{
	if (summonAtDeath || master)
		return nullptr;

	Item* corpse = Creature::createCorpse(deathList);
	if (!corpse)
		return nullptr;

	if (mType->corpseUnique)
		corpse->setUniqueId(mType->corpseUnique);

	if (mType->corpseAction)
		corpse->setActionId(mType->corpseAction, false);

	if (deathList[0].isNameKill())
		return corpse;

	Creature* killer = deathList[0].getKillerCreature();

	if (deathList.size() > 1 && deathList[1].getDamage() > deathList[0].getDamage())
	{
		killer = deathList[1].getKillerCreature();
	}

	if (!killer)
		return corpse;

	Player* owner = nullptr;

	if (killer->getPlayer())
		owner = killer->getPlayer();
	else if (killer->isPlayerSummon())
		owner = killer->getPlayerMaster();

	if (!owner)
		return corpse;

	uint64_t stamina = g_config.getNumber(ConfigManager::STAMINA_DESTROY_LOOT);

	if (stamina && owner->getStamina() < (stamina * STAMINA_MULTIPLIER))
		lootDrop = LOOT_DROP_NONE;

	corpse->setCorpseOwner(owner->getGUID());
	return corpse;
}

bool Monster::inDespawnRange(const Position& pos)
{
	if (!spawn || mType->isLureable)
		return false;

	int32_t radius = g_config.getNumber(ConfigManager::DEFAULT_DESPAWNRADIUS);
	if (!radius)
		return false;

	if (masterRadius == -1)
		return false;

	if (!Spawns::getInstance()->isInZone(masterPosition, radius, pos))
		return true;

	return false;
}

bool Monster::despawn()
{
	if (g_config.getBool(ConfigManager::MONSTER_SPAWN_WALKBACK) && spawn && !attackedCreature && !followCreature)
	{
		return false;
	}

	return inDespawnRange(getPosition());
}

bool Monster::getCombatValues(int32_t& min, int32_t& max)
{
	if (!minCombatValue && !maxCombatValue)
		return false;

	double multiplier = (maxCombatValue > 0) ? g_config.getDouble(ConfigManager::RATE_MONSTER_DEFENSE)
		: g_config.getDouble(ConfigManager::RATE_MONSTER_ATTACK);

	min = static_cast<int32_t>(minCombatValue * multiplier);
	max = static_cast<int32_t>(maxCombatValue * multiplier);

	return true;
}

void Monster::cancelPendingAttack()
{
	pendingAttack = false;
	++pendingAttackToken;
}

void Monster::castAttackSpell(BaseSpell* spell, Creature* target, size_t spellIndex)
{
	if (!spell->requiresTargetDirection())
	{
		spell->castSpell(this, target);
		return;
	}

	const DirectionalCastContext context{spell, target->getID(), spellIndex, mType->spellRevision, g_spells->getRevision(),
		attackContextRevision, getPosition(), target->getPosition(), getDirection()};
	struct RestoreContext
	{
		const DirectionalCastContext*& slot;
		const DirectionalCastContext* previous;
		~RestoreContext() { slot = previous; }
	} restore{directionalCastContext, directionalCastContext};
	directionalCastContext = &context;
	spell->castSpell(this, target);
}

bool Monster::validateDirectionalCast(const BaseSpell* spell)
{
	const DirectionalCastContext* context = directionalCastContext;
	if (!context || context->spell != spell)
		return true;

	Creature* target = g_game.getCreatureByID(context->targetId);
	if (isRemoved() || getHealth() <= 0 || !target || target != attackedCreature || target->getHealth() <= 0 || !isTarget(target) ||
		context->monsterRevision != mType->spellRevision || context->registryRevision != g_spells->getRevision() ||
		context->contextRevision != attackContextRevision || !(context->position == getPosition()) ||
		!(context->targetPosition == target->getPosition()) || context->direction != getDirection() ||
		context->spellIndex >= mType->spellAttackList.size())
		return false;

	auto it = mType->spellAttackList.begin();
	std::advance(it, context->spellIndex);
	bool inRange = false;
	return it->getSpell() == spell && canHitTargetFromDirection(spell, target, getDirection()) &&
		canUseSpell(getPosition(), target->getPosition(), *it, inRange) &&
		g_game.isSightClear(getPosition(), target->getPosition(), true, this);
}

bool Monster::getTargetLookDirection(const Creature* target, Direction& lookDirection) const
{
	if (!target)
		return false;

	const Position& pos = getPosition();
	const Position& targetPos = target->getPosition();
	if (pos.z != targetPos.z || pos == targetPos)
		return false;

	const int_fast32_t offsetx = Position::getOffsetX(targetPos, pos);
	const int_fast32_t offsety = Position::getOffsetY(targetPos, pos);
	if (std::abs(offsetx) >= std::abs(offsety))
		lookDirection = offsetx < 0 ? WEST : EAST;
	else
		lookDirection = offsety < 0 ? NORTH : SOUTH;
	return true;
}

bool Monster::canHitTargetFromDirection(const BaseSpell* spell, const Creature* target, Direction attackDirection) const
{
	if (!spell || !target)
		return false;
	const DirectionalAreaMatch match = spell->getDirectionalAreaMatch(this, target, attackDirection);
	if (match != DirectionalAreaMatch::Unknown)
		return match == DirectionalAreaMatch::Inside;
	Direction targetDirection;
	return getTargetLookDirection(target, targetDirection) && targetDirection == attackDirection;
}

bool Monster::getTargetAttackDirection(const BaseSpell* spell, const Creature* target, Direction& attackDirection) const
{
	if (canHitTargetFromDirection(spell, target, getDirection()))
	{
		attackDirection = getDirection();
		return true;
	}
	if (!getTargetLookDirection(target, attackDirection))
		return false;
	if (canHitTargetFromDirection(spell, target, attackDirection))
		return true;
	for (Direction candidate : {NORTH, SOUTH, WEST, EAST})
	{
		if (canHitTargetFromDirection(spell, target, candidate))
		{
			attackDirection = candidate;
			return true;
		}
	}
	return false;
}

void Monster::finishPendingAttack(uint64_t token)
{
	if (!pendingAttack || token != pendingAttackToken)
		return;

	const uint32_t minimumAttackInterval = mType->minimumAttackInterval ? mType->minimumAttackInterval :
		(mType->targetDistance > 1 ? MONSTER_RANGED_ATTACK_CADENCE : 0);
	auto valid = [&]()
	{
		Creature* target = g_game.getCreatureByID(pendingAttackTargetId);
		const Position& pos = getPosition();
		const int32_t dx = static_cast<int32_t>(pos.x) - static_cast<int32_t>(pendingAttackPosition.x);
		const int32_t dy = static_cast<int32_t>(pos.y) - static_cast<int32_t>(pendingAttackPosition.y);
		if (isRemoved() || getHealth() <= 0 || pos.z != pendingAttackPosition.z || std::max(std::abs(dx), std::abs(dy)) > 1 ||
			!target || target != attackedCreature || target->getHealth() <= 0 ||
			!isTarget(target) || pendingAttackRevision != mType->spellRevision || attackSpellRevision != mType->spellRevision ||
			pendingAttackRegistryRevision != g_spells->getRevision() ||
			pendingAttackIndex >= mType->spellAttackList.size() || pendingAttackIndex >= attackSpellLastCast.size() ||
			pendingAttackIndex >= attackSpellLastTriggered.size() ||
			(minimumAttackInterval && static_cast<uint32_t>(OTSYS_TIME()) - lastAttackAction < minimumAttackInterval))
			return false;

		auto it = mType->spellAttackList.begin();
		std::advance(it, pendingAttackIndex);
		if (it->isMelee && isFleeing())
		{
			const Position& targetPos = target->getPosition();
			const int32_t distance = std::max(std::abs(pos.x - targetPos.x), std::abs(pos.y - targetPos.y));
			if (distance > (it->range ? static_cast<int32_t>(it->range) : 1))
				return false;
		}
		bool inRange = false;
		BaseSpell* spell = it->getSpell();
		return spell && spell->requiresTargetDirection() && canHitTargetFromDirection(spell, target, pendingAttackDirection) &&
			canUseSpell(getPosition(), target->getPosition(), *it, inRange) &&
			g_game.isSightClear(getPosition(), target->getPosition(), true, this);
	};

	if (!valid())
	{
		cancelPendingAttack();
		return;
	}

	const Direction attackDirection = pendingAttackDirection;
	if (attackDirection != getDirection())
	{
		const uint64_t context = attackContextRevision;
		const bool turned = g_game.internalCreatureTurn(this, attackDirection);
		if (!pendingAttack || token != pendingAttackToken)
			return;
		if (!turned || context != attackContextRevision || !valid() || getDirection() != attackDirection)
		{
			cancelPendingAttack();
			return;
		}
	}

	auto it = mType->spellAttackList.begin();
	std::advance(it, pendingAttackIndex);
	BaseSpell* spell = it->getSpell();
	const bool melee = it->isMelee;
	minCombatValue = it->minCombatValue;
	maxCombatValue = it->maxCombatValue;
	const uint32_t now = OTSYS_TIME();
	attackSpellLastCast[pendingAttackIndex] = now;
	attackSpellLastTriggered[pendingAttackIndex] = now;
	lastAttackAction = now;
	Creature* target = attackedCreature;
	cancelPendingAttack();
	if (melee)
		extraMeleeAttack = false;
	castAttackSpell(spell, target, pendingAttackIndex);
}

void Monster::finishPendingLook(uint64_t token)
{
	if (!pendingLook || token != pendingLookToken)
		return;

	pendingLook = false;
	Direction lookDirection;
	if (!isRemoved() && getHealth() > 0 && attackedCreature && attackedCreature->getID() == pendingLookTargetId &&
		isTarget(attackedCreature) && !isCloseTargetReactionPending() &&
		getTargetLookDirection(attackedCreature, lookDirection) && lookDirection != getDirection())
		g_game.internalCreatureTurn(this, lookDirection);
}

void Monster::updateLookDirection(bool afterStep)
{
	if (pendingLook || pendingAttack || !attackedCreature || !isTarget(attackedCreature) || isCloseTargetReactionPending())
		return;

	const uint32_t now = OTSYS_TIME();
	if (now - lastLookUpdate < (afterStep ? MONSTER_STEP_LOOK_INTERVAL : MONSTER_LOOK_INTERVAL))
		return;

	Direction newDir;
	if (!getTargetLookDirection(attackedCreature, newDir) || newDir == getDirection())
		return;

	pendingLookTargetId = attackedCreature->getID();
	pendingLook = true;
	const uint64_t token = ++pendingLookToken;
	const uint32_t monsterId = getID();
	auto finish = [monsterId, token]()
	{
		if (Creature* creature = g_game.getCreatureByID(monsterId))
			if (Monster* monster = creature->getMonster())
				monster->finishPendingLook(token);
	};
	if (!g_scheduler.addEvent(createSchedulerTask(MONSTER_FORCED_LOOK_DELAY, std::move(finish))))
	{
		std::clog << "[Error - Monster::updateLookDirection] Failed to schedule forced look for monster " << getID() << "." << std::endl;
		pendingLook = false;
		return;
	}
	lastLookUpdate = now;
}

void Monster::dropLoot(Container* corpse)
{
	if (corpse && lootDrop == LOOT_DROP_FULL)
		mType->dropLoot(corpse);
}

bool Monster::isAttackable() const
{
	return mType->isAttackable;
}

bool Monster::isHostile() const
{
	return mType->isHostile;
}

bool Monster::isPushable() const
{
	if (baseSpeed < 1)
		return false;

	return mType->pushable;
}

bool Monster::isWalkable() const
{
	return mType->isWalkable;
}

bool Monster::isFleeing() const
{
	// if challengeFocusDuration is active, it must NOT flee
	if (challengeFocusDuration > 0)
		return false;

	if (mType->runAwayHealth <= 0)
		return false;

	if (isSummon())
		return false;

	return getHealth() <= mType->runAwayHealth;
}

bool Monster::isImmune(CombatType_t type) const
{
	if (Creature::isImmune(type))
		return true;

	auto it = mType->elementMap.find(type);
	if (it == mType->elementMap.end())
		return false;

	return it->second >= 100;
}

void Monster::resetLight()
{
	internalLight.level = mType->lightLevel;
	internalLight.color = mType->lightColor;
}

void Monster::drainHealth(Creature* attacker, CombatType_t combatType, int32_t damage)
{
	const bool previouslyIgnoring = canIgnoreFieldDamage();
	Creature::drainHealth(attacker, combatType, damage);
	updateFieldWalkPolicy(previouslyIgnoring);

	if (damage > 0 && randomStepping)
	{
		ignoreFieldDamage = true;
		updateMapCache();
	}

	if (isInvisible())
		removeCondition(CONDITION_INVISIBLE);
}

void Monster::drainMana(Creature* attacker, CombatType_t combatType, int32_t damage)
{
	const bool previouslyIgnoring = canIgnoreFieldDamage();
	Creature::drainMana(attacker, combatType, damage);
	updateFieldWalkPolicy(previouslyIgnoring);
}

void Monster::onRecoverFromFlee()
{
	// Reset combat timers so attacks resume immediately
	attackTicks = 0;
	defenseTicks = 0;
	resetTicks = true;
	extraMeleeAttack = true;

	if (ignoreFieldDamage)
	{
		ignoreFieldDamage = false;
		updateMapCache();
	}

	updateTargetList();
	updateIdleStatus();

	if (attackedCreature && !attackedCreature->isRemoved())
	{
		const Position& myPos = getPosition();
		const Position& targetPos = attackedCreature->getPosition();
		int32_t dist = std::max(std::abs(myPos.x - targetPos.x), std::abs(myPos.y - targetPos.y));

		int32_t meleeRange = 1;
		for (const auto& sb : mType->spellAttackList)
		{
			if (sb.isMelee)
			{
				meleeRange = (sb.range > 0 ? std::min<int32_t>(meleeRange, sb.range) : 1);
			}
		}

		if (dist <= meleeRange)
		{
			setFollowCreature(attackedCreature);
			setAttackedCreature(attackedCreature);
		}
		else
		{
			hasFollowPath = false;
		}
	}
}

void Monster::changeHealth(int32_t healthChange)
{
	// Detect if we were fleeing before the change
	bool wasFleeing = isFleeing();

	setIdle(false);

	if (!hasRecentBattle())
	{
		lastDamage = OTSYS_TIME();
		updateMapCache();
	}

	Creature::changeHealth(healthChange);

	// If we were fleeing and now we are not, restore combat state so attacks resume promptly
	if (wasFleeing && !isFleeing())
	{
		onRecoverFromFlee();
	}
}

bool Monster::challengeCreature(Creature* creature, int32_t targetChangeCooldown)
{
	if (isSummon() || !selectTarget(creature))
		return false;

	// Challenge Focus: Blocks target changes during the cooldown.
	challengeFocusDuration = targetChangeCooldown; // normally 6000 ms
	targetChangeTicks = 0;

	// optional: we can also reset the internal cooldown
	m_targetChangeCooldown = 0;

	setAttackedCreature(creature);
	setFollowCreature(creature);

	return true;
}

bool Monster::convinceCreature(Creature* creature)
{
	Player* player = creature->getPlayer();

	if (player && !player->hasFlag(PlayerFlag_CanConvinceAll) && !mType->isConvinceable)
		return false;

	if (master)
	{
		if (master == creature)
			return false;

		master->removeSummon(this);
	}

	setFollowCreature(nullptr);
	setAttackedCreature(nullptr);
	destroySummons();

	creature->addSummon(this);
	updateTargetList();
	updateIdleStatus();

	SpectatorVec spectators;
	g_game.getSpectators(spectators, getPosition(), true, false);
	g_game.getSpectators(spectators, creature->getPosition(), true, false);

	isMasterInRange = true;

	for (auto* spectator : spectators)
		spectator->onCreatureConvinced(creature, this);

	if (spawn)
	{
		spawn->removeMonster(this);
		spawn = nullptr;
		masterRadius = -1;
	}

	if (raid)
	{
		raid->unRef();
		raid = nullptr;
	}

	return true;
}

void Monster::onCreatureConvinced(const Creature* convincer, const Creature* creature)
{
	if (convincer == this || (!isFriend(creature) && !isOpponent(creature)))
		return;

	updateTargetList();
	updateIdleStatus();
}

void Monster::getPathSearchParams(const Creature* creature, FindPathParams& fpp) const
{
	Creature::getPathSearchParams(creature, fpp);

	fpp.minTargetDist = 1;
	fpp.maxTargetDist = mType->targetDistance;
	if (!isSummon() && !isFleeing() && mType->targetDistance > 1 && creature == attackedCreature &&
		combatRepositionTargetId == creature->getID() && combatRepositionTargetPosition == creature->getPosition() &&
		canUseAttack(getPosition(), creature) && isTargetEnclosedByFields())
	{
		const Position& targetPos = creature->getPosition();
		const int32_t distance = std::max(std::abs(getPosition().x - targetPos.x), std::abs(getPosition().y - targetPos.y));
		if (distance > 1 && distance <= mType->targetDistance)
		{
			fpp.minTargetDist = distance;
			fpp.maxTargetDist = distance;
			fpp.fullPathSearch = true;
			return;
		}
	}

	if (isSummon())
	{
		if (master == creature)
		{
			fpp.maxTargetDist = 2;
			fpp.fullPathSearch = true;
		}
		else if (mType->targetDistance <= 1)
		{
			fpp.fullPathSearch = true;
		}
		else
		{
			fpp.fullPathSearch = !canUseAttack(getPosition(), creature);
		}
	}
	else if (isFleeing())
	{
		fpp.maxTargetDist = Map::maxViewportX;
		fpp.clearSight = false;
		fpp.keepDistance = true;
		fpp.fullPathSearch = true;
	}
	else if (mType->targetDistance <= 1)
	{
		fpp.fullPathSearch = true;
	}
	else
	{
		fpp.fullPathSearch = !canUseAttack(getPosition(), creature);
	}
}
