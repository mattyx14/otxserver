/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Creature system: core entity for living beings, 
 * handling movement, combat, conditions, 
 * events, and interactions with the game world.
 */

#include "otpch.h"
#include "creature.h"
#include "player.h"
#include "npc.h"
#include "monster.h"
#include "condition.h"
#include "combat.h"
#include "container.h"
#include "configmanager.h"
#include "game.h"

std::recursive_mutex AutoId::lock;
uint32_t AutoId::count = 1000;
AutoId::List AutoId::list;

extern Game g_game;
extern ConfigManager g_config;
extern CreatureEvents* g_creatureEvents;

Creature::Creature()
	: _tile(nullptr), id(0), removed(false), summonAtDeath(false), isMapLoaded(false), isUpdatingPath(false), checked(false),
		checkVector(-1), health(1000), healthMax(1000), mana(0), manaMax(0), lastFailedFollow(0), hideName(false), hideHealth(false),
		cannotMove(false), speakType(MSG_NONE), masterPosition(), masterRadius(-1), lastStep(0), lastStepCost(1), baseSpeed(220), varSpeed(0),
		skillLoss(true), lootDrop(LOOT_DROP_FULL), skull(SKULL_NONE), partyShield(SHIELD_NONE), guildEmblem(GUILDEMBLEM_NONE),
		direction(SOUTH), master(nullptr), followCreature(nullptr), eventWalk(0), cancelNextWalk(false), walkUpdateTicks(0),
		hasFollowPath(false), forceUpdateFollowPath(false), attackedCreature(nullptr), blockCount(0), blockTicks(0), lastHitCreature(0),
		lastDamageSource(COMBAT_NONE)
{
	std::memset(localMapCache, false, sizeof(localMapCache));
	onIdleStatus();
}

Creature::~Creature()
{
	attackedCreature = nullptr;
	conditionCleanup = true;
	removeConditions(CONDITIONEND_CLEANUP, false);

	for (auto* summon : summons)
	{
		summon->setAttackedCreature(nullptr);
		summon->setMaster(nullptr);
		summon->unRef();
	}

	summons.clear();

	conditions.clear();
	eventsList.clear();
}

bool Creature::canSee(const Position& myPos, const Position& pos, uint32_t viewRangeX, uint32_t viewRangeY)
{
	if (myPos.z <= 7)
	{
		if (pos.z > 7 || std::abs(myPos.z - pos.z) > 1)
			return false;
	}
	else if (myPos.z >= 8)
	{
		if (std::abs(myPos.z - pos.z) > 1)
			return false;
	}

	const int64_t offsetz = static_cast<int64_t>(myPos.z) - pos.z;
	const int64_t centerX = static_cast<int64_t>(myPos.x) + offsetz;
	const int64_t centerY = static_cast<int64_t>(myPos.y) + offsetz;

	return (static_cast<int64_t>(pos.x) >= centerX - viewRangeX && static_cast<int64_t>(pos.x) <= centerX + viewRangeX &&
		static_cast<int64_t>(pos.y) >= centerY - viewRangeY && static_cast<int64_t>(pos.y) <= centerY + viewRangeY);
}

bool Creature::canSee(const Position& pos) const
{
	return canSee(getPosition(), pos, Map::maxViewportX, Map::maxViewportY);
}

bool Creature::canSeeCreature(const Creature* creature) const
{
	return creature == this || (!creature->isGhost() && (!creature->isInvisible() || canSeeInvisibility()));
}

bool Creature::canWalkthrough(const Creature* creature) const
{
	if (creature == this)
		return true;

	if (const Creature* m = creature->getMaster())
	{
		if (m != this && canWalkthrough(m))
			return true;
	}

	return creature->isGhost() || creature->isWalkable() || (master && master != creature && master->canWalkthrough(creature));
}

int64_t Creature::getTimeSinceLastMove() const
{
	return lastStep ? (OTSYS_TIME() - lastStep) : 0x7FFFFFFFFFFFFFFFLL;
}

int32_t Creature::getWalkDelay(Direction dir) const
{
	return lastStep ? (getStepDuration(dir) - (OTSYS_TIME() - lastStep)) : 0;
}

int32_t Creature::getWalkDelay() const
{
	return lastStep ? (getStepDuration() - (OTSYS_TIME() - lastStep)) : 0;
}

void Creature::onThink(uint32_t interval)
{
	if (!isMapLoaded && useCacheMap())
	{
		isMapLoaded = true;
		updateMapCache();
	}

	if (followCreature && master != followCreature && !canSeeCreature(followCreature))
		internalCreatureDisappear(followCreature, false);

	if (attackedCreature && master != attackedCreature && !canSeeCreature(attackedCreature))
		internalCreatureDisappear(attackedCreature, false);

	blockTicks += interval;
	if (blockTicks >= 1000)
	{
		blockCount = std::min<uint32_t>(blockCount + 1, 2);
		blockTicks = 0;
	}

	if (followCreature)
	{
		walkUpdateTicks += interval;
		if (forceUpdateFollowPath || walkUpdateTicks >= 2000)
		{
			walkUpdateTicks = 0;
			forceUpdateFollowPath = false;
			isUpdatingPath = true;
		}
	}

	if (isUpdatingPath)
	{
		isUpdatingPath = false;
		goToFollowCreature();
	}

#ifndef __GROUPED_ATTACKS__
	onAttacking(interval / EVENT_CREATURECOUNT);
#else
	onAttacking(interval);
#endif
	if (isRemoved())
		return;

	executeConditions(interval);
	if (isRemoved())
		return;

	for (auto* event : getCreatureEvents(CREATURE_EVENT_THINK))
	{
		event->executeThink(this, interval);
		if (isRemoved())
			return;
	}
}

void Creature::onAttacking(uint32_t interval)
{
	if (!attackedCreature || attackedCreature->getHealth() < 1 || interval < 100)
		return;

	bool deny = false;
	for (auto* event : getCreatureEvents(CREATURE_EVENT_ATTACK))
	{
		if (!event->executeAction(this, attackedCreature) && !deny)
			deny = true;

		if (isRemoved() || !attackedCreature || attackedCreature->isRemoved())
			return;
	}

	if (deny)
		setAttackedCreature(nullptr);

	if (!attackedCreature)
		return;

	onAttacked();
	attackedCreature->onAttacked();

	if (g_game.isSightClear(getPosition(), attackedCreature->getPosition(), true, this))
		doAttacking(interval);
}

void Creature::onWalk()
{
	int64_t walkRetryDelay = 0;
	bool walkThrottleRetry = false;
	if (getWalkDelay() <= 0)
	{
		Direction dir;
		uint32_t flags = FLAG_IGNOREFIELDDAMAGE;

		if (!getNextStep(dir, flags))
		{
			if (Monster* monster = getMonster())
			{
				walkRetryDelay = monster->getWalkRetryDelay();
				walkThrottleRetry = monster->isWalkThrottleRetry();
			}
			if (!walkRetryDelay && listWalkDir.empty())
				onWalkComplete();

			stopEventWalk();
		}
		else if (g_game.internalMoveCreature(this, dir, flags) != RET_NOERROR)
		{
			forceUpdateFollowPath = true;
		}
	}

	if (cancelNextWalk)
	{
		walkRetryDelay = 0;
		cancelNextWalk = false;
		listWalkDir.clear();
		onWalkAborted();
	}

	if (eventWalk)
	{
		eventWalk = 0;
		addEventWalk();
	}
	else if (walkRetryDelay > 0 && getStepSpeed() > 0)
	{
		auto checkWalk = [creatureId = getID(), generation = ++walkEventGeneration]()
		{
			Creature* creature = g_game.getCreatureByID(creatureId);
			if (creature && creature->walkEventGeneration == generation)
				g_game.checkCreatureWalk(creatureId);
		};
		const int64_t delay = walkThrottleRetry ? walkRetryDelay : std::max<int64_t>(SCHEDULER_MINTICKS, walkRetryDelay);
		eventWalk = g_scheduler.addEvent(createSchedulerTask(delay, std::move(checkWalk)));
	}
}

void Creature::onWalk(Direction& dir)
{
	int32_t drunk = -1;

	if (!isSuppress(CONDITION_DRUNK))
	{
		for (auto* condition : conditions)
		{
			if (!condition || condition->getType() != CONDITION_DRUNK)
				continue;

			int32_t subId = condition->getSubId();
			if ((!condition->getEndTime() || condition->getEndTime() >= OTSYS_TIME()) && subId > drunk)
				drunk = subId;
		}
	}

	if (drunk < 0)
		return;

	drunk += 25;
	int32_t r = random_range(1, 100);
	if (r > drunk)
		return;

	int32_t tmp = drunk / 5;

	if (r <= tmp)
		dir = NORTH;
	else if (r <= tmp * 2)
		dir = WEST;
	else if (r <= tmp * 3)
		dir = SOUTH;
	else if (r <= tmp * 4)
		dir = EAST;

	g_game.internalCreatureSay(this, MSG_SPEAK_MONSTER_SAY, "Hicks!", isGhost());
}

bool Creature::getNextStep(Direction& dir, uint32_t&)
{
	if (listWalkDir.empty())
		return false;

	dir = listWalkDir.front();
	listWalkDir.pop_front();

	onWalk(dir);
	return true;
}

bool Creature::startAutoWalk(std::list<Direction>& listDir)
{
	listWalkDir = listDir;
	addEventWalk(listDir.size() == 1);
	return true;
}

void Creature::addEventWalk(bool firstStep)
{
	cancelNextWalk = false;

	if (getStepSpeed() < 1 || eventWalk)
		return;

	int64_t ticks = getEventStepTicks(firstStep);
	if (ticks < 1)
		return;
	bool walkThrottleWait = false;
	if (Monster* monster = getMonster())
	{
		const int64_t throttleDelay = monster->getWalkThrottleDelay();
		walkThrottleWait = throttleDelay > 0 && throttleDelay >= ticks && throttleDelay < SCHEDULER_MINTICKS;
		ticks = std::max<int64_t>(ticks, throttleDelay);
	}

	// A one-millisecond throttle is a real delay, not the immediate-step sentinel.
	if (ticks == 1 && !walkThrottleWait)
	{
		g_game.checkCreatureWalk(getID());
		if (isRemoved() || eventWalk)
			return;
	}

	auto checkWalk = [creatureId = getID(), generation = ++walkEventGeneration]()
	{
		Creature* creature = g_game.getCreatureByID(creatureId);
		if (creature && creature->walkEventGeneration == generation)
			g_game.checkCreatureWalk(creatureId);
	};
	const int64_t delay = walkThrottleWait ? ticks : std::max<int64_t>(SCHEDULER_MINTICKS, ticks);
	eventWalk = g_scheduler.addEvent(createSchedulerTask(delay, std::move(checkWalk)));
}

void Creature::stopEventWalk()
{
	if (!eventWalk)
		return;

	g_scheduler.stopEvent(eventWalk);
	eventWalk = 0;
	++walkEventGeneration;
}

void Creature::updateMapCache()
{
	const Position& pos = getPosition();
	Position dest(0, 0, pos.z);
	for (int32_t y = -((mapWalkHeight - 1) / 2); y <= ((mapWalkHeight - 1) / 2); ++y)
	{
		for (int32_t x = -((mapWalkWidth - 1) / 2); x <= ((mapWalkWidth - 1) / 2); ++x)
		{
			const int32_t tileX = static_cast<int32_t>(pos.x) + x;
			const int32_t tileY = static_cast<int32_t>(pos.y) + y;
			if (tileX < 0 || tileY < 0 || tileX > 0xFFFF || tileY > 0xFFFF)
			{
				updateTileCache(nullptr, x, y);
				continue;
			}

			dest.x = static_cast<uint16_t>(tileX);
			dest.y = static_cast<uint16_t>(tileY);
			updateTileCache(g_game.getTile(dest), x, y);
		}
	}
}

void Creature::updateTileCache(const Tile* tile, int32_t dx, int32_t dy)
{
	if (std::abs(dx) <= (mapWalkWidth - 1) / 2 && std::abs(dy) <= (mapWalkHeight - 1) / 2)
	{
		int32_t x = (mapWalkWidth - 1) / 2 + dx;
		int32_t y = (mapWalkHeight - 1) / 2 + dy;

		localMapCache[y][x] = (tile && tile->__queryAdd(0, this, 1, FLAG_PATHFINDING) == RET_NOERROR);
	}
}

void Creature::updateTileCache(const Tile* tile, const Position& pos)
{
	const Position& myPos = getPosition();
	if (pos.z == myPos.z)
		updateTileCache(tile, pos.x - myPos.x, pos.y - myPos.y);
}

void Creature::updateTileCache(const Tile* tile)
{
	if (isMapLoaded && tile->getPosition().z == getPosition().z)
		updateTileCache(tile, tile->getPosition());
}

int32_t Creature::getWalkCache(const Position& pos) const
{
	if (!useCacheMap())
		return 2;

	const Position& myPos = getPosition();
	if (myPos.z != pos.z)
		return 0;

	if (pos == myPos)
		return 1;

	int32_t dx = pos.x - myPos.x;
	int32_t dy = pos.y - myPos.y;

	if (std::abs(dx) <= (mapWalkWidth - 1) / 2 && std::abs(dy) <= (mapWalkHeight - 1) / 2)
	{
		int32_t x = (mapWalkWidth - 1) / 2 + dx;
		int32_t y = (mapWalkHeight - 1) / 2 + dy;
		return localMapCache[y][x] ? 1 : 0;
	}

	return 2;
}

void Creature::onAddTileItem(const Tile* tile, const Position& pos, const Item*)
{
	if (isMapLoaded && pos.z == getPosition().z)
		updateTileCache(tile, pos);
}

void Creature::onUpdateTileItem(
	const Tile* tile, const Position& pos, const Item*, const ItemType& oldType, const Item*, const ItemType& newType)
{
	if (isMapLoaded &&
		(oldType.blockSolid || oldType.blockPathFind || oldType.isMagicField() || newType.blockPathFind || newType.blockSolid ||
			newType.isMagicField()) &&
		pos.z == getPosition().z)
	{
		updateTileCache(tile, pos);
	}
}

void Creature::onRemoveTileItem(const Tile* tile, const Position& pos, const ItemType& iType, const Item*)
{
	if (isMapLoaded && (iType.blockSolid || iType.blockPathFind || iType.isGroundTile() || iType.isMagicField()) &&
		pos.z == getPosition().z)
	{
		updateTileCache(tile, pos);
	}
}

void Creature::onCreatureAppear(const Creature* creature)
{
	if (creature == this)
	{
		if (useCacheMap())
		{
			isMapLoaded = true;
			updateMapCache();
		}
	}
	else if (isMapLoaded && creature->getPosition().z == getPosition().z)
	{
		updateTileCache(creature->getTile(), creature->getPosition());
	}
}

void Creature::internalCreatureDisappear(const Creature* creature, bool isLogout)
{
	if (attackedCreature == creature)
	{
		setAttackedCreature(nullptr);
		onTargetDisappear(isLogout);
	}

	if (followCreature == creature)
	{
		setFollowCreature(nullptr);
		onFollowCreatureDisappear(isLogout);
	}
}

void Creature::onRemovedCreature()
{
	setRemoved();
	removeList();
	if (master && !master->isRemoved())
		master->removeSummon(this);
}

void Creature::onChangeZone(ZoneType_t zone)
{
	if (attackedCreature && zone == ZONE_PROTECTION)
		internalCreatureDisappear(attackedCreature, false);
}

void Creature::onTargetChangeZone(ZoneType_t zone)
{
	if (zone == ZONE_PROTECTION)
		internalCreatureDisappear(attackedCreature, false);
}

void Creature::onCreatureMove(
	const Creature* creature, const Tile* newTile, const Position& newPos, const Tile* oldTile, const Position& oldPos, bool teleport)
{
	if (creature == this)
	{
		if (!oldTile->floorChange() && !oldTile->positionChange())
			setLastPosition(oldPos);

		lastStep = OTSYS_TIME();
		lastStepCost = 1;

		if (!teleport)
		{
			if (oldPos.z != newPos.z)
				lastStepCost = 2;
			else if (std::abs(newPos.x - oldPos.x) >= 1 && std::abs(newPos.y - oldPos.y) >= 1)
				lastStepCost = 3;
		}
		else
		{
			stopEventWalk();
		}

		if (!summons.empty() &&
			(!g_config.getBool(ConfigManager::TELEPORT_SUMMONS) ||
				(g_config.getBool(ConfigManager::TELEPORT_PLAYER_SUMMONS) && !getPlayer())))
		{
			std::list<Creature*> despawnList;
			for (auto* s : summons)
			{
				const Position pos = s->getPosition();
				if (std::abs(pos.z - newPos.z) > 2 || std::max(std::abs(newPos.x - pos.x), std::abs((newPos.y - 1) - pos.y)) > 30)
				{
					despawnList.push_back(s);
				}
			}

			for (auto* s : despawnList)
				g_game.removeCreature(s, true);
		}

		if (newTile->getZone() != oldTile->getZone())
			onChangeZone(getZone());

		if (isMapLoaded)
		{
			if (!teleport && oldPos.z == newPos.z && newPos.x >= (mapWalkWidth - 1) / 2 && newPos.x <= 0xFFFF - (mapWalkWidth - 1) / 2 &&
				newPos.y >= (mapWalkHeight - 1) / 2 && newPos.y <= 0xFFFF - (mapWalkHeight - 1) / 2)
			{
				Tile* tile = nullptr;
				const Position& myPos = getPosition();

				if (oldPos.y > newPos.y)
				{
					for (int32_t y = mapWalkHeight - 2; y >= 0; --y)
						memcpy(localMapCache[y + 1], localMapCache[y], sizeof(localMapCache[y]));

					for (int32_t x = -((mapWalkWidth - 1) / 2); x <= ((mapWalkWidth - 1) / 2); ++x)
					{
						tile = g_game.getTile(myPos.x + x, myPos.y - ((mapWalkHeight - 1) / 2), myPos.z);
						updateTileCache(tile, x, -((mapWalkHeight - 1) / 2));
					}
				}
				else if (oldPos.y < newPos.y)
				{
					for (int32_t y = 0; y <= mapWalkHeight - 2; ++y)
						memcpy(localMapCache[y], localMapCache[y + 1], sizeof(localMapCache[y]));

					for (int32_t x = -((mapWalkWidth - 1) / 2); x <= ((mapWalkWidth - 1) / 2); ++x)
					{
						tile = g_game.getTile(myPos.x + x, myPos.y + ((mapWalkHeight - 1) / 2), myPos.z);
						updateTileCache(tile, x, (mapWalkHeight - 1) / 2);
					}
				}

				if (oldPos.x < newPos.x)
				{
					int32_t starty = 0, endy = mapWalkHeight - 1;
					int32_t dy = oldPos.y - newPos.y;

					if (dy < 0)
						endy += dy;
					else if (dy > 0)
						starty += dy;

					for (int32_t y = starty; y <= endy; ++y)
					{
						for (int32_t x = 0; x <= mapWalkWidth - 2; ++x)
							localMapCache[y][x] = localMapCache[y][x + 1];
					}

					for (int32_t y = -((mapWalkHeight - 1) / 2); y <= ((mapWalkHeight - 1) / 2); ++y)
					{
						tile = g_game.getTile(myPos.x + ((mapWalkWidth - 1) / 2), myPos.y + y, myPos.z);
						updateTileCache(tile, (mapWalkWidth - 1) / 2, y);
					}
				}
				else if (oldPos.x > newPos.x)
				{
					int32_t starty = 0, endy = mapWalkHeight - 1;
					int32_t dy = oldPos.y - newPos.y;

					if (dy < 0)
						endy += dy;
					else if (dy > 0)
						starty += dy;

					for (int32_t y = starty; y <= endy; ++y)
					{
						for (int32_t x = mapWalkWidth - 2; x >= 0; --x)
							localMapCache[y][x + 1] = localMapCache[y][x];
					}

					for (int32_t y = -((mapWalkHeight - 1) / 2); y <= ((mapWalkHeight - 1) / 2); ++y)
					{
						tile = g_game.getTile(myPos.x - ((mapWalkWidth - 1) / 2), myPos.y + y, myPos.z);
						updateTileCache(tile, -((mapWalkWidth - 1) / 2), y);
					}
				}

				updateTileCache(oldTile, oldPos);
			}
			else
			{
				updateMapCache();
			}
		}
	}
	else if (isMapLoaded)
	{
		const Position& myPos = getPosition();

		if (newPos.z == myPos.z)
			updateTileCache(newTile, newPos);

		if (oldPos.z == myPos.z)
			updateTileCache(oldTile, oldPos);
	}

	if (creature == followCreature || (creature == this && followCreature))
	{
		if (hasFollowPath)
		{
			if (getWalkDelay() <= 0)
			{
				isUpdatingPath = false;
				auto updateWalk = [creatureId = getID()]()
				{
					g_game.updateCreatureWalk(creatureId);
				};
				g_dispatcher.addTask(createTask(std::move(updateWalk)));
			}
			else
			{
				isUpdatingPath = true;
			}
		}

		if (newPos.z != oldPos.z || !canSee(followCreature->getPosition()))
			internalCreatureDisappear(followCreature, false);
	}

	if (creature == attackedCreature || (creature == this && attackedCreature))
	{
		if (newPos.z == oldPos.z && canSee(attackedCreature->getPosition()))
		{
			if (hasExtraSwing())
			{
				auto checkAttack = [creatureId = getID()]()
				{
					g_game.checkCreatureAttack(creatureId);
				};
				g_dispatcher.addTask(createTask(std::move(checkAttack)));
			}

			if (newTile->getZone() != oldTile->getZone())
				onTargetChangeZone(attackedCreature->getZone());
		}
		else
		{
			internalCreatureDisappear(attackedCreature, false);
		}
	}
}

bool Creature::onDeath()
{
	summonAtDeath = summonAtDeath || isSummon();
	DeathList deathList = getKillers();
	bool deny = false;

	for (auto* event : getCreatureEvents(CREATURE_EVENT_PREPAREDEATH))
	{
		if (!event->executePrepareDeath(this, deathList) && !deny)
			deny = true;
	}

	if (deny)
		return false;

	int32_t size = deathList.size();
	int32_t limit = g_config.getNumber(ConfigManager::DEATH_ASSISTS) + 1;
	if (limit > 0 && size > limit)
		size = limit;

	Creature* tmp = nullptr;
	CreatureVector justifyVec;
	int32_t i = 0;

	for (auto it = deathList.begin(); it != deathList.end(); ++it, ++i)
	{
		if (it->isNameKill())
			continue;

		if (it == deathList.begin())
			it->setLast();

		if (i < size)
		{
			if (it->getKillerCreature()->getPlayer())
				tmp = it->getKillerCreature();
			else if (it->getKillerCreature()->getPlayerMaster())
				tmp = it->getKillerCreature()->getMaster();
		}

		if (tmp)
		{
			if (std::find(justifyVec.begin(), justifyVec.end(), tmp) == justifyVec.end())
			{
				it->setJustify();
				justifyVec.push_back(tmp);
			}

			tmp = nullptr;
		}

		if (!it->getKillerCreature()->onKilledCreature(this, *it) && it->isLast())
			return false;
	}

	for (auto& it : damageMap)
	{
		if ((tmp = g_game.getCreatureByID(it.first)))
			tmp->onTargetKilled(this);
	}

	if (summonAtDeath)
	{
		g_game.addMagicEffect(getPosition(), MAGIC_EFFECT_POFF);
	}
	else
	{
		dropCorpse(deathList);
	}

	if (master)
		master->removeSummon(this);

	return true;
}

void Creature::dropCorpse(DeathList deathList)
{
	if (summonAtDeath || master)
	{
		g_game.addMagicEffect(getPosition(), MAGIC_EFFECT_POFF);
		return;
	}

	Item* corpse = createCorpse(deathList);
	if (corpse)
	{
		corpse->addRef();
		corpse->setCorpse(true);
		corpse->setParent(VirtualCylinder::virtualCylinder);
	}

	bool deny = false;
	for (auto* event : getCreatureEvents(CREATURE_EVENT_DEATH))
	{
		if (!event->executeDeath(this, corpse, deathList) && !deny)
			deny = true;
	}

	if (!corpse)
		return;

	if (corpse->getParent() != VirtualCylinder::virtualCylinder)
	{
		corpse->unRef();
		return;
	}

	corpse->setParent(nullptr);

	if (deny)
	{
		corpse->unRef();
		return;
	}

	Tile* tile = getTile();
	if (!tile)
	{
		corpse->unRef();
		return;
	}

	Item* splash = nullptr;

	switch (getRace())
	{
		case RACE_VENOM:
			splash = Item::CreateItem(ITEM_FULLSPLASH, FLUID_GREEN);
			break;
		case RACE_BLOOD:
			splash = Item::CreateItem(ITEM_FULLSPLASH, FLUID_BLOOD);
			break;
		default:
			break;
	}

	if (splash)
	{
		splash->addRef();
		const ReturnValue result = g_game.internalAddItem(nullptr, tile, splash, INDEX_WHEREEVER, FLAG_NOLIMIT);
		if (result == RET_NOERROR && !splash->isRemoved())
			g_game.startDecay(splash);
		else if (result != RET_NOERROR)
		{
			std::clog << "[Error - Creature::dropCorpse] Could not add splash, error " << result << std::endl;
		}

		splash->unRef();
	}

	const ReturnValue result = g_game.internalAddItem(nullptr, tile, corpse, INDEX_WHEREEVER, FLAG_NOLIMIT);
	if (result == RET_NOERROR)
	{
		if (!corpse->isRemoved())
		{
			dropLoot(corpse->getContainer());
			if (!corpse->isRemoved())
				g_game.startDecay(corpse);
		}
	}
	else
	{
		std::clog << "[Error - Creature::dropCorpse] Could not add corpse, error " << result << std::endl;
	}

	corpse->unRef();
}

DeathList Creature::getKillers()
{
	DeathList killers;

	Creature* lhc = g_game.getCreatureByID(lastHitCreature);
	if (lhc)
	{
		int32_t damage = 0;
		auto it = damageMap.find(lastHitCreature);
		if (it != damageMap.end())
			damage = it->second.total;

		killers.push_back(DeathEntry(lhc, damage));
	}
	else
	{
		killers.push_back(DeathEntry(getCombatName(lastDamageSource), 0));
	}

	int32_t requiredTime = g_config.getNumber(ConfigManager::DEATHLIST_REQUIRED_TIME);
	int64_t now = OTSYS_TIME();

	for (auto& it : damageMap)
	{
		auto cb = it.second;

		if ((now - cb.ticks) > requiredTime)
			continue;

		Creature* mdc = g_game.getCreatureByID(it.first);
		if (!mdc || mdc == lhc || (lhc && (mdc->getMaster() == lhc || lhc->getMaster() == mdc)))
			continue;

		bool deny = false;

		for (auto fit = killers.begin(); fit != killers.end(); ++fit)
		{
			if (fit->isNameKill())
				continue;

			Creature* tmp = fit->getKillerCreature();

			if (!(mdc->getName() == tmp->getName() && mdc->getMaster() == tmp->getMaster()) &&
				(!mdc->getMaster() || (mdc->getMaster() != tmp && mdc->getMaster() != tmp->getMaster())) &&
				(mdc->getSummonCount() <= 0 || tmp->getMaster() != mdc))
				continue;

			deny = true;
			break;
		}

		if (!deny)
			killers.push_back(DeathEntry(mdc, cb.total));
	}

	if (killers.size() > 1)
		std::sort(killers.begin() + 1, killers.end(), DeathLessThan());

	return killers;
}

bool Creature::hasBeenAttacked(uint32_t attackerId) const
{
	auto it = damageMap.find(attackerId);
	if (it != damageMap.end())
		return (OTSYS_TIME() - it->second.ticks) <= g_config.getNumber(ConfigManager::PZ_LOCKED);

	return false;
}

Item* Creature::createCorpse(DeathList)
{
	return Item::CreateItem(getLookCorpse());
}

void Creature::changeHealth(int32_t healthChange)
{
	if (healthChange > 0)
		health += std::min(healthChange, getMaxHealth() - health);
	else
		health = std::max<int32_t>(0, health + healthChange);

	g_game.addCreatureHealth(this);
}

void Creature::changeMana(int32_t manaChange)
{
	if (manaChange > 0)
		mana += std::min(manaChange, getMaxMana() - mana);
	else
		mana = std::max<int32_t>(0, mana + manaChange);
}

void Creature::changeMaxMana(int32_t manaChange)
{
	manaMax = manaChange;
	if (mana > getMaxMana())
		mana = getMaxMana();
	if (Player* player = getPlayer())
		player->sendStats();
}

void Creature::changeMaxHealth(int32_t healthChange)
{
	healthMax = healthChange;
	if (health > getMaxHealth())
		health = getMaxHealth();
	g_game.addCreatureHealth(this);
	if (Player* player = getPlayer())
		player->sendStats();
}

bool Creature::getStorage(const std::string& key, std::string& value) const
{
	auto it = storageMap.find(key);
	if (it == storageMap.end())
	{
		value = "-1";
		return false;
	}

	value = it->second;
	return true;
}

bool Creature::setStorage(const std::string& key, const std::string& value)
{
	storageMap[key] = value;
	return true;
}

void Creature::gainHealth(Creature* caster, int32_t healthGain)
{
	if (healthGain > 0)
	{
		int32_t prev = getHealth();
		changeHealth(healthGain);
		int32_t effective = getHealth() - prev;
		if (caster)
			caster->onTargetGainHealth(this, effective);
	}
	else
	{
		changeHealth(healthGain);
	}
}

void Creature::drainHealth(Creature* attacker, CombatType_t combatType, int32_t damage)
{
	lastDamageSource = combatType;
	onAttacked();
	changeHealth(-damage);
	if (attacker)
		attacker->onTargetDrainHealth(this, damage);
}

void Creature::drainMana(Creature* attacker, CombatType_t combatType, int32_t damage)
{
	lastDamageSource = combatType;
	onAttacked();
	changeMana(-damage);
	if (attacker)
		attacker->onTargetDrainMana(this, damage);
}

BlockType_t Creature::blockHit(
	Creature* attacker, CombatType_t combatType, int32_t& damage, bool checkDefense, bool checkArmor, bool, bool, bool)
{
	BlockType_t blockType = BLOCK_NONE;

	if (isImmune(combatType))
	{
		damage = 0;
		blockType = BLOCK_IMMUNITY;
	}
	else if (checkDefense || checkArmor)
	{
		bool hasDefense = false;

		if (blockCount > 0)
		{
			--blockCount;
			hasDefense = true;
		}

		if (checkDefense && hasDefense)
		{
			int32_t maxDef = getDefense();
			damage -= random_range(0, maxDef);

			if (damage <= 0)
			{
				damage = 0;
				blockType = BLOCK_DEFENSE;
				checkArmor = false;
			}
		}

		if (checkArmor)
		{
			const int32_t armor = getArmor();
			if (armor > 0)
			{
				const int32_t minAbsorption = armor / 2;
				const int32_t maxAbsorption = armor - 1;
				damage -= random_range(minAbsorption, std::max(minAbsorption, maxAbsorption));
			}

			if (damage <= 0)
			{
				damage = 0;
				blockType = BLOCK_ARMOR;
			}
		}

		if (hasDefense && blockType != BLOCK_NONE)
			onBlockHit(blockType);
	}

	if (attacker)
	{
		attacker->onTarget(this);
		attacker->onTargetBlockHit(this, blockType);
	}

	onAttacked();
	return blockType;
}

bool Creature::setAttackedCreature(Creature* creature)
{
	if (creature)
	{
		const Position& pos = creature->getPosition();
		if (pos.z != getPosition().z || !canSee(pos))
		{
			attackedCreature = nullptr;
			return false;
		}
	}

	attackedCreature = creature;

	if (attackedCreature)
	{
		onTarget(attackedCreature);
		attackedCreature->onAttacked();
	}

	for (auto* s : summons)
		s->setAttackedCreature(creature);

	if (creature)
	{
		if (auto* cond = getCondition(CONDITION_LOGINPROTECTION, static_cast<ConditionId_t>(CONDITIONID_DEFAULT)))
			removeCondition(cond);
	}

	return true;
}

void Creature::getPathSearchParams(const Creature*, FindPathParams& fpp) const
{
	fpp.fullPathSearch = !hasFollowPath;
	fpp.clearSight = true;
	fpp.maxSearchDist = 12;
	fpp.minTargetDist = 1;
	fpp.maxTargetDist = 1;
}

void Creature::goToFollowCreature()
{
	if (getPlayer() && (OTSYS_TIME() - lastFailedFollow <= g_config.getNumber(ConfigManager::FOLLOW_EXHAUST)))
		return;

	if (followCreature)
	{
		Monster* monster = getMonster();
		FindPathParams fpp;
		getPathSearchParams(followCreature, fpp);

		Direction distanceStep;
		if (monster && (monster->isTrappedByTarget() || monster->isAtRangedAttackPosition()))
		{
			listWalkDir.clear();
			hasFollowPath = true;
		}
		else if (monster && monster->hasRangedRetreatPath())
		{
			hasFollowPath = true;
		}
		else if (monster && !monster->isSummon() && followCreature == attackedCreature && !monster->isFleeing() &&
			monster->getDistanceStep(followCreature->getPosition(), distanceStep))
		{
			listWalkDir.clear();
			listWalkDir.push_back(distanceStep);
			hasFollowPath = true;
			startAutoWalk(listWalkDir);
		}
		else if (monster ? monster->getPreferredFollowPath(followCreature, listWalkDir, fpp)
			: g_game.getPathToEx(this, followCreature->getPosition(), listWalkDir, fpp))
		{
			if (monster)
			{
				monster->clearFieldRetreat();
				monster->rememberRangedRetreatPath(followCreature);
			}

			hasFollowPath = true;
			startAutoWalk(listWalkDir);
		}
		else if (monster && monster->getCloserFollowPath(followCreature, listWalkDir))
		{
			hasFollowPath = true;
			startAutoWalk(listWalkDir);
		}
		else
		{
			hasFollowPath = false;
			lastFailedFollow = OTSYS_TIME();
			if (Player* player = getPlayer())
			{
				player->setFollowCreature(nullptr);
				player->sendCancelMessage(RET_THEREISNOWAY);
			}
		}
	}

	onFollowCreatureComplete(followCreature);
}

bool Creature::setFollowCreature(Creature* creature, bool)
{
	if (creature)
	{
		if (followCreature == creature)
			return true;

		const Position& pos = creature->getPosition();
		if (pos.z != getPosition().z || !canSee(pos))
		{
			followCreature = nullptr;
			return false;
		}

		if (!listWalkDir.empty())
		{
			listWalkDir.clear();
			onWalkAborted();
		}

		hasFollowPath = false;
		forceUpdateFollowPath = false;
		followCreature = creature;
		isUpdatingPath = true;
	}
	else
	{
		isUpdatingPath = false;
		followCreature = nullptr;
	}

	onFollowCreature(creature);
	return true;
}

double Creature::getDamageRatio(Creature* attacker) const
{
	if (!attacker)
		return 0.0;

	double totalDamage = 0.0;
	double attackerDamage = 0.0;
	const uint32_t attackerId = attacker->getID();

	for (const auto& it : damageMap)
	{
		totalDamage += it.second.total;
		if (it.first == attackerId)
			attackerDamage += it.second.total;
	}

	return totalDamage > 0.0 ? (attackerDamage / totalDamage) : 0.0;
}

uint64_t Creature::getMostDamageDealer() const
{
	uint64_t topAttacker = 0;
	double highestDamage = 0.0;
	for (const auto& entry : damageMap)
	{
		if (static_cast<double>(entry.second.total) > highestDamage)
		{
			highestDamage = static_cast<double>(entry.second.total);
			topAttacker = entry.first;
		}
	}

	return topAttacker;
}

double Creature::getGainedExperience(Creature* attacker) const
{
	return getDamageRatio(attacker) * static_cast<double>(getLostExperience());
}

void Creature::addDamagePoints(Creature* attacker, int32_t damagePoints)
{
	if (damagePoints < 0)
		return;

	const uint32_t attackerId = attacker ? attacker->getID() : 0;
	auto it = damageMap.find(attackerId);

	if (it != damageMap.end())
	{
		it->second.ticks = OTSYS_TIME();
		if (damagePoints > 0)
			it->second.total += damagePoints;
	}
	else
	{
		damageMap[attackerId] = CountBlock_t(damagePoints);
	}

	if (damagePoints > 0)
		lastHitCreature = attackerId;
}

void Creature::addHealPoints(Creature* caster, int32_t healthPoints)
{
	if (healthPoints <= 0)
		return;

	const uint32_t casterId = caster ? caster->getID() : 0;
	auto it = healMap.find(casterId);

	if (it != healMap.end())
	{
		it->second.ticks = OTSYS_TIME();
		it->second.total += healthPoints;
	}
	else
	{
		healMap[casterId] = CountBlock_t(healthPoints);
	}
}

void Creature::onAddCondition(ConditionType_t type, bool hadCondition)
{
	switch (type)
	{
		case CONDITION_INVISIBLE:
			if (!hadCondition)
				g_game.internalCreatureChangeVisible(this, VISIBLE_DISAPPEAR);
			break;

		case CONDITION_PARALYZE:
			if (hasCondition(CONDITION_HASTE, -1, false))
				removeCondition(CONDITION_HASTE);
			break;

		case CONDITION_HASTE:
			if (hasCondition(CONDITION_PARALYZE, -1, false))
				removeCondition(CONDITION_PARALYZE);
			break;

		default:
			break;
	}
}

void Creature::onEndCondition(ConditionType_t type, ConditionId_t)
{
	if (type == CONDITION_INVISIBLE && !hasCondition(CONDITION_INVISIBLE, -1, false))
		g_game.internalCreatureChangeVisible(this, VISIBLE_APPEAR);
}

void Creature::onTickCondition(ConditionType_t type, ConditionId_t, int32_t, bool& remove)
{
	if (getTile()->getFieldItem())
	{
		const CombatType_t combatType = conditionToCombatType(type);
		if (combatType != COMBAT_NONE)
		{
			auto matchesCombatType = [&](const MagicField* field)
			{
				return field->getCombatType() == combatType;
			};
			remove = !getTile()->hasFieldMatching(std::move(matchesCombatType));
		}
	}
}

void Creature::onCombatRemoveCondition(const Creature*, Condition* condition)
{
	removeCondition(condition);
}

void Creature::onIdleStatus()
{
	if (getHealth() > 0)
	{
		healMap.clear();
		damageMap.clear();
	}
}

void Creature::onTargetDrainHealth(Creature* target, int32_t points)
{
	onTargetDrain(target, points);
}

void Creature::onTargetDrainMana(Creature* target, int32_t points)
{
	onTargetDrain(target, points);
}

void Creature::onTargetDrain(Creature* target, int32_t points)
{
	if (points >= 0)
		target->addDamagePoints(this, points);
}

void Creature::onTargetGainHealth(Creature* target, int32_t points)
{
	onTargetGain(target, points);
}

void Creature::onTargetGainMana(Creature* target, int32_t points)
{
	onTargetGain(target, points);
}

void Creature::onTargetGain(Creature* target, int32_t points)
{
	if (points > 0)
		target->addHealPoints(this, points);
}

void Creature::onTargetKilled(Creature* target)
{
	if (target == this)
		return;

	double exp = target->getGainedExperience(this);
	onGainExperience(exp, target, false);
}

bool Creature::onKilledCreature(Creature* target, DeathEntry& entry)
{
	bool ret = true;

	if (master)
		ret = master->onKilledCreature(target, entry);

	auto events = getCreatureEvents(CREATURE_EVENT_KILL);

	if (!entry.isLast())
	{
		for (auto* e : events)
			e->executeKill(this, target, entry);

		return true;
	}

	for (auto* e : events)
	{
		if (!e->executeKill(this, target, entry) && ret)
			ret = false;
	}

	return ret;
}

std::string Creature::TransformExpToString(double& gainExp)
{
	std::stringstream ss;

	const long long TRILLION = 1000000000000LL;
	const long long BILLION = 1000000000LL;
	const long long MILLION = 1000000LL;
	const long long THOUSAND = 1000LL;

	ss << "+";

	if (gainExp >= TRILLION)
	{
		ss << std::fixed << std::setprecision(2) << (gainExp / TRILLION) << "T";
	}
	else if (gainExp >= BILLION)
	{
		ss << std::fixed << std::setprecision(2) << (gainExp / BILLION) << "B";
	}
	else if (gainExp >= MILLION)
	{
		ss << std::fixed << std::setprecision(2) << (gainExp / MILLION) << "M";
	}
	else if (gainExp >= THOUSAND)
	{
		ss << std::fixed << std::setprecision(2) << (gainExp / THOUSAND) << "K";
	}
	else
	{
		ss << static_cast<long long>(gainExp);
	}

	return ss.str();
}

void Creature::onGainExperience(double& gainExp, Creature* target, bool multiplied)
{
	if (gainExp <= 0)
		return;

	if (master)
	{
		gainExp /= 2;
		master->onGainExperience(gainExp, target, multiplied);
	}
	else if (!multiplied)
	{
		gainExp *= g_config.getDouble(ConfigManager::RATE_EXPERIENCE);
	}

	int16_t color = g_config.getNumber(ConfigManager::EXPERIENCE_COLOR);
	if (color < 0)
		color = random_range(0, 255);

	const Position& targetPos = getPosition();
	SpectatorVec spectators;
	g_game.getSpectators(spectators, targetPos, false, true, Map::maxViewportX, Map::maxViewportX, Map::maxViewportY, Map::maxViewportY);

	std::ostringstream ss;
	ss << ucfirst(getNameDescription()) << " gained " << static_cast<uint64_t>(gainExp) << " experience points.";

	SpectatorVec textList;
	for (auto* spectator : spectators)
	{
		if (spectator != this)
		{
			textList.insert(spectator);
		}
	}

	std::string sss;
	if (g_config.getBool(ConfigManager::USEEXP_IN_K))
	{
		sss = TransformExpToString(gainExp);
	}

	MessageDetails* details = nullptr;
	if (!g_config.getBool(ConfigManager::USEEXP_IN_K))
	{
		details = new MessageDetails(static_cast<uint32_t>(gainExp), static_cast<Color_t>(color));
		g_game.addStatsMessage(textList, MSG_EXPERIENCE_OTHERS, ss.str(), targetPos, details);
	}
	else
	{
		uint16_t colorExp = g_config.getNumber(ConfigManager::EXPERIENCE_COLOR);
		g_game.addAnimatedText(targetPos, static_cast<Color_t>(colorExp), sss);
	}

	if (auto* player = getPlayer())
	{
		ss.str("");
		ss << "You gained " << static_cast<uint64_t>(gainExp) << " experience points.";
		player->sendStatsMessage(MSG_EXPERIENCE, ss.str(), targetPos, details);
	}

	if (details)
	{
		delete details;
	}
}

void Creature::onGainSharedExperience(double& gainExp, Creature* target, bool multiplied)
{
	if (gainExp <= 0)
		return;

	if (master)
	{
		gainExp /= 2;
		master->onGainSharedExperience(gainExp, target, multiplied);
	}
	else if (!multiplied)
	{
		gainExp *= g_config.getDouble(ConfigManager::RATE_EXPERIENCE);
	}

	int16_t color = g_config.getNumber(ConfigManager::EXPERIENCE_COLOR);
	if (color < 0)
		color = random_range(0, 255);

	const Position& targetPos = getPosition();
	SpectatorVec spectators;
	g_game.getSpectators(spectators, targetPos, false, true, Map::maxViewportX, Map::maxViewportX, Map::maxViewportY, Map::maxViewportY);

	std::ostringstream ss;
	ss << ucfirst(getNameDescription()) << " gained " << static_cast<uint64_t>(gainExp) << " experience points.";

	SpectatorVec textList;
	for (auto* spectator : spectators)
	{
		if (spectator != this)
		{
			textList.insert(spectator);
		}
	}

	std::string sss;
	if (g_config.getBool(ConfigManager::USEEXP_IN_K))
	{
		sss = TransformExpToString(gainExp);
	}

	MessageDetails* details = nullptr;
	if (!g_config.getBool(ConfigManager::USEEXP_IN_K))
	{
		details = new MessageDetails(static_cast<uint32_t>(gainExp), static_cast<Color_t>(color));
		g_game.addStatsMessage(textList, MSG_EXPERIENCE_OTHERS, ss.str(), targetPos, details);
	}
	else
	{
		uint16_t colorExp = g_config.getNumber(ConfigManager::EXPERIENCE_COLOR);
		g_game.addAnimatedText(targetPos, static_cast<Color_t>(colorExp), sss);
	}

	if (auto* player = getPlayer())
	{
		ss.str("");
		ss << "You gained " << static_cast<uint64_t>(gainExp) << " experience points.";
		player->sendStatsMessage(MSG_EXPERIENCE, ss.str(), targetPos, details);
	}

	if (details)
	{
		delete details;
	}
}

void Creature::addSummon(Creature* creature)
{
	if (!creature)
		return;

	// Prevent loot/exp for summons
	creature->setDropLoot(LOOT_DROP_NONE);
	creature->setLossSkill(false);
	// set master and keep a reference
	creature->setMaster(this);
	creature->addRef();
	summons.push_back(creature);
}

void Creature::removeSummon(const Creature* creature)
{
	auto it = std::find(summons.begin(), summons.end(), creature);
	if (it == summons.end())
		return;

	// Unlink master and release our reference
	(*it)->setMaster(nullptr);
	(*it)->unRef();
	summons.erase(it);
}

void Creature::destroySummons()
{
	// Copy list to avoid modification while iterating
	std::vector<Creature*> toRemove;
	toRemove.reserve(summons.size());
	for (auto* s : summons)
	{
		if (!s)
			continue;

		toRemove.push_back(s);
	}

	// Clear original list so other code doesn't see partial state
	summons.clear();

	for (auto* s : toRemove)
	{
		if (!s)
			continue;

		// Clear combat target to avoid callbacks
		s->setAttackedCreature(nullptr);

		// Unlink master so onRemovedCreature won't try to call master->removeSummon(this)
		s->setMaster(nullptr);

		// If creature still present in world, ask engine to remove it so spawn logic runs correctly.
		if (!s->isRemoved())
		{
			g_game.removeCreature(s, true);
			// removeCreature will not unRef this pointer here because we already own a ref from addSummon,
			// so we must unRef to balance.
			s->unRef();
		}
		else
		{
			// If already removed, just unRef to balance addRef from addSummon.
			s->unRef();
		}
	}
}

bool Creature::addCondition(Condition* condition)
{
	if (!condition)
		return false;

	ConditionOperation operation(*this);

	if (conditionCleanup)
	{
		delete condition;
		return false;
	}

	// If the condition is suppressed by immunity/flags
	if (isSuppress(condition->getType()))
	{
		delete condition;
		return false;
	}

	// If a condition of the same type/id/subid already exists -> merge
	if (Condition* prev = getCondition(condition->getType(), condition->getId(), condition->getSubId()))
	{
		prev->addCondition(this, condition);
		delete condition;
		return true;
	}

	// Start the condition
	if (condition->startCondition(this))
	{
		bool hadCondition = hasCondition(condition->getType(), -1, false);
		conditions.push_back(condition);
		onAddCondition(condition->getType(), hadCondition);
		return true;
	}

	delete condition;
	return false;
}

bool Creature::addCombatCondition(Condition* condition)
{
	if (!condition)
		return false;

	const ConditionType_t type = condition->getType();
	const bool hadCondition = hasCondition(type, static_cast<ConditionId_t>(-1), false);
	if (!addCondition(condition))
		return false;

	onAddCombatCondition(type, hadCondition);
	return true;
}

void Creature::removeCondition(ConditionType_t type)
{
	ConditionOperation operation(*this);
	const ConditionList snapshot = conditions;
	for (Condition* cond : snapshot)
	{
		auto it = std::find(conditions.begin(), conditions.end(), cond);
		if (it == conditions.end() || cond->getType() != type)
			continue;

		conditions.erase(it);
		cond->endCondition(this, CONDITIONEND_ABORT);
		onEndCondition(cond->getType(), cond->getId());
		deleteCondition(cond);
	}
}

void Creature::removeCondition(ConditionType_t type, ConditionId_t conditionId)
{
	ConditionOperation operation(*this);
	const ConditionList snapshot = conditions;
	for (Condition* cond : snapshot)
	{
		auto it = std::find(conditions.begin(), conditions.end(), cond);
		if (it == conditions.end() || cond->getType() != type || cond->getId() != conditionId)
			continue;

		// Special handling for PARALYZE: if walkDelay is present, schedule delayed removal
		if (type == CONDITION_PARALYZE)
		{
			int32_t walkDelay = getWalkDelay();
			if (walkDelay > 0)
			{
				// Schedule deferred removal using the current dispatcher/scheduler
				uint32_t creatureId = getID();
				ConditionType_t ctype = type;
				ConditionId_t cid = conditionId;
				auto removeCondition = [creatureId, ctype, cid]()
				{
					g_game.forceRemoveCondition(creatureId, ctype, cid);
				};
				g_dispatcher.addTask(createTask(std::move(removeCondition)));
				return;
			}
		}

		conditions.erase(it);
		cond->endCondition(this, CONDITIONEND_ABORT);
		onEndCondition(cond->getType(), cond->getId());
		deleteCondition(cond);
	}
}

void Creature::removeCondition(Condition* condition)
{
	ConditionOperation operation(*this);
	auto it = std::find(conditions.begin(), conditions.end(), condition);
	if (it == conditions.end())
		return;

	Condition* c = *it;
	it = conditions.erase(it);
	c->endCondition(this, CONDITIONEND_ABORT);
	onEndCondition(c->getType(), c->getId());
	deleteCondition(c);
}

void Creature::removeCondition(const Creature* attacker, ConditionType_t type)
{
	ConditionOperation operation(*this);
	const ConditionList snapshot = conditions;
	for (auto* c : snapshot)
	{
		if (std::find(conditions.begin(), conditions.end(), c) != conditions.end() && c->getType() == type)
			onCombatRemoveCondition(attacker, c);
	}
}

void Creature::removeConditions(ConditionEnd_t reason, bool onlyPersistent)
{
	ConditionOperation operation(*this);
	const ConditionList snapshot = conditions;
	for (Condition* cond : snapshot)
	{
		auto it = std::find(conditions.begin(), conditions.end(), cond);
		if (it == conditions.end() || (onlyPersistent && !cond->isPersistent()))
			continue;

		conditions.erase(it);
		cond->endCondition(this, reason);
		onEndCondition(cond->getType(), cond->getId());
		deleteCondition(cond);
	}
}

Condition* Creature::getCondition(ConditionType_t type, ConditionId_t conditionId, uint32_t subId) const
{
	for (auto* c : conditions)
	{
		if (c->getType() == type && c->getId() == conditionId && c->getSubId() == subId)
			return c;
	}

	return nullptr;
}

void Creature::executeConditions(uint32_t interval)
{
	ConditionOperation operation(*this);
	const ConditionList snapshot = conditions;
	for (Condition* cond : snapshot)
	{
		if (isRemoved())
			break;

		if (std::find(conditions.begin(), conditions.end(), cond) == conditions.end())
			continue;

		const bool keep = cond->executeCondition(this, interval);
		auto it = std::find(conditions.begin(), conditions.end(), cond);
		if (keep || it == conditions.end())
			continue;

		ConditionType_t type = cond->getType();
		conditions.erase(it);
		cond->endCondition(this, CONDITIONEND_TICKS);
		onEndCondition(type, cond->getId());
		deleteCondition(cond);
	}
}

bool Creature::hasCondition(ConditionType_t type, int32_t subId, bool checkTime) const
{
	if (isSuppress(type))
		return false;

	int64_t now = OTSYS_TIME();
	for (auto* c : conditions)
	{
		if (!c || c->getType() != type || (subId != -1 && c->getSubId() != static_cast<uint32_t>(subId)))
			continue;

		if (!checkTime || !c->getEndTime() || c->getEndTime() >= now)
			return true;
	}

	return false;
}

std::vector<Condition*> Creature::getCleansableConditions() const
{
	std::vector<Condition*> out;
	for (auto* c : conditions)
	{
		switch (c->getType())
		{
			case CONDITION_POISON:
			case CONDITION_FIRE:
			case CONDITION_ENERGY:
			case CONDITION_FREEZING:
			case CONDITION_CURSED:
			case CONDITION_DAZZLED:
			case CONDITION_BLEEDING:
			case CONDITION_PARALYZE:
				out.push_back(c);
				break;
			default:
				break;
		}
	}

	return out;
}

std::vector<Condition*> Creature::getConditionsByType(ConditionType_t type) const
{
	std::vector<Condition*> out;
	for (auto* c : conditions)
	{
		if (c->getType() == type)
			out.push_back(c);
	}

	return out;
}

bool Creature::isImmune(CombatType_t type) const
{
	return (getDamageImmunities() & static_cast<uint32_t>(type)) == static_cast<uint32_t>(type);
}

bool Creature::isImmune(ConditionType_t type) const
{
	return (getConditionImmunities() & static_cast<uint32_t>(type)) == static_cast<uint32_t>(type);
}

bool Creature::isSuppress(ConditionType_t type) const
{
	return (getConditionSuppressions() & static_cast<uint32_t>(type)) == static_cast<uint32_t>(type);
}

std::string Creature::getDescription(int32_t) const
{
	return "a creature";
}

int64_t Creature::getStepDuration(Direction dir) const
{
	if (dir == NORTHWEST || dir == NORTHEAST || dir == SOUTHWEST || dir == SOUTHEAST)
		return getStepDuration() << 1;

	return getStepDuration();
}

int64_t Creature::getStepDuration() const
{
	if (removed)
		return 0;

	uint32_t stepSpeed = getStepSpeed();
	if (!stepSpeed)
		return 0;

	const Tile* tile = getTile();
	if (!tile || !tile->ground)
		return 0;

	const uint16_t groundSpeed = Item::items[tile->ground->getID()].speed;

	return ((1000 * groundSpeed) / stepSpeed) * lastStepCost;
}

int64_t Creature::getEventStepTicks(bool onlyDelay) const
{
	int64_t ret = getWalkDelay();
	if (ret > 0)
		return ret;

	if (!onlyDelay)
		return getStepDuration();

	return 1;
}

void Creature::getCreatureLight(LightInfo& light) const
{
	light = internalLight;
}

void Creature::resetLight()
{
	internalLight.level = internalLight.color = 0;
}

bool Creature::registerCreatureEvent(const std::string& name)
{
	CreatureEvent* newEvent = g_creatureEvents->getEventByName(name);
	if (!newEvent || !newEvent->isLoaded())
		return false;

	for (const auto& kv : eventsList)
	{
		for (auto* e : kv.second)
		{
			if (e == newEvent)
				return false;
		}
	}

	eventsList[newEvent->getEventType()].push_back(newEvent);
	return true;
}

bool Creature::unregisterCreatureEvent(const std::string& name)
{
	CreatureEvent* event = g_creatureEvents->getEventByName(name);
	if (!event || !event->isLoaded())
		return false;

	for (auto& kv : eventsList)
	{
		for (auto it = kv.second.begin(); it != kv.second.end(); ++it)
		{
			if (*it != event)
				continue;

			kv.second.erase(it);
			return true;
		}
	}

	return false;
}

void Creature::unregisterCreatureEvent(CreatureEventType_t type)
{
	eventsList.erase(type);
}

CreatureEventList Creature::getCreatureEvents(CreatureEventType_t type)
{
	auto it = eventsList.find(type);
	return it != eventsList.end() ? it->second : CreatureEventList();
}

FrozenPathingConditionCall::FrozenPathingConditionCall(const Position& _targetPos, const Creature* _creature)
	: targetPos(_targetPos), creature(_creature)
{
}

bool FrozenPathingConditionCall::isInRange(const Position& startPos, const Position& testPos, const FindPathParams& fpp) const
{
	if (fpp.fullPathSearch)
	{
		if (testPos.x > targetPos.x + fpp.maxTargetDist)
			return false;

		if (testPos.x < targetPos.x - fpp.maxTargetDist)
			return false;

		if (testPos.y > targetPos.y + fpp.maxTargetDist)
			return false;

		if (testPos.y < targetPos.y - fpp.maxTargetDist)
			return false;
	}
	else
	{
		int_fast32_t dx = Position::getOffsetX(startPos, targetPos);
		int32_t dxMax = (dx >= 0 ? fpp.maxTargetDist : 0);
		if (testPos.x > targetPos.x + dxMax)
			return false;

		int32_t dxMin = (dx <= 0 ? fpp.maxTargetDist : 0);
		if (testPos.x < targetPos.x - dxMin)
			return false;

		int_fast32_t dy = Position::getOffsetY(startPos, targetPos);
		int32_t dyMax = (dy >= 0 ? fpp.maxTargetDist : 0);
		if (testPos.y > targetPos.y + dyMax)
			return false;

		int32_t dyMin = (dy <= 0 ? fpp.maxTargetDist : 0);
		if (testPos.y < targetPos.y - dyMin)
			return false;
	}

	return true;
}

bool FrozenPathingConditionCall::operator()(
	const Position& startPos, const Position& testPos, const FindPathParams& fpp, int32_t& bestMatchDist) const
{
	if (!isInRange(startPos, testPos, fpp))
		return false;

	if (fpp.clearSight && !g_game.isSightClear(testPos, targetPos, true, creature))
		return false;

	int32_t testDist = std::max<int32_t>(Position::getDistanceX(targetPos, testPos), Position::getDistanceY(targetPos, testPos));

	if (fpp.maxTargetDist == 1)
	{
		if (testDist < fpp.minTargetDist || testDist > fpp.maxTargetDist)
			return false;

		return true;
	}

	if (testDist <= fpp.maxTargetDist)
	{
		if (testDist < fpp.minTargetDist)
			return false;

		if (testDist == fpp.maxTargetDist)
		{
			bestMatchDist = 0;
			return true;
		}

		if (testDist > bestMatchDist)
		{
			bestMatchDist = testDist;
			return true;
		}
	}

	return false;
}
