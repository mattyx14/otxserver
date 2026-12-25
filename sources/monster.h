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

#ifndef OTX_MONSTER_H
#define OTX_MONSTER_H

#include "otsystem.h"
#include "monsters.h"
#include "raids.h"
#include "tile.h"

#include <vector>
#include <unordered_map>
#include <list>
#include <random>

class Creature;
class Game;
class Spawn;

enum TargetSearchType_t
{
	TARGETSEARCH_DEFAULT = 0,
	TARGETSEARCH_RANDOM = 1,
	TARGETSEARCH_ATTACKRANGE = 2,
	TARGETSEARCH_NEAREST = 3,
	TARGETSEARCH_HP = 10,
	TARGETSEARCH_DAMAGE = 11
};

typedef std::list<Creature*> CreatureList;
class Monster : public Creature
{
	private:
		Monster(MonsterType* _mType);

	public:
#ifdef __ENABLE_SERVER_DIAGNOSTIC__
		static uint32_t monsterCount;
#endif
		virtual ~Monster();

		static Monster* createMonster(MonsterType* mType);
		static Monster* createMonster(const std::string& name);

		virtual Monster* getMonster() { return this; }
		virtual const Monster* getMonster() const { return this; }
		virtual CreatureType_t getType() const { return CREATURETYPE_MONSTER; }

		static uint32_t monsterAutoID;
		void setID() override
		{
			if (id == 0)
			{
				id = monsterAutoID++;
			}
		}

		virtual uint32_t rangeId() { return MONSTER_ID_RANGE; }
		static AutoList<Monster> autoList;

		void addList() { autoList[id] = this; }
		void removeList() { autoList.erase(id); }

		virtual const std::string& getName() const { return mType->name; }
		virtual const std::string& getNameDescription() const { return mType->nameDescription; }
		virtual std::string getDescription(int32_t) const { return mType->nameDescription + "."; }

		virtual RaceType_t getRace() const { return mType->race; }
		virtual int32_t getArmor() const { return mType->armor; }
		virtual int32_t getDefense() const { return mType->defense; }
		virtual MonsterType* getMonsterType() const { return mType; }
		virtual bool isPushable() const;
		virtual bool isAttackable() const;
		virtual bool isImmune(CombatType_t type) const;
		bool isEliminable() const { return mType->eliminable; }

		bool canPushItems() const { return mType->canPushItems; }
		bool canPushCreatures() const { return mType->canPushCreatures; }
		bool isHostile() const;
		bool isPassive() const { return mType->isPassive; }
		virtual bool isWalkable() const;
		virtual bool canSeeInvisibility() const { return Creature::isImmune(CONDITION_INVISIBLE); }
		bool canSeeCreature(const Creature* creature) const override;
		void onCreatureVisible(Creature* creature);
		void onCreatureInvisible(Creature* creature);
		void onXLogVisibilityChanged(Player* player);
		uint32_t getManaCost() const { return mType->manaCost; }
		bool hasRecentBattle() const { return lastDamage && (uint64_t)OTSYS_TIME() < (lastDamage + 30000); }

		void setSpawn(Spawn* _spawn) { spawn = _spawn; }
		void setRaid(Raid* _raid) { raid = _raid; }

		bool canWalkOnFieldType(CombatType_t combatType) const;
		bool canIgnoreFieldDamage() const;
		void updateFieldWalkPolicy(bool previouslyIgnoring);
		bool canEnterField(const MagicField* field) const;
		bool isHarmfulField(Tile* tile) const;
		bool isIgnoringFieldDamage() const { return ignoreFieldDamage; }
		bool getPreferredFollowPath(const Creature* target, std::list<Direction>& path, FindPathParams fpp);
		bool getCloserFollowPath(const Creature* target, std::list<Direction>& path);
		bool hasRangedRetreatPath();
		void rememberRangedRetreatPath(const Creature* target);
		void clearFieldRetreat() { fieldRetreatTargetId = 0; }
		bool setAttackedCreature(Creature* creature) override;
		bool isAtRangedAttackPosition() const;
		bool isTrappedByTarget();
		bool getRangedDiagonalEscapeStep(Direction& dir);
		int64_t getWalkRetryDelay() const { return pendingWalkRetryDelay; }
		bool isWalkThrottleRetry() const { return pendingWalkRetryIsThrottle; }
		int64_t getWalkThrottleDelay() const;

		virtual void onTarget(Creature* target);
		virtual void onTargetDisappear(bool isLogout);
		virtual void onFollowCreatureDisappear(bool isLogout);
		virtual void onTargetDrain(Creature* target, int32_t points);

		virtual void onCreatureAppear(const Creature* creature);
		virtual void onCreatureDisappear(const Creature* creature, bool isLogout);
		virtual void onCreatureMove(const Creature* creature, const Tile* newTile, const Position& newPos, const Tile* oldTile,
			const Position& oldPos, bool teleport);

		virtual void drainHealth(Creature* attacker, CombatType_t combatType, int32_t damage);
		void drainMana(Creature* attacker, CombatType_t combatType, int32_t damage) override;
		virtual void changeHealth(int32_t healthChange);
		virtual bool getNextStep(Direction& dir, uint32_t& flags);
		virtual void onFollowCreatureComplete(const Creature* creature);

		virtual void onThink(uint32_t interval);
		virtual void onWalkComplete();

		virtual bool challengeCreature(Creature* creature, int32_t targetChangeCooldown);
		virtual bool convinceCreature(Creature* creature);

		virtual void resetLight();
		virtual bool getCombatValues(int32_t& min, int32_t& max);

		virtual void onAttacking(uint32_t interval);
		virtual void doAttacking(uint32_t interval);
		bool validateDirectionalCast(const BaseSpell* spell);
		virtual bool hasExtraSwing() { return extraMeleeAttack; }

		bool searchTarget(TargetSearchType_t searchType = TARGETSEARCH_DEFAULT);
		bool selectTarget(Creature* creature);

		const CreatureList& getTargetList() { return targetList; }
		const std::unordered_map<uint32_t, Creature*>& getFriendList() { return friendList; }

		bool isTarget(Creature* creature);
		bool getIdleStatus() const { return isIdle; }
		bool isFleeing() const;
		bool hasRaid() const { return raid != NULL; }

		virtual BlockType_t blockHit(Creature* attacker, CombatType_t combatType, int32_t& damage, bool checkDefense = false,
			bool checkArmor = false, bool reflect = true, bool field = false, bool element = false);

		void doRandomStep(Direction& nextDirection, bool& result);
		void doFollowCreature(uint32_t& flags, Direction& nextDirection, bool& result);
		void doWalkBack(uint32_t& flags, Direction& nextDirection, bool& result);
		bool getDistanceStep(const Position& targetPos, Direction& nextDirection, bool flee = false);

		// Summons
		virtual void addSummon(Creature* creature) override;
		virtual void removeSummon(const Creature* creature) override;
		virtual void destroySummons() override;
		const std::vector<Monster*>& getSummons() const { return summons; }

		// IDLE MOVEMENT / WALKBACK
		void doIdleSpells(uint32_t interval);

		// Forced look
		void applyForcedLook();

	private:
		struct DirectionalCastContext
		{
			const BaseSpell* spell;
			uint32_t targetId;
			size_t spellIndex;
			uint64_t monsterRevision;
			uint64_t registryRevision;
			uint64_t contextRevision;
			Position position;
			Position targetPosition;
			Direction direction;
		};
		const DirectionalCastContext* directionalCastContext = nullptr;
		CreatureList targetList;
		std::unordered_map<uint32_t, Creature*> friendList;

		MonsterType* mType;
		uint64_t attackSpellRevision;
		std::vector<uint32_t> attackSpellLastCast;
		std::vector<uint32_t> attackSpellLastTriggered;
		std::vector<uint32_t> idleSpellLastCast;

		int32_t healthMin;
		int32_t minCombatValue;
		int32_t maxCombatValue;
		int32_t m_targetChangeCooldown;
		int32_t challengeFocusDuration;
		int32_t masterRadius;

		uint32_t attackTicks;
		uint32_t targetTicks;
		uint32_t targetChangeTicks;
		uint32_t defenseTicks;
		uint32_t yellTicks;
		uint32_t lastMoveTime;
		uint32_t combatRepositionTargetId;
		uint32_t combatRepositionTimerTargetId;
		uint32_t fieldRetreatTargetId;
		uint32_t rangedRetreatTargetId;
		uint32_t combatRepositionSteps;
		uint32_t closeReactionTargetId = 0;
		uint32_t lastAttackAction;
		uint32_t pendingLookTargetId;
		uint32_t pendingAttackTargetId = 0;
		Direction pendingAttackDirection = NORTH;
		Position pendingAttackPosition;
		size_t pendingAttackIndex = 0;
		uint64_t pendingAttackToken = 0;
		uint64_t pendingAttackRevision = 0;
		uint64_t pendingAttackRegistryRevision = 0;
		uint64_t attackContextRevision = 0;
		uint64_t pendingLookToken = 0;
		bool pendingAttack = false;
		std::minstd_rand movementRandom;

		int64_t closeReactionUntil = 0;
		int64_t nextCombatRepositionTime;
		int64_t nextFieldCombatRepositionTime;
		int64_t pendingWalkRetryDelay;
		bool pendingWalkRetryIsThrottle = false;
		uint64_t lastDamage;
		uint64_t lastFailedWalkBack;

		bool resetTicks;
		bool isIdle;
		bool extraMeleeAttack;
		bool isMasterInRange;
		bool teleportToMaster;
		bool randomStepping;
		bool ignoreFieldDamage;
		bool isDying;
		bool isWalkingBack;
		bool pendingLook;
		Position combatRepositionTargetPosition;
		Position fieldRetreatTargetPosition;
		Position rangedRetreatTargetPosition;

		Spawn* spawn;
		Raid* raid;

		// Summons
		std::vector<Monster*> summons;

		// Idle movement
		uint32_t idleTicks;

		// Forced look
		uint32_t lastLookUpdate;

		virtual void onCreatureEnter(Creature* creature);
		virtual void onCreatureLeave(Creature* creature);
		void onCreatureFound(Creature* creature, bool pushFront = false);

		bool doTeleportToMaster();
		void updateLookDirection(bool afterStep = false);
		void finishPendingLook(uint64_t token);
		bool isCloseTargetReactionPending() const;
		bool getTargetLookDirection(const Creature* target, Direction& lookDirection) const;
		bool canHitTargetFromDirection(const BaseSpell* spell, const Creature* target, Direction attackDirection) const;
		bool getTargetAttackDirection(const BaseSpell* spell, const Creature* target, Direction& attackDirection) const;
		void finishPendingAttack(uint64_t token);
		void cancelPendingAttack();
		void castAttackSpell(BaseSpell* spell, Creature* target, size_t spellIndex);

		void updateTargetList();
		void resetCombatRepositionTimer();
		void clearTargetList();
		void clearFriendList();
		bool hasInvisiblePlayerInRange() const;
		bool hasProtectedPlayerInRange() const;
		Creature* getOtherFloorTarget() const;

		virtual bool onDeath();
		virtual Item* createCorpse(DeathList deathList);
		bool despawn();
		bool inDespawnRange(const Position& pos);

		void setIdle(bool _idle);
		void updateIdleStatus();
		void startWalkBack();

		virtual void onAddCondition(ConditionType_t type, bool hadCondition);
		virtual void onEndCondition(ConditionType_t type, ConditionId_t id);
		virtual void onCreatureConvinced(const Creature* convincer, const Creature* creature);

		bool canUseAttack(const Position& pos, const Creature* target) const;
		bool isTargetEnclosedByFields() const;
		bool canUseSpell(const Position& pos, const Position& targetPos, const spellBlock_t& sb, bool& inRange);
		bool getRandomStep(const Position& creaturePos, Direction& dir);
		int32_t movementRandomRange(int32_t min, int32_t max);
		uint32_t countNearbyHarmfulFields(const Position& pos) const;
		bool getFieldRetreatStep(const Position& creaturePos, Direction& dir);
		bool tryCombatReposition(Direction& dir);
		bool getCombatRepositionStep(const Position& creaturePos, Direction& dir);
		bool getDanceStep(const Position& creaturePos, Direction& dir, bool keepAttack = true, bool keepDistance = true,
			bool avoidLastPosition = false, int32_t maxDistance = 0, bool preferLastPosition = false);
		bool isInSpawnRange(const Position& toPos);
		bool canWalkTo(Position pos, Direction dir);

		bool pushItem(Item* item, int32_t radius);
		void pushItems(Tile* tile);
		bool pushCreature(Creature* creature);
		void pushCreatures(Tile* tile);

		void onThinkTarget(uint32_t interval);
		void onThinkYell(uint32_t interval);
		void doHealing(uint32_t interval);
		void synchronizeAttackSpellCooldowns();

		bool isFriend(const Creature* creature);
		bool isOpponent(const Creature* creature);

		// Restore combat state when monster recovers from flee
		void onRecoverFromFlee();

		virtual uint64_t getLostExperience() const { return ((skillLoss ? mType->experience : 0)); }
		virtual void dropLoot(Container* corpse);
		virtual uint32_t getDamageImmunities() const { return mType->damageImmunities; }
		virtual uint32_t getConditionImmunities() const { return mType->conditionImmunities; }
		virtual uint16_t getLookCorpse() { return mType->lookCorpse; }
		virtual uint16_t getLookCorpse() const { return mType->lookCorpse; }
		virtual void getPathSearchParams(const Creature* creature, FindPathParams& fpp) const;
		virtual bool useCacheMap() const { return !randomStepping; }
};
#endif // OTX_MONSTER_H
