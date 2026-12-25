/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Combat system: damage formulas, conditions, dispels, area effects.
 */

#include "otpch.h"
#include "const.h"

#include "combat.h"
#include "tools.h"

#include "game.h"
#include "configmanager.h"

#include "creature.h"
#include "player.h"
#include "equipment.h"
#include "tile.h"

#include <cmath>
#include <cstdlib>
#include <algorithm>
#include <limits>

extern Game g_game;
extern Equipment* g_equipment;
extern ConfigManager g_config;

MatrixArea::MatrixArea(uint32_t _rows, uint32_t _cols)
{
	centerX = centerY = 0;
	rows = _rows;
	cols = _cols;

	data_ = new bool*[rows];
	for (uint32_t row = 0; row < rows; ++row)
	{
		data_[row] = new bool[cols];
		for (uint32_t col = 0; col < cols; ++col)
		{
			data_[row][col] = false;
		}
	}
}

MatrixArea::MatrixArea(const MatrixArea& rhs)
{
	centerX = rhs.centerX;
	centerY = rhs.centerY;
	rows = rhs.rows;
	cols = rhs.cols;

	data_ = new bool*[rows];
	for (uint32_t row = 0; row < rows; ++row)
	{
		data_[row] = new bool[cols];
		for (uint32_t col = 0; col < cols; ++col)
		{
			data_[row][col] = rhs.data_[row][col];
		}
	}
}

MatrixArea::~MatrixArea()
{
	for (uint32_t row = 0; row < rows; ++row)
	{
		delete[] data_[row];
	}

	delete[] data_;
}

MatrixArea* CombatArea::getArea(const Position& centerPos, const Position& targetPos) const
{
	int32_t dx = targetPos.x - centerPos.x;
	int32_t dy = targetPos.y - centerPos.y;
	Direction dir = NORTH;

	if (dx < 0)
	{
		dir = WEST;
	}
	else if (dx > 0)
	{
		dir = EAST;
	}
	else if (dy < 0)
	{
		dir = NORTH;
	}
	else
	{
		dir = SOUTH;
	}

	if (hasExtArea)
	{
		if (dx < 0 && dy < 0)
		{
			dir = NORTHWEST;
		}
		else if (dx > 0 && dy < 0)
		{
			dir = NORTHEAST;
		}
		else if (dx < 0 && dy > 0)
		{
			dir = SOUTHWEST;
		}
		else if (dx > 0 && dy > 0)
		{
			dir = SOUTHEAST;
		}
	}

	auto it = areas.find(dir);
	if (it != areas.end())
	{
		return it->second;
	}

	return nullptr;
}

Combat::Combat()
	: formulaType(FORMULA_UNDEFINED), mina(0), minb(0), maxa(0), maxb(0), minl(0), maxl(0), minm(0), maxm(0), minc(0), maxc(0),
		area(nullptr)
{
	params.valueCallback = nullptr;
	params.tileCallback = nullptr;
	params.targetCallback = nullptr;
}

Combat::~Combat()
{
	for (const Condition* condition : params.conditionList)
	{
		delete condition;
	}

	params.conditionList.clear();

	delete area;
	delete params.valueCallback;
	delete params.tileCallback;
	delete params.targetCallback;
}

bool Combat::getMinMaxValues(Creature* creature, Creature* target, CombatParams& combatParams, int32_t& min, int32_t& max) const
{
	if (creature)
	{
		if (creature->getCombatValues(min, max))
			return true;

		Player* player = creature->getPlayer();

		if (player)
		{
			if (params.valueCallback)
			{
				params.valueCallback->getMinMaxValues(player, combatParams, min, max);

				return true;
			}

			min = 0;
			max = 0;

			switch (formulaType)
			{
				case FORMULA_LEVELMAGIC:
				{
					const double denominatorMin = minl == 0.0 ? 1.0 : minl;
					const double denominatorMax = maxl == 0.0 ? 1.0 : maxl;

					min = static_cast<int32_t>((std::floor(player->getLevel() / denominatorMin) + (player->getMagicLevel() * minm)) * mina +
						minb);

					max = static_cast<int32_t>((std::floor(player->getLevel() / denominatorMax) + (player->getMagicLevel() * maxm)) * maxa +
						maxb);

					if (minc && std::abs(min) < std::abs(minc))
						min = minc;

					if (maxc && std::abs(max) < std::abs(maxc))
						max = maxc;

					player->increaseCombatValues(min, max, params.useCharges, true);

					return true;
				}

				case FORMULA_SKILL:
				{
					bool critical = false;
					Item* item = player->getWeapon(false);

					const Weapon* weapon = g_equipment ? g_equipment->getWeapon(item) : nullptr;

					if (weapon && item)
					{
						max = static_cast<int32_t>(weapon->getWeaponDamage(player, target, item, critical, true) * maxa + maxb);

						combatParams.element.type = item->getElementType();

						if (combatParams.element.type != COMBAT_NONE)
						{
							const int32_t physicalAttack = std::max<int32_t>(0, static_cast<int32_t>(item->getAttack()) +
								static_cast<int32_t>(item->getExtraAttack()));
							const int32_t elementalAttack = std::max<int32_t>(0, item->getElementDamage());
							const int32_t combinedAttack = physicalAttack + elementalAttack;

							combatParams.element.ratio = combinedAttack > 0 ? static_cast<double>(elementalAttack) / combinedAttack : 0.0;

							combatParams.element.damage = 0;
						}
						else
						{
							combatParams.element.ratio = 0.0;
							combatParams.element.damage = 0;
						}
					}
					else
					{
						max = static_cast<int32_t>(maxb);
						combatParams.element.type = COMBAT_NONE;
						combatParams.element.ratio = 0.0;
						combatParams.element.damage = 0;
					}

					min = critical ? max : static_cast<int32_t>(minb);

					if (maxc && std::abs(max) < std::abs(maxc))
						max = maxc;

					return true;
				}

				case FORMULA_VALUE:
				{
					min = static_cast<int32_t>(minb);
					max = static_cast<int32_t>(maxb);
					return true;
				}

				default:
					return false;
			}
		}
	}

	if (formulaType == FORMULA_VALUE)
	{
		min = static_cast<int32_t>(mina);
		max = static_cast<int32_t>(maxa);
		return true;
	}

	return false;
}

void Combat::getCombatArea(
	const Position& centerPos, const Position& targetPos, const CombatArea* area, std::list<Tile*>& list, const Creature* caster)
{
	if (area)
	{
		area->getList(centerPos, targetPos, list, caster);
	}
	else if (targetPos.z < MAP_MAX_LAYERS)
	{
		Tile* tile = g_game.getTile(targetPos);
		if (!tile)
		{
			tile = new StaticTile(targetPos.x, targetPos.y, targetPos.z);
			g_game.setTile(tile);
		}

		list.push_back(tile);
	}
}

CombatType_t Combat::ConditionToDamageType(ConditionType_t type)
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

ConditionType_t Combat::DamageToConditionType(CombatType_t type)
{
	if (!combatMaskValid(static_cast<uint32_t>(type)))
	{
		return CONDITION_NONE;
	}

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
		case COMBAT_PHYSICALDAMAGE:
			return CONDITION_BLEEDING;
		case COMBAT_DROWNDAMAGE:
			return CONDITION_DROWN;
		default:
			return CONDITION_NONE;
	}
}

ReturnValue Combat::canDoCombat(const Creature* caster, const Tile* tile, bool isAggressive, bool createItem, bool stackPlayerWall)
{
	(void)createItem;
	if (caster && caster->isRemoved())
	{
		return RET_NOTPOSSIBLE;
	}

	if ((tile->hasBlockingPropertyForCreature(BLOCKPROJECTILE, caster) && !(stackPlayerWall && tile->canStackPlayerWall(caster))) ||
		tile->floorChange() || tile->getTeleportItem())
	{
		return RET_NOTENOUGHROOM;
	}

	if (caster)
	{
		bool success = true;
		CreatureEventList combatAreaEvents = const_cast<Creature*>(caster)->getCreatureEvents(CREATURE_EVENT_COMBAT_AREA);
		for (CreatureEvent* event : combatAreaEvents)
		{
			if (!event->executeCombatArea(const_cast<Creature*>(caster), const_cast<Tile*>(tile), isAggressive))
			{
				success = false;
			}

			if (caster->isRemoved())
			{
				return RET_NOTPOSSIBLE;
			}
		}

		if (!success)
		{
			return RET_NOTPOSSIBLE;
		}

		const Position& casterPos = caster->getPosition();
		const Position& tilePos = tile->getPosition();

		if (casterPos.z < tilePos.z)
		{
			return RET_FIRSTGODOWNSTAIRS;
		}

		if (casterPos.z > tilePos.z)
		{
			return RET_FIRSTGOUPSTAIRS;
		}

		if (!isAggressive)
		{
			return RET_NOERROR;
		}

		const Player* player = caster->getPlayer();
		if (player && player->hasFlag(PlayerFlag_IgnoreProtectionZone))
		{
			return RET_NOERROR;
		}
	}

	return (isAggressive && tile->hasFlag(TILESTATE_PROTECTIONZONE)) ? RET_ACTIONNOTPERMITTEDINPROTECTIONZONE : RET_NOERROR;
}

ReturnValue Combat::canDoCombat(const Creature* attacker, const Creature* target, bool isAggressive)
{
	if ((attacker && attacker->isRemoved()) || (target && target->isRemoved()))
	{
		return RET_NOTPOSSIBLE;
	}

	if (isAggressive && target)
	{
		if (const Player* targetPlayer = target->getPlayer())
		{
			if (targetPlayer->checkLoginDelay())
			{
				return RET_YOUMAYNOTATTACKIMMEDIATELYAFTERLOGGINGIN;
			}
		}
	}

	if (!attacker)
	{
		return RET_NOERROR;
	}

	bool success = true;
	CreatureEventList combatEvents = const_cast<Creature*>(attacker)->getCreatureEvents(CREATURE_EVENT_COMBAT);

	for (CreatureEvent* event : combatEvents)
	{
		if (!event->executeCombat(const_cast<Creature*>(attacker), const_cast<Creature*>(target), isAggressive))
		{
			success = false;
		}

		if (attacker->isRemoved() || (target && target->isRemoved()))
		{
			return RET_NOTPOSSIBLE;
		}
	}

	if (!success)
	{
		return RET_NOTPOSSIBLE;
	}

	if (g_config.getBool(ConfigManager::MONSTER_ATTACK_MONSTER))
	{
		if (attacker->getType() == CREATURETYPE_MONSTER && target->getType() == CREATURETYPE_MONSTER && !attacker->isPlayerSummon() &&
			!target->isPlayerSummon())
		{
			return RET_NOTPOSSIBLE;
		}
	}

	if (attacker->isSummon() && target == attacker->getMaster())
	{
		return RET_NOTPOSSIBLE;
	}

	if (const Player* attackerP = attacker->getPlayer())
	{
		if (attackerP->checkLoginDelay())
		{
			return RET_YOUMAYNOTATTACKIMMEDIATELYAFTERLOGGINGIN;
		}
	}

	bool checkZones = false;

	if (const Player* targetPlayer = target->getPlayer())
	{
		if (!targetPlayer->isAttackable())
		{
			return RET_YOUMAYNOTATTACKTHISPLAYER;
		}

		const Player* attackerPlayer = attacker->getPlayer() ? attacker->getPlayer() : attacker->getPlayerMaster();

		if (attackerPlayer)
		{
			checkZones = true;
			if ((g_game.getWorldType(attackerPlayer, targetPlayer) == WORLDTYPE_OPTIONAL && !Combat::isInPvpZone(attacker, target) &&
				!attackerPlayer->isEnemy(targetPlayer, true)) ||
				(isAggressive && isProtected(const_cast<Player*>(attackerPlayer), const_cast<Player*>(targetPlayer))) ||
				(g_config.getBool(ConfigManager::CANNOT_ATTACK_SAME_LOOKFEET) &&
					attackerPlayer->getDefaultOutfit().lookFeet == targetPlayer->getDefaultOutfit().lookFeet) ||
				!attackerPlayer->canSeeCreature(targetPlayer))
			{
				return RET_YOUMAYNOTATTACKTHISPLAYER;
			}
		}
	}
	else if (target->getMonster())
	{
		if (!target->isAttackable())
		{
			return RET_YOUMAYNOTATTACKTHISCREATURE;
		}

		const Player* attackerPlayer = attacker->getPlayer() ? attacker->getPlayer() : attacker->getPlayerMaster();

		if (attackerPlayer)
		{
			if (attackerPlayer->hasFlag(PlayerFlag_CannotAttackMonster))
			{
				return RET_YOUMAYNOTATTACKTHISCREATURE;
			}

			if (target->isPlayerSummon())
			{
				checkZones = true;
				if (g_game.getWorldType(attackerPlayer, target->getPlayerMaster()) == WORLDTYPE_OPTIONAL &&
					!Combat::isInPvpZone(attacker, target) && !attackerPlayer->isEnemy(target->getPlayerMaster(), true))
				{
					return RET_YOUMAYNOTATTACKTHISCREATURE;
				}
			}
		}
	}

	if (checkZones &&
		(target->getTile()->hasFlag(TILESTATE_OPTIONALZONE) ||
			(attacker->getTile()->hasFlag(TILESTATE_OPTIONALZONE) && !target->getTile()->hasFlag(TILESTATE_OPTIONALZONE) &&
				!target->getTile()->hasFlag(TILESTATE_PROTECTIONZONE))))
	{
		return RET_ACTIONNOTPERMITTEDINANOPVPZONE;
	}

	return RET_NOERROR;
}

ReturnValue Combat::canTargetCreature(const Player* player, const Creature* target)
{
	if (player->isRemoved() || target->isRemoved())
	{
		return RET_NEEDEXCHANGE;
	}

	if (player == target)
	{
		return RET_YOUMAYNOTATTACKTHISPLAYER;
	}

	Player* tmpPlayer = const_cast<Player*>(player);
	bool deny = false;

	CreatureEventList targetEvents = tmpPlayer->getCreatureEvents(CREATURE_EVENT_TARGET);
	for (CreatureEvent* event : targetEvents)
	{
		if (!event->executeAction(tmpPlayer, const_cast<Creature*>(target)))
		{
			deny = true;
		}

		if (player->isRemoved() || target->isRemoved())
		{
			return RET_NEEDEXCHANGE;
		}
	}

	if (deny)
	{
		return RET_NEEDEXCHANGE;
	}

	if (!player->hasFlag(PlayerFlag_IgnoreProtectionZone))
	{
		if (player->getZone() == ZONE_PROTECTION)
		{
			return RET_YOUMAYNOTATTACKAPERSONWHILEINPROTECTIONZONE;
		}

		if (target->getZone() == ZONE_PROTECTION)
		{
			return RET_YOUMAYNOTATTACKAPERSONINPROTECTIONZONE;
		}

		if (target->getPlayer() || target->isPlayerSummon())
		{
			if (player->getZone() == ZONE_OPTIONAL)
			{
				return RET_ACTIONNOTPERMITTEDINANOPVPZONE;
			}

			if (target->getZone() == ZONE_OPTIONAL)
			{
				return RET_YOUMAYNOTATTACKAPERSONINPROTECTIONZONE;
			}
		}
	}

	if (player->hasFlag(PlayerFlag_CannotUseCombat))
	{
		return target->getPlayer() ? RET_YOUMAYNOTATTACKTHISPLAYER : RET_YOUMAYNOTATTACKTHISCREATURE;
	}

	// PVP checks ONLY apply when target is a player
	if (target->getPlayer())
	{
		if (!Combat::isInPvpZone(player, target) && player->getSkullType(target->getPlayer()) == SKULL_NONE)
		{
			if (player->getSecureMode() == SECUREMODE_ON)
			{
				return RET_TURNSECUREMODETOATTACKUNMARKEDPLAYERS;
			}

			if (g_config.getBool(ConfigManager::USE_BLACK_SKULL) && player->getSkull() == SKULL_BLACK)
			{
				return RET_YOUMAYNOTATTACKTHISPLAYER;
			}
		}
	}

	if (target->getNpc())
	{
		return RET_YOUMAYNOTATTACKTHISCREATURE;
	}

	return Combat::canDoCombat(player, target, true);
}

bool Combat::isInPvpZone(const Creature* attacker, const Creature* target)
{
	return attacker->getZone() == ZONE_HARDCORE && target->getZone() == ZONE_HARDCORE;
}

bool Combat::isProtectedFromField(const Player* player)
{
	return player && (player->isProtected() || g_game.getWorldType(player) == WORLDTYPE_OPTIONAL);
}

bool Combat::isProtected(Player* attacker, Player* target)
{
	if (attacker->hasFlag(PlayerFlag_CannotAttackPlayer))
	{
		return true;
	}

	if (attacker->hasCustomFlag(PlayerCustomFlag_GamemasterPrivileges))
	{
		return false;
	}

	if (attacker->getZone() == ZONE_HARDCORE && target->getZone() == ZONE_HARDCORE &&
		g_config.getBool(ConfigManager::PVP_TILE_IGNORE_PROTECTION))
	{
		return false;
	}

	if (target->checkLoginDelay())
	{
		return true;
	}

	return target->isProtected() || attacker->isProtected() || attacker->checkLoginDelay();
}

void Combat::setPlayerCombatValues(formulaType_t _type, double _mina, double _minb, double _maxa, double _maxb, double _minl, double _maxl,
	double _minm, double _maxm, int32_t _minc, int32_t _maxc)
{
	formulaType = _type;
	mina = _mina;
	minb = _minb;
	maxa = _maxa;
	maxb = _maxb;
	minl = _minl;
	maxl = _maxl;
	minm = _minm;
	maxm = _maxm;
	minc = _minc;
	maxc = _maxc;
}

bool Combat::setParam(CombatParam_t param, uint32_t value)
{
	switch (param)
	{
		case COMBATPARAM_COMBATTYPE:
			params.combatType = static_cast<CombatType_t>(value);
			return true;

		case COMBATPARAM_EFFECT:
			params.effects.impact = static_cast<MagicEffect_t>(value);
			return true;

		case COMBATPARAM_DISTANCEEFFECT:
			params.effects.distance = static_cast<ShootEffect_t>(value);
			return true;

		case COMBATPARAM_BLOCKEDBYARMOR:
			params.blockedByArmor = (value != 0);
			return true;

		case COMBATPARAM_BLOCKEDBYSHIELD:
			params.blockedByShield = (value != 0);
			return true;

		case COMBATPARAM_TARGETCASTERORTOPMOST:
			params.targetCasterOrTopMost = (value != 0);
			return true;

		case COMBATPARAM_TARGETPLAYERSORSUMMONS:
			params.targetPlayersOrSummons = (value != 0);
			return true;

		case COMBATPARAM_DIFFERENTAREADAMAGE:
			params.differentAreaDamage = (value != 0);
			return true;

		case COMBATPARAM_CREATEITEM:
			params.itemId = value;
			return true;

		case COMBATPARAM_AGGRESSIVE:
			params.isAggressive = (value != 0);
			return true;

		case COMBATPARAM_DISPEL:
			params.dispelType = static_cast<ConditionType_t>(value);
			return true;

		case COMBATPARAM_USECHARGES:
			params.useCharges = (value != 0);
			return true;

		case COMBATPARAM_HITEFFECT:
			params.effects.hit = static_cast<MagicEffect_t>(value);
			return true;

		case COMBATPARAM_HITCOLOR:
			params.effects.color = static_cast<Color_t>(value);
			return true;

		case COMBATPARAM_ELEMENTDAMAGE:
			params.element.damage = value;
			return true;

		case COMBATPARAM_ELEMENTTYPE:
			params.element.type = static_cast<CombatType_t>(value);
			return true;

		default:
			break;
	}

	return false;
}

bool Combat::setCallback(CallBackParam_t key)
{
	switch (key)
	{
		case CALLBACKPARAM_LEVELMAGICVALUE:
			delete params.valueCallback;
			params.valueCallback = new ValueCallback(FORMULA_LEVELMAGIC);
			return true;

		case CALLBACKPARAM_SKILLVALUE:
			delete params.valueCallback;
			params.valueCallback = new ValueCallback(FORMULA_SKILL);
			return true;

		case CALLBACKPARAM_TARGETTILECALLBACK:
			delete params.tileCallback;
			params.tileCallback = new TileCallback();
			return true;

		case CALLBACKPARAM_TARGETCREATURECALLBACK:
			delete params.targetCallback;
			params.targetCallback = new TargetCallback();
			return true;

		default:
			std::clog << "[Warning - Combat::setCallback] Unknown callback type: " << static_cast<uint32_t>(key) << std::endl;
			return false;
	}
}

CallBack* Combat::getCallback(CallBackParam_t key)
{
	switch (key)
	{
		case CALLBACKPARAM_LEVELMAGICVALUE:
		case CALLBACKPARAM_SKILLVALUE:
			return params.valueCallback;

		case CALLBACKPARAM_TARGETTILECALLBACK:
			return params.tileCallback;

		case CALLBACKPARAM_TARGETCREATURECALLBACK:
			return params.targetCallback;

		default:
			return nullptr;
	}
}

bool Combat::CombatHealthFunc(Creature* caster, Creature* target, const CombatParams& params, void* data)
{
	int32_t change = 0;
	if (auto* var = static_cast<Combat2Var*>(data))
	{
		change = var->hasChange ? var->change : random_range(var->minChange, var->maxChange, DISTRO_NORMAL);
	}

	CombatParams _params = params;
	if (_params.element.ratio > 0.0 && change < 0)
	{
		_params.element.damage = -static_cast<int32_t>(std::floor(static_cast<double>(-change) * _params.element.ratio));
		change -= _params.element.damage;
	}

	if (caster && caster->getPlayer() && target->getPlayer())
	{
		if (g_config.getBool(ConfigManager::USE_BLACK_SKULL))
		{
			if (target->getSkull() != SKULL_BLACK)
			{
				_params.element.damage /= 2;
				if (change < 0)
				{
					change /= 2;
				}
			}
		}
		else
		{
			_params.element.damage /= 2;
			if (change < 0)
			{
				change /= 2;
			}
		}
	}

	const bool physicalBlocked =
		g_game.combatBlockHit(params.combatType, caster, target, change, params.blockedByShield, params.blockedByArmor, params.itemId != 0);

	bool elementBlocked = true;
	if (_params.element.damage && _params.element.type != COMBAT_NONE)
	{
		elementBlocked =
			g_game.combatBlockHit(_params.element.type, caster, target, _params.element.damage, false, false, params.itemId != 0, true);
	}

	if (physicalBlocked && elementBlocked)
	{
		return false;
	}

	if (!g_game.combatChangeHealth(_params, caster, target, change, false))
	{
		return false;
	}

	if (target->isRemoved() || (caster && caster->isRemoved()))
	{
		return true;
	}

	// Mark fight when monster attacks player (login delay bypass)
	if (caster && caster->getMonster())
	{
		if (Player* targetPlayer = target->getPlayer())
		{
			targetPlayer->addInFightTicks(false);
		}
	}

	CombatConditionFunc(caster, target, params, nullptr);
	if (!target->isRemoved() && (!caster || !caster->isRemoved()))
	{
		CombatDispelFunc(caster, target, params, nullptr);
	}

	return true;
}

bool Combat::CombatManaFunc(Creature* caster, Creature* target, const CombatParams& params, void* data)
{
	int32_t change = 0;
	if (auto* var = static_cast<Combat2Var*>(data))
	{
		change = var->hasChange ? var->change : random_range(var->minChange, var->maxChange, DISTRO_NORMAL);
	}

	if (g_game.combatBlockHit(COMBAT_MANADRAIN, caster, target, change, false, false, params.itemId != 0))
	{
		return false;
	}

	if (change < 0 && caster && caster->getPlayer() && target->getPlayer())
	{
		if (g_config.getBool(ConfigManager::USE_BLACK_SKULL))
		{
			if (target->getSkull() != SKULL_BLACK)
			{
				change /= 2;
			}
		}
		else
		{
			change /= 2;
		}
	}

	if (!g_game.combatChangeMana(caster, target, change))
	{
		return false;
	}

	if (target->isRemoved() || (caster && caster->isRemoved()))
	{
		return true;
	}

	CombatConditionFunc(caster, target, params, nullptr);
	if (!target->isRemoved() && (!caster || !caster->isRemoved()))
	{
		CombatDispelFunc(caster, target, params, nullptr);
	}

	return true;
}

bool Combat::CombatConditionFunc(Creature* caster, Creature* target, const CombatParams& params, void*)
{
	if (params.conditionList.empty())
	{
		return false;
	}

	bool result = true;
	for (const Condition* cond : params.conditionList)
	{
		if (target->isRemoved() || (caster && caster->isRemoved()))
		{
			break;
		}

		if (caster != target && target->isImmune(cond->getType()))
		{
			continue;
		}

		Condition* tmp = cond->clone();
		if (!tmp)
		{
			result = false;
			continue;
		}

		if (caster)
		{
			tmp->setParam(CONDITIONPARAM_OWNER, caster->getID());
			if (params.isAggressive)
			{
				caster->onTargetDrain(target, 0);
			}
			else
			{
				caster->onTargetGain(target, 0);
			}
		}

		if (target->isRemoved() || (caster && caster->isRemoved()))
		{
			delete tmp;
			break;
		}

		if (!target->addCombatCondition(tmp))
		{
			result = false;
		}
	}

	return result;
}

bool Combat::CombatDispelFunc(Creature* caster, Creature* target, const CombatParams& params, void*)
{
	if (!target->hasCondition(params.dispelType, -1, false))
	{
		return false;
	}

	if (params.dispelType == CONDITION_INVISIBLE)
	{
		if (Player* player = target->getPlayer())
		{
			Player* casterPlayer = caster ? caster->getPlayer() : nullptr;
			Item* item = player->getEquippedItem(SLOT_RING);

			if (item && item->getID() == ITEM_STEALTH_RING &&
				(g_game.getWorldType(casterPlayer, player) == WORLDTYPE_HARDCORE || player->getTile()->hasFlag(TILESTATE_HARDCOREZONE)) &&
				random_range(1, 100) <= 10)
			{
				g_game.internalRemoveItem(nullptr, item);
			}
		}
	}

	target->removeCondition(caster, params.dispelType);
	return true;
}

bool Combat::CombatnullptrFunc(Creature* caster, Creature* target, const CombatParams& params, void*)
{
	CombatConditionFunc(caster, target, params, nullptr);
	if (!target->isRemoved() && (!caster || !caster->isRemoved()))
	{
		CombatDispelFunc(caster, target, params, nullptr);
	}

	return true;
}

void Combat::combatTileEffects(const SpectatorVec& list, Creature* caster, Tile* tile, const CombatParams& params)
{
	if (!tile)
	{
		return;
	}

	if (params.itemId)
	{
		Player* player = caster ? (caster->getPlayer() ? caster->getPlayer() : caster->getPlayerMaster()) : nullptr;
		uint32_t itemId = params.itemId;

		if (player)
		{
			bool pzLock = false;
			const bool wallItem = itemId == ITEM_MAGICWALL || itemId == ITEM_WILDGROWTH;
			const bool noPvpContext = player->isProtected() || (((g_game.getWorldType(player) == WORLDTYPE_OPTIONAL ||
				(!wallItem && g_config.getBool(ConfigManager::OPTIONAL_PROTECTION))) &&
				!tile->hasFlag(TILESTATE_HARDCOREZONE)) || tile->hasFlag(TILESTATE_OPTIONALZONE));

			if (noPvpContext)
			{
				switch (itemId)
				{
					case ITEM_FIREFIELD:
						itemId = ITEM_FIREFIELD_SAFE;
						break;
					case ITEM_POISONFIELD:
						itemId = ITEM_POISONFIELD_SAFE;
						break;
					case ITEM_ENERGYFIELD:
						itemId = ITEM_ENERGYFIELD_SAFE;
						break;
					case ITEM_MAGICWALL:
						itemId = ITEM_MAGICWALL_SAFE;
						break;
					case ITEM_WILDGROWTH:
						itemId = ITEM_WILDGROWTH_SAFE;
						break;
					default:
						break;
				}
			}
			else if (params.isAggressive && !Item::items[itemId].blockPathFind)
			{
				pzLock = true;
			}

			player->addInFightTicks(pzLock);
		}

		if (Item* item = Item::CreateItem(itemId))
		{
			if (caster)
			{
				item->setOwner(caster->getID());
			}

			if (player && item->getMagicField())
			{
				item->setAttribute("fieldplayer", true);
				if (item->getMagicField()->isWall() && player->getGUID())
					item->setAttribute("fieldplayerguid", std::to_string(player->getGUID()));
			}

			if (g_game.internalAddItem(caster, tile, item) == RET_NOERROR)
			{
				g_game.startDecay(item);
			}
			else
			{
				delete item;
			}
		}
	}

	if (params.tileCallback)
	{
		params.tileCallback->onTileCombat(caster, tile);
	}

	if (params.effects.impact != MAGIC_EFFECT_NONE &&
		(!caster || !caster->isGhost() || g_config.getBool(ConfigManager::GHOST_SPELL_EFFECTS)))
	{
		g_game.addMagicEffect(list, tile->getPosition(), params.effects.impact);
	}
}

void Combat::postCombatEffects(Creature* caster, const Position& pos, const CombatParams& params)
{
	if (caster && params.effects.distance != SHOOT_EFFECT_NONE)
	{
		addDistanceEffect(caster, caster->getPosition(), pos, params.effects.distance);
	}
}

void Combat::addDistanceEffect(Creature* caster, const Position& fromPos, const Position& toPos, ShootEffect_t effect)
{
	if (effect == SHOOT_EFFECT_WEAPONTYPE && caster)
	{
		switch (caster->getWeaponType())
		{
			case WEAPON_AXE:
				effect = SHOOT_EFFECT_WHIRLWINDAXE;
				break;
			case WEAPON_SWORD:
				effect = SHOOT_EFFECT_WHIRLWINDSWORD;
				break;
			case WEAPON_CLUB:
				effect = SHOOT_EFFECT_WHIRLWINDCLUB;
				break;
			case WEAPON_FIST:
				effect = SHOOT_EFFECT_LARGEROCK;
				break;
			default:
				effect = SHOOT_EFFECT_NONE;
				break;
		}
	}

	if (caster && effect != SHOOT_EFFECT_NONE)
	{
		g_game.addDistanceEffect(fromPos, toPos, effect);
	}
}

void Combat::CombatFunc(
	Creature* caster, const Position& pos, const CombatArea* area, const CombatParams& params, COMBATFUNC func, void* data)
{
	std::list<Tile*> tileList;
	if (caster)
	{
		getCombatArea(caster->getPosition(), pos, area, tileList, caster);
	}
	else
	{
		getCombatArea(pos, pos, area, tileList, nullptr);
	}

	Combat2Var* var = static_cast<Combat2Var*>(data);

	if (var && !params.differentAreaDamage)
	{
		var->change = random_range(var->minChange, var->maxChange, DISTRO_NORMAL);
		var->hasChange = true;
	}

	int32_t maxX = 0, maxY = 0;
	for (Tile* tile : tileList)
	{
		const Position& tPos = tile->getPosition();
		maxX = std::max<int32_t>(maxX, std::abs(tPos.x - pos.x));
		maxY = std::max<int32_t>(maxY, std::abs(tPos.y - pos.y));
	}

	SpectatorVec list;
	g_game.getSpectators(
		list, pos, true, true, maxX + Map::maxViewportX, maxX + Map::maxViewportX, maxY + Map::maxViewportY, maxY + Map::maxViewportY);

	for (Tile* tile : tileList)
	{
		if (caster && caster->isRemoved())
		{
			return;
		}

		const bool wallItem = params.itemId == ITEM_MAGICWALL || params.itemId == ITEM_WILDGROWTH;
		if (!tile || canDoCombat(caster, tile, params.isAggressive, params.itemId != 0, wallItem) != RET_NOERROR)
		{
			continue;
		}

		if (CreatureVector* creatures = tile->getCreatures())
		{
			const CreatureVector targets(*creatures);
			for (Creature* creature : targets)
			{
				if (creature->isRemoved() || creature->getTile() != tile)
					continue;

				if (params.targetPlayersOrSummons && !creature->getPlayer() && !creature->isPlayerSummon())
				{
					continue;
				}

				if (params.targetCasterOrTopMost)
				{
					if (caster && caster->getTile() == tile)
					{
						if (creature != caster)
						{
							continue;
						}
					}
					else if (creature != tile->getTopCreature())
					{
						continue;
					}
				}

				if (!params.isAggressive && caster && caster->getPlayer() && creature->getPlayer())
				{
					Player* casterPlayer = caster->getPlayer();
					Player* targetPlayer = creature->getPlayer();
					const bool differentProtection = casterPlayer->isProtected() != targetPlayer->isProtected();
					const bool protectedHealingActivePvp =
						casterPlayer->isProtected() && !targetPlayer->isProtected() && targetPlayer->isPzLocked();

					if (differentProtection && (!casterPlayer->isProtected() || protectedHealingActivePvp))
					{
						continue;
					}
				}

				if (!params.isAggressive || (caster != creature && Combat::canDoCombat(caster, creature, true) == RET_NOERROR))
				{
					if (creature->isRemoved() || creature->getTile() != tile)
						continue;

					func(caster, creature, params, var);

					if (caster && caster->isRemoved())
					{
						return;
					}

					if (params.targetCallback && !creature->isRemoved())
					{
						params.targetCallback->onTargetCombat(caster, creature);
						if (caster && caster->isRemoved())
						{
							return;
						}
					}
				}
			}
		}

		combatTileEffects(list, caster, tile, params);
	}

	if (caster && caster->isRemoved())
	{
		return;
	}

	postCombatEffects(caster, pos, params);
}

void Combat::doCombat(Creature* caster, Creature* target) const
{
	if (params.combatType != COMBAT_NONE)
	{
		if (params.isAggressive && (caster == target || Combat::canDoCombat(caster, target, true) != RET_NOERROR))
		{
			return;
		}

		int32_t minChange = 0, maxChange = 0;
		CombatParams _params = params;

		getMinMaxValues(caster, target, _params, minChange, maxChange);

		if (params.combatType != COMBAT_MANADRAIN)
		{
			doCombatHealth(caster, target, minChange, maxChange, _params, false);
		}
		else
		{
			doCombatMana(caster, target, minChange, maxChange, _params, false);
		}

		if (params.useCharges && params.combatType == COMBAT_PHYSICALDAMAGE && g_config.getBool(ConfigManager::REMOVE_ITEM_CHARGES))
		{
			if (Player* player = caster ? caster->getPlayer() : nullptr)
			{
				if (Item* weapon = player->getWeapon(false))
				{
					if (weapon->hasCharges())
					{
						g_game.transformItem(weapon, weapon->getID(), std::max<int32_t>(0, weapon->getCharges() - 1));
					}
				}
			}
		}
	}
	else
	{
		doCombatDefault(caster, target, params);
	}
}

void Combat::doCombat(Creature* caster, const Position& pos) const
{
	if (params.combatType != COMBAT_NONE)
	{
		int32_t minChange = 0, maxChange = 0;
		CombatParams _params = params;

		getMinMaxValues(caster, nullptr, _params, minChange, maxChange);

		if (params.combatType != COMBAT_MANADRAIN)
		{
			doCombatHealth(caster, pos, area, minChange, maxChange, _params);
		}
		else
		{
			doCombatMana(caster, pos, area, minChange, maxChange, _params);
		}

		if (params.useCharges && params.combatType == COMBAT_PHYSICALDAMAGE && g_config.getBool(ConfigManager::REMOVE_ITEM_CHARGES))
		{
			if (Player* player = caster ? caster->getPlayer() : nullptr)
			{
				if (Item* weapon = player->getWeapon(false))
				{
					if (weapon->hasCharges())
					{
						g_game.transformItem(weapon, weapon->getID(), std::max<int32_t>(0, weapon->getCharges() - 1));
					}
				}
			}
		}
	}
	else
	{
		CombatFunc(caster, pos, area, params, CombatnullptrFunc, nullptr);
	}
}

void Combat::doCombatHealth(Creature* caster, Creature* target, int32_t minChange, int32_t maxChange, const CombatParams& params,
	bool check)
{
	if (check && params.isAggressive && (caster == target || Combat::canDoCombat(caster, target, true) != RET_NOERROR))
	{
		return;
	}

	if (target->isRemoved() || (caster && caster->isRemoved()))
	{
		return;
	}

	// Monster attacking player: mark fight immediately
	if (caster && caster->getMonster())
	{
		if (Player* targetPlayer = target->getPlayer())
		{
			targetPlayer->addInFightTicks(false);
		}
	}

	Combat2Var var;
	var.minChange = minChange;
	var.maxChange = maxChange;
	var.change = 0;

	CombatHealthFunc(caster, target, params, &var);
	if (target->isRemoved() || (caster && caster->isRemoved()))
	{
		return;
	}

	if (params.targetCallback)
	{
		params.targetCallback->onTargetCombat(caster, target);
		if (target->isRemoved() || (caster && caster->isRemoved()))
		{
			return;
		}
	}

	if (params.effects.impact != MAGIC_EFFECT_NONE &&
		(!caster || !caster->isGhost() || g_config.getBool(ConfigManager::GHOST_SPELL_EFFECTS)))
	{
		g_game.addMagicEffect(target->getPosition(), params.effects.impact);
	}

	if (caster && params.effects.distance != SHOOT_EFFECT_NONE)
	{
		addDistanceEffect(caster, caster->getPosition(), target->getPosition(), params.effects.distance);
	}
}

void Combat::doCombatHealth(
	Creature* caster, const Position& pos, const CombatArea* area, int32_t minChange, int32_t maxChange, const CombatParams& params)
{
	Combat2Var var;
	var.minChange = minChange;
	var.maxChange = maxChange;
	var.change = 0;

	CombatFunc(caster, pos, area, params, CombatHealthFunc, &var);
}

void Combat::doCombatMana(Creature* caster, Creature* target, int32_t minChange, int32_t maxChange, const CombatParams& params, bool check)
{
	if (check && params.isAggressive && (caster == target || Combat::canDoCombat(caster, target, true) != RET_NOERROR))
	{
		return;
	}

	if (target->isRemoved() || (caster && caster->isRemoved()))
	{
		return;
	}

	Combat2Var var;
	var.minChange = minChange;
	var.maxChange = maxChange;
	var.change = 0;

	CombatManaFunc(caster, target, params, &var);
	if (target->isRemoved() || (caster && caster->isRemoved()))
	{
		return;
	}

	if (params.targetCallback)
	{
		params.targetCallback->onTargetCombat(caster, target);
		if (target->isRemoved() || (caster && caster->isRemoved()))
		{
			return;
		}
	}

	if (params.effects.impact != MAGIC_EFFECT_NONE &&
		(!caster || !caster->isGhost() || g_config.getBool(ConfigManager::GHOST_SPELL_EFFECTS)))
	{
		g_game.addMagicEffect(target->getPosition(), params.effects.impact);
	}

	if (caster && params.effects.distance != SHOOT_EFFECT_NONE)
	{
		addDistanceEffect(caster, caster->getPosition(), target->getPosition(), params.effects.distance);
	}
}

void Combat::doCombatMana(
	Creature* caster, const Position& pos, const CombatArea* area, int32_t minChange, int32_t maxChange, const CombatParams& params)
{
	Combat2Var var;
	var.minChange = minChange;
	var.maxChange = maxChange;
	var.change = 0;

	CombatFunc(caster, pos, area, params, CombatManaFunc, &var);
}

void Combat::doCombatCondition(Creature* caster, const Position& pos, const CombatArea* area, const CombatParams& params)
{
	CombatFunc(caster, pos, area, params, CombatConditionFunc, nullptr);
}

void Combat::doCombatCondition(Creature* caster, Creature* target, const CombatParams& params, bool check /* = true */)
{
	if (check && params.isAggressive && (caster == target || Combat::canDoCombat(caster, target, true) != RET_NOERROR))
	{
		return;
	}

	if (target->isRemoved() || (caster && caster->isRemoved()))
	{
		return;
	}

	CombatConditionFunc(caster, target, params, nullptr);
	if (target->isRemoved() || (caster && caster->isRemoved()))
	{
		return;
	}

	if (params.targetCallback)
	{
		params.targetCallback->onTargetCombat(caster, target);
		if (target->isRemoved() || (caster && caster->isRemoved()))
		{
			return;
		}
	}

	if (params.effects.impact != MAGIC_EFFECT_NONE &&
		(!caster || !caster->isGhost() || g_config.getBool(ConfigManager::GHOST_SPELL_EFFECTS)))
	{
		g_game.addMagicEffect(target->getPosition(), params.effects.impact);
	}

	if (caster && params.effects.distance != SHOOT_EFFECT_NONE)
	{
		addDistanceEffect(caster, caster->getPosition(), target->getPosition(), params.effects.distance);
	}
}

void Combat::doCombatDispel(Creature* caster, const Position& pos, const CombatArea* area, const CombatParams& params)
{
	CombatFunc(caster, pos, area, params, CombatDispelFunc, nullptr);
}

void Combat::doCombatDispel(Creature* caster, Creature* target, const CombatParams& params, bool check /* = true */)
{
	if (check && params.isAggressive && (caster == target || Combat::canDoCombat(caster, target, true) != RET_NOERROR))
	{
		return;
	}

	if (target->isRemoved() || (caster && caster->isRemoved()))
	{
		return;
	}

	CombatDispelFunc(caster, target, params, nullptr);
	if (target->isRemoved() || (caster && caster->isRemoved()))
	{
		return;
	}

	if (params.targetCallback)
	{
		params.targetCallback->onTargetCombat(caster, target);
		if (target->isRemoved() || (caster && caster->isRemoved()))
		{
			return;
		}
	}

	if (params.effects.impact != MAGIC_EFFECT_NONE &&
		(!caster || !caster->isGhost() || g_config.getBool(ConfigManager::GHOST_SPELL_EFFECTS)))
	{
		g_game.addMagicEffect(target->getPosition(), params.effects.impact);
	}

	if (caster && params.effects.distance != SHOOT_EFFECT_NONE)
	{
		addDistanceEffect(caster, caster->getPosition(), target->getPosition(), params.effects.distance);
	}
}

void Combat::doCombatDefault(Creature* caster, Creature* target, const CombatParams& params)
{
	if (params.isAggressive && (caster == target || Combat::canDoCombat(caster, target, true) != RET_NOERROR))
	{
		return;
	}

	if (target->isRemoved() || (caster && caster->isRemoved()))
	{
		return;
	}

	SpectatorVec list;
	g_game.getSpectators(list, target->getPosition(), true, true);

	CombatnullptrFunc(caster, target, params, nullptr);
	if (target->isRemoved() || (caster && caster->isRemoved()))
	{
		return;
	}

	combatTileEffects(list, caster, target->getTile(), params);
	if (target->isRemoved() || (caster && caster->isRemoved()))
	{
		return;
	}

	if (params.targetCallback)
	{
		params.targetCallback->onTargetCombat(caster, target);
		if (target->isRemoved() || (caster && caster->isRemoved()))
		{
			return;
		}
	}

	if (params.effects.impact != MAGIC_EFFECT_NONE &&
		(!caster || !caster->isGhost() || g_config.getBool(ConfigManager::GHOST_SPELL_EFFECTS)))
	{
		g_game.addMagicEffect(target->getPosition(), params.effects.impact);
	}

	if (caster && params.effects.distance != SHOOT_EFFECT_NONE)
	{
		addDistanceEffect(caster, caster->getPosition(), target->getPosition(), params.effects.distance);
	}
}

void ValueCallback::getMinMaxValues(Player* player, CombatParams& params, int32_t& min, int32_t& max) const
{
	if (!player || !isAvailable())
		return;

	if (!m_interface->reserveEnv())
	{
		std::clog << "[Error - ValueCallback::getMinMaxValues] "
			<< "Call stack overflow." << std::endl;

		return;
	}

	ScriptEnviroment* environment = m_interface->getEnv();

	if (!environment)
	{
		m_interface->releaseEnv();
		return;
	}

	if (!environment->setCallbackId(m_scriptId, m_interface))
	{
		m_interface->releaseEnv();
		return;
	}

	m_interface->pushFunction(m_scriptId);

	lua_State* state = m_interface->getState();

	if (!state)
	{
		environment->resetCallback();
		m_interface->releaseEnv();
		return;
	}

	lua_pushinteger(state, environment->addThing(player));

	int32_t parameters = 1;

	switch (type)
	{
		case FORMULA_LEVELMAGIC:
		{
			lua_pushinteger(state, player->getLevel());
			lua_pushinteger(state, player->getMagicLevel());

			parameters += 2;
			break;
		}

		case FORMULA_SKILL:
		{
			lua_pushinteger(state, player->getLevel());

			Item* weapon = player->getWeapon(false);

			if (weapon)
			{
				lua_pushinteger(state, player->getWeaponSkill(weapon));

				int32_t attack = static_cast<int32_t>(weapon->getAttack()) + static_cast<int32_t>(weapon->getExtraAttack());

				if (weapon->getWeaponType() == WEAPON_AMMO)
				{
					Item* bow = player->getWeapon(true);

					if (bow)
					{
						attack += static_cast<int32_t>(bow->getAttack()) + static_cast<int32_t>(bow->getExtraAttack());
					}
				}

				const int32_t elementDamage = std::max<int32_t>(0, weapon->getElementDamage());

				if (weapon->getElementType() != COMBAT_NONE && elementDamage > 0)
				{
					const int32_t physicalAttack = std::max<int32_t>(0, attack);
					const int32_t combinedAttack = physicalAttack + elementDamage;
					params.element.ratio = combinedAttack > 0 ? static_cast<double>(elementDamage) / combinedAttack : 0.0;
					attack = combinedAttack;

					lua_pushinteger(state, attack);
					lua_pushinteger(state, 0);

					params.element.type = weapon->getElementType();
				}
				else
				{
					params.element.ratio = 0.0;
					lua_pushinteger(state, std::max<int32_t>(0, attack));

					lua_pushinteger(state, 0);

					params.element.type = COMBAT_NONE;
					params.element.damage = 0;
				}
			}
			else
			{
				lua_pushinteger(state, player->getSkill(SKILL_FIST, SKILL_LEVEL));

				lua_pushinteger(state, g_config.getNumber(ConfigManager::FIST_BASE_ATTACK));

				lua_pushinteger(state, 0);

				params.element.type = COMBAT_NONE;
				params.element.damage = 0;
			}

			lua_pushnumber(state, player->getAttackFactor());

			parameters += 5;
			break;
		}

		default:
		{
			std::clog << "[Warning - ValueCallback::getMinMaxValues] "
				<< "Unknown callback type." << std::endl;

			environment->resetCallback();
			m_interface->releaseEnv();
			return;
		}
	}

	const int32_t stackSize = lua_gettop(state);

	if (lua_pcall(state, parameters, 3, 0) == 0)
	{
		params.element.damage = LuaInterface::popNumber(state);

		max = LuaInterface::popNumber(state);
		min = LuaInterface::popNumber(state);

		player->increaseCombatValues(min, max, params.useCharges, type != FORMULA_SKILL);
	}
	else
	{
		LuaInterface::error(nullptr, std::string(LuaInterface::popString(state)));
	}

	if ((lua_gettop(state) + parameters + 1) != stackSize)
	{
		LuaInterface::error(__FUNCTION__, "Stack size changed!");
	}

	environment->resetCallback();
	m_interface->releaseEnv();
}

void TileCallback::onTileCombat(Creature* creature, Tile* tile) const
{
	if (!isAvailable())
		return;

	if (!m_interface->reserveEnv())
	{
		std::clog << "[Error - TileCallback::onTileCombat] Call stack overflow." << std::endl;
		return;
	}

	ScriptEnviroment* env = m_interface->getEnv();
	if (!env->setCallbackId(m_scriptId, m_interface))
	{
		m_interface->releaseEnv();
		return;
	}

	m_interface->pushFunction(m_scriptId);
	lua_State* L = m_interface->getState();

	lua_pushinteger(L, creature ? env->addThing(creature) : 0);
	m_interface->pushPosition(L, tile->getPosition(), 0);

	m_interface->callFunction(2);
	env->resetCallback();
	m_interface->releaseEnv();
}

void TargetCallback::onTargetCombat(Creature* creature, Creature* target) const
{
	if (!isAvailable())
		return;

	if (!m_interface->reserveEnv())
	{
		std::clog << "[Error - TargetCallback::onTargetCombat] Call stack overflow." << std::endl;
		return;
	}

	ScriptEnviroment* env = m_interface->getEnv();
	if (!env->setCallbackId(m_scriptId, m_interface))
	{
		m_interface->releaseEnv();
		return;
	}

	uint32_t cid = creature ? env->addThing(creature) : 0;

	m_interface->pushFunction(m_scriptId);
	lua_State* L = m_interface->getState();

	lua_pushinteger(L, cid);
	lua_pushinteger(L, env->addThing(target));

	int32_t size = lua_gettop(L);
	if (lua_pcall(L, 2, 0, 0) != 0)
	{
		LuaInterface::error(nullptr, std::string(LuaInterface::popString(L)));
	}

	if ((lua_gettop(L) + 2 + 1) != size)
	{
		LuaInterface::error(__FUNCTION__, "Stack size changed!");
	}

	env->resetCallback();
	m_interface->releaseEnv();
}

void CombatArea::clear()
{
	for (auto& it : areas)
	{
		delete it.second;
	}

	areas.clear();
	hasExtArea = false;
}

CombatArea::CombatArea(const CombatArea& rhs) : hasExtArea(rhs.hasExtArea)
{
	for (const auto& it : rhs.areas)
	{
		areas[it.first] = new MatrixArea(*it.second);
	}
}

bool CombatArea::contains(const Position& centerPos, const Position& targetPos, const Position& position, bool& inside) const
{
	const MatrixArea* area = getArea(centerPos, targetPos);
	if (!area)
		return false;

	uint16_t centerY = 0, centerX = 0;
	area->getCenter(centerY, centerX);
	const int32_t x = static_cast<int32_t>(position.x) - static_cast<int32_t>(targetPos.x) + centerX;
	const int32_t y = static_cast<int32_t>(position.y) - static_cast<int32_t>(targetPos.y) + centerY;
	inside = position.z == targetPos.z && x >= 0 && y >= 0 && static_cast<size_t>(x) < area->getCols() &&
		static_cast<size_t>(y) < area->getRows() && area->getValue(static_cast<uint32_t>(y), static_cast<uint32_t>(x));
	return true;
}

bool CombatArea::getList(const Position& centerPos, const Position& targetPos, std::list<Tile*>& list, const Creature* caster) const
{
	Tile* tile = g_game.getTile(targetPos);
	if (tile)
	{
		if (tile->hasBlockingPropertyForCreature(BLOCKPROJECTILE, caster) || tile->hasFlag(TILESTATE_FLOORCHANGE) ||
			tile->getTeleportItem())
		{
			return false;
		}
	}

	const MatrixArea* area = getArea(centerPos, targetPos);
	if (!area)
	{
		return false;
	}

	int32_t tmpX = static_cast<int32_t>(targetPos.x);
	int32_t tmpY = static_cast<int32_t>(targetPos.y);

	uint16_t centerY_u = 0, centerX_u = 0;
	area->getCenter(centerY_u, centerX_u);

	int32_t centerY = static_cast<int32_t>(centerY_u);
	int32_t centerX = static_cast<int32_t>(centerX_u);

	const size_t cols = area->getCols();
	const size_t rows = area->getRows();

	tmpX -= centerX;
	tmpY -= centerY;

	for (size_t y = 0; y < rows; ++y)
	{
		for (size_t x = 0; x < cols; ++x)
		{
			if (area->getValue(static_cast<uint32_t>(y), static_cast<uint32_t>(x)) != 0)
			{
				if (tmpX >= 0 && tmpY >= 0 && tmpX <= 0xFFFF && tmpY <= 0xFFFF)
				{
					if (targetPos.z < MAP_MAX_LAYERS &&
						g_game.isSightClear(
							targetPos, Position(static_cast<uint16_t>(tmpX), static_cast<uint16_t>(tmpY), targetPos.z), true, caster))
					{
						if (!(tile = g_game.getTile(static_cast<uint16_t>(tmpX), static_cast<uint16_t>(tmpY), targetPos.z)))
						{
							tile = new StaticTile(static_cast<uint16_t>(tmpX), static_cast<uint16_t>(tmpY), targetPos.z);
							g_game.setTile(tile);
						}

						list.push_back(tile);
					}
				}
			}

			tmpX++;
		}

		tmpX -= static_cast<int32_t>(cols);
		tmpY++;
	}
	return true;
}

void CombatArea::copyArea(const MatrixArea* input, MatrixArea* output, MatrixOperation_t op) const
{
	uint16_t centerY, centerX;
	input->getCenter(centerY, centerX);

	if (op == MATRIXOPERATION_COPY)
	{
		for (uint32_t y = 0; y < input->getRows(); ++y)
		{
			for (uint32_t x = 0; x < input->getCols(); ++x)
			{
				(*output)[y][x] = (*input)[y][x];
			}
		}

		output->setCenter(centerY, centerX);
	}
	else if (op == MATRIXOPERATION_MIRROR)
	{
		for (uint32_t y = 0; y < input->getRows(); ++y)
		{
			int32_t rx = 0;
			for (int32_t x = static_cast<int32_t>(input->getCols()) - 1; x >= 0; --x)
			{
				(*output)[y][rx++] = (*input)[y][static_cast<uint32_t>(x)];
			}
		}

		output->setCenter(centerY, (input->getCols() - 1) - centerX);
	}
	else if (op == MATRIXOPERATION_FLIP)
	{
		for (uint32_t x = 0; x < input->getCols(); ++x)
		{
			int32_t ry = 0;
			for (int32_t y = static_cast<int32_t>(input->getRows()) - 1; y >= 0; --y)
			{
				(*output)[ry++][x] = (*input)[static_cast<uint32_t>(y)][x];
			}
		}

		output->setCenter((input->getRows() - 1) - centerY, centerX);
	}
	else
	{
		uint16_t cY, cX;
		input->getCenter(cY, cX);

		int32_t rotateCenterX = (output->getCols() / 2) - 1;
		int32_t rotateCenterY = (output->getRows() / 2) - 1;
		int angle = 0;

		switch (op)
		{
			case MATRIXOPERATION_ROTATE90:
				angle = 90;
				break;
			case MATRIXOPERATION_ROTATE180:
				angle = 180;
				break;
			case MATRIXOPERATION_ROTATE270:
				angle = 270;
				break;
			default:
				angle = 0;
				break;
		}

		double _angle = 3.141592653589793 * angle / 180.0;
		double a = std::cos(_angle), b = std::sin(_angle);

		for (int32_t x = 0; x < static_cast<int32_t>(input->getCols()); ++x)
		{
			for (int32_t y = 0; y < static_cast<int32_t>(input->getRows()); ++y)
			{
				int32_t newX = x - cX;
				int32_t newY = y - cY;

				int32_t rotatedX = static_cast<int32_t>(std::round(newX * a + newY * -b));
				int32_t rotatedY = static_cast<int32_t>(std::round(newX * b + newY * a));

				(*output)[rotatedY + rotateCenterY][rotatedX + rotateCenterX] = (*input)[y][x];
			}
		}

		output->setCenter(rotateCenterY, rotateCenterX);
	}
}

MatrixArea* CombatArea::createArea(const std::list<uint32_t>& list, uint32_t rows)
{
	if (rows == 0 || list.empty() || list.size() % rows != 0 || rows > std::numeric_limits<uint16_t>::max() ||
		list.size() / rows > std::numeric_limits<uint16_t>::max())
	{
		std::clog << "[Error - CombatArea::createArea] Invalid combat area dimensions." << std::endl;
		return nullptr;
	}

	uint32_t cols = static_cast<uint32_t>(list.size()) / rows;
	MatrixArea* area = new MatrixArea(rows, cols);

	uint16_t x = 0, y = 0;
	for (auto it = list.begin(); it != list.end(); ++it)
	{
		if (*it == 1 || *it == 3)
		{
			area->setValue(y, x, true);
		}

		if (*it == 2 || *it == 3)
		{
			area->setCenter(y, x);
		}

		++x;
		if (cols != x)
		{
			continue;
		}

		x = 0;
		++y;
	}

	return area;
}

void CombatArea::setupArea(const std::list<uint32_t>& list, uint32_t rows)
{
	MatrixArea* area = createArea(list, rows);
	if (!area)
		return;

	for (Direction direction : {NORTH, SOUTH, EAST, WEST})
	{
		auto it = areas.find(direction);
		if (it != areas.end())
		{
			delete it->second;
			areas.erase(it);
		}
	}

	areas[NORTH] = area;

	uint32_t maxOutput = std::max(area->getCols(), area->getRows()) << 1;

	MatrixArea* southArea = new MatrixArea(maxOutput, maxOutput);
	copyArea(area, southArea, MATRIXOPERATION_ROTATE180);
	areas[SOUTH] = southArea;

	MatrixArea* eastArea = new MatrixArea(maxOutput, maxOutput);
	copyArea(area, eastArea, MATRIXOPERATION_ROTATE90);
	areas[EAST] = eastArea;

	MatrixArea* westArea = new MatrixArea(maxOutput, maxOutput);
	copyArea(area, westArea, MATRIXOPERATION_ROTATE270);
	areas[WEST] = westArea;
}

void CombatArea::setupArea(int32_t length, int32_t spread)
{
	std::list<uint32_t> list;
	uint32_t rows = static_cast<uint32_t>(length);

	int32_t cols = 1;
	if (spread != 0)
	{
		cols = (((length - length % spread) / spread) << 1) + 1;
	}

	int32_t colSpread = cols;
	for (uint32_t y = 1; y <= rows; ++y)
	{
		int32_t mincol = cols - colSpread + 1;
		int32_t maxcol = cols - (cols - colSpread);

		for (int32_t x = 1; x <= cols; ++x)
		{
			if (y == rows && x == ((cols - cols % 2) / 2) + 1)
			{
				list.push_back(3);
			}
			else if (x >= mincol && x <= maxcol)
			{
				list.push_back(1);
			}
			else
			{
				list.push_back(0);
			}
		}

		if (spread > 0 && y % static_cast<uint32_t>(spread) == 0)
		{
			--colSpread;
		}
	}

	setupArea(list, rows);
}

void CombatArea::setupArea(int32_t radius)
{
	int32_t area[13][13] = {
		{0, 0, 0, 0, 0, 0, 8, 0, 0, 0, 0, 0, 0},
		{0, 0, 0, 0, 8, 8, 7, 8, 8, 0, 0, 0, 0},
		{0, 0, 0, 8, 7, 6, 6, 6, 7, 8, 0, 0, 0},
		{0, 0, 8, 7, 6, 5, 5, 5, 6, 7, 8, 0, 0},
		{0, 8, 7, 6, 5, 4, 4, 4, 5, 6, 7, 8, 0},
		{0, 8, 6, 5, 4, 3, 2, 3, 4, 5, 6, 8, 0},
		{8, 7, 6, 5, 4, 2, 1, 2, 4, 5, 6, 7, 8},
		{0, 8, 6, 5, 4, 3, 2, 3, 4, 5, 6, 8, 0},
		{0, 8, 7, 6, 5, 4, 4, 4, 5, 6, 7, 8, 0},
		{0, 0, 8, 7, 6, 5, 5, 5, 6, 7, 8, 0, 0},
		{0, 0, 0, 8, 7, 6, 6, 6, 7, 8, 0, 0, 0},
		{0, 0, 0, 0, 8, 8, 7, 8, 8, 0, 0, 0, 0},
		{0, 0, 0, 0, 0, 0, 8, 0, 0, 0, 0, 0, 0}
	};

	std::list<uint32_t> list;
	for (int32_t y = 0; y < 13; ++y)
	{
		for (int32_t x = 0; x < 13; ++x)
		{
			if (area[y][x] == 1)
			{
				list.push_back(3);
			}
			else if (area[y][x] > 0 && area[y][x] <= radius)
			{
				list.push_back(1);
			}
			else
			{
				list.push_back(0);
			}
		}
	}

	setupArea(list, 13);
}

void CombatArea::setupExtArea(const std::list<uint32_t>& list, uint32_t rows)
{
	MatrixArea* area = createArea(list, rows);
	if (!area)
		return;

	for (Direction direction : {NORTHWEST, NORTHEAST, SOUTHWEST, SOUTHEAST})
	{
		auto it = areas.find(direction);
		if (it != areas.end())
		{
			delete it->second;
			areas.erase(it);
		}
	}

	areas[NORTHWEST] = area;

	uint32_t maxOutput = std::max(area->getCols(), area->getRows()) << 1;

	MatrixArea* neArea = new MatrixArea(maxOutput, maxOutput);
	copyArea(area, neArea, MATRIXOPERATION_MIRROR);
	areas[NORTHEAST] = neArea;

	MatrixArea* swArea = new MatrixArea(maxOutput, maxOutput);
	copyArea(area, swArea, MATRIXOPERATION_FLIP);
	areas[SOUTHWEST] = swArea;

	MatrixArea* seArea = new MatrixArea(maxOutput, maxOutput);
	copyArea(swArea, seArea, MATRIXOPERATION_MIRROR);
	areas[SOUTHEAST] = seArea;

	hasExtArea = true;
}

bool MagicField::canPlayerPassThrough(const Creature* creature) const
{
	if (!isWall() || !creature || !creature->getPlayer())
	{
		return false;
	}

	const bool protectedPlayer = Combat::isProtectedFromField(creature->getPlayer());
	return isUnstepable() ? !protectedPlayer : isPlayerField() && protectedPlayer;
}

bool MagicField::isBlocking(const Creature* creature) const
{
	if (canPlayerPassThrough(creature))
	{
		return false;
	}

	if (!isUnstepable())
	{
		return Item::isBlocking(creature);
	}

	return true;
}

void MagicField::onStepInField(Creature* creature)
{
	if (!creature)
	{
		return;
	}

	// Magic wall / wild growth (and safe variants) do not apply field conditions.
	if (id == ITEM_MAGICWALL || id == ITEM_WILDGROWTH || id == ITEM_MAGICWALL_SAFE || id == ITEM_WILDGROWTH_SAFE)
	{
		return;
	}

	if (isUnstepable() || isBlocking(creature))
	{
		if (!creature->isGhost())
		{
			g_game.internalRemoveItem(creature, this, 1);
		}

		return;
	}

	const ItemType& it = items[id];
	if (!it.condition || !combatMaskValid(static_cast<uint32_t>(it.combatType)))
	{
		return;
	}

	Player* steppedPlayer = creature->getPlayer();
	if (steppedPlayer && (isNoPvpField() || Combat::isProtectedFromField(steppedPlayer)))
	{
		return;
	}

	const uint32_t ownerId = getOwner();
	Tile* tile = getTile();

	Condition* condition = it.condition->clone();
	if (ownerId && tile && !tile->hasFlag(TILESTATE_HARDCOREZONE))
	{
		if (Creature* owner = g_game.getCreatureByID(ownerId))
		{
			Player* ownerPlayer = owner->getPlayer();
			if (!ownerPlayer && owner->isPlayerSummon())
			{
				ownerPlayer = owner->getPlayerMaster();
			}

			bool harmful = true;

			// Optional world / tile logic only makes sense if there is an ownerPlayer.
			if (ownerPlayer)
			{
				if (tile->hasFlag(TILESTATE_OPTIONALZONE))
				{
					harmful = false;
				}
				else if (steppedPlayer)
				{
					// World type and protection checks only if the creature is a player.
					if (g_game.getWorldType(ownerPlayer, steppedPlayer) == WORLDTYPE_OPTIONAL ||
						(ownerPlayer && Combat::isProtected(ownerPlayer, steppedPlayer)))
					{
						harmful = false;
					}
				}
			}

			if (!harmful && creature->getPlayer())
			{
				delete condition;
				return;
			}

			if (!harmful || (OTSYS_TIME() - createTime) <= static_cast<uint32_t>(g_config.getNumber(ConfigManager::FIELD_OWNERSHIP)) ||
				creature->hasBeenAttacked(ownerId))
			{
				condition->setParam(CONDITIONPARAM_OWNER, ownerId);
			}
		}
	}

	creature->addCondition(condition);
}
