/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Player system: Handles player state, login/logout flow, combat flags,
 * movement, conditions, stamina, offline training, vocation bonuses,
 * and all gameplay interactions tied to player entities.
 */

#include "otpch.h"

#include "player.h"

#include "iologindata.h"
#include "ioban.h"

#include "town.h"
#include "house.h"
#include "beds.h"
#include "quests.h"

#include "combat.h"
#include "movement.h"
#include "equipment.h"
#include "creatureevent.h"

#include "configmanager.h"
#include "gameservers.h"
#include "game.h"
#include "monster.h"
#include "chat.h"
#include "mailbox.h"
#include "textlogger.h"
#include "outputmessage.h"
#ifdef _WIN32
#include "windows_gui.h"
#endif

#include "spectators.h"
extern ConfigManager g_config;
extern Game g_game;
extern Chat g_chat;
extern MoveEvents* g_moveEvents;
extern Equipment* g_equipment;
extern CreatureEvents* g_creatureEvents;

uint32_t Player::playerAutoID = 0x10000000;
AutoList<Player> Player::autoList;

#ifdef __ENABLE_SERVER_DIAGNOSTIC__
uint32_t Player::playerCount = 0;
#endif
MuteCountMap Player::muteCountMap;

Player::Player(const std::string& _name, ProtocolGame_ptr p)
	: Creature(), transferContainer(ITEM_LOCKER), name(_name), nameDescription(_name), client(new Spectators(p))
{
	// Link protocol owner to this player (if available)
	if (auto owner = client->getOwner())
	{
		owner->setPlayer(this);
	}

	// Reset system values
	damageMultiplier = 1.0f;
	reset = 0;

	// Boolean states
	pvpBlessing = false;
	pzLocked = false;
	isConnecting = false;
	addAttackSkillPoint = false;
	requestedOutfit = false;
	outfitAttributes = false;
	outfitAttributesInitialized = false;
	sentChat = false;
	showLoot = false;
	saving = true;

	autoLootStatus = true;
	autoMoneyCollect = true;

	// Combat and movement states
	lastAttackBlockType = BLOCK_NONE;
	chaseMode = CHASEMODE_STANDSTILL;
	fightMode = FIGHTMODE_ATTACK;

	// Trade, guild, vocation
	tradeState = TRADE_NONE;
	accountManager = MANAGER_NONE;
	guildLevel = GUILDLEVEL_NONE;
	vocationId = VOCATION_NONE;

	// Numeric counters and timers
	promotionLevel = 0;
	walkTaskEvent = 0;
	actionTaskEvent = 0;
	nextStepEvent = 0;
	bloodHitCount = 0;
	shieldBlockCount = 0;

	mailAttempts = 0;
	idleTime = 0;
	marriage = 0;
	blessings = 0;
	balance = 0;
	premiumDays = 0;

	mana = 0;
	manaMax = 0;
	manaSpent = 0;
	extraAttackSpeed = 0;

	soul = 0;
	guildId = 0;
	levelPercent = 0;
	magLevelPercent = 0;
	magLevel = 0;
	experience = 0;

	damageImmunities = 0;
	rankId = 0;
	conditionImmunities = 0;
	conditionSuppressions = 0;
	groupId = 0;
	managerNumber = 0;
	town = 0;
	skullEnd = 0;

	lastLogin = 0;
	lastLogout = 0;
	lastIP = 0;

	messageTicks = 0;
	messageBuffer = 0;
	nextAction = 0;
	editListId = 0;
	maxWriteLen = 0;

	windowTextId = 0;
	nextExAction = 0;
	offlineTrainingTime = 0;
	lastStatsTrainingTime = 0;

	purchaseCallback = -1;
	saleCallback = -1;
	offlineTrainingSkill = -1;

	// Initial level and rates
	level = 1;
	rates[SKILL__MAGLEVEL] = 1.0f;
	rates[SKILL__LEVEL] = 1.0f;

	soulMax = 100;
	capacity = 400.0;
	stamina = STAMINA_MAX;

	// Time initialization
	const uint64_t now = OTSYS_TIME();
	lastLoad = now;
	lastPing = now;
	lastPong = now;
	lastAttack = now;
	lastMail = now;

	// Pointer initialization
	writeItem = nullptr;
	group = nullptr;
	editHouse = nullptr;
	shopOwner = nullptr;
	tradeItem = nullptr;
	tradePartner = nullptr;
	walkTask = nullptr;
	weapon = nullptr;

	// Vocation and party initialization
	setVocation(0);
	setParty(nullptr);

	// Transfer container setup
	transferContainer.setParent(nullptr);

	// Inventory initialization
	for (int32_t i = 0; i < 11; ++i)
	{
		inventory[i] = nullptr;
		inventoryAbilities[i] = false;
	}

	// Skills initialization
	for (int32_t i = SKILL_FIRST; i <= SKILL_LAST; ++i)
	{
		skills[i][SKILL_LEVEL] = 10;
		skills[i][SKILL_TRIES] = 0;
		skills[i][SKILL_PERCENT] = 0;
		rates[i] = 1.0f;
		varSkills[i] = 0;
	}

	// Stats initialization
	for (int32_t i = STAT_FIRST; i <= STAT_LAST; ++i)
	{
		varStats[i] = 0;
	}

	// Loss percent initialization
	for (int32_t i = LOSS_FIRST; i <= LOSS_LAST; ++i)
	{
		lossPercent[i] = 100;
	}

#ifdef __ENABLE_SERVER_DIAGNOSTIC__
	playerCount++;
#endif
}

Player::~Player()
{
	if (xlogSessionId && !IOLoginData::getInstance()->endXLogSession(xlogSessionId, xlogUnexpected))
		std::clog << "Could not close X-Log session for " << getName() << "." << std::endl;
#ifdef __ENABLE_SERVER_DIAGNOSTIC__
	playerCount--;
#endif

	// Delete client instance
	delete client;

	// Clear inventory items
	for (int32_t i = 0; i < 11; ++i)
	{
		if (!inventory[i])
			continue;

		inventory[i]->setParent(nullptr);
		inventory[i]->unRef();

		inventory[i] = nullptr;
		inventoryAbilities[i] = false;
	}

	// Clear write and walk tasks
	setWriteItem(nullptr);
	setNextWalkActionTask(nullptr);

	// Clear transfer container parent
	transferContainer.setParent(nullptr);

	// Clear depot items
	for (auto& entry : depots)
	{
		entry.second.first->unRef();
	}

	for (Item* item : houseDeliveryQueue)
		item->unRef();
}

bool Player::beginXLogSession()
{
	bool recovery = false;
	if (!IOLoginData::getInstance()->beginXLogSession(guid, xlogSessionId, recovery))
		return false;

	xlogUnexpected = recovery;
	return true;
}

bool Player::queueHouseDelivery(Container* deliveryBag)
{
	if (!deliveryBag || deliveryBag->getParent() ||
		std::find(houseDeliveryQueue.begin(), houseDeliveryQueue.end(), deliveryBag) != houseDeliveryQueue.end())
	{
		std::clog << "[Error - Player::queueHouseDelivery] Invalid delivery for player " << getName() << std::endl;
		return false;
	}

	houseDeliveryQueue.push_back(deliveryBag);
	refillHouseInbox();
	return true;
}

void Player::refillHouseInbox()
{
	if (houseDeliveryQueue.empty())
		return;

	Container* inbox = getHouseInbox(true);
	if (!inbox)
		return;

	while (!houseDeliveryQueue.empty() && inbox->size() < inbox->capacity())
	{
		Item* item = houseDeliveryQueue.front();
		houseDeliveryQueue.pop_front();
		inbox->__addThing(this, INDEX_WHEREEVER, item);

		if (getContainerID(inbox) != -1 && !inbox->isItemNotificationRecipient(this, true))
			sendAddContainerItem(inbox, item);
	}
}

void Player::onXLogPlaced()
{
	const Condition* loginProtection = getCondition(CONDITION_LOGINPROTECTION, CONDITIONID_DEFAULT);
	if (xlogUnexpected && loginProtection && hasLoginProtection())
	{
		for (Creature* creature : g_game.getSpectators(getPosition()))
		{
			const Monster* monster = creature->getMonster();
			if (monster && !monster->getPlayerMaster() && monster->getPosition().z == getPosition().z && monster->canSee(getPosition()))
			{
				xlogMonsterProtectionUntil = loginProtection->getEndTime();
				xlogProtectionActive = true;
				break;
			}
		}
	}

	xlogUnexpected = false;
}

void Player::refreshXLogMonsters()
{
	for (Creature* creature : g_game.getSpectators(getPosition()))
	{
		if (Monster* monster = creature->getMonster())
			monster->onXLogVisibilityChanged(this);
	}
}

void Player::onConnectionLost()
{
	removeCondition(CONDITION_LOGINPROTECTION);
	xlogUnexpected = true;
	xlogDisconnectTime = OTSYS_TIME();
	if (!pzLocked && xlogPvPUntil <= xlogDisconnectTime)
	{
		xlogMonsterProtectionUntil =
			xlogDisconnectTime + std::max<int64_t>(0, g_config.getNumber(ConfigManager::XLOG_DISCONNECT_PROTECTION));
		xlogProtectionActive = true;
		refreshXLogMonsters();
	}

	if (!pzLocked && xlogPvPUntil <= xlogDisconnectTime && !hasCondition(CONDITION_INFIGHT))
		kick(true, true);
}

void Player::onConnectionRestored()
{
	lastPong = OTSYS_TIME();
	if (!xlogUnexpected)
		return;

	xlogDisconnectTime = 0;
	xlogMonsterProtectionUntil = 0;
	xlogProtectionActive = false;
	if (!pzLocked && xlogPvPUntil <= OTSYS_TIME())
		onXLogPlaced();
	else
		xlogUnexpected = false;

	refreshXLogMonsters();
}

void Player::recordXLogPvP()
{
	xlogPvPUntil = OTSYS_TIME() + std::max<int64_t>(0, g_config.getNumber(ConfigManager::PZ_LOCKED));
	if (isHiddenFromMonsters())
	{
		xlogMonsterProtectionUntil = 0;
		xlogProtectionActive = false;
		refreshXLogMonsters();
	}
}

bool Player::setVocation(uint32_t newVocationId)
{
	if (newVocationId == std::numeric_limits<uint32_t>::max())
		newVocationId = VOCATION_NONE;

	if (newVocationId != VOCATION_NONE && !Vocations::getInstance()->hasVocation(newVocationId))
	{
		std::clog << "[Error - Player::setVocation] Invalid vocation " << newVocationId << " for " << getName() << "." << std::endl;
		return false;
	}
	Vocation* newVocation = Vocations::getInstance()->getVocation(newVocationId);

	const bool updateOutfit = (outfitAttributesInitialized || outfitAttributes) && newVocationId != getVocationId();
	if (updateOutfit && !removeOutfitAttributes())
		return false;

	vocationId = newVocationId;

	// Load vocation data
	vocation = newVocation;

	// Apply vocation drop and skill loss rules
	Creature::setDropLoot(vocation->getDropLoot() ? LOOT_DROP_FULL : LOOT_DROP_PREVENT);
	Creature::setLossSkill(vocation->getLossSkill());

	// Apply soul regeneration
	soulMax = vocation->getGain(GAIN_SOUL);

	// Update regeneration condition parameters
	if (Condition* condition = getCondition(CONDITION_REGENERATION, CONDITIONID_DEFAULT))
	{
		condition->setParam(CONDITIONPARAM_HEALTHGAIN, vocation->getGainAmount(GAIN_HEALTH));
		condition->setParam(CONDITIONPARAM_HEALTHTICKS, vocation->getGainTicks(GAIN_HEALTH) * 1000);
		condition->setParam(CONDITIONPARAM_MANAGAIN, vocation->getGainAmount(GAIN_MANA));
		condition->setParam(CONDITIONPARAM_MANATICKS, vocation->getGainTicks(GAIN_MANA) * 1000);
	}

	if (updateOutfit)
		applyOutfitAttributes();

	return true;
}

void Player::setDropLoot(lootDrop_t newLootDrop)
{
	// Prevent loot drop if vocation forbids it
	if (vocation && !vocation->getDropLoot())
		newLootDrop = LOOT_DROP_PREVENT;

	Creature::setDropLoot(newLootDrop);
}

void Player::setLossSkill(bool shouldLoseSkill)
{
	// Prevent skill loss if vocation forbids it
	if (vocation && !vocation->getLossSkill())
		shouldLoseSkill = false;

	Creature::setLossSkill(shouldLoseSkill);
}

bool Player::isPushable() const
{
	return accountManager == MANAGER_NONE && !hasFlag(PlayerFlag_CannotBePushed) && Creature::isPushable();
}

std::string Player::getDescription(int32_t lookDistance) const
{
	std::ostringstream s;

	// Self description
	if (lookDistance == -1)
	{
		s << "yourself.";

		if (hasFlag(PlayerFlag_ShowGroupNameInsteadOfVocation))
			s << " You are " << group->getName();
		else if (vocationId != VOCATION_NONE)
			s << " You are " << vocation->getDescription();
		else
			s << " You have no vocation";
	}
	else
	{
		s << nameDescription;

		if (!hasCustomFlag(PlayerCustomFlag_HideLevel))
			s << " (Level " << level << ")";

		s << ". " << (sex % 2 ? "He" : "She");

		if (hasFlag(PlayerFlag_ShowGroupNameInsteadOfVocation))
			s << " is " << group->getName();
		else if (vocationId != VOCATION_NONE)
			s << " is " << vocation->getDescription();
		else
			s << " has no vocation";
	}

	// Marriage info
	std::string tmp;
	if (marriage && IOLoginData::getInstance()->getNameByGuid(marriage, tmp))
	{
		s << ", ";

		if (vocationId == VOCATION_NONE)
		{
			s << (lookDistance == -1 ? "and you are " : "and is ");
		}

		s << (sex % 2 ? "husband" : "wife") << " of " << tmp;
	}

	s << ".";

	// Guild info
	if (guildId)
	{
		if (lookDistance == -1)
			s << " You are ";
		else
			s << " " << (sex % 2 ? "He" : "She") << " is ";

		s << (rankName.empty() ? "a member" : rankName) << " of the " << guildName;

		if (!guildNick.empty())
			s << " (" << guildNick << ")";

		s << ".";
	}

	// Special description (scripts)
	s << getSpecialDescription();
	return s.str();
}

Item* Player::getInventoryItem(slots_t slot) const
{
	if (slot > SLOT_PRE_FIRST && slot < SLOT_LAST)
		return inventory[slot];

	if (slot == SLOT_HAND)
		return inventory[SLOT_LEFT] ? inventory[SLOT_LEFT] : inventory[SLOT_RIGHT];

	return nullptr;
}

bool Player::isValidModernHandItem(slots_t slot, const Item* item) const
{
	if (!item || (item->getWieldPosition() != SLOT_HAND && item->getWieldPosition() != slot))
		return false;

	if (slot == SLOT_LEFT)
	{
		const WeaponType_t type = item->getWeaponType();
		return (item->getSlotPosition() & SLOTP_LEFT) && type != WEAPON_NONE && type != WEAPON_SHIELD && type != WEAPON_AMMO;
	}
	if (slot == SLOT_RIGHT)
	{
		if (!(item->getSlotPosition() & SLOTP_RIGHT) || item->getWeaponType() != WEAPON_SHIELD ||
			(item->getSlotPosition() & SLOTP_TWO_HAND))
			return false;

		const Item* left = inventory[SLOT_LEFT];
		return !left || left == item || !(left->getSlotPosition() & SLOTP_TWO_HAND) || !isValidModernHandItem(SLOT_LEFT, left);
	}

	return false;
}

bool Player::isInactiveModernHandItem(slots_t slot, const Item* item) const
{
	return (slot == SLOT_LEFT || slot == SLOT_RIGHT) && !g_config.getBool(ConfigManager::CLASSIC_EQUIPMENT_SLOTS) &&
		(inactiveModernHands[slot] || !isValidModernHandItem(slot, item));
}

Item* Player::getEquippedItem(slots_t slot) const
{
	Item* item = getInventoryItem(slot);
	if (!item)
		return nullptr;

	if (isInactiveModernHandItem(slot, item))
		return nullptr;

	switch (slot)
	{
		case SLOT_LEFT:
		case SLOT_RIGHT:
			if (item->getWieldPosition() == SLOT_HAND)
				return item;
			break;

		default:
			break;
	}

	return item->getWieldPosition() == slot ? item : nullptr;
}

void Player::refreshEquipmentSlots(bool previousClassic)
{
	const bool classic = g_config.getBool(ConfigManager::CLASSIC_EQUIPMENT_SLOTS);
	if (classic == previousClassic)
		return;

	bool invalidEquipment = false;
	for (slots_t slot : {SLOT_RIGHT, SLOT_LEFT})
	{
		Item* item = getInventoryItem(slot);
		if (!item || (!inactiveModernHands[slot] && isValidModernHandItem(slot, item)))
			continue;

		const bool success =
			classic ? g_equipment->onPlayerEquip(this, item, slot, false) : g_equipment->onPlayerDeEquip(this, item, slot, false);
		if (!success)
		{
			std::clog << "[Error - Player::refreshEquipmentSlots] Cannot update hand equipment for " << getName() << std::endl;
			sendTextMessage(MSG_STATUS_DEFAULT, "Could not update your hand equipment. Please contact an administrator.");
		}

		inactiveModernHands[slot] = !classic;
		invalidEquipment = invalidEquipment || !classic;
	}

	updateWeapon();
	updateItemsLight();
	sendStats();

	if (invalidEquipment)
		sendTextMessage(MSG_STATUS_DEFAULT, "Some hand equipment is inactive under modern slot rules. Move it to your backpack.");
}

void Player::setConditionSuppressions(uint32_t conditionMask, bool remove)
{
	for (uint32_t bit = 0; bit < 32; ++bit)
	{
		const uint32_t flag = uint32_t(1) << bit;
		if (!(conditionMask & flag))
			continue;

		if (remove)
		{
			if (conditionSuppressionCounts[bit] > 0 && --conditionSuppressionCounts[bit] == 0)
				conditionSuppressions &= ~flag;
		}
		else
		{
			++conditionSuppressionCounts[bit];
			conditionSuppressions |= flag;
		}
	}
}

void Player::setOutfitConditionSuppressions(uint32_t conditionMask, bool remove)
{
	if (remove)
		outfitConditionSuppressions &= ~conditionMask;
	else
		outfitConditionSuppressions |= conditionMask;
}

bool Player::isSuppress(ConditionType_t type) const
{
	if (conditionSuppressions & static_cast<uint32_t>(type))
		return true;

	if (!(outfitConditionSuppressions & static_cast<uint32_t>(type)))
		return false;

	const int16_t chance = Outfits::getInstance()->getOutfitSuppressChance(
		defaultOutfit.lookType, defaultOutfit.lookAddons, vocation->getId(), static_cast<uint32_t>(type));
	return chance < 0 || chance >= random_range(1, 100);
}

Item* Player::getWeapon(bool ignoreAmmo)
{
	// Use cached weapon if allowed
	if (!ignoreAmmo && weapon)
		return weapon;

	Item* item = nullptr;

	// Check both hands
	for (int32_t slot = SLOT_RIGHT; slot <= SLOT_LEFT; ++slot)
	{
		item = getEquippedItem(static_cast<slots_t>(slot));
		if (!item || item->getWeaponType() != WEAPON_DIST)
			continue;

		// Ammo handling
		if (!ignoreAmmo && item->getAmmoType() != AMMO_NONE)
		{
			Item* ammoItem = getInventoryItem(SLOT_AMMO);

			if (ammoItem && ammoItem->getAmmoType() == item->getAmmoType() && ammoItem->getWeaponType() != WEAPON_DIST)
			{
				if (g_equipment->getWeapon(ammoItem))
					return ammoItem;
			}
		}
		else if (g_equipment->getWeapon(item))
		{
			return item;
		}
	}

	return nullptr;
}

ItemVector Player::getWeapons() const
{
	ItemVector weapons;
	Item* item = nullptr;

	// Check both hands
	for (int32_t slot = SLOT_RIGHT; slot <= SLOT_LEFT; ++slot)
	{
		item = getEquippedItem(static_cast<slots_t>(slot));
		if (!item)
			continue;

		switch (item->getWeaponType())
		{
			case WEAPON_SHIELD:
				break;

			case WEAPON_DIST:
			{
				if (item->getAmmoType() != AMMO_NONE)
				{
					Item* weaponItem = item;
					Item* ammoItem = getInventoryItem(SLOT_AMMO);

					if (ammoItem)
					{
						if (ammoItem->getAmmoType() == item->getAmmoType())
						{
							item = ammoItem;
						}
						else if (ammoItem->isContainer())
						{
							item = nullptr;

							if (Container* container = ammoItem->getContainer())
							{
								for (int32_t i = 0; i < static_cast<int32_t>(container->size()); ++i)
								{
									Item* subitem = container->getItem(i);
									if (!subitem)
										break;

									if (weaponItem->getAmmoType() == subitem->getAmmoType() && container->getName() == "Quiver")
									{
										item = subitem;
										break;
									}
									else
									{
										item = nullptr;
									}
								}
							}
						}
						else
						{
							break;
						}
					}
					else
					{
						break;
					}
				}
			}
			/* fall through */

			default:
			{
				if (g_equipment->getWeapon(item))
					weapons.push_back(item);

				break;
			}
		}
	}

	return weapons;
}

void Player::updateWeapon()
{
	// Retrieve all valid weapons from equipped items
	ItemVector weapons = getWeapons();

	// No weapons available
	if (weapons.empty())
	{
		weapon = nullptr;
		return;
	}

	// If no current weapon or only one weapon exists
	if (!weapon || weapons.size() == 1 || weapons[1] == weapon)
	{
		weapon = weapons[0];
		return;
	}

	// If the first weapon matches the current one, switch to the second
	if (weapons[0] == weapon)
	{
		weapon = weapons[1];
		return;
	}

	// No valid match found
	weapon = nullptr;
}

WeaponType_t Player::getWeaponType()
{
	// Return weapon type if a weapon is equipped
	if (weapon)
		return weapon->getWeaponType();

	return WEAPON_NONE;
}

int32_t Player::getWeaponSkill(const Item* item) const
{
	if (!item)
		return getSkill(SKILL_FIST, SKILL_LEVEL);

	switch (item->getWeaponType())
	{
		case WEAPON_SWORD:
			return getSkill(SKILL_SWORD, SKILL_LEVEL);

		case WEAPON_CLUB:
			return getSkill(SKILL_CLUB, SKILL_LEVEL);

		case WEAPON_AXE:
			return getSkill(SKILL_AXE, SKILL_LEVEL);

		case WEAPON_FIST:
			return getSkill(SKILL_FIST, SKILL_LEVEL);

		case WEAPON_DIST:
		case WEAPON_AMMO:
			return getSkill(SKILL_DIST, SKILL_LEVEL);

		default:
			break;
	}

	return 0;
}

int32_t Player::getArmor() const
{
	int32_t armor = 0;

	// Sum armor from equipped items
	for (int32_t i = SLOT_FIRST; i < SLOT_LAST; ++i)
	{
		if (Item* item = getInventoryItem(static_cast<slots_t>(i)))
		{
			if (item->getWieldPosition() == i)
			{
				armor += item->getArmor();
			}
		}
	}

	// Apply vocation multiplier
	float mult = vocation->getMultiplier(MULTIPLIER_ARMOR);
	if (mult != 1.0f)
		return static_cast<int32_t>(armor * mult);

	return armor;
}

int32_t Player::getCriticalHitChance() const
{
	int32_t crit = 0;

	// Sum critical chance from equipped items
	for (int32_t i = SLOT_FIRST; i < SLOT_LAST; ++i)
	{
		const slots_t slot = static_cast<slots_t>(i);
		Item* item = getInventoryItem(slot);
		if (item && !isInactiveModernHandItem(slot, item))
			crit += item->getCriticalHitChance();
	}

	return crit;
}

void Player::getShieldAndWeapon(const Item*& _shield, const Item*& _weapon) const
{
	_shield = nullptr;
	Item* item = nullptr;

	// Find best shield
	for (uint32_t slot = SLOT_RIGHT; slot <= SLOT_LEFT; ++slot)
	{
		item = g_config.getBool(ConfigManager::CLASSIC_EQUIPMENT_SLOTS) ? getInventoryItem(static_cast<slots_t>(slot))
			: getEquippedItem(static_cast<slots_t>(slot));
		if (!item || item->getWeaponType() != WEAPON_SHIELD)
			continue;

		if (!_shield || item->getDefense() > _shield->getDefense())
			_shield = item;
	}

	// Current weapon
	_weapon = weapon;
}

int32_t Player::getDefense() const
{
	const Item* _weapon = nullptr;
	const Item* _shield = nullptr;
	getShieldAndWeapon(_shield, _weapon);

	int32_t shieldDefense = 0;
	int32_t shieldingSkill = 0;
	if (_shield)
	{
		shieldDefense = _shield->getDefense() + (_weapon ? _weapon->getExtraDefense() : 0);
		shieldingSkill = getSkill(SKILL_SHIELD, SKILL_LEVEL);
	}
	else if (_weapon)
	{
		shieldDefense = _weapon->getDefense();
		shieldingSkill = getSkill(SKILL_SHIELD, SKILL_LEVEL);
	}

	if (shieldDefense <= 0 || shieldingSkill <= 0)
		return 0;

	float stanceDefense = 0.5f;
	if (fightMode == FIGHTMODE_BALANCED)
		stanceDefense = 0.7f;
	else if (fightMode == FIGHTMODE_DEFENSE)
		stanceDefense = 1.0f;

	return static_cast<int32_t>(shieldDefense * shieldingSkill * stanceDefense * 0.05f);
}

float Player::getAttackFactor() const
{
	switch (fightMode)
	{
		case FIGHTMODE_BALANCED:
			return 1.2f;

		case FIGHTMODE_DEFENSE:
			return 2.0f;

		case FIGHTMODE_ATTACK:
		default:
			break;
	}

	return 1.0f;
}

float Player::getDefenseFactor() const
{
	switch (fightMode)
	{
		case FIGHTMODE_BALANCED:
			return 1.2f;

		case FIGHTMODE_DEFENSE:
		{
			// Attacking resets defense bonus
			if ((OTSYS_TIME() - lastAttack) < getAttackSpeed())
				return 1.0f;

			return 2.0f;
		}

		case FIGHTMODE_ATTACK:
		default:
			break;
	}

	return 1.0f;
}

void Player::sendIcons() const
{
	if (!client)
		return;

	uint32_t icons = ICON_NONE;

	// Collect condition icons
	for (const auto& condition : conditions)
	{
		if (!isSuppress(condition->getType()))
			icons |= condition->getIcons();
	}

	// Protection zone icon
	if (getZone() == ZONE_PROTECTION)
	{
		icons |= ICON_PZ;

		if (hasBitSet(ICON_SWORDS, icons))
			icons &= ~ICON_SWORDS;
	}

	// PZ lock icon
	if (pzLocked)
		icons |= ICON_PZBLOCK;

	// Prevent client debug (max 9 icons)
	std::bitset<20> iconBits(static_cast<uint64_t>(icons));
	for (size_t i = 0; i < iconBits.size(); ++i)
	{
		if (iconBits.count() < 10)
			break;

		if (iconBits[i])
			iconBits.reset(i);
	}

	client->sendIcons(iconBits.to_ulong());
}

void Player::updateInventoryWeight()
{
	inventoryWeight = 0.0;

	// Infinite capacity or disabled capacity system
	if (hasFlag(PlayerFlag_HasInfiniteCapacity) || !g_config.getBool(ConfigManager::USE_CAPACITY))
		return;

	// Sum item weights
	for (int32_t i = SLOT_FIRST; i < SLOT_LAST; ++i)
	{
		if (Item* item = getInventoryItem(static_cast<slots_t>(i)))
			inventoryWeight += item->getWeight();
	}
}

void Player::updateInventoryGoods(uint32_t itemId)
{
	// Direct worth check
	if (Item::items[itemId].worth)
	{
		sendGoods();
		return;
	}

	// Check shop offers
	for (auto& offer : shopOffer)
	{
		if (offer.itemId == itemId)
		{
			sendGoods();
			break;
		}
	}
}

int32_t Player::getPlayerInfo(playerinfo_t playerinfo) const
{
	switch (playerinfo)
	{
		case PLAYERINFO_LEVEL:
			return level;

		case PLAYERINFO_LEVELPERCENT:
			return levelPercent;

		case PLAYERINFO_MAGICLEVEL:
			return std::max(0, static_cast<int32_t>(magLevel + varStats[STAT_MAGICLEVEL]));

		case PLAYERINFO_MAGICLEVELPERCENT:
			return magLevelPercent;

		case PLAYERINFO_HEALTH:
			return health;

		case PLAYERINFO_MAXHEALTH:
			return std::max(1, static_cast<int32_t>(healthMax + varStats[STAT_MAXHEALTH]));

		case PLAYERINFO_MANA:
			return mana;

		case PLAYERINFO_MAXMANA:
			return std::max(0, static_cast<int32_t>(manaMax + varStats[STAT_MAXMANA]));

		case PLAYERINFO_SOUL:
			return static_cast<int32_t>(std::max<int64_t>(0,
				std::min<int64_t>(std::numeric_limits<int32_t>::max(), static_cast<int64_t>(soul) + varStats[STAT_SOUL])));

		default:
			break;
	}

	return 0;
}

int32_t Player::getSkill(skills_t skilltype, skillsid_t skillinfo) const
{
	int32_t ret = skills[skilltype][skillinfo];

	if (skillinfo == SKILL_LEVEL)
		ret += varSkills[skilltype];

	return std::max(0, ret);
}

bool Player::addSkillAdvance(skills_t skill, uint64_t skillTries, bool useMultiplier /* = true */, bool advanceZeroCost /* = false */)
{
	if (!skillTries && !advanceZeroCost)
		return true;
	if (skill < SKILL_FIRST || skill > SKILL_LAST || !vocation)
		return false;

	// Retrieve required tries for current and next skill level
	uint64_t currReqTries, nextReqTries;
	if (skills[skill][SKILL_LEVEL] >= static_cast<uint64_t>(std::numeric_limits<int32_t>::max()) ||
		!vocation->tryGetReqSkillTries(skill, static_cast<int32_t>(skills[skill][SKILL_LEVEL]), currReqTries) ||
		!vocation->tryGetReqSkillTries(skill, static_cast<int32_t>(skills[skill][SKILL_LEVEL] + 1), nextReqTries))
		return false;

	// Player has reached max skill
	if (currReqTries > nextReqTries)
		return false;
	const bool singleZeroCost = advanceZeroCost && skillTries == 0;
	if (singleZeroCost && skills[skill][SKILL_TRIES] != nextReqTries)
		return false;

	// Apply skill rate multiplier
	if (useMultiplier && skillTries)
	{
		const double adjusted = static_cast<double>(skillTries) * rates[skill] * g_config.getDouble(ConfigManager::RATE_SKILL);
		if (!std::isfinite(adjusted) || adjusted < 0 || adjusted >= std::ldexp(1.0, 64))
			return false;
		skillTries = static_cast<uint64_t>(adjusted);
	}

	std::ostringstream s;
	bool success = true;

	// Skill advancement loop
	while (true)
	{
		if (skills[skill][SKILL_TRIES] > nextReqTries)
		{
			success = false;
			skillTries = 0;
			break;
		}
		if (skillTries < nextReqTries - skills[skill][SKILL_TRIES])
			break;
		if (nextReqTries == 0 && skills[skill][SKILL_LEVEL] >= 10 && !singleZeroCost)
		{
			success = skillTries == 0;
			skillTries = 0;
			break;
		}
		skillTries -= nextReqTries - skills[skill][SKILL_TRIES];
		skills[skill][SKILL_TRIES] = 0;
		skills[skill][SKILL_PERCENT] = 0;
		skills[skill][SKILL_LEVEL]++;

		s.str("");
		s << "You advanced to " << getSkillName(skill) << " level " << skills[skill][SKILL_LEVEL] << ".";
		sendTextMessage(MSG_EVENT_ADVANCE, s.str().c_str());

		// Trigger advance events
		CreatureEventList advanceEvents = getCreatureEvents(CREATURE_EVENT_ADVANCE);
		for (auto& event : advanceEvents)
			event->executeAdvance(this, skill, skills[skill][SKILL_LEVEL] - 1, skills[skill][SKILL_LEVEL]);

		currReqTries = nextReqTries;
		if (!vocation || skills[skill][SKILL_LEVEL] >= static_cast<uint64_t>(std::numeric_limits<int32_t>::max()) ||
			!vocation->tryGetReqSkillTries(skill, static_cast<int32_t>(skills[skill][SKILL_LEVEL] + 1), nextReqTries))
		{
			success = false;
			skillTries = 0;
			nextReqTries = 0;
			break;
		}

		if (currReqTries > nextReqTries)
		{
			success = skillTries == 0;
			skillTries = 0;
			break;
		}
		if (singleZeroCost)
			break;
	}

	// Add remaining tries
	if (skillTries)
		skills[skill][SKILL_TRIES] += skillTries;

	// Update percent
	uint16_t newPercent = Player::getPercentLevel(skills[skill][SKILL_TRIES], nextReqTries);
	if (skills[skill][SKILL_PERCENT] != newPercent)
	{
		skills[skill][SKILL_PERCENT] = newPercent;
		sendSkills();
	}
	else if (!s.str().empty())
		sendSkills();
	return success;
}

void Player::setVarStats(stats_t stat, int32_t modifier)
{
	varStats[stat] += modifier;

	switch (stat)
	{
		case STAT_MAXHEALTH:
		{
			if (getHealth() > getMaxHealth())
				Creature::changeHealth(getMaxHealth() - getHealth());
			else
				g_game.addCreatureHealth(this);
			break;
		}

		case STAT_MAXMANA:
		{
			if (getMana() > getMaxMana())
				Creature::changeMana(getMaxMana() - getMana());
			break;
		}

		default:
			break;
	}
}

int32_t Player::getDefaultStats(stats_t stat)
{
	switch (stat)
	{
		case STAT_MAGICLEVEL:
			return getMagicLevel() - getVarStats(STAT_MAGICLEVEL);

		case STAT_MAXHEALTH:
			return getMaxHealth() - getVarStats(STAT_MAXHEALTH);

		case STAT_MAXMANA:
			return getMaxMana() - getVarStats(STAT_MAXMANA);

		case STAT_SOUL:
			return getSoul() - getVarStats(STAT_SOUL);

		default:
			break;
	}

	return 0;
}

Container* Player::getContainer(uint32_t cid)
{
	for (auto& entry : containerVec)
	{
		if (entry.first == cid)
			return entry.second;
	}

	return nullptr;
}

int32_t Player::getContainerID(const Container* container) const
{
	for (const auto& entry : containerVec)
	{
		if (entry.second == container)
			return entry.first;
	}

	return -1;
}

void Player::addContainer(uint32_t cid, Container* container)
{
	if (cid > 0xF)
		return;

	for (auto& entry : containerVec)
	{
		if (entry.first == cid)
		{
			entry.second = container;
			return;
		}
	}

	containerVec.emplace_back(cid, container);
}

void Player::closeContainer(uint32_t cid)
{
	for (auto it = containerVec.begin(); it != containerVec.end(); ++it)
	{
		if (it->first == cid)
		{
			containerVec.erase(it);
			break;
		}
	}
}

bool Player::canOpenCorpse(uint32_t ownerId)
{
	return guid == ownerId || (party && party->canOpenCorpse(ownerId)) || hasCustomFlag(PlayerCustomFlag_GamemasterPrivileges);
}

uint16_t Player::getLookCorpse() const
{
	return (sex % 2) ? ITEM_MALE_CORPSE : ITEM_FEMALE_CORPSE;
}

void Player::dropLoot(Container* corpse)
{
	if (!corpse || lootDrop != LOOT_DROP_FULL)
		return;

	std::string lostItems;

	uint32_t loss = lossPercent[LOSS_CONTAINERS];
	uint32_t start = g_config.getNumber(ConfigManager::BLESS_REDUCTION_BASE);
	uint32_t bless = getBlessings();

	// Blessing reduction
	while (bless > 0 && loss > 0)
	{
		loss = (loss > start) ? loss - start : 0;
		const uint32_t decrement = g_config.getNumber(ConfigManager::BLESS_REDUCTION_DECREMENT);
		start = (start > decrement) ? start - decrement : 0;
		--bless;
	}

	static constexpr uint32_t equipmentLoss[] = {100, 70, 45, 25, 10, 0, 0, 0};
	const uint32_t blessingIndex = std::min<uint32_t>(getBlessings(), 7);
	const uint32_t itemLoss = equipmentLoss[blessingIndex] * lossPercent[LOSS_ITEMS] / 100;

	// Drop items
	for (int32_t i = SLOT_FIRST; i < SLOT_LAST; ++i)
	{
		Item* item = inventory[i];
		if (!item)
			continue;

		const uint32_t containerRoll = random_range(1, 100);
		const uint32_t itemRoll = random_range(1, 1000);

		const bool dropContainer = item->getContainer() && containerRoll <= loss;
		const bool dropItem = !item->getContainer() && itemRoll <= itemLoss;

		if (skull > SKULL_WHITE || dropContainer || dropItem)
		{
			const std::string itemDescription = item->getNameDescription();
			Item* movedItem = nullptr;
			const ReturnValue result = g_game.internalMoveItem(
				nullptr, this, corpse, INDEX_WHEREEVER, item, item->getItemCount(), &movedItem, static_cast<uint32_t>(FLAG_CHILDISOWNER));
			if (result == RET_NOERROR)
			{
				if (!lostItems.empty())
					lostItems += "; ";
				lostItems += itemDescription;
				sendRemoveInventoryItem(static_cast<slots_t>(i), inventory[static_cast<slots_t>(i)]);
			}
		}
	}

	setStorage("death.items.lost", lostItems.empty() ? "none" : lostItems);
}

bool Player::setStorage(const std::string& key, const std::string& value)
{
	uint32_t numericKey = std::strtoul(key.c_str(), nullptr, 10);

	// Non-reserved storage
	if (!IS_IN_KEYRANGE(numericKey, RESERVED_RANGE))
	{
		if (!Creature::setStorage(key, value))
			return false;

		if (Quests::getInstance()->isQuestStorage(key, value, true))
			onUpdateQuest();

		return true;
	}

	// Outfit storage
	if (IS_IN_KEYRANGE(numericKey, OUTFITS_RANGE))
	{
		uint32_t lookType = std::atoi(value.c_str()) >> 16;
		uint32_t addons = std::atoi(value.c_str()) & 0xFF;

		if (addons < 4)
		{
			Outfit outfit;
			if (Outfits::getInstance()->getOutfit(lookType, outfit))
				return addOutfit(outfit.outfitId, addons);
		}
		else
		{
			std::clog << "[Warning - Player::setStorage] Invalid addons value key: " << key << ", value: " << value
				<< " for player: " << getName() << std::endl;
		}
	}
	else if (IS_IN_KEYRANGE(numericKey, OUTFITSID_RANGE))
	{
		uint32_t outfitId = std::atoi(value.c_str()) >> 16;
		uint32_t addons = std::atoi(value.c_str()) & 0xFF;

		if (addons < 4)
			return addOutfit(outfitId, addons);
		else
		{
			std::clog << "[Warning - Player::setStorage] Invalid addons value key: " << key << ", value: " << value
				<< " for player: " << getName() << std::endl;
		}
	}
	else
	{
		std::clog << "[Warning - Player::setStorage] Unknown reserved key: " << key << " for player: " << getName() << std::endl;
	}

	return false;
}

void Player::eraseStorage(const std::string& key)
{
	Creature::eraseStorage(key);

	// Warn if reserved key is unknown
	if (IS_IN_KEYRANGE(std::strtoul(key.c_str(), nullptr, 10), RESERVED_RANGE))
		std::clog << "[Warning - Player::eraseStorage] Unknown reserved key: " << key << " for player: " << name << std::endl;
}

bool Player::canSee(const Position& pos) const
{
	// Client visibility check
	if (client)
		return client->canSee(pos);

	return false;
}

bool Player::canSeeCreature(const Creature* creature) const
{
	// Always see self
	if (creature == this)
		return true;

	// Player visibility rules
	if (const Player* player = creature->getPlayer())
		return !player->isGhost() || getGhostAccess() >= player->getGhostAccess();

	// Creature visibility rules
	return !creature->isInvisible() || canSeeInvisibility();
}

bool Player::canWalkthrough(const Creature* creature) const
{
	if (!creature)
		return false;

	if (hasFlag(PlayerFlag_CanPassThroughAllCreatures) || getGroup()->getId() >= 3 || hasCustomFlag(PlayerCustomFlag_GamemasterPrivileges))
		return true;

	uint64_t now = OTSYS_TIME();

	if ((now - lastWalkthroughAttempt) > 2000)
	{
		lastWalkthroughAttempt = now;
		lastWalkthroughPosition = creature->getPosition();
		return false;
	}

	if (creature->getPosition() != lastWalkthroughPosition)
	{
		lastWalkthroughPosition = creature->getPosition();
		return false;
	}

	lastWalkthroughPosition = creature->getPosition();
	return true;
}

bool Player::canWalkthroughEx(const Creature* creature) const
{
	if (!creature)
		return false;

	if (creature == this || hasFlag(PlayerFlag_CanPassThroughAllCreatures) || hasCustomFlag(PlayerCustomFlag_GamemasterPrivileges) ||
		creature->isWalkable() ||
		std::find(forceWalkthrough.begin(), forceWalkthrough.end(), creature->getID()) != forceWalkthrough.end() ||
		(creature->getMaster() && creature->getMaster() != this && canWalkthrough(creature->getMaster())))
		return true;

	const Player* player = creature->getPlayer();
	if (!player)
		return false;

	if ((getGroup()->getId() >= 3 || player->getGroup()->getId() >= 3 || hasCustomFlag(PlayerCustomFlag_GamemasterPrivileges) ||
		player->hasCustomFlag(PlayerCustomFlag_GamemasterPrivileges)) ||
		(player->isGhost() && getGhostAccess() < player->getGhostAccess()) || (isGhost() && getGhostAccess() > player->getGhostAccess()))
		return true;

	const Tile* tile = player->getTile();
	if (!tile || !tile->ground)
		return false;

	const bool canPass = Item::items[tile->ground->getID()].walkStack &&
		(!player->hasCustomFlag(PlayerCustomFlag_GamemasterPrivileges) || player->getAccess() <= getAccess());
	const bool protectedPlayer = isProtected() || player->isProtected() || tile->hasFlag(TILESTATE_PROTECTIONZONE);

	if (!canPass)
		return false;

	if (protectedPlayer)
		return true;

	const bool directCombat =
		getAttackedCreature() == player || player->getAttackedCreature() == this || hasAttacked(player) || player->hasAttacked(this);

	if (directCombat || player->isEnemy(this, true) || isEnemy(player, true))
		return false;

	return true;
}

Depot* Player::getDepot(uint32_t depotId, bool autoCreateDepot)
{
	auto it = depots.find(depotId);
	if (it != depots.end())
		return it->second.first;

	// Create a new depot if allowed
	if (autoCreateDepot)
	{
		Item* locker = Item::CreateItem(ITEM_LOCKER);

		if (Container* container = locker->getContainer())
		{
			if (Depot* depot = container->getDepot())
			{
				Item* depotChest = Item::CreateItem(ITEM_DEPOT);
				if (depotChest)
				{
					if (Container* chest = depotChest->getContainer())
						chest->setCapacity(20);
					container->__internalAddThing(depotChest);
				}

				Item* royalMail = new Mailbox(ITEM_MAILBOX);
				if (royalMail)
				{
					royalMail->setAttribute("inbox", true);
					if (Container* mailContainer = royalMail->getContainer())
						mailContainer->setCapacity(
							static_cast<uint32_t>(std::max<int64_t>(1, g_config.getNumber(ConfigManager::MAILBOX_INBOX_LIMIT))));
					container->__internalAddThing(royalMail);
				}

				internalAddDepot(depot, depotId);
				return depot;
			}
		}

		g_game.freeThing(locker);
		std::clog << "Failure: Creating a new depot with id: " << depotId << ", for player: " << getName() << std::endl;
	}

	return nullptr;
}

Depot* Player::getInbox(bool autoCreateInbox)
{
	Depot* inbox = nullptr;
	Depot* globalDepot = getDepot(1, autoCreateInbox);
	if (globalDepot)
	{
		for (Item* item : globalDepot->getItemList())
		{
			bool isInbox = false;
			if (item->getBooleanAttribute("inbox", isInbox) && isInbox)
				inbox = dynamic_cast<Depot*>(item);
			if (inbox)
				break;
		}

		if (!inbox && autoCreateInbox)
		{
			inbox = new Mailbox(ITEM_MAILBOX);
			inbox->setAttribute("inbox", true);
			globalDepot->__internalAddThing(inbox);
		}
	}

	if (inbox)
	{
		inbox->setInbox(true);
		inbox->setCapacity(static_cast<uint32_t>(std::max<int64_t>(1, g_config.getNumber(ConfigManager::MAILBOX_INBOX_LIMIT))));
		inbox->setMaxDepotLimit(static_cast<uint32_t>(std::max<int64_t>(1, g_config.getNumber(ConfigManager::MAILBOX_INBOX_LIMIT))));
	}

	return inbox;
}

Container* Player::getHouseInbox(bool autoCreateInbox)
{
	Depot* globalDepot = getDepot(1, autoCreateInbox);
	if (!globalDepot)
		return nullptr;

	for (Item* item : globalDepot->getItemList())
	{
		bool houseInbox = false;
		if (item->getID() == ITEM_DEPOT_BOX && item->getBooleanAttribute("houseinbox", houseInbox) && houseInbox)
		{
			Container* box = item->getContainer();
			if (!box)
			{
				std::clog << "[Error - Player::getHouseInbox] Invalid house inbox for player " << getName() << std::endl;
				return nullptr;
			}
			item->setAttribute("depotbox", true);
			box->setCapacity(30);
			return box;
		}
	}

	if (!autoCreateInbox)
		return nullptr;

	if (globalDepot->size() >= 255)
	{
		std::clog << "[Error - Player::getHouseInbox] Locker is full for player " << getName() << std::endl;
		return nullptr;
	}

	Item* item = Item::CreateItem(ITEM_DEPOT_BOX);
	Container* box = item ? item->getContainer() : nullptr;
	if (!box)
	{
		if (item)
			g_game.freeThing(item);
		std::clog << "[Error - Player::getHouseInbox] Cannot create house inbox for player " << getName() << std::endl;
		return nullptr;
	}

	item->setAttribute("name", std::string("house inbox"));
	item->setAttribute("depotbox", true);
	item->setAttribute("houseinbox", true);
	box->setCapacity(30);
	globalDepot->__internalAddThing(item);
	globalDepot->setCapacity(std::max<uint32_t>(3, globalDepot->size()));
	return box;
}

void Player::unifyDepots()
{
	Depot* globalDepot = getDepot(1, true);
	if (!globalDepot)
		return;

	globalDepot->setInbox(false);
	globalDepot->setMaxDepotLimit(group ? group->getDepotLimit(isPremium()) : 1000);

	Container* depotChest = nullptr;
	for (Item* item : globalDepot->getItemList())
	{
		if (item->getID() == ITEM_DEPOT)
		{
			depotChest = item->getContainer();
			break;
		}
	}

	if (!depotChest)
	{
		Item* chest = Item::CreateItem(ITEM_DEPOT);
		if (chest)
		{
			if (Container* chestContainer = chest->getContainer())
				chestContainer->setCapacity(20);
			globalDepot->__internalAddThing(chest);
			depotChest = chest->getContainer();
		}
	}

	bool hasRoyalMail = false;
	for (Item* item : globalDepot->getItemList())
	{
		bool isInbox = false;
		if (item->getBooleanAttribute("inbox", isInbox) && isInbox)
		{
			hasRoyalMail = true;
			break;
		}
	}
	if (!hasRoyalMail)
	{
		if (Item* royalMail = new Mailbox(ITEM_MAILBOX))
		{
			royalMail->setAttribute("inbox", true);
			globalDepot->__internalAddThing(royalMail);
		}
	}
	Container* houseInbox = getHouseInbox(true);
	globalDepot->setCapacity(std::max<uint32_t>(3, std::min<uint32_t>(255, globalDepot->size())));

	int32_t chestIndex = -1;
	int32_t mailIndex = -1;
	Item* chestItem = nullptr;
	Item* mailItem = nullptr;
	for (Item* item : globalDepot->getItemList())
	{
		const int32_t index = globalDepot->__getIndexOfThing(item);
		bool isInbox = false;
		if (item->getID() == ITEM_DEPOT)
		{
			chestIndex = index;
			chestItem = item;
		}
		else if (item->getBooleanAttribute("inbox", isInbox) && isInbox)
		{
			mailIndex = index;
			mailItem = item;
		}
	}
	if (chestIndex >= 0 && mailIndex >= 0 && chestIndex != 0)
	{
		globalDepot->swapItems(0, static_cast<uint32_t>(chestIndex));
		chestIndex = globalDepot->__getIndexOfThing(chestItem);
		mailIndex = globalDepot->__getIndexOfThing(mailItem);
	}
	if (mailIndex >= 0 && mailIndex != 1 && globalDepot->size() > 1)
	{
		globalDepot->swapItems(1, static_cast<uint32_t>(mailIndex));
	}
	if (houseInbox && globalDepot->size() > 2)
	{
		const int32_t houseIndex = globalDepot->__getIndexOfThing(houseInbox);
		if (houseIndex >= 0 && houseIndex != 2)
			globalDepot->swapItems(2, static_cast<uint32_t>(houseIndex));
	}

	if (!depotChest)
		return;

	Container* depotBoxes[21] = {};
	for (uint32_t i = 1; i <= 20; ++i)
	{
		for (Item* item : depotChest->getItemList())
		{
			if (item->getID() != 1738)
				continue;

			bool hasDepotId = false;
			const int32_t depotId = item->getIntegerAttribute("depotid", hasDepotId);
			if (hasDepotId && depotId == static_cast<int32_t>(i))
			{
				item->setAttribute("depotbox", true);
				if (Container* boxContainer = item->getContainer())
				{
					boxContainer->setCapacity(30);
					depotBoxes[i] = boxContainer;
				}
				break;
			}
		}

		if (!depotBoxes[i])
		{
			Item* box = Item::CreateItem(1738);
			if (box)
			{
				if (Container* boxContainer = box->getContainer())
					boxContainer->setCapacity(30);
				box->setAttribute("depotid", static_cast<int32_t>(i));
				box->setAttribute("name", "depot " + std::to_string(i));
				box->setAttribute("depotbox", true);
				depotChest->__internalAddThing(box);
				depotBoxes[i] = box->getContainer();
			}
		}
	}

	for (uint32_t targetIndex = 0; targetIndex < 20; ++targetIndex)
	{
		const uint32_t expectedDepotId = targetIndex + 1;
		int32_t currentIndex = -1;
		for (Item* item : depotChest->getItemList())
		{
			bool hasDepotId = false;
			if (item->getID() == 1738 && item->getIntegerAttribute("depotid", hasDepotId) == static_cast<int32_t>(expectedDepotId) &&
				hasDepotId)
			{
				currentIndex = depotChest->__getIndexOfThing(item);
				break;
			}
		}

		if (currentIndex >= 0 && currentIndex != static_cast<int32_t>(targetIndex))
			depotChest->swapItems(targetIndex, static_cast<uint32_t>(currentIndex));
	}
}

bool Player::addDepot(Depot* depot, uint32_t depotId)
{
	// Prevent duplicate depots
	if (getDepot(depotId, false))
		return false;

	internalAddDepot(depot, depotId);
	return true;
}

void Player::internalAddDepot(Depot* depot, uint32_t depotId)
{
	depots[depotId] = std::make_pair(depot, false);

	if (depotId == INBOX_DEPOT_ID)
	{
		depot->setInbox(true);
		depot->setMaxDepotLimit(static_cast<uint32_t>(std::max<int64_t>(1, g_config.getNumber(ConfigManager::MAILBOX_INBOX_LIMIT))));
	}
	else
	{
		// Set depot limit based on group
		depot->setMaxDepotLimit(group ? group->getDepotLimit(isPremium()) : 1000);
	}
}

void Player::useDepot(uint32_t depotId, bool value)
{
	auto it = depots.find(depotId);
	if (it != depots.end())
		depots[depotId] = std::make_pair(it->second.first, value);
}

void Player::sendCancelMessage(ReturnValue message) const
{
	switch (message)
	{
		case RET_DESTINATIONOUTOFREACH:
			sendCancel("Destination is out of reach.");
			break;

		case RET_NOTMOVABLE:
			sendCancel("You cannot move this object.");
			break;

		case RET_DROPTWOHANDEDITEM:
			sendCancel("Drop the double-handed object first.");
			break;

		case RET_BOTHHANDSNEEDTOBEFREE:
			sendCancel("Both hands need to be free.");
			break;

		case RET_CANNOTBEDRESSED:
			sendCancel("You cannot dress this object there.");
			break;

		case RET_YOURVOCATIONCANNOTUSETHISITEM:
			sendCancel("Your vocation cannot equip this item.");
			break;

		case RET_PUTTHISOBJECTINYOURHAND:
			sendCancel("Put this object in your hand.");
			break;

		case RET_PUTTHISOBJECTINBOTHHANDS:
			sendCancel("Put this object in both hands.");
			break;

		case RET_CANONLYUSEONEWEAPON:
			sendCancel("You may use only one weapon.");
			break;

		case RET_TOOFARAWAY:
			sendCancel("Too far away.");
			break;

		case RET_FIRSTGODOWNSTAIRS:
			sendCancel("First go downstairs.");
			break;

		case RET_FIRSTGOUPSTAIRS:
			sendCancel("First go upstairs.");
			break;

		case RET_NOTENOUGHCAPACITY:
			sendCancel("This object is too heavy for you to carry.");
			break;

		case RET_CONTAINERNOTENOUGHROOM:
			sendCancel("You cannot put more objects in this container.");
			break;

		case RET_WALKTHROUGHDELAY:
			break;

		case RET_NEEDEXCHANGE:
		case RET_NOTENOUGHROOM:
			sendCancel("There is not enough room.");
			break;

		case RET_CANNOTPICKUP:
			sendCancel("You cannot take this object.");
			break;

		case RET_CANNOTTHROW:
			sendCancel("You cannot throw there.");
			break;

		case RET_THEREISNOWAY:
			sendCancel("There is no way.");
			break;

		case RET_THISISIMPOSSIBLE:
			sendCancel("This is impossible.");
			break;

		case RET_PLAYERISPZLOCKED:
			sendCancel("You cannot enter a protection zone after attacking another player.");
			break;

		case RET_PLAYERISNOTINVITED:
			sendCancel("You are not invited.");
			break;

		case RET_HOUSEPROTECTED:
			sendCancel("This house is protected, you cannot move or put or remove items!");
			break;

		case RET_CREATUREDOESNOTEXIST:
			sendCancel("Creature does not exist.");
			break;

		case RET_DEPOTISFULL:
			sendCancel("Your depot is full. Remove surplus items before storing new ones.");
			break;

		case RET_CANNOTUSETHISOBJECT:
			sendCancel("You cannot use this object.");
			break;

		case RET_PLAYERWITHTHISNAMEISNOTONLINE:
			sendCancel("A player with this name is not online.");
			break;

		case RET_NOTREQUIREDLEVELTOUSERUNE:
			sendCancel("You do not have the required magic level to use this rune.");
			break;

		case RET_YOUAREALREADYTRADING:
			sendCancel("You are already trading. Finish this trade first.");
			break;

		case RET_THISPLAYERISALREADYTRADING:
			sendCancel("This person is already trading.");
			break;

		case RET_YOUMAYNOTLOGOUTDURINGAFIGHT:
			sendCancel("You may not logout during or immediately after a fight.");
			break;

		case RET_DIRECTPLAYERSHOOT:
			sendCancel("You are not allowed to shoot directly on players.");
			break;

		case RET_NOTENOUGHLEVEL:
			sendCancel("You do not have enough level.");
			break;

		case RET_NOTENOUGHMAGICLEVEL:
			sendCancel("You do not have enough magic level.");
			break;

		case RET_NOTENOUGHMANA:
			sendCancel("You do not have enough mana.");
			break;

		case RET_NOTENOUGHSOUL:
			sendCancel("You do not have enough soul.");
			break;

		case RET_YOUAREEXHAUSTED:
			sendCancel("You are exhausted.");
			break;

		case RET_CANONLYUSETHISRUNEONCREATURES:
			sendCancel("You can only use this rune on creatures.");
			break;

		case RET_PLAYERISNOTREACHABLE:
			sendCancel("Player is not reachable.");
			break;

		case RET_CREATUREISNOTREACHABLE:
			sendCancel("Creature is not reachable.");
			break;

		case RET_ACTIONNOTPERMITTEDINPROTECTIONZONE:
			sendCancel("This action is not permitted in a protection zone.");
			break;

		case RET_YOUMAYNOTATTACKTHISPLAYER:
			sendCancel("You may not attack this player.");
			break;

		case RET_YOUMAYNOTATTACKTHISCREATURE:
			sendCancel("You may not attack this creature.");
			break;

		case RET_YOUMAYNOTATTACKAPERSONINPROTECTIONZONE:
			sendCancel("You may not attack a person in a protection zone.");
			break;

		case RET_YOUMAYNOTATTACKAPERSONWHILEINPROTECTIONZONE:
			sendCancel("You may not attack a person while you are in a protection zone.");
			break;

		case RET_YOUCANONLYUSEITONCREATURES:
			sendCancel("You can only use it on creatures.");
			break;

		case RET_TURNSECUREMODETOATTACKUNMARKEDPLAYERS:
			sendCancel("Turn secure mode off if you really want to attack unmarked players.");
			break;

		case RET_YOUNEEDPREMIUMACCOUNT:
			sendCancel("You need a premium account.");
			break;

		case RET_YOUNEEDTOLEARNTHISSPELL:
			sendCancel("You need to learn this spell first.");
			break;

		case RET_YOURVOCATIONCANNOTUSETHISSPELL:
			sendCancel("Your vocation cannot use this spell.");
			break;

		case RET_YOUNEEDAWEAPONTOUSETHISSPELL:
			sendCancel("You need to equip a weapon to use this spell.");
			break;

		case RET_PLAYERISPZLOCKEDLEAVEPVPZONE:
			sendCancel("You cannot leave a pvp zone after attacking another player.");
			break;

		case RET_PLAYERISPZLOCKEDENTERPVPZONE:
			sendCancel("You cannot enter a pvp zone after attacking another player.");
			break;

		case RET_ACTIONNOTPERMITTEDINANOPVPZONE:
			sendCancel("This action is not permitted in a safe zone.");
			break;

		case RET_YOUCANNOTLOGOUTHERE:
			sendCancel("You cannot logout here.");
			break;

		case RET_YOUNEEDAMAGICITEMTOCASTSPELL:
			sendCancel("You need a magic item to cast this spell.");
			break;

		case RET_CANNOTCONJUREITEMHERE:
			sendCancel("You cannot conjure items here.");
			break;

		case RET_NAMEISTOOAMBIGUOUS:
			sendCancel("Name is too ambiguous.");
			break;

		case RET_CANONLYUSEONESHIELD:
			sendCancel("You may use only one shield.");
			break;

		case RET_YOUARENOTTHEOWNER:
			sendCancel("You are not the owner.");
			break;

		case RET_YOUMAYNOTCASTAREAONBLACKSKULL:
			sendCancel("You may not cast area spells while you have a black skull.");
			break;

		case RET_TILEISFULL:
			sendCancel("You cannot add more items on this tile.");
			break;

		case RET_NOTENOUGHSKILL:
			sendCancel("You do not have enough skill.");
			break;

		case RET_NOTPOSSIBLE:
			sendCancel("Sorry, not possible.");
			break;

		case RET_YOUMAYNOTATTACKIMMEDIATELYAFTERLOGGINGIN:
			sendCancel("You may not attack immediately after logging in.");
			break;

		case RET_YOUHAVETOWAIT:
			sendCancel("Sorry, you have to wait.");
			break;

		case RET_YOUCANONLYTRADEUPTOX:
		{
			std::ostringstream s;
			s << "You can only trade up to " << g_config.getNumber(ConfigManager::TRADE_LIMIT) << " items at a time.";
			sendCancel(s.str());
		}
		break;

		default:
			break;
	}
}

void Player::sendStats()
{
	if (client)
	{
		client->sendStats();
		lastStatsTrainingTime = getOfflineTrainingTime() / 60 / 1000;
	}
}

Item* Player::getWriteItem(uint32_t& _windowTextId, uint16_t& _maxWriteLen)
{
	_windowTextId = windowTextId;
	_maxWriteLen = maxWriteLen;
	return writeItem;
}

void Player::setWriteItem(Item* item, uint16_t _maxLen /* = 0 */)
{
	windowTextId++;

	if (writeItem)
		writeItem->unRef();

	if (item)
	{
		writeItem = item;
		maxWriteLen = _maxLen;
		writeItem->addRef();
	}
	else
	{
		writeItem = nullptr;
		maxWriteLen = 0;
	}
}

House* Player::getEditHouse(uint32_t& _windowTextId, uint32_t& _listId)
{
	_windowTextId = windowTextId;
	_listId = editListId;
	return editHouse;
}

void Player::setEditHouse(House* house, uint32_t listId /* = 0 */)
{
	windowTextId++;
	editHouse = house;
	editListId = listId;
}

void Player::sendHouseWindow(House* house, uint32_t listId) const
{
	if (!client)
		return;

	std::string text;
	if (house->getAccessList(listId, text))
		client->sendHouseWindow(windowTextId, house, listId, text);
}

void Player::sendCreatureChangeVisible(const Creature* creature, Visible_t visible)
{
	if (!client)
		return;

	const Player* player = creature->getPlayer();

	// Player visibility rules
	if (player == this || (player && (visible < VISIBLE_GHOST_APPEAR || getGhostAccess() >= player->getGhostAccess())) ||
		(!player && canSeeInvisibility()))
	{
		sendCreatureChangeOutfit(creature, creature->getCurrentOutfit());
	}
	else if (visible == VISIBLE_DISAPPEAR || visible == VISIBLE_GHOST_DISAPPEAR)
	{
		sendCreatureDisappear(creature, creature->getTile()->getClientIndexOfThing(this, creature));
	}
	else
	{
		sendCreatureAppear(creature);
	}
}

void Player::sendAddContainerItem(const Container* container, const Item* item)
{
	if (!client)
		return;

	for (const auto& entry : containerVec)
	{
		if (entry.second == container)
			client->sendAddContainerItem(entry.first, item);
	}
}

void Player::sendUpdateContainerItem(const Container* container, uint8_t slot, const Item*, const Item* newItem)
{
	if (!client)
		return;

	for (const auto& entry : containerVec)
	{
		if (entry.second == container)
			client->sendUpdateContainerItem(entry.first, slot, newItem);
	}
}

void Player::sendRemoveContainerItem(const Container* container, uint8_t slot, const Item*)
{
	if (!client)
		return;

	for (const auto& entry : containerVec)
	{
		if (entry.second == container)
			client->sendRemoveContainerItem(entry.first, slot);
	}
}

void Player::sendContainers(ProtocolGame* target)
{
	if (!target)
		return;

	for (const auto& entry : containerVec)
	{
		bool parentIsContainer = dynamic_cast<const Container*>(entry.second->getParent()) != nullptr;
		target->sendContainer(entry.first, entry.second, parentIsContainer);
	}
}

void Player::onUpdateTileItem(
	const Tile* tile, const Position& pos, const Item* oldItem, const ItemType& oldType, const Item* newItem, const ItemType& newType)
{
	Creature::onUpdateTileItem(tile, pos, oldItem, oldType, newItem, newType);

	if (oldItem != newItem)
		onRemoveTileItem(tile, pos, oldType, oldItem);

	if (tradeState != TRADE_TRANSFER && tradeItem && oldItem == tradeItem)
		g_game.internalCloseTrade(this);
}

void Player::onRemoveTileItem(const Tile* tile, const Position& pos, const ItemType& iType, const Item* item)
{
	Creature::onRemoveTileItem(tile, pos, iType, item);

	if (tradeState == TRADE_TRANSFER)
		return;

	checkTradeState(item);

	if (tradeItem)
	{
		const Container* container = item->getContainer();
		if (container && container->isHoldingItem(tradeItem))
			g_game.internalCloseTrade(this);
	}
}

bool Player::hasLoginProtection() const
{
	return hasCondition(CONDITION_LOGINPROTECTION);
}

void Player::applyLoginProtection()
{
	removeCondition(CONDITION_LOGINPROTECTION);
	const int64_t seconds = g_config.getNumber(ConfigManager::LOGIN_PROTECTION_TIME);
	if (seconds <= 0 || hasCustomFlag(PlayerCustomFlag_IgnoreLoginDelay))
		return;

	const int32_t duration = static_cast<int32_t>(std::min<int64_t>(seconds, std::numeric_limits<int32_t>::max() / 1000) * 1000);
	addCondition(Condition::createCondition(CONDITIONID_DEFAULT, CONDITION_LOGINPROTECTION, duration));
}

void Player::cancelLoginProtection()
{
	removeCondition(CONDITION_LOGINPROTECTION);
	if (hasClient() && xlogProtectionActive)
	{
		xlogMonsterProtectionUntil = 0;
		xlogProtectionActive = false;
		refreshXLogMonsters();
	}
}

void Player::onCreatureAppear(const Creature* creature)
{
	Creature::onCreatureAppear(creature);

	if (creature != this)
		return;

	bool invalidHandEquipment = false;
	// Start decay and equip events
	for (int32_t slot = SLOT_FIRST; slot < SLOT_LAST; ++slot)
	{
		Item* item = getInventoryItem(static_cast<slots_t>(slot));
		if (!item)
			continue;

		item->__startDecaying();
		if ((slot == SLOT_LEFT || slot == SLOT_RIGHT) && !g_config.getBool(ConfigManager::CLASSIC_EQUIPMENT_SLOTS) &&
			!isValidModernHandItem(static_cast<slots_t>(slot), item))
		{
			inactiveModernHands[slot] = true;
			invalidHandEquipment = true;
			continue;
		}

		g_equipment->onPlayerEquip(this, item, static_cast<slots_t>(slot), false);
	}

	if (invalidHandEquipment)
		sendTextMessage(MSG_STATUS_DEFAULT, "Some hand equipment is inactive under modern slot rules. Move it to your backpack.");

	updateWeapon();

	// Wake up from bed
	if (BedItem* bed = Beds::getInstance()->getBedBySleeper(guid))
		bed->wakeUp();

	// Outfit attributes
	Outfit outfit;
	if (Outfits::getInstance()->getOutfit(defaultOutfit.lookType, outfit))
		outfitAttributes = Outfits::getInstance()->addAttributes(getID(), outfit.outfitId, sex, defaultOutfit.lookAddons);
	outfitAttributesInitialized = true;

	// Stamina restoration
	if (lastLogout && stamina < STAMINA_MAX)
	{
		int64_t ticks = static_cast<int64_t>(time(nullptr)) - lastLogout - 600;

		if (ticks > 0)
		{
			ticks = static_cast<int64_t>((ticks * 1000) / g_config.getDouble(ConfigManager::RATE_STAMINA_GAIN));

			int64_t premium = g_config.getNumber(ConfigManager::STAMINA_LIMIT_TOP) * STAMINA_MULTIPLIER;
			int64_t period = ticks;

			if (static_cast<int64_t>(stamina) <= premium)
			{
				period += stamina;

				if (period > premium)
					period -= premium;
				else
					period = 0;

				useStamina(ticks - period);
			}

			if (period > 0)
			{
				ticks = static_cast<int64_t>((g_config.getDouble(ConfigManager::RATE_STAMINA_GAIN) * period) /
					g_config.getDouble(ConfigManager::RATE_STAMINA_THRESHOLD));

				if (stamina + ticks > STAMINA_MAX)
					ticks = STAMINA_MAX - stamina;

				useStamina(ticks);
			}

			sendStats();
		}
	}

	// Offline training time
	int32_t offlineTime = getLastLogout() ? std::min(static_cast<int32_t>(time(nullptr) - getLastLogout()), 86400 * 21) : 0;

	if (offlineTrainingSkill != SKILL_NONE)
	{
		int32_t trainingTime = std::max(0, std::min(offlineTime, std::min(43200, getOfflineTrainingTime() / 1000)));

		if (offlineTime >= 600)
		{
			removeOfflineTrainingTime(trainingTime * 1000);

			int32_t remainder = offlineTime - trainingTime;
			if (remainder > 0)
				addOfflineTrainingTime(remainder * 1000);

			if (trainingTime >= 60)
			{
				std::ostringstream ss;
				ss << "During your absence you trained for ";

				int32_t hours = trainingTime / 3600;
				if (hours > 1)
					ss << hours << " hours";
				else if (hours == 1)
					ss << "1 hour";

				int32_t minutes = (trainingTime % 3600) / 60;
				if (minutes != 0)
				{
					if (hours != 0)
						ss << " and ";

					ss << (minutes > 1 ? std::to_string(minutes) + " minutes" : "1 minute");
				}

				ss << ".";
				sendTextMessage(MSG_EVENT_ADVANCE, ss.str());

				Vocation* voc = getVocation();

				// Promotion check
				if (!isPromoted(promotionLevel + 1))
				{
					int32_t vocId = Vocations::getInstance()->getPromotedVocation(voc->getId());
					if (vocId > 0)
					{
						if (Vocation* tmp = Vocations::getInstance()->getVocation(vocId))
							voc = tmp;
					}
				}

				// Skill training
				if (offlineTrainingSkill == SKILL_CLUB || offlineTrainingSkill == SKILL_SWORD || offlineTrainingSkill == SKILL_AXE)
				{
					float modifier = voc->getAttackSpeed() / 1000.f;
					addOfflineTrainingTries(static_cast<skills_t>(offlineTrainingSkill), (trainingTime / modifier) / 2);
				}
				else if (offlineTrainingSkill == SKILL_DIST)
				{
					float modifier = voc->getAttackSpeed() / 1000.f;
					addOfflineTrainingTries(SKILL_DIST, (trainingTime / modifier) / 4);
				}
				else if (offlineTrainingSkill == SKILL__MAGLEVEL)
				{
					int32_t gainTicks = voc->getGainTicks(GAIN_MANA) << 1;
					if (!gainTicks)
						gainTicks = 1;

					addOfflineTrainingTries(SKILL__MAGLEVEL,
						static_cast<int32_t>(
							trainingTime * (static_cast<float>(voc->getGainAmount(GAIN_MANA)) / static_cast<float>(gainTicks))));
				}

				if (addOfflineTrainingTries(SKILL_SHIELD, trainingTime / 4))
					sendSkills();
			}

			sendStats();
		}
		else
		{
			sendTextMessage(MSG_EVENT_ADVANCE, "You must be logged out for more than 10 minutes to start offline training.");
		}

		offlineTrainingSkill = SKILL_NONE;
	}
	else
	{
		uint16_t oldMinutes = getOfflineTrainingTime() / 60 / 1000;
		addOfflineTrainingTime(offlineTime * 1000);
		uint16_t newMinutes = getOfflineTrainingTime() / 60 / 1000;

		if (oldMinutes != newMinutes)
			sendStats();
	}

	// Record check
	g_game.checkPlayersRecord(this);

	// Update online status for ghost protection
	IOLoginData::getInstance()->updateOnlineStatus(guid, true);

	for (auto& entry : autoList)
	{
		if (entry.second->canSeeCreature(this))
			entry.second->notifyLogIn(this);
	}

	if (g_config.getBool(ConfigManager::DISPLAY_LOGGING))
		std::clog << name << " has logged in." << std::endl;
}

void Player::onTargetDisappear(bool isLogout)
{
	sendCancelTarget();
	if (!isLogout)
		sendTextMessage(MSG_STATUS_SMALL, "Target lost.");
}

void Player::onFollowCreatureDisappear(bool isLogout)
{
	sendCancelTarget();
	if (!isLogout)
		sendTextMessage(MSG_STATUS_SMALL, "Target lost.");
}

void Player::onChangeZone(ZoneType_t zone)
{
	if (zone == ZONE_PROTECTION && !hasFlag(PlayerFlag_IgnoreProtectionZone))
	{
		// Fix party system not used in PZ
		if (isPartner(this))
		{
			party->updateExperienceMult();
			party->canUseSharedExperience(this);
		}

		if (attackedCreature)
		{
			setAttackedCreature(nullptr);
			onTargetDisappear(false);
		}
	}
	else
	{
		// Fix party system, reactivates outside PZ
		if (isPartner(this))
		{
			party->updateExperienceMult();
			party->canUseSharedExperience(this);
		}
	}

	g_game.updateCreatureWalkthrough(this);
	sendIcons();
}

void Player::onTargetChangeZone(ZoneType_t zone)
{
	if (zone == ZONE_PROTECTION)
	{
		if (!hasFlag(PlayerFlag_IgnoreProtectionZone))
		{
			setAttackedCreature(nullptr);
			onTargetDisappear(false);
		}
	}
	else if (zone == ZONE_OPTIONAL)
	{
		if (attackedCreature->getPlayer() && !hasFlag(PlayerFlag_IgnoreProtectionZone))
		{
			setAttackedCreature(nullptr);
			onTargetDisappear(false);
		}
	}
	else if (zone == ZONE_OPEN)
	{
		if (g_game.getWorldType(this, attackedCreature->getPlayer()) == WORLDTYPE_OPTIONAL && attackedCreature->getPlayer() &&
			!attackedCreature->getPlayer()->isEnemy(this, true))
		{
			// attackedCreature can leave a pvp zone if not pzlocked
			setAttackedCreature(nullptr);
			onTargetDisappear(false);
		}
	}
}

void Player::onCreatureDisappear(const Creature* creature, bool isLogout)
{
	Creature::onCreatureDisappear(creature, isLogout);

	if (creature != this)
		return;

	client->clear(true);
	lastLogout = time(nullptr);

	if (isLogout)
		loginPosition = getPosition();

	// De-equip items
	for (int32_t slot = SLOT_FIRST; slot < SLOT_LAST; ++slot)
	{
		Item* item = getInventoryItem(static_cast<slots_t>(slot));
		if (!item)
			continue;

		if (isInactiveModernHandItem(static_cast<slots_t>(slot), item))
			continue;

		g_equipment->onPlayerDeEquip(this, item, static_cast<slots_t>(slot), false);
	}

	if (eventWalk)
		setFollowCreature(nullptr);

	closeShopWindow();

	if (tradePartner)
		g_game.internalCloseTrade(this);

	clearPartyInvitations();

	if (party)
		party->leave(this);

	g_game.cancelRuleViolation(this);

	if (hasFlag(PlayerFlag_CanAnswerRuleViolations))
	{
		PlayerVector closeReportList;

		for (const auto& entry : g_game.getRuleViolations())
		{
			if (entry.second->gamemaster == this)
				closeReportList.push_back(entry.second->reporter);
		}

		for (auto reporter : closeReportList)
			g_game.closeRuleViolation(reporter);
	}

	g_chat.removeUserFromChannels(this);

	if (!isGhost())
		IOLoginData::getInstance()->updateOnlineStatus(guid, false);

	if (g_config.getBool(ConfigManager::DISPLAY_LOGGING))
		std::clog << getName() << " has logged out." << std::endl;

	// Save player (retry up to 3 times)
	bool saved = false;
	for (uint32_t tries = 0; !saved && tries < 3; ++tries)
	{
		if (IOLoginData::getInstance()->savePlayer(this))
			saved = true;
	}

	if (!saved)
	{
		std::clog << "Player " << getName() << " couldn't be saved." << std::endl;
		g_game.recordGlobalSaveLogoutFailure();
		if (xlogSessionId)
		{
			IOLoginData::getInstance()->endXLogSession(xlogSessionId, true);
			xlogSessionId = 0;
		}
	}
	else if (xlogSessionId)
	{
		if (IOLoginData::getInstance()->endXLogSession(xlogSessionId, xlogUnexpected))
			xlogSessionId = 0;
		else
			std::clog << "Could not close X-Log session for " << getName() << "." << std::endl;
	}
}

void Player::openShopWindow(Npc* shopNpc)
{
	sendShop(shopNpc);
	sendGoods();
}

void Player::closeShopWindow(bool send /* = true */)
{
	int32_t onBuy = -1, onSell = -1;

	if (Npc* shopNpc = getShopOwner(onBuy, onSell))
		shopNpc->onPlayerEndTrade(this, onBuy, onSell);

	if (shopOwner)
	{
		shopOwner = nullptr;
		if (send)
			sendCloseShop();
	}

	purchaseCallback = saleCallback = -1;
	shopOffer.clear();
}

bool Player::canShopItem(uint16_t itemId, uint8_t subType, ShopEvent_t event)
{
	for (auto& offer : shopOffer)
	{
		if (offer.itemId != itemId || ((event != SHOPEVENT_BUY || offer.buyPrice < 0) && (event != SHOPEVENT_SELL || offer.sellPrice < 0)))
		{
			continue;
		}

		if (event == SHOPEVENT_SELL)
			return true;

		const ItemType& it = Item::items[itemId];

		if (it.isFluidContainer() || it.isSplash())
		{
			if (offer.subType == subType)
				return true;
		}
		else
		{
			return true;
		}
	}

	return false;
}

void Player::onWalk(Direction& dir)
{
	Creature::onWalk(dir);

	setNextActionTask(nullptr);
	setNextAction(OTSYS_TIME() + getStepDuration(dir));
}

void Player::onCreatureMove(
	const Creature* creature, const Tile* newTile, const Position& newPos, const Tile* oldTile, const Position& oldPos, bool teleport)
{
	Creature::onCreatureMove(creature, newTile, newPos, oldTile, oldPos, teleport);

	if (creature != this)
		return;

	if (party)
		party->updateSharedExperience();

	// Close trade if out of range
	if (tradeState != TRADE_TRANSFER &&
		((tradeItem && !Position::areInRange<1, 1, 0>(tradeItem->getPosition(), getPosition())) ||
			(tradePartner && !Position::areInRange<2, 2, 0>(tradePartner->getPosition(), getPosition()))))
	{
		g_game.internalCloseTrade(this);
	}

	// Stairhop protection
	if ((teleport || oldPos.z != newPos.z) && !hasCustomFlag(PlayerCustomFlag_CanStairhop))
	{
		int32_t ticks = g_config.getNumber(ConfigManager::STAIRHOP_DELAY);

		if (ticks > 0)
		{
			addExhaust(ticks, EXHAUST_MELEE);

			if (Condition* condition = Condition::createCondition(CONDITIONID_DEFAULT, CONDITION_PACIFIED, ticks))
				addCondition(condition);
		}
	}

	// Unset house editing if leaving house tile
	if (editHouse && !newTile->hasFlag(TILESTATE_HOUSE))
		editHouse = nullptr;

	// Update walkthrough when walkStack changes
	if (getZone() == ZONE_PROTECTION && newTile->ground && oldTile->ground &&
		Item::items[newTile->ground->getID()].walkStack != Item::items[oldTile->ground->getID()].walkStack)
	{
		g_game.updateCreatureWalkthrough(this);
	}
}

void Player::onAddContainerItem(const Container* container, const Item* item)
{
	checkTradeState(item);

	if (backpack.first && (const_cast<Container*>(container) != backpack.first || backpack.first->full()))
	{
		backpack.first = nullptr;
	}
}

void Player::onUpdateContainerItem(
	const Container* container, uint8_t, const Item* oldItem, const ItemType&, const Item* newItem, const ItemType&)
{
	if (tradeState == TRADE_TRANSFER)
		return;

	checkTradeState(oldItem);

	if (oldItem != newItem && tradeItem)
	{
		if (tradeItem->getParent() != container && container->isHoldingItem(tradeItem))
			g_game.internalCloseTrade(this);
	}

	if (tradeState != TRADE_TRANSFER)
		checkTradeState(oldItem);
}

void Player::onRemoveContainerItem(const Container* container, uint8_t, const Item* item)
{
	backpack.first = nullptr;

	if (tradeState == TRADE_TRANSFER)
		return;

	checkTradeState(item);

	if (tradeItem)
	{
		if (tradeItem->getParent() != container && container->isHoldingItem(tradeItem))
			g_game.internalCloseTrade(this);
	}
}

void Player::onCloseContainer(const Container* container)
{
	if (!client)
		return;

	for (const auto& entry : containerVec)
	{
		if (entry.second == container)
			client->sendCloseContainer(entry.first);
	}
}

void Player::onSendContainer(const Container* container)
{
	if (!client)
		return;

	bool hasParent = dynamic_cast<const Container*>(container->getParent()) != nullptr;

	for (const auto& entry : containerVec)
	{
		if (entry.second == container)
			client->sendContainer(entry.first, container, hasParent);
	}
}

void Player::onUpdateInventoryItem(slots_t, Item* oldItem, const ItemType&, Item* newItem, const ItemType&)
{
	if (tradeState == TRADE_TRANSFER)
		return;

	checkTradeState(oldItem);

	if (oldItem != newItem && tradeItem)
	{
		const Container* container = oldItem->getContainer();
		if (container && container->isHoldingItem(tradeItem))
			g_game.internalCloseTrade(this);
	}

	if (tradeState != TRADE_TRANSFER)
		checkTradeState(oldItem);
}

void Player::onRemoveInventoryItem(slots_t, Item* item)
{
	backpack.first = nullptr;

	if (tradeState == TRADE_TRANSFER)
		return;

	checkTradeState(item);

	if (tradeItem)
	{
		const Container* container = item->getContainer();
		if (container && container->isHoldingItem(tradeItem))
			g_game.internalCloseTrade(this);
	}
}

void Player::checkTradeState(const Item* item)
{
	if (!tradeItem || tradeState == TRADE_TRANSFER)
		return;

	if (tradeItem != item)
	{
		const Container* container = dynamic_cast<const Container*>(item->getParent());

		while (container != nullptr)
		{
			if (container == tradeItem)
			{
				g_game.internalCloseTrade(this);
				break;
			}

			container = dynamic_cast<const Container*>(container->getParent());
		}
	}
	else
	{
		g_game.internalCloseTrade(this);
	}
}

void Player::setNextWalkActionTask(SchedulerTask* task)
{
	if (walkTaskEvent)
	{
		g_scheduler.stopEvent(walkTaskEvent);
		walkTaskEvent = 0;
	}

	delete walkTask;
	walkTask = task;

	setIdleTime(0);
}

void Player::setNextWalkTask(SchedulerTask* task)
{
	if (nextStepEvent)
	{
		g_scheduler.stopEvent(nextStepEvent);
		nextStepEvent = 0;
	}

	if (task)
	{
		nextStepEvent = g_scheduler.addEvent(task);
		setIdleTime(0);
	}
}

void Player::setNextActionTask(SchedulerTask* task)
{
	if (actionTaskEvent)
	{
		g_scheduler.stopEvent(actionTaskEvent);
		actionTaskEvent = 0;
	}

	if (task)
	{
		actionTaskEvent = g_scheduler.addEvent(task);
		setIdleTime(0);
	}
}

uint32_t Player::getNextActionTime(bool scheduler /* = true */) const
{
	if (!scheduler)
		return static_cast<uint32_t>(std::max<int64_t>(0, nextAction - OTSYS_TIME()));

	return static_cast<uint32_t>(std::max<int64_t>(SCHEDULER_MINTICKS, nextAction - OTSYS_TIME()));
}

void Player::onThink(uint32_t interval)
{
	Creature::onThink(interval);
	if (isRemoved())
		return;

	int64_t timeNow = OTSYS_TIME();
	if (xlogProtectionActive && timeNow >= xlogMonsterProtectionUntil)
	{
		xlogProtectionActive = false;
		refreshXLogMonsters();
	}
	if (xlogDisconnectTime && !hasClient() && !isConnecting)
	{
		uint32_t baseId = vocationId;
		for (uint32_t depth = 0; depth < 16; ++depth)
		{
			Vocation* current = Vocations::getInstance()->getVocation(baseId);
			if (!current || current->getFromVocation() == baseId)
				break;

			baseId = current->getFromVocation();
		}

		const ConfigManager::number_config_t setting =
			baseId == 4 ? ConfigManager::XLOG_LOGOUT_KNIGHT
				: (baseId == 3 ? ConfigManager::XLOG_LOGOUT_PALADIN : ConfigManager::XLOG_LOGOUT_DEFAULT);
		const int64_t delay = std::max<int64_t>(0, g_config.getNumber(setting));
		if (!pzLocked && timeNow >= xlogPvPUntil && timeNow - xlogDisconnectTime >= delay)
		{
			kick(true, true);
			return;
		}
	}

	// Ping every 5 seconds
	if (timeNow - lastPing >= 5000)
	{
		lastPing = timeNow;

		if (hasClient())
			client->sendPing();
		else if (g_config.getBool(ConfigManager::STOP_ATTACK_AT_EXIT))
			setAttackedCreature(nullptr);
	}

	if (hasClient() && !isConnecting && (timeNow - lastPong) >= 60000)
		client->disconnect();

	// Message buffer timing
	messageTicks += interval;
	if (messageTicks >= 1500)
	{
		messageTicks = 0;
		addMessageBuffer();
	}

	// Mail fade
	if (lastMail && lastMail < (uint64_t)(OTSYS_TIME() + g_config.getNumber(ConfigManager::MAIL_ATTEMPTS_FADE)))
		mailAttempts = lastMail = 0;

	// Offline training time
	addOfflineTrainingTime(interval);

	if (lastStatsTrainingTime != getOfflineTrainingTime() / 60 / 1000)
		sendStats();
}

bool Player::isMuted(uint16_t channelId, MessageClasses type, int32_t& time)
{
	time = 0;

	if (hasFlag(PlayerFlag_CannotBeMuted))
		return false;

	int32_t muteTicks = 0;

	for (auto& condition : conditions)
	{
		if (condition->getType() == CONDITION_MUTED && condition->getSubId() == 0)
		{
			if (condition->getTicks() == -1)
			{
				time = -1;
				break;
			}

			if (condition->getTicks() > muteTicks)
				muteTicks = condition->getTicks();
		}
	}

	if (muteTicks)
		time = muteTicks / 1000;

	return type != MSG_NPC_TO && (type != MSG_CHANNEL || (channelId != CHANNEL_GUILD && !g_chat.isPrivateChannel(channelId)));
}

void Player::addMessageBuffer()
{
	if (!hasFlag(PlayerFlag_CannotBeMuted) && g_config.getNumber(ConfigManager::MAX_MESSAGEBUFFER) && messageBuffer)
	{
		messageBuffer--;
	}
}

void Player::removeMessageBuffer()
{
	if (hasFlag(PlayerFlag_CannotBeMuted))
		return;

	int32_t maxBuffer = g_config.getNumber(ConfigManager::MAX_MESSAGEBUFFER);

	if (!maxBuffer || messageBuffer > maxBuffer + 1 || ++messageBuffer <= maxBuffer)
		return;

	uint32_t muteCount = 1;

	auto it = muteCountMap.find(guid);
	if (it != muteCountMap.end())
		muteCount = it->second;

	uint32_t muteTime = 5 * muteCount * muteCount;

	muteCountMap[guid] = muteCount + 1;

	if (Condition* condition = Condition::createCondition(CONDITIONID_DEFAULT, CONDITION_MUTED, muteTime * 1000))
		addCondition(condition);

	char buffer[50];
	sprintf(buffer, "You are muted for %d seconds.", muteTime);
	sendTextMessage(MSG_STATUS_SMALL, buffer);
}

double Player::getFreeCapacity() const
{
	if (hasFlag(PlayerFlag_HasInfiniteCapacity) || !g_config.getBool(ConfigManager::USE_CAPACITY))
	{
		return 10000.0;
	}

	return std::max(0.0, capacity - inventoryWeight);
}

void Player::drainHealth(Creature* attacker, CombatType_t combatType, int32_t damage)
{
	if (attacker && (attacker->getPlayer() || attacker->getPlayerMaster()))
		recordXLogPvP();

	Creature::drainHealth(attacker, combatType, damage);
	sendStats();
}

void Player::drainMana(Creature* attacker, CombatType_t combatType, int32_t damage)
{
	if (attacker && (attacker->getPlayer() || attacker->getPlayerMaster()))
		recordXLogPvP();

	Creature::drainMana(attacker, combatType, damage);
	sendStats();
}

bool Player::addManaSpent(uint64_t amount, bool useMultiplier /* = true */, bool advanceZeroCost /* = false */)
{
	if (!amount && !advanceZeroCost)
		return true;
	if (!vocation)
		return false;

	uint64_t currReqMana, nextReqMana;
	if (magLevel == std::numeric_limits<uint32_t>::max() ||
		!vocation->tryGetReqMana(magLevel, currReqMana) ||
		!vocation->tryGetReqMana(magLevel + 1, nextReqMana))
		return false;

	// Max magic level reached
	if (magLevel > 0 && currReqMana > nextReqMana)
		return false;
	const bool singleZeroCost = advanceZeroCost && amount == 0;
	if (singleZeroCost && (manaSpent != nextReqMana || (nextReqMana == 0 && magLevel != 0)))
		return false;

	if (useMultiplier && amount)
	{
		const double adjusted = static_cast<double>(amount) * rates[SKILL__MAGLEVEL] * g_config.getDouble(ConfigManager::RATE_MAGIC);
		if (!std::isfinite(adjusted) || adjusted < 0 || adjusted >= std::ldexp(1.0, 64))
			return false;
		amount = static_cast<uint64_t>(adjusted);
	}

	std::ostringstream s;
	bool success = true;

	while (true)
	{
		if (manaSpent > nextReqMana)
		{
			success = false;
			amount = 0;
			break;
		}
		if (amount < nextReqMana - manaSpent)
			break;
		if (nextReqMana == 0 && magLevel > 0)
		{
			success = amount == 0;
			amount = 0;
			break;
		}
		amount -= nextReqMana - manaSpent;
		manaSpent = 0;

		s.str("");
		s << "You advanced to magic level " << ++magLevel << ".";
		sendTextMessage(MSG_EVENT_ADVANCE, s.str());

		CreatureEventList advanceEvents = getCreatureEvents(CREATURE_EVENT_ADVANCE);

		for (auto& event : advanceEvents)
			event->executeAdvance(this, SKILL__MAGLEVEL, magLevel - 1, magLevel);

		currReqMana = nextReqMana;
		if (!vocation || magLevel == std::numeric_limits<uint32_t>::max() ||
			!vocation->tryGetReqMana(magLevel + 1, nextReqMana))
		{
			success = false;
			amount = 0;
			nextReqMana = 0;
			break;
		}

		if (currReqMana > nextReqMana)
		{
			success = amount == 0;
			amount = 0;
			break;
		}
		if (singleZeroCost)
			break;
	}

	if (amount)
		manaSpent += amount;

	uint16_t newPercent = Player::getPercentLevel(manaSpent, nextReqMana);

	if (magLevelPercent != newPercent)
	{
		magLevelPercent = newPercent;
		sendStats();
	}
	else if (!s.str().empty())
	{
		sendStats();
	}
	return success;
}

bool Player::canApplyLevelChange(uint32_t targetLevel) const
{
	if (!vocation || level == 0 || targetLevel == 0 || !std::isfinite(capacity))
		return false;
	if (targetLevel != level && !hasFlag(PlayerFlag_SetMaxSpeed) &&
		static_cast<uint64_t>(vocation->getBaseSpeed()) + 2ULL * (targetLevel - 1) > std::numeric_limits<uint32_t>::max())
		return false;

	int64_t checkedHealth = health, checkedHealthMax = healthMax;
	int64_t checkedMana = mana, checkedManaMax = manaMax;
	double checkedCapacity = capacity;
	const bool increasing = targetLevel > level;
	const bool rookSystem = vocation->getId() > 0 && g_config.getBool(ConfigManager::ROOK_SYSTEM);
	const uint32_t rookLevel = rookSystem ? static_cast<uint32_t>(g_config.getNumber(ConfigManager::ROOK_TOLEVEL)) : 0;
	for (uint32_t next = level; next != targetLevel;)
	{
		if (increasing)
			++next;
		else
			--next;
		Vocation* voc = vocation;
		if (rookSystem && (increasing ? next <= rookLevel : next < rookLevel))
		{
			if (Vocation* rookie = Vocations::getInstance()->getVocation(0))
				voc = rookie;
		}
		const uint32_t healthGain = voc->getGain(GAIN_HEALTH);
		const uint32_t manaGain = voc->getGain(GAIN_MANA);
		if (increasing)
		{
			checkedHealth += healthGain;
			checkedHealthMax += healthGain;
			checkedMana += manaGain;
			checkedManaMax += manaGain;
			checkedCapacity += voc->getGainCap();
		}
		else
		{
			if (healthGain > static_cast<uint32_t>(std::numeric_limits<int32_t>::max()) ||
				manaGain > static_cast<uint32_t>(std::numeric_limits<int32_t>::max()))
				return false;
			checkedHealthMax -= healthGain;
			checkedManaMax -= manaGain;
			checkedCapacity = std::max<double>(0.0, checkedCapacity - static_cast<double>(voc->getGainCap()));
		}
		const int64_t minimum = std::numeric_limits<int32_t>::min();
		const int64_t maximum = std::numeric_limits<int32_t>::max();
		if (checkedHealth < minimum || checkedHealth > maximum || checkedHealthMax < minimum || checkedHealthMax > maximum ||
			checkedMana < minimum || checkedMana > maximum || checkedManaMax < minimum || checkedManaMax > maximum ||
			!std::isfinite(checkedCapacity))
			return false;
		if (!increasing)
		{
			checkedHealthMax = std::max<int64_t>(0, checkedHealthMax);
			checkedManaMax = std::max<int64_t>(0, checkedManaMax);
		}
	}
	return true;
}

void Player::addExperience(uint64_t exp)
{
	bool attackable = isProtected();
	uint32_t prevLevel = level;

	uint64_t nextLevelExp = Player::getExpForLevel(level + 1);

	// Max level reached
	if (Player::getExpForLevel(level) > nextLevelExp)
	{
		levelPercent = 0;
		sendStats();
		return;
	}

	experience += exp;

	while (experience >= nextLevelExp)
	{
		++level;

		Vocation* voc = vocation;

		// Rook system
		if (voc->getId() > 0 && g_config.getBool(ConfigManager::ROOK_SYSTEM) &&
			level <= static_cast<uint32_t>(g_config.getNumber(ConfigManager::ROOK_TOLEVEL)))
		{
			if (Vocation* tmp = Vocations::getInstance()->getVocation(0))
				voc = tmp;
		}

		healthMax += voc->getGain(GAIN_HEALTH);
		health += voc->getGain(GAIN_HEALTH);

		manaMax += voc->getGain(GAIN_MANA);
		mana += voc->getGain(GAIN_MANA);

		capacity += voc->getGainCap();

		nextLevelExp = Player::getExpForLevel(level + 1);

		if (Player::getExpForLevel(level) > nextLevelExp)
			break;
	}

	if (prevLevel != level)
	{
		updateBaseSpeed();
		g_game.changeSpeed(this, 0);

		if (party)
			party->updateSharedExperience();

		CreatureEventList advanceEvents = getCreatureEvents(CREATURE_EVENT_ADVANCE);

		for (auto& event : advanceEvents)
			event->executeAdvance(this, SKILL__LEVEL, prevLevel, level);

		std::ostringstream s;
		s << "You advanced from Level " << prevLevel << " to Level " << level << ".";
		sendTextMessage(MSG_EVENT_ADVANCE, s.str());

		if (isProtected() != attackable)
			g_game.updateCreatureWalkthrough(this);
	}

	uint64_t currLevelExp = Player::getExpForLevel(level);
	nextLevelExp = Player::getExpForLevel(level + 1);

	levelPercent = 0;

	if (nextLevelExp > currLevelExp)
		levelPercent = Player::getPercentLevel(experience - currLevelExp, nextLevelExp - currLevelExp);

	sendStats();
}

void Player::removeExperience(uint64_t exp, bool updateStats /* = true */)
{
	uint32_t prevLevel = level;
	bool attackable = isProtected();

	// Prevent underflow
	experience -= std::min(exp, experience);

	// Level down loop
	while (level > 1 && experience < Player::getExpForLevel(level))
	{
		--level;

		Vocation* voc = vocation;

		// Rook system handling
		if (voc->getId() > 0 && g_config.getBool(ConfigManager::ROOK_SYSTEM) &&
			level < static_cast<uint32_t>(g_config.getNumber(ConfigManager::ROOK_TOLEVEL)))
		{
			if (Vocation* tmp = Vocations::getInstance()->getVocation(0))
				voc = tmp;
		}

		healthMax = std::max<int32_t>(0, healthMax - static_cast<int32_t>(voc->getGain(GAIN_HEALTH)));
		manaMax = std::max<int32_t>(0, manaMax - static_cast<int32_t>(voc->getGain(GAIN_MANA)));
		capacity = std::max<double>(0.0, capacity - static_cast<double>(voc->getGainCap()));
	}

	// Level changed
	if (prevLevel != level)
	{
		if (updateStats)
		{
			updateBaseSpeed();
			g_game.changeSpeed(this, 0);
			g_game.addCreatureHealth(this);
		}

		// Trigger level downgrade events
		CreatureEventList advanceEvents = getCreatureEvents(CREATURE_EVENT_ADVANCE);
		for (auto& event : advanceEvents)
			event->executeAdvance(this, SKILL__LEVEL, prevLevel, level);

		std::ostringstream s;
		s << "You were downgraded from Level " << prevLevel << " to Level " << level << ".";
		sendTextMessage(MSG_EVENT_ADVANCE, s.str());

		if (!isProtected() != attackable)
			g_game.updateCreatureWalkthrough(this);
	}

	uint64_t currLevelExp = Player::getExpForLevel(level);
	uint64_t nextLevelExp = Player::getExpForLevel(level + 1);

	if (nextLevelExp > currLevelExp)
		levelPercent = Player::getPercentLevel(experience - currLevelExp, nextLevelExp - currLevelExp);
	else
		levelPercent = 0;

	if (updateStats)
		sendStats();
}

uint16_t Player::getPercentLevel(uint64_t currentCount, uint64_t nextLevelCount)
{
	if (nextLevelCount == 0)
		return 0;
	if (currentCount >= nextLevelCount)
		return 100;
	if (currentCount <= std::numeric_limits<uint64_t>::max() / 100)
		return static_cast<uint16_t>(currentCount * 100 / nextLevelCount);

	// Compare against percentage thresholds without multiplying the counter by 100.
	uint16_t low = 0, high = 100;
	while (low + 1 < high)
	{
		const uint16_t middle = (low + high) / 2;
		const uint64_t threshold = (nextLevelCount / 100) * middle +
			((nextLevelCount % 100) * middle + 99) / 100;
		if (currentCount >= threshold)
			low = middle;
		else
			high = middle;
	}
	return low;
}

void Player::onBlockHit(BlockType_t)
{
	if (shieldBlockCount > 0)
	{
		--shieldBlockCount;

		if (hasShield())
			addSkillAdvance(SKILL_SHIELD, 1);
	}
}

void Player::onTargetBlockHit(Creature* target, BlockType_t blockType)
{
	Creature::onTargetBlockHit(target, blockType);
	lastAttackBlockType = blockType;

	switch (blockType)
	{
		case BLOCK_NONE:
		{
			bloodHitCount = shieldBlockCount = 30;
			addAttackSkillPoint = true;
			break;
		}

		case BLOCK_DEFENSE:
		case BLOCK_ARMOR:
		{
			// Draw blood every 30 hits
			if (bloodHitCount > 0)
			{
				addAttackSkillPoint = true;
				--bloodHitCount;
			}
			else
			{
				addAttackSkillPoint = false;
			}
			break;
		}

		default:
		{
			addAttackSkillPoint = false;
			break;
		}
	}
}

bool Player::hasShield() const
{
	Item* item = g_config.getBool(ConfigManager::CLASSIC_EQUIPMENT_SLOTS) ? getInventoryItem(SLOT_LEFT) : nullptr;
	if (item && item->getWeaponType() == WEAPON_SHIELD)
		return true;

	item = g_config.getBool(ConfigManager::CLASSIC_EQUIPMENT_SLOTS) ? getInventoryItem(SLOT_RIGHT) : getEquippedItem(SLOT_RIGHT);
	return (item && item->getWeaponType() == WEAPON_SHIELD);
}

BlockType_t Player::blockHit(Creature* attacker, CombatType_t combatType, int32_t& damage, bool checkDefense /* = false */,
	bool checkArmor /* = false */, bool reflect /* = true */, bool field /* = false */, bool element /* = false */)
{
	BlockType_t blockType = Creature::blockHit(attacker, combatType, damage, checkDefense, checkArmor, reflect, field);

	// Show square color
	if (attacker && !element)
	{
		int16_t color = g_config.getNumber(ConfigManager::SQUARE_COLOR);
		if (color < 0)
			color = random_range(0, 254);

		sendCreatureSquare(attacker, color);
	}

	if (blockType != BLOCK_NONE)
		return blockType;

	// Magic defense multiplier
	if (vocation->getMultiplier(MULTIPLIER_MAGICDEFENSE) != 1.0 && combatType != COMBAT_PHYSICALDAMAGE && combatType != COMBAT_NONE &&
		combatType != COMBAT_UNDEFINEDDAMAGE && combatType != COMBAT_DROWNDAMAGE)
	{
		damage -= static_cast<int32_t>(std::ceil((double)damage * vocation->getMultiplier(MULTIPLIER_MAGICDEFENSE) / 100.0));
	}

	if (damage <= 0)
		return blockType;

	int32_t reflected = 0;

	if (reflect)
		reflect = attacker && !attacker->isRemoved() && attacker->getHealth() > 0;

	// Item abilities
	for (int32_t slot = SLOT_FIRST; slot < SLOT_LAST; ++slot)
	{
		Item* item = getInventoryItem(static_cast<slots_t>(slot));

		if (!item || item->isRemoved() || isInactiveModernHandItem(static_cast<slots_t>(slot), item) ||
			(g_equipment->hasEquipEvent(item) && !isItemAbilityEnabled(static_cast<slots_t>(slot))))
		{
			continue;
		}

		const ItemType& it = Item::items[item->getID()];
		if (!it.hasAbilities())
			continue;

		bool transform = false;

		// Absorb
		if (it.abilities->absorb[combatType])
		{
			const int32_t absorbed =
				static_cast<int32_t>(std::floor(static_cast<double>(damage) * it.abilities->absorb[combatType] / 100.0));
			damage -= absorbed;

			if (item->hasCharges())
				transform = true;
		}

		// Field absorb
		if (field && it.abilities->fieldAbsorb[combatType])
		{
			const int32_t absorbed =
				static_cast<int32_t>(std::floor(static_cast<double>(damage) * it.abilities->fieldAbsorb[combatType] / 100.0));
			damage -= absorbed;

			if (item->hasCharges())
				transform = true;
		}

		// Reflect
		if (reflect && it.abilities->reflect[REFLECT_PERCENT][combatType] &&
			it.abilities->reflect[REFLECT_CHANCE][combatType] >= random_range(1, 100))
		{
			reflected += static_cast<int32_t>(std::ceil((double)damage * it.abilities->reflect[REFLECT_PERCENT][combatType] / 100.0));

			if (item->hasCharges())
				transform = true;
		}

		// Reduce charges
		if (!element && transform)
		{
			g_game.transformItem(item, item->getID(), std::max<int32_t>(0, item->getCharges() - 1));
		}
	}

	// Vocation absorb
	if (vocation->getAbsorb(combatType))
	{
		const int32_t absorbed = static_cast<int32_t>(std::floor(static_cast<double>(damage) * vocation->getAbsorb(combatType) / 100.0));
		damage -= absorbed;
	}

	// Outfit absorb
	const int16_t outfitAbsorb =
		Outfits::getInstance()->getOutfitAbsorb(defaultOutfit.lookType, sex, defaultOutfit.lookAddons, vocation->getId(), combatType);
	if (outfitAbsorb)
	{
		const int32_t absorbed = static_cast<int32_t>(std::floor(static_cast<double>(damage) * outfitAbsorb / 100.0));
		damage -= absorbed;
	}

	// Vocation reflect
	if (reflect && vocation->getReflect(combatType))
	{
		reflected += static_cast<int32_t>(std::ceil((double)damage * vocation->getReflect(combatType) / 100.0));
	}

	// Outfit reflect
	if (reflect)
	{
		const int16_t outfitReflect =
			Outfits::getInstance()->getOutfitReflect(defaultOutfit.lookType, sex, defaultOutfit.lookAddons, vocation->getId(), combatType);
		if (outfitReflect)
			reflected += static_cast<int32_t>(std::ceil((double)damage * outfitReflect / 100.0));
	}

	if (damage <= 0)
	{
		damage = 0;
		blockType = BLOCK_DEFENSE;
	}

	// Apply reflect damage
	if (reflected && !element)
	{
		if (combatType != COMBAT_HEALING)
			reflected = -reflected;

		if (!g_game.combatBlockHit(combatType, this, attacker, reflected, false, false, true, false))
		{
			g_game.combatChangeHealth(combatType, nullptr, attacker, reflected);
		}
	}

	return blockType;
}

uint32_t Player::getIP() const
{
	if (client)
		return client->getIP();

	return lastIP;
}

bool Player::onDeath()
{
	const uint32_t levelBeforeDeath = level;
	const DeathList deathList = getKillers();
	std::string deathKillers;
	for (const DeathEntry& entry : deathList)
	{
		if (!deathKillers.empty())
			deathKillers += "; ";

		if (entry.isCreatureKill())
			deathKillers += entry.getKillerCreature()->getNameDescription();
		else
			deathKillers += entry.getKillerName();

		deathKillers += " (" + std::to_string(entry.getDamage()) + " damage)";
	}

	int32_t reduceSkillLoss = 0;
	Item* reduceItem = nullptr;
	Item* preventLoss = nullptr;
	Item* preventDrop = nullptr;

	// Hardcore zone: no loot, no skill loss
	if (getZone() == ZONE_HARDCORE)
	{
		setDropLoot(LOOT_DROP_NONE);
		setLossSkill(false);
	}
	else if (skull < SKULL_RED)
	{
		// Check equipped items for preventDrop / preventLoss abilities
		for (int32_t i = SLOT_FIRST; (!preventDrop || !preventLoss) && i < SLOT_LAST; ++i)
		{
			Item* item = getInventoryItem(static_cast<slots_t>(i));
			if (!item || item->isRemoved() || isInactiveModernHandItem(static_cast<slots_t>(i), item) ||
				(g_equipment->hasEquipEvent(item) && !isItemAbilityEnabled(static_cast<slots_t>(i))))
			{
				continue;
			}

			const ItemType& it = Item::items[item->getID()];
			if (!it.hasAbilities())
				continue;

			if (lootDrop == LOOT_DROP_FULL && it.abilities->preventDrop)
			{
				setDropLoot(LOOT_DROP_PREVENT);
				preventDrop = item;
			}

			if (skillLoss && !preventLoss && it.abilities->preventLoss)
			{
				preventLoss = item;

				if (preventLoss != preventDrop && it.abilities->preventDrop)
					preventDrop = item;
			}

			reduceItem = getEquippedItem(static_cast<slots_t>(i));
			if (reduceItem)
			{
				int32_t tempReduceSkillLoss = reduceItem->getReduceSkillLoss();
				if (tempReduceSkillLoss != 0)
					reduceSkillLoss += tempReduceSkillLoss;
			}
		}
	}

	// Creature death handling
	if (!Creature::onDeath())
	{
		if (preventDrop)
			setDropLoot(LOOT_DROP_FULL);

		return false;
	}

	// Damage analysis for fair fight / blessings
	uint32_t totalDamage = 0, pvpDamage = 0, opponents = 0;

	for (auto& entry : damageMap)
	{
		if (((OTSYS_TIME() - entry.second.ticks) / 1000) > g_config.getNumber(ConfigManager::FAIRFIGHT_TIMERANGE))
		{
			continue;
		}

		totalDamage += entry.second.total;

		if (Creature* creature = g_game.getCreatureByID(entry.first))
		{
			Player* player = creature->getPlayer();
			if (!player)
				player = creature->getPlayerMaster();

			if (!player)
				continue;

			opponents += player->getLevel();
			pvpDamage += entry.second.total;
		}
	}

	bool usePVPBlessing = false;
	uint64_t deathExperienceLoss = 0;
	const bool pvpDeath = static_cast<int32_t>(std::floor((100.0 * pvpDamage) / std::max<uint32_t>(1, totalDamage))) >=
		g_config.getNumber(ConfigManager::PVP_BLESSING_THRESHOLD);

	// Prevent skill loss item
	if (preventLoss)
	{
		setLossSkill(false);
		g_game.transformItem(preventLoss, preventLoss->getID(), std::max(0, static_cast<int32_t>(preventLoss->getCharges()) - 1));
	}
	else if (pvpBlessing && skull < SKULL_RED && pvpDeath)
	{
		usePVPBlessing = true;
	}

	// Prevent drop item
	if (preventDrop && preventDrop != preventLoss && !usePVPBlessing)
	{
		g_game.transformItem(preventDrop, preventDrop->getID(), std::max(0, static_cast<int32_t>(preventDrop->getCharges()) - 1));
	}

	removeConditions(CONDITIONEND_DEATH, false);
	sendTextMessage(MSG_EVENT_ADVANCE, "You are dead.");

	if (pvpDeath && !usePVPBlessing)
		blessings = 0;

	// Skill loss handling
	if (skillLoss)
	{
		double reduction = 1.0;

		if (g_config.getBool(ConfigManager::FAIRFIGHT_REDUCTION) && opponents > level)
			reduction -= static_cast<double>(level) / opponents;

		uint64_t lossExperience = static_cast<uint64_t>(std::floor(reduction * getLostExperience()));

		if (reduceSkillLoss > 0)
			lossExperience -= (lossExperience * reduceSkillLoss / 100);

		deathExperienceLoss = lossExperience;

		removeExperience(lossExperience, false);

		double percent = static_cast<double>(lossExperience) / std::max<uint64_t>(1, experience);

		// Magic level loss
		uint64_t sumMana = 0;
		for (uint32_t i = 1; i <= magLevel; ++i)
			sumMana += vocation->getReqMana(i);

		sumMana += manaSpent;

		uint64_t lostMana = static_cast<uint64_t>(std::ceil(percent * lossPercent[LOSS_MANA] / 100.0 * sumMana));

		while (lostMana > manaSpent && magLevel > 0)
		{
			lostMana -= manaSpent;
			manaSpent = vocation->getReqMana(magLevel);
			--magLevel;
		}

		manaSpent -= lostMana;

		if (reduceSkillLoss > 0)
			manaSpent -= (manaSpent * reduceSkillLoss / 100);

		uint64_t nextReqMana = vocation->getReqMana(magLevel + 1);

		if (nextReqMana > vocation->getReqMana(magLevel))
			magLevelPercent = Player::getPercentLevel(manaSpent, nextReqMana);
		else
			magLevelPercent = 0;

		// Skill tries loss
		for (int16_t i = 0; i < 7; ++i)
		{
			uint64_t lostSkillTries = 0;
			uint64_t sumSkillTries = 0;

			for (uint32_t c = 11; c <= skills[i][SKILL_LEVEL]; ++c)
				sumSkillTries += vocation->getReqSkillTries(i, c);

			sumSkillTries += skills[i][SKILL_TRIES];

			lostSkillTries = static_cast<uint64_t>(std::ceil(percent * lossPercent[LOSS_SKILLS] / 100.0 * sumSkillTries));

			if (reduceSkillLoss > 0)
				lostSkillTries -= (lostSkillTries * reduceSkillLoss / 100);

			while (lostSkillTries > skills[i][SKILL_TRIES] && skills[i][SKILL_LEVEL] > 10)
			{
				lostSkillTries -= skills[i][SKILL_TRIES];
				skills[i][SKILL_TRIES] = vocation->getReqSkillTries(i, skills[i][SKILL_LEVEL]);
				--skills[i][SKILL_LEVEL];
			}

			skills[i][SKILL_TRIES] -= lostSkillTries;
		}

		// Blessings
		if (usePVPBlessing)
			pvpBlessing = false;
		else
			blessings = 0;

		setStorage("death.experience.loss", std::to_string(deathExperienceLoss));
		setStorage("death.level.before", std::to_string(levelBeforeDeath));
		setStorage("death.level.after", std::to_string(level));
		setStorage("death.killers", deathKillers.empty() ? "unknown" : deathKillers);
		sendTextMessage(MSG_EVENT_ADVANCE, skillLoss ? "You were killed and lost experience and skills." : "You were killed.");

		// Rook system reset
		loginPosition = masterPosition;

		if (vocationId > VOCATION_NONE && g_config.getBool(ConfigManager::ROOK_SYSTEM) &&
			level <= static_cast<uint32_t>(g_config.getNumber(ConfigManager::ROOK_LEVELTO)))
		{
			if (Town* rook = Towns::getInstance()->getTown(g_config.getNumber(ConfigManager::ROOK_TOWN)))
			{
				level = 1;
				soulMax = soul = 100;
				capacity = 400;
				stamina = STAMINA_MAX;
				health = healthMax = 150;

				loginPosition = masterPosition = rook->getPosition();

				experience = magLevel = manaSpent = mana = manaMax = balance = marriage = 0;

				promotionLevel = 0;

				setTown(rook->getID());
				setVocation(0);
				Outfit_t rookOutfit = defaultOutfit;
				rookOutfit.lookAddons = 0;
				changeOutfit(rookOutfit, false);
				leaveGuild();

				storageMap.clear();

				for (uint32_t i = SKILL_FIRST; i <= SKILL_LAST; ++i)
				{
					skills[i][SKILL_LEVEL] = 10;
					skills[i][SKILL_TRIES] = 0;
				}

				for (uint32_t i = SLOT_FIRST; i < SLOT_LAST; ++i)
				{
					if (inventory[i])
						g_game.internalRemoveItem(nullptr, inventory[i]);
				}
			}
		}
		else if (!inventory[SLOT_BACKPACK])
		{
			__internalAddThing(SLOT_BACKPACK, Item::CreateItem(g_config.getNumber(ConfigManager::DEATH_CONTAINER)));
		}

		sendIcons();
		sendStats();
		sendSkills();

		IOLoginData::getInstance()->savePlayer(this);
		g_creatureEvents->playerLogout(this, true);
		sendReLoginWindow();
		g_game.removeCreature(this, false);
	}
	else
	{
		// No skill loss
		setLossSkill(true);

		loginPosition = masterPosition;
		setStorage("death.experience.loss", "0");
		setStorage("death.level.before", std::to_string(levelBeforeDeath));
		setStorage("death.level.after", std::to_string(level));
		setStorage("death.items.lost", "none");
		setStorage("death.killers", deathKillers.empty() ? "unknown" : deathKillers);
		IOLoginData::getInstance()->savePlayer(this);
		g_creatureEvents->playerLogout(this, true);
		g_game.removeCreature(this, false);
		sendReLoginWindow();
	}

	return true;
}

void Player::dropCorpse(DeathList deathList)
{
	removeConditions(CONDITIONEND_DEATH, false);

	if (lootDrop == LOOT_DROP_NONE)
	{
		// No corpse: revive player in place
		pzLocked = false;

		if (health <= 0)
		{
			health = healthMax;

			if (getZone() != ZONE_HARDCORE || g_config.getBool(ConfigManager::PVPZONE_RECOVERMANA))
			{
				mana = manaMax;
			}
		}

		setDropLoot(LOOT_DROP_FULL);
		sendStats();
		sendIcons();

		onIdleStatus();
		g_game.addCreatureHealth(this);
		g_game.internalTeleport(this, masterPosition, false);
	}
	else
	{
		// Normal corpse drop
		Creature::dropCorpse(deathList);

		if (g_config.getBool(ConfigManager::DEATH_LIST))
			IOLoginData::getInstance()->playerDeath(this, deathList);
	}
}

Item* Player::createCorpse(DeathList deathList)
{
	Item* corpse = Creature::createCorpse(deathList);
	if (!corpse)
		return nullptr;

	std::ostringstream ss;
	ss << "You recognize " << nameDescription << ". " << (sex % 2 ? "He" : "She") << " was killed by ";

	// First killer
	if (deathList[0].isCreatureKill())
	{
		ss << deathList[0].getKillerCreature()->getNameDescription();

		if (deathList[0].getKillerCreature()->getMaster())
		{
			ss << " summoned by " << deathList[0].getKillerCreature()->getMaster()->getNameDescription();
		}
	}
	else
	{
		ss << deathList[0].getKillerName();
	}

	// Multiple killers
	if (deathList.size() > 1 && g_config.getBool(ConfigManager::MULTIPLE_NAME))
	{
		const auto& k0 = deathList[0];
		const auto& k1 = deathList[1];

		if (k0.getKillerType() != k1.getKillerType())
		{
			if (k1.isCreatureKill())
			{
				ss << " and by " << k1.getKillerCreature()->getNameDescription();

				if (k1.getKillerCreature()->getMaster())
				{
					ss << " summoned by " << k1.getKillerCreature()->getMaster()->getNameDescription();
				}
			}
			else
			{
				ss << " and by " << k1.getKillerName();
			}
		}
		else if (k1.isCreatureKill())
		{
			if (k0.getKillerCreature()->getName() != k1.getKillerCreature()->getName())
			{
				ss << " and by " << k1.getKillerCreature()->getNameDescription();

				if (k1.getKillerCreature()->getMaster())
				{
					ss << " summoned by " << k1.getKillerCreature()->getMaster()->getNameDescription();
				}
			}
		}
		else if (asLowerCaseString(k0.getKillerName()) != asLowerCaseString(k1.getKillerName()))
		{
			ss << " and by " << k1.getKillerName();
		}
	}

	ss << ".";
	corpse->setSpecialDescription(ss.str());
	return corpse;
}

void Player::addCooldown(uint32_t ticks, uint16_t spellId)
{
	if (Condition* condition = Condition::createCondition(CONDITIONID_DEFAULT, CONDITION_SPELLCOOLDOWN, ticks, 0, false, spellId))
	{
		addCondition(condition);
	}
}

void Player::addExhaust(uint32_t ticks, Exhaust_t exhaust)
{
	if (Condition* condition =
		Condition::createCondition(CONDITIONID_DEFAULT, CONDITION_EXHAUST, ticks, 0, false, static_cast<int32_t>(exhaust)))
	{
		addCondition(condition);
	}
}

void Player::addInFightTicks(bool pzLock, int32_t ticks /* = 0 */)
{
	if (hasFlag(PlayerFlag_NotGainInFight) || getZone() == ZONE_PROTECTION)
		return;

	if (!ticks)
		ticks = g_config.getNumber(ConfigManager::PZ_LOCKED);
	else
		ticks = std::max(-1, ticks);

	if (pzLock)
		pzLocked = true;

	if (Condition* condition = Condition::createCondition(CONDITIONID_DEFAULT, CONDITION_INFIGHT, ticks))
	{
		addCondition(condition);
	}
}

bool Player::addDefaultRegeneration(uint32_t addTicks)
{
	Condition* condition = getCondition(CONDITION_REGENERATION, CONDITIONID_DEFAULT);

	if (condition)
	{
		const int32_t ticks = condition->getTicks();
		if (ticks == -1)
			return true;

		if (ticks < 0 || static_cast<int64_t>(ticks) + addTicks > std::numeric_limits<int32_t>::max())
			return false;

		condition->setTicks(static_cast<int32_t>(static_cast<int64_t>(ticks) + addTicks));
		return true;
	}

	if (addTicks > static_cast<uint32_t>(std::numeric_limits<int32_t>::max()))
		return false;

	if ((condition = Condition::createCondition(CONDITIONID_DEFAULT, CONDITION_REGENERATION, static_cast<int32_t>(addTicks))))
	{
		condition->setParam(CONDITIONPARAM_HEALTHGAIN, vocation->getGainAmount(GAIN_HEALTH));
		condition->setParam(CONDITIONPARAM_HEALTHTICKS, vocation->getGainTicks(GAIN_HEALTH) * 1000);

		condition->setParam(CONDITIONPARAM_MANAGAIN, vocation->getGainAmount(GAIN_MANA));
		condition->setParam(CONDITIONPARAM_MANATICKS, vocation->getGainTicks(GAIN_MANA) * 1000);

		return addCondition(condition);
	}

	return false;
}

void Player::removeList()
{
	autoList.erase(id);

#ifdef _WIN32
	windowsGuiRefreshPlayers();
#endif

	if (!isGhost())
	{
		for (auto& entry : autoList)
			entry.second->notifyLogOut(this);
	}
	else
	{
		for (auto& entry : autoList)
		{
			if (entry.second->canSeeCreature(this))
				entry.second->notifyLogOut(this);
		}
	}
}

void Player::addList()
{
	autoList[id] = this;

#ifdef _WIN32
	windowsGuiRefreshPlayers();
#endif
}

void Player::kick(bool displayEffect, bool forceLogout)
{
	if (!hasClient())
	{
		bool allowLogout = g_creatureEvents->playerLogout(this, forceLogout);

		if (allowLogout || forceLogout)
		{
			client->clear(true);
			g_game.removeCreature(this);
		}
	}
	else
	{
		client->logout(displayEffect, forceLogout);
	}
}

void Player::notifyLogIn(Player* loginPlayer)
{
	if (!client)
		return;

	if (VIPList.find(loginPlayer->getGUID()) != VIPList.end())
		client->sendVIPLogIn(loginPlayer->getGUID());
}

void Player::notifyLogOut(Player* logoutPlayer)
{
	if (!client)
		return;

	if (VIPList.find(logoutPlayer->getGUID()) != VIPList.end())
		client->sendVIPLogOut(logoutPlayer->getGUID());
}

bool Player::removeVIP(uint32_t _guid)
{
	auto it = VIPList.find(_guid);
	if (it == VIPList.end())
		return false;

	VIPList.erase(it);
	return true;
}

bool Player::addVIP(uint32_t _guid, const std::string& playerName, bool online, bool loading /* = false */)
{
	if (guid == _guid)
	{
		if (!loading)
			sendTextMessage(MSG_STATUS_SMALL, "You cannot add yourself.");

		return false;
	}

	size_t limit = group ? group->getMaxVips(isPremium()) : g_config.getNumber(ConfigManager::VIPLIST_DEFAULT_LIMIT);

	if (!loading && VIPList.size() > limit)
	{
		sendTextMessage(MSG_STATUS_SMALL, "You cannot add more buddies.");
		return false;
	}

	if (VIPList.find(_guid) != VIPList.end())
	{
		if (!loading)
			sendTextMessage(MSG_STATUS_SMALL, "This player is already in your list.");

		return false;
	}

	VIPList.insert(_guid);

	if (!loading && client)
		client->sendVIP(_guid, playerName, online);

	return true;
}

void Player::autoCloseContainers(const Container* container)
{
	std::vector<uint32_t> closeList;

	for (auto& entry : containerVec)
	{
		Container* tmp = entry.second;

		while (tmp != nullptr)
		{
			if (tmp->isRemoved() || tmp == container)
			{
				closeList.push_back(entry.first);
				break;
			}

			tmp = dynamic_cast<Container*>(tmp->getParent());
		}
	}

	for (uint32_t cid : closeList)
	{
		closeContainer(cid);

		if (client)
			client->sendCloseContainer(cid);
	}
}

bool Player::hasCapacity(const Item* item, uint32_t itemCount) const
{
	if (hasFlag(PlayerFlag_HasInfiniteCapacity) || item->getHoldingPlayer() == this)
	{
		return true;
	}

	double unitWeight = item->getWeight();

	if (item->isStackable())
	{
		if (item->getItemCount() > 0)
			unitWeight /= item->getItemCount();
	}
	else
	{
		itemCount = 1;
	}

	double totalWeight = unitWeight * itemCount;
	return (totalWeight <= getFreeCapacity());
}

ReturnValue Player::__queryAdd(int32_t index, const Thing* thing, uint32_t itemCount, uint32_t flags, Creature*) const
{
	const Item* item = thing->getItem();
	if (!item)
		return RET_NOTPOSSIBLE;

	// Cannot pick up item?
	if (!item->isPickupable() ||
		(hasFlag(PlayerFlag_CannotPickupItem) && item->getParent() && item->getParent() != VirtualCylinder::virtualCylinder))
	{
		return RET_CANNOTPICKUP;
	}

	// Child container querying capacity
	if ((flags & FLAG_CHILDISOWNER) == FLAG_CHILDISOWNER)
	{
		if ((flags & FLAG_NOLIMIT) == FLAG_NOLIMIT || hasCapacity(item, itemCount))
			return RET_NOERROR;

		return RET_NOTENOUGHCAPACITY;
	}

	ReturnValue ret = RET_NOERROR;

	// Basic slot-position validation
	if ((item->getSlotPosition() & SLOTP_HEAD) || (item->getSlotPosition() & SLOTP_NECKLACE) ||
		(item->getSlotPosition() & SLOTP_BACKPACK) || (item->getSlotPosition() & SLOTP_ARMOR) || (item->getSlotPosition() & SLOTP_LEGS) ||
		(item->getSlotPosition() & SLOTP_FEET) || (item->getSlotPosition() & SLOTP_RING))
	{
		ret = RET_CANNOTBEDRESSED;
	}
	else if (item->getSlotPosition() & SLOTP_TWO_HAND)
	{
		ret = RET_PUTTHISOBJECTINBOTHHANDS;
	}
	else if ((item->getSlotPosition() & SLOTP_RIGHT) || (item->getSlotPosition() & SLOTP_LEFT))
	{
		if (!g_config.getBool(ConfigManager::CLASSIC_EQUIPMENT_SLOTS))
			ret = RET_CANNOTBEDRESSED;
		else
			ret = RET_PUTTHISOBJECTINYOURHAND;
	}

	// Slot-specific validation
	switch (index)
	{
		case SLOT_HEAD:
			if (item->getSlotPosition() & SLOTP_HEAD)
				ret = RET_NOERROR;
			break;

		case SLOT_NECKLACE:
			if (item->getSlotPosition() & SLOTP_NECKLACE)
				ret = RET_NOERROR;
			break;

		case SLOT_BACKPACK:
			if (item->getSlotPosition() & SLOTP_BACKPACK)
				ret = RET_NOERROR;
			break;

		case SLOT_ARMOR:
			if (item->getSlotPosition() & SLOTP_ARMOR)
				ret = RET_NOERROR;
			break;

		case SLOT_RIGHT:
		{
			if (item->getSlotPosition() & SLOTP_RIGHT)
			{
				if (!g_config.getBool(ConfigManager::CLASSIC_EQUIPMENT_SLOTS))
				{
					// Modern equipment rules
					if (item->getWeaponType() != WEAPON_SHIELD || (item->getSlotPosition() & SLOTP_TWO_HAND) ||
						(item->getWieldPosition() != SLOT_HAND && item->getWieldPosition() != SLOT_RIGHT))
					{
						ret = RET_CANNOTBEDRESSED;
					}
					else
					{
						const Item* leftItem = inventory[SLOT_LEFT];
						if (leftItem && leftItem != item)
						{
							if (leftItem->getSlotPosition() & SLOTP_TWO_HAND)
								ret = RET_BOTHHANDSNEEDTOBEFREE;
							else if (leftItem->getWeaponType() == WEAPON_SHIELD)
								ret = RET_CANONLYUSEONESHIELD;
							else if (!isValidModernHandItem(SLOT_LEFT, leftItem))
								ret = RET_CANNOTBEDRESSED;
							else
								ret = RET_NOERROR;
						}
						else
						{
							ret = RET_NOERROR;
						}
					}
				}
				else
				{
					// Classic equipment rules
					if (item->getSlotPosition() & SLOTP_TWO_HAND)
					{
						if (inventory[SLOT_LEFT] && inventory[SLOT_LEFT] != item)
							ret = RET_BOTHHANDSNEEDTOBEFREE;
						else
							ret = RET_NOERROR;
					}
					else if (inventory[SLOT_LEFT])
					{
						const Item* leftItem = inventory[SLOT_LEFT];
						WeaponType_t type = item->getWeaponType();
						WeaponType_t leftType = leftItem->getWeaponType();

						if (leftItem->getSlotPosition() & SLOTP_TWO_HAND)
							ret = RET_DROPTWOHANDEDITEM;
						else if (item == leftItem && itemCount == item->getItemCount())
							ret = RET_NOERROR;
						else if (leftType == WEAPON_SHIELD && type == WEAPON_SHIELD)
							ret = RET_CANONLYUSEONESHIELD;
						else if (!leftItem->isWeapon() || !item->isWeapon() || leftType == WEAPON_SHIELD || leftType == WEAPON_AMMO ||
							type == WEAPON_SHIELD || type == WEAPON_AMMO || (leftItem->isDualWield() && item->isDualWield()))
						{
							ret = RET_NOERROR;
						}
						else
						{
							ret = RET_CANONLYUSEONEWEAPON;
						}
					}
					else
					{
						ret = RET_NOERROR;
					}
				}
			}
			break;
		}

		case SLOT_LEFT:
		{
			if (item->getSlotPosition() & SLOTP_LEFT)
			{
				if (!g_config.getBool(ConfigManager::CLASSIC_EQUIPMENT_SLOTS))
				{
					if (!item->isWeapon() || item->getWeaponType() == WEAPON_SHIELD || item->getWeaponType() == WEAPON_AMMO ||
						(item->getWieldPosition() != SLOT_HAND && item->getWieldPosition() != SLOT_LEFT))
						ret = RET_CANNOTBEDRESSED;
					else if (inventory[SLOT_RIGHT] && inventory[SLOT_RIGHT] != item && (item->getSlotPosition() & SLOTP_TWO_HAND))
					{
						ret = RET_BOTHHANDSNEEDTOBEFREE;
					}
					else if (inventory[SLOT_RIGHT] && inventory[SLOT_RIGHT] != item &&
						(inventory[SLOT_RIGHT]->getSlotPosition() & SLOTP_TWO_HAND))
						ret = RET_DROPTWOHANDEDITEM;
					else if (inventory[SLOT_RIGHT] && inventory[SLOT_RIGHT] != item && inventory[SLOT_RIGHT]->getWeaponType() != WEAPON_SHIELD)
						ret = RET_CANONLYUSEONEWEAPON;
					else
					{
						ret = RET_NOERROR;
					}
				}
				else
				{
					if (item->getSlotPosition() & SLOTP_TWO_HAND)
					{
						if (inventory[SLOT_RIGHT] && inventory[SLOT_RIGHT] != item)
							ret = RET_BOTHHANDSNEEDTOBEFREE;
						else
							ret = RET_NOERROR;
					}
					else if (inventory[SLOT_RIGHT])
					{
						const Item* rightItem = inventory[SLOT_RIGHT];
						WeaponType_t type = item->getWeaponType();
						WeaponType_t rightType = rightItem->getWeaponType();

						if (rightItem->getSlotPosition() & SLOTP_TWO_HAND)
							ret = RET_DROPTWOHANDEDITEM;
						else if (item == rightItem && itemCount == item->getItemCount())
							ret = RET_NOERROR;
						else if (rightType == WEAPON_SHIELD && type == WEAPON_SHIELD)
							ret = RET_CANONLYUSEONESHIELD;
						else if (!rightItem->isWeapon() || !item->isWeapon() || rightType == WEAPON_SHIELD || rightType == WEAPON_AMMO ||
							type == WEAPON_SHIELD || type == WEAPON_AMMO || (rightItem->isDualWield() && item->isDualWield()))
						{
							ret = RET_NOERROR;
						}
						else
						{
							ret = RET_CANONLYUSEONEWEAPON;
						}
					}
					else
					{
						ret = RET_NOERROR;
					}
				}
			}
			break;
		}

		case SLOT_LEGS:
			if (item->getSlotPosition() & SLOTP_LEGS)
				ret = RET_NOERROR;
			break;

		case SLOT_FEET:
			if (item->getSlotPosition() & SLOTP_FEET)
				ret = RET_NOERROR;
			break;

		case SLOT_RING:
			if (item->getSlotPosition() & SLOTP_RING)
				ret = RET_NOERROR;
			break;

		case SLOT_AMMO:
			if ((item->getSlotPosition() & SLOTP_AMMO) || g_config.getBool(ConfigManager::CLASSIC_EQUIPMENT_SLOTS))
			{
				ret = RET_NOERROR;
			}
			break;

		case SLOT_WHEREEVER:
		case -1:
			ret = RET_NOTENOUGHROOM;
			break;

		default:
			ret = RET_NOTPOSSIBLE;
			break;
	}

	Player* self = const_cast<Player*>(this);

	// Final validation: capacity + equip events
	if (ret == RET_NOERROR || ret == RET_NOTENOUGHROOM)
	{
		Item* tmpItem = getInventoryItem(static_cast<slots_t>(index));

		if (tmpItem && (!tmpItem->isStackable() || (tmpItem != item && !tmpItem->canStackWith(*item))))
		{
			if (!g_equipment->onPlayerEquip(self, const_cast<Item*>(item), static_cast<slots_t>(index), true))
				return g_equipment->getEquipFailure(self, const_cast<Item*>(item), static_cast<slots_t>(index));
			return RET_NEEDEXCHANGE;
		}

		if (!hasCapacity(item, itemCount))
			return RET_NOTENOUGHCAPACITY;

		if (!g_equipment->onPlayerEquip(self, const_cast<Item*>(item), static_cast<slots_t>(index), true))
		{
			return g_equipment->getEquipFailure(self, const_cast<Item*>(item), static_cast<slots_t>(index));
		}
	}

	// Weapon equip logic
	if (index == SLOT_LEFT || index == SLOT_RIGHT)
	{
		if (ret == RET_NOERROR && item->getWeaponType() != WEAPON_NONE)
			self->setLastAttack(OTSYS_TIME());

		Item* tmpItem = inventory[static_cast<slots_t>(index)];

		if (ret == RET_NOTENOUGHROOM && g_game.internalAddItem(nullptr, self, tmpItem, INDEX_WHEREEVER) == RET_NOERROR)
		{
			self->sendRemoveInventoryItem(static_cast<slots_t>(index), tmpItem);
			self->onRemoveInventoryItem(static_cast<slots_t>(index), tmpItem);

			self->inventory[static_cast<slots_t>(index)] = nullptr;
			self->updateWeapon();
			self->inventoryWeight -= tmpItem->getWeight();
			self->sendStats();
		}
	}

	return ret;
}

ReturnValue Player::__queryMaxCount(int32_t index, const Thing* thing, uint32_t itemCount, uint32_t& maxQueryCount, uint32_t flags) const
{
	const Item* item = thing->getItem();
	if (!item)
	{
		maxQueryCount = 0;
		return RET_NOTPOSSIBLE;
	}

	if (index == INDEX_WHEREEVER)
	{
		uint32_t n = 0;

		for (int32_t i = SLOT_FIRST; i < SLOT_LAST; ++i)
		{
			if (Item* inventoryItem = inventory[i])
			{
				if (Container* subContainer = inventoryItem->getContainer())
				{
					uint32_t queryCount = 0;
					subContainer->__queryMaxCount(INDEX_WHEREEVER, item, item->getItemCount(), queryCount, flags);

					n += queryCount;

					// Deep search inside nested containers
					for (ContainerIterator cit = subContainer->begin(); cit != subContainer->end(); ++cit)
					{
						if (Container* tmpContainer = (*cit)->getContainer())
						{
							queryCount = 0;
							tmpContainer->__queryMaxCount(INDEX_WHEREEVER, item, item->getItemCount(), queryCount, flags);
							n += queryCount;
						}
					}
				}
				else if (!hasBitSet(FLAG_IGNOREAUTOSTACK, flags) && inventoryItem != item && inventoryItem->canStackWith(*item) &&
					inventoryItem->getItemCount() < 100)
				{
					uint32_t remainder = 100 - inventoryItem->getItemCount();
					if (__queryAdd(i, item, remainder, flags) == RET_NOERROR)
						n += remainder;
				}
			}
			else if (__queryAdd(i, item, item->getItemCount(), flags) == RET_NOERROR)
			{
				if (item->isStackable())
					n += 100;
				else
					n += 1;
			}
		}

		maxQueryCount = n;
	}
	else
	{
		const Thing* destThing = __getThing(index);
		const Item* destItem = destThing ? destThing->getItem() : nullptr;

		if (destItem)
		{
			if (destItem != item && destItem->canStackWith(*item) && destItem->getItemCount() < 100)
			{
				maxQueryCount = 100 - destItem->getItemCount();
			}
			else
			{
				maxQueryCount = 0;
			}
		}
		else if (__queryAdd(index, item, itemCount, flags) == RET_NOERROR)
		{
			maxQueryCount = item->isStackable() ? 100 : 1;
			return RET_NOERROR;
		}
		else
			maxQueryCount = 0;
	}

	if (maxQueryCount < itemCount)
		return RET_NOTENOUGHROOM;

	return RET_NOERROR;
}

ReturnValue Player::__queryRemove(const Thing* thing, uint32_t itemCount, uint32_t flags, Creature*) const
{
	int32_t index = __getIndexOfThing(thing);
	if (index == -1)
		return RET_NOTPOSSIBLE;

	const Item* item = thing->getItem();
	if (!item)
		return RET_NOTPOSSIBLE;

	if (!itemCount || (item->isStackable() && itemCount > item->getItemCount()))
		return RET_NOTPOSSIBLE;

	if (!item->isMovable() && !hasBitSet(FLAG_IGNORENOTMOVABLE, flags))
		return RET_NOTMOVABLE;

	return RET_NOERROR;
}

Cylinder* Player::__queryDestination(int32_t& index, const Thing* thing, Item** destItem, uint32_t& flags)
{
	if (!index || index == INDEX_WHEREEVER)
	{
		*destItem = nullptr;

		const Item* item = thing->getItem();
		if (!item)
			return this;

		bool autoStack = (flags & FLAG_IGNOREAUTOSTACK) != FLAG_IGNOREAUTOSTACK;

		// Try backpack first
		if ((!autoStack || !item->isStackable()) && backpack.first &&
			backpack.first->__queryAdd(INDEX_WHEREEVER, item, item->getItemCount(), flags) == RET_NOERROR)
		{
			index = INDEX_WHEREEVER;
			return backpack.first;
		}

		std::list<std::pair<Container*, int32_t>> containers;
		std::list<std::pair<Cylinder*, int32_t>> freeSlots;

		// Scan inventory
		for (int32_t i = SLOT_FIRST; i < SLOT_LAST; ++i)
		{
			if (Item* invItem = inventory[i])
			{
				if (invItem == item || invItem == tradeItem)
					continue;

				if (autoStack && item->isStackable() && invItem->canStackWith(*item) && invItem->getItemCount() < 100 &&
					__queryAdd(i, item, item->getItemCount(), 0) == RET_NOERROR)
				{
					*destItem = invItem;
					index = i;
					return this;
				}

				if (Container* container = invItem->getContainer())
				{
					if (!autoStack && container->__queryAdd(INDEX_WHEREEVER, item, item->getItemCount(), flags) == RET_NOERROR)
					{
						index = INDEX_WHEREEVER;
						backpack = std::make_pair(container, index + 1);
						return container;
					}

					containers.push_back(std::make_pair(container, 0));
				}
			}
			else if (!autoStack)
			{
				if (__queryAdd(i, item, item->getItemCount(), 0) == RET_NOERROR)
				{
					index = i;
					return this;
				}
			}
			else
			{
				freeSlots.push_back(std::make_pair(this, i));
			}
		}

		// Deep search inside nested containers
		int32_t deepness = g_config.getNumber(ConfigManager::PLAYER_DEEPNESS);

		while (!containers.empty())
		{
			Container* tmpContainer = containers.front().first;
			int32_t containerLevel = containers.front().second;

			containers.pop_front();

			if (!tmpContainer)
				continue;

			for (uint32_t n = 0; n < tmpContainer->capacity(); ++n)
			{
				if (Item* tmpItem = tmpContainer->getItem(n))
				{
					if (tmpItem == item || tmpItem == tradeItem)
						continue;

					if (autoStack && item->isStackable() && tmpItem->canStackWith(*item) && tmpItem->getItemCount() < 100 &&
						tmpContainer->__queryAdd(n, item, item->getItemCount(), 0) == RET_NOERROR)
					{
						index = n;
						*destItem = tmpItem;
						return tmpContainer;
					}

					if (Container* container = tmpItem->getContainer())
					{
						if (!autoStack && container->__queryAdd(INDEX_WHEREEVER, item, item->getItemCount(), flags) == RET_NOERROR)
						{
							index = INDEX_WHEREEVER;
							backpack = std::make_pair(container, index + 1);
							return container;
						}

						if (deepness < 0 || containerLevel < deepness)
							containers.push_back(std::make_pair(container, containerLevel + 1));
					}
				}
				else
				{
					if (!autoStack)
					{
						if (tmpContainer->__queryAdd(n, item, item->getItemCount(), 0) == RET_NOERROR)
						{
							index = n;
							backpack = std::make_pair(tmpContainer, index + 1);
							return tmpContainer;
						}
					}
					else
					{
						freeSlots.push_back(std::make_pair(tmpContainer, n));
					}

					break;
				}
			}
		}

		// Try free slots
		if (autoStack)
		{
			while (!freeSlots.empty())
			{
				Cylinder* tmpCylinder = freeSlots.front().first;
				int32_t i = freeSlots.front().second;

				freeSlots.pop_front();

				if (!tmpCylinder)
					continue;

				if (tmpCylinder->__queryAdd(i, item, item->getItemCount(), flags) == RET_NOERROR)
				{
					index = i;
					return tmpCylinder;
				}
			}
		}

		return this;
	}

	Thing* destThing = __getThing(index);
	if (destThing)
		*destItem = destThing->getItem();

	if (Cylinder* subCylinder = dynamic_cast<Cylinder*>(destThing))
	{
		index = INDEX_WHEREEVER;
		*destItem = nullptr;
		return subCylinder;
	}

	return this;
}

void Player::__addThing(Creature* actor, Thing* thing)
{
	__addThing(actor, 0, thing);
}

void Player::__addThing(Creature*, int32_t index, Thing* thing)
{
	if (index < 0 || index > 11)
	{
		return;
	}

	if (!index)
	{
		return;
	}

	Item* item = thing->getItem();
	if (!item)
	{
		return;
	}

	item->setParent(this);
	inventory[index] = item;

	sendAddInventoryItem((slots_t)index, item);
	onAddInventoryItem((slots_t)index, item);
}

void Player::__updateThing(Thing* thing, uint16_t itemId, uint32_t itemCount)
{
	int32_t index = __getIndexOfThing(thing);
	if (index == -1)
	{
		return;
	}

	Item* item = thing->getItem();
	if (!item)
	{
		return;
	}

	const ItemType& oldType = Item::items[item->getID()];
	const ItemType& newType = Item::items[itemId];

	item->setID(itemId);
	item->setSubType(itemCount);

	sendUpdateInventoryItem((slots_t)index, item, item);
	onUpdateInventoryItem((slots_t)index, item, oldType, item, newType);
}

void Player::__updateStackCount(Thing* thing, uint32_t itemCount)
{
	if (!thing)
	{
		std::clog << "[Error - Player::__updateStackCount] Missing item." << std::endl;
		return;
	}
	const int32_t index = __getIndexOfThing(thing);
	Item* item = thing->getItem();
	if (index == -1 || !item || !item->isStackable() || itemCount == 0 || itemCount > 100)
	{
		std::clog << "[Error - Player::__updateStackCount] Invalid item or count." << std::endl;
		return;
	}

	const ItemType& type = Item::items[item->getID()];
	item->setItemCount(static_cast<uint16_t>(itemCount));
	updateInventoryWeight();
	sendUpdateInventoryItem((slots_t)index, item, item);
	onUpdateInventoryItem((slots_t)index, item, type, item, type);
}

void Player::__replaceThing(uint32_t index, Thing* thing)
{
	if (index > 11)
	{
		return;
	}

	Item* oldItem = getInventoryItem((slots_t)index);
	if (!oldItem)
	{
		return;
	}

	Item* item = thing->getItem();
	if (!item)
	{
		return;
	}

	const ItemType& oldType = Item::items[oldItem->getID()];
	const ItemType& newType = Item::items[item->getID()];

	sendUpdateInventoryItem((slots_t)index, oldItem, item);
	onUpdateInventoryItem((slots_t)index, oldItem, oldType, item, newType);

	item->setParent(this);
	inventory[index] = item;
}

void Player::__removeThing(Thing* thing, uint32_t itemCount)
{
	Item* item = thing->getItem();
	if (!item)
	{
		return;
	}

	int32_t index = __getIndexOfThing(thing);
	if (index == -1)
	{
		return;
	}

	if (item->isStackable())
	{
		if (itemCount == item->getItemCount())
		{
			sendRemoveInventoryItem((slots_t)index, item);
			onRemoveInventoryItem((slots_t)index, item);

			item->setParent(nullptr);
			inventory[index] = nullptr;
		}
		else
		{
			item->setItemCount(std::max(0, (int32_t)item->getItemCount() - (int32_t)itemCount));
			const ItemType& it = Item::items[item->getID()];

			sendUpdateInventoryItem((slots_t)index, item, item);
			onUpdateInventoryItem((slots_t)index, item, it, item, it);
		}
	}
	else
	{
		sendRemoveInventoryItem((slots_t)index, item);
		onRemoveInventoryItem((slots_t)index, item);

		item->setParent(nullptr);
		inventory[index] = nullptr;
	}
}

Thing* Player::__getThing(uint32_t index) const
{
	if (index > SLOT_PRE_FIRST && index < SLOT_LAST)
		return inventory[index];

	return nullptr;
}

int32_t Player::__getIndexOfThing(const Thing* thing) const
{
	for (int32_t i = SLOT_FIRST; i < SLOT_LAST; ++i)
	{
		if (inventory[i] == thing)
			return i;
	}

	return -1;
}

int32_t Player::__getFirstIndex() const
{
	return SLOT_FIRST;
}

int32_t Player::__getLastIndex() const
{
	return SLOT_LAST;
}

uint32_t Player::__getItemTypeCount(uint16_t itemId, int32_t subType /*= -1*/) const
{
	uint32_t itemCount = 0;

	for (int32_t i = SLOT_FIRST; i < SLOT_LAST; ++i)
	{
		Item* item = inventory[i];
		if (!item)
			continue;

		if (item->getID() == itemId)
			itemCount += Item::countByType(item, subType);

		if (Container* container = item->getContainer())
		{
			for (ContainerIterator it = container->begin(); it != container->end(); ++it)
			{
				if ((*it)->getID() == itemId)
					itemCount += Item::countByType(*it, subType);
			}
		}
	}

	return itemCount;
}

std::map<uint32_t, uint32_t>& Player::__getAllItemTypeCount(std::map<uint32_t, uint32_t>& countMap) const
{
	Item* item = nullptr;
	Container* container = nullptr;

	for (int32_t i = SLOT_FIRST; i < SLOT_LAST; ++i)
	{
		if (!(item = inventory[i]))
			continue;

		countMap[item->getID()] += Item::countByType(item, -1);

		if (!(container = item->getContainer()))
			continue;

		for (ContainerIterator it = container->begin(), end = container->end(); it != end; ++it)
			countMap[(*it)->getID()] += Item::countByType(*it, -1);
	}

	return countMap;
}

void Player::postAddNotification(Creature*, Thing* thing, const Cylinder* oldParent, int32_t index, CylinderLink_t link /*= LINK_OWNER*/)
{
	if (link == LINK_OWNER)
	{
		const slots_t slot = static_cast<slots_t>(index);
		Item* item = thing->getItem();
		if ((slot == SLOT_LEFT || slot == SLOT_RIGHT) && !g_config.getBool(ConfigManager::CLASSIC_EQUIPMENT_SLOTS) &&
			!isValidModernHandItem(slot, item))
		{
			inactiveModernHands[slot] = true;
			sendTextMessage(MSG_STATUS_DEFAULT, "Some hand equipment is inactive under modern slot rules. Move it to your backpack.");
		}
		else
		{
			if (slot == SLOT_LEFT || slot == SLOT_RIGHT)
				inactiveModernHands[slot] = false;
			g_equipment->onPlayerEquip(this, item, slot, false);
		}
	}

	bool requireListUpdate = true;

	if (link == LINK_OWNER || link == LINK_TOPPARENT)
	{
		if (const Item* item = (oldParent ? oldParent->getItem() : nullptr))
		{
			assert(item->getContainer() != nullptr);
			requireListUpdate = item->getContainer()->getHoldingPlayer() != this;
		}
		else
			requireListUpdate = oldParent != this;

		updateInventoryWeight();
		updateItemsLight();
		updateWeapon();
		sendStats();
	}

	if (const Item* item = thing->getItem())
	{
		if (const Container* container = item->getContainer())
			onSendContainer(container);

		if (shopOwner && requireListUpdate)
			updateInventoryGoods(item->getID());
	}
	else if (const Creature* creature = thing->getCreature())
	{
		if (creature != this)
			return;

		std::vector<Container*> containers;

		for (ContainerVector::iterator it = containerVec.begin(); it != containerVec.end(); ++it)
		{
			if (!Position::areInRange<1, 1, 0>(it->second->getPosition(), getPosition()))
				containers.push_back(it->second);
		}

		for (Container* c : containers)
			autoCloseContainers(c);
	}
}

void Player::postRemoveNotification(
	Creature*, Thing* thing, const Cylinder* newParent, int32_t index, bool isCompleteRemoval, CylinderLink_t link /*= LINK_OWNER*/)
{
	if (link == LINK_OWNER)
	{
		if (!isInactiveModernHandItem(static_cast<slots_t>(index), thing->getItem()))
			g_equipment->onPlayerDeEquip(this, thing->getItem(), (slots_t)index, isCompleteRemoval);
		if (isCompleteRemoval && (index == SLOT_LEFT || index == SLOT_RIGHT))
			inactiveModernHands[index] = false;
	}

	bool requireListUpdate = true;

	if (link == LINK_OWNER || link == LINK_TOPPARENT)
	{
		if (const Item* item = (newParent ? newParent->getItem() : nullptr))
		{
			assert(item->getContainer() != nullptr);
			requireListUpdate = item->getContainer()->getHoldingPlayer() == this;
		}
		else
			requireListUpdate = newParent == this;

		updateInventoryWeight();
		updateItemsLight();
		updateWeapon();
		sendStats();
	}

	if (const Item* item = thing->getItem())
	{
		if (const Container* container = item->getContainer())
		{
			if (container->isRemoved() || !Position::areInRange<1, 1, 0>(getPosition(), container->getPosition()))
			{
				autoCloseContainers(container);
			}
			else if (container->getTopParent() == this)
			{
				onSendContainer(container);
			}
			else if (const Container* topContainer = dynamic_cast<const Container*>(container->getTopParent()))
			{
				if (const Depot* depot = dynamic_cast<const Depot*>(topContainer))
				{
					bool isOwner = false;

					for (DepotMap::iterator it = depots.begin(); it != depots.end(); ++it)
					{
						if (it->second.first != depot)
							continue;

						isOwner = true;
						onSendContainer(container);
					}

					if (!isOwner)
						autoCloseContainers(container);
				}
				else
					onSendContainer(container);
			}
			else if (isCompleteRemoval || newParent != container->getParent() || !dynamic_cast<const Tile*>(newParent))
				autoCloseContainers(container);
		}

		if (shopOwner && requireListUpdate)
			updateInventoryGoods(item->getID());
	}
}

void Player::__internalAddThing(Thing* thing)
{
	__internalAddThing(0, thing);
}

void Player::__internalAddThing(uint32_t index, Thing* thing)
{
	if (!index || index > 11)
	{
		return;
	}

	if (inventory[index])
	{
		return;
	}

	Item* item = thing->getItem();
	if (!item)
	{
		return;
	}

	inventory[index] = item;
	item->setParent(this);
}

bool Player::setFollowCreature(Creature* creature, bool fullPathSearch /*= false*/)
{
	bool deny = false;

	CreatureEventList followEvents = getCreatureEvents(CREATURE_EVENT_FOLLOW);
	for (CreatureEvent* event : followEvents)
	{
		if (!event->executeAction(this, creature) && !deny)
			deny = true;
	}

	if (deny || Creature::setFollowCreature(creature, fullPathSearch))
		return true;

	setFollowCreature(nullptr);
	setAttackedCreature(nullptr);

	if (!deny)
		sendCancelMessage(RET_THEREISNOWAY);

	sendCancelTarget();
	cancelNextWalk = true;
	return false;
}

bool Player::setAttackedCreature(Creature* creature)
{
	if (!Creature::setAttackedCreature(creature))
	{
		sendCancelTarget();
		return false;
	}

	if (chaseMode == CHASEMODE_FOLLOW && creature && !getNoMove())
	{
		if (followCreature != creature)
			setFollowCreature(creature);
	}
	else
	{
		setFollowCreature(nullptr);
	}

	if (creature)
	{
		auto checkAttack = [playerId = getID()]()
		{
			g_game.checkCreatureAttack(playerId);
		};
		g_dispatcher.addTask(createTask(std::move(checkAttack)));
	}

	return true;
}

void Player::goToFollowCreature()
{
	if (!walkTask)
		Creature::goToFollowCreature();
}

void Player::getPathSearchParams(const Creature* creature, FindPathParams& fpp) const
{
	Creature::getPathSearchParams(creature, fpp);
	fpp.fullPathSearch = true;
}

void Player::doAttacking(uint32_t)
{
	uint32_t attackSpeed = getAttackSpeed();
	if (attackSpeed == 0 || (hasCondition(CONDITION_PACIFIED) && !hasCustomFlag(PlayerCustomFlag_IgnorePacification)))
	{
		lastAttack = OTSYS_TIME();
		return;
	}

	if (!lastAttack)
		lastAttack = OTSYS_TIME() - attackSpeed - 1;
	else if ((OTSYS_TIME() - lastAttack) < attackSpeed)
		return;

	if (const Weapon* _weapon = g_equipment->getWeapon(weapon))
	{
		if (_weapon->interruptSwing() && !canDoAction())
		{
			auto checkAttack = [playerId = getID()]()
			{
				g_game.checkCreatureAttack(playerId);
			};
			SchedulerTask* task = createSchedulerTask(getNextActionTime(), std::move(checkAttack));
			setNextActionTask(task);
		}
		else
		{
			if ((!_weapon->hasExhaustion() || !hasCondition(CONDITION_EXHAUST, EXHAUST_MELEE)) &&
				_weapon->useWeapon(this, weapon, attackedCreature))
			{
				lastAttack = OTSYS_TIME();
			}

			updateWeapon();
		}
	}
	else if (Weapon::useFist(this, attackedCreature))
	{
		lastAttack = OTSYS_TIME();
	}
}

double Player::getGainedExperience(Creature* attacker) const
{
	if (!skillLoss)
		return 0;

	double rate = g_config.getDouble(ConfigManager::RATE_PVP_EXPERIENCE);
	if (rate <= 0)
		return 0;

	Player* attackerPlayer = attacker->getPlayer();
	if (!attackerPlayer || attackerPlayer == this)
		return 0;

	double attackerLevel = (double)attackerPlayer->getLevel();
	double min = g_config.getDouble(ConfigManager::EFP_MIN_THRESHOLD);
	double max = g_config.getDouble(ConfigManager::EFP_MAX_THRESHOLD);

	if ((min > 0.0 && level < (uint32_t)std::floor(attackerLevel * min)) ||
		(max > 0.0 && level > (uint32_t)std::floor(attackerLevel * max)))
	{
		return 0;
	}

	uint32_t a = (uint32_t)std::floor(attackerLevel * 0.9);
	uint32_t b = level;
	uint64_t c = getExperience();

	double base = std::max(0.0, getDamageRatio(attacker) * std::max(0.0, (1.0 - ((double)a / (double)b))) * 0.05 * (double)c);

	return (double)std::max((uint64_t)0, (uint64_t)std::floor(base)) * rate;
}

void Player::onFollowCreature(const Creature* creature)
{
	if (!creature)
		cancelNextWalk = true;
}

void Player::setChaseMode(chaseMode_t mode)
{
	if (chaseMode == mode)
		return;

	chaseMode = mode;

	if (chaseMode == CHASEMODE_FOLLOW)
	{
		if (!followCreature && attackedCreature && !getNoMove())
			setFollowCreature(attackedCreature);
	}
	else if (attackedCreature)
	{
		setFollowCreature(nullptr);
		cancelNextWalk = true;
	}
}

void Player::onWalkAborted()
{
	setNextWalkActionTask(nullptr);
	sendCancelWalk();
}

void Player::onWalkComplete()
{
	if (!walkTask)
		return;

	walkTaskEvent = g_scheduler.addEvent(walkTask);
	walkTask = nullptr;
}

void Player::getCreatureLight(LightInfo& light) const
{
	if (hasCustomFlag(PlayerCustomFlag_HasFullLight))
	{
		light.level = 0xFF;
		light.color = 215;
	}
	else if (internalLight.level > itemsLight.level)
		light = internalLight;
	else
		light = itemsLight;
}

void Player::updateItemsLight(bool internal /*= false*/)
{
	LightInfo maxLight, curLight;
	Item* item = nullptr;

	for (int32_t i = SLOT_FIRST; i < SLOT_LAST; ++i)
	{
		if (!(item = getInventoryItem((slots_t)i)))
			continue;
		if (isInactiveModernHandItem(static_cast<slots_t>(i), item))
			continue;

		item->getLight(curLight);
		if (curLight.level > maxLight.level)
			maxLight = curLight;
	}

	if (maxLight.level != itemsLight.level || maxLight.color != itemsLight.color)
	{
		itemsLight = maxLight;
		if (!internal)
			g_game.changeLight(this);
	}
}

void Player::onAddCondition(ConditionType_t type, bool hadCondition)
{
	Creature::onAddCondition(type, hadCondition);

	if (type == CONDITION_GAMEMASTER)
		return;

	if (getLastPosition().x)
		sendIcons();
}

void Player::onAddCombatCondition(ConditionType_t type, bool)
{
	std::string tmp;

	switch (type)
	{
		case CONDITION_FIRE:
			tmp = "burning";
			break;
		case CONDITION_POISON:
			tmp = "poisoned";
			break;
		case CONDITION_ENERGY:
			tmp = "electrified";
			break;
		case CONDITION_FREEZING:
			tmp = "freezing";
			break;
		case CONDITION_DAZZLED:
			tmp = "dazzled";
			break;
		case CONDITION_CURSED:
			tmp = "cursed";
			break;
		case CONDITION_DROWN:
			tmp = "drowning";
			break;
		case CONDITION_DRUNK:
			tmp = "drunk";
			break;
		case CONDITION_PARALYZE:
			tmp = "paralyzed";
			break;
		case CONDITION_BLEEDING:
			tmp = "bleeding";
			break;
		default:
			break;
	}

	if (!tmp.empty())
		sendTextMessage(MSG_STATUS_DEFAULT, "You are " + tmp + ".");
}

void Player::onEndCondition(ConditionType_t type, ConditionId_t conditionId)
{
	Creature::onEndCondition(type, conditionId);

	if (type == CONDITION_INFIGHT)
	{
		onIdleStatus();
		clearAttacked();

		pzLocked = false;

		// Only remove white skull in Open PvP worlds
		if (g_game.getWorldType(this) == WORLDTYPE_OPEN)
		{
			if (skull < SKULL_RED)
				setSkull(SKULL_NONE);
		}

		// Update skull to spectators
		g_game.updateCreatureSkull(this);
	}

	sendIcons();
}

void Player::onCombatRemoveCondition(const Creature* attacker, Condition* condition)
{
	bool remove = true;

	if (condition->getId() > 0)
	{
		remove = false;

		if (g_game.getWorldType(this, attacker ? attacker->getPlayer() : nullptr) == WORLDTYPE_HARDCORE)
		{
			if (Item* item = getInventoryItem((slots_t)condition->getId()))
			{
				if (random_range(1, 100) < 26)
					g_game.internalRemoveItem(nullptr, item);
			}
		}
	}

	if (remove)
	{
		if (!canDoAction())
		{
			int32_t delay = getNextActionTime(false);
			delay -= (delay % EVENT_CREATURE_THINK_INTERVAL);

			if (delay < 0)
				removeCondition(condition);
			else
				condition->setTicks(delay);
		}
		else
		{
			removeCondition(condition);
		}
	}
}

void Player::onTickCondition(ConditionType_t type, ConditionId_t conditionId, int32_t interval, bool& _remove)
{
	Creature::onTickCondition(type, conditionId, interval, _remove);

	switch (type)
	{
		case CONDITION_HUNTING:
			useStamina(-(interval * g_config.getNumber(ConfigManager::RATE_STAMINA_LOSS)));
			break;

		default:
			break;
	}
}

void Player::onTarget(Creature* target)
{
	Creature::onTarget(target);

	if (target == this)
	{
		addInFightTicks(false);
		return;
	}

	Player* targetPlayer = target->getPlayer();
	if (!targetPlayer)
	{
		addInFightTicks(false);
		return;
	}

	recordXLogPvP();
	targetPlayer->recordXLogPvP();

	// GOD / GM / special flags do NOT generate skulls or PvP restrictions
	if (hasCustomFlag(PlayerCustomFlag_GamemasterPrivileges) || hasFlag(PlayerFlag_NotGainInFight) ||
		hasCustomFlag(PlayerCustomFlag_NotGainSkull))
	{
		addAttacked(targetPlayer);
		addInFightTicks(true);
		return;
	}

	// If target has GM privileges, do NOT generate skulls
	if (targetPlayer->hasCustomFlag(PlayerCustomFlag_GamemasterPrivileges))
	{
		addAttacked(targetPlayer);
		addInFightTicks(true);
		return;
	}

	// If target has higher access, do NOT generate skulls
	if (targetPlayer->getAccess() > getAccess())
	{
		addAttacked(targetPlayer);
		addInFightTicks(true);
		return;
	}

	// Allies and partners no skulls
	if (isAlly(targetPlayer) || isPartner(targetPlayer))
	{
		addAttacked(targetPlayer);
		addInFightTicks(true);
		return;
	}

	WorldType_t worldType = g_game.getWorldType(this, targetPlayer);

	// OPTIONAL PVP no skulls, only infight tracking
	if (worldType == WORLDTYPE_OPTIONAL)
	{
		addAttacked(targetPlayer);
		addInFightTicks(true);
		return;
	}

	// HARDCORE PVP only white skull on attack
	if (worldType == WORLDTYPE_HARDCORE)
	{
		addAttacked(targetPlayer);

		if (getSkull() == SKULL_NONE)
		{
			setSkull(SKULL_WHITE);
			g_game.updateCreatureSkull(this);
		}

		addInFightTicks(true);
		return;
	}

	// OPEN PVP full skull system
	addAttacked(targetPlayer);

	// White skull if both players are clean and not in PvP zone
	if (getSkull() == SKULL_NONE && targetPlayer->getSkull() == SKULL_NONE && !Combat::isInPvpZone(this, targetPlayer))
	{
		setSkull(SKULL_WHITE);
		g_game.updateCreatureSkull(this);
	}

	// PZ lock when attacking skulled players is controlled by config.
	// Clean-player attacks still receive normal PvP PZ lock.
	if (targetPlayer->getSkull() >= SKULL_WHITE)
	{
		addInFightTicks(g_config.getBool(ConfigManager::PZLOCK_ON_ATTACK_SKULLED_PLAYERS));
	}
	else
	{
		addInFightTicks(true);
	}
}

void Player::onSummonTarget(Creature* summon, Creature* target)
{
	Creature::onSummonTarget(summon, target);
	onTarget(target);
}

void Player::onAttacked()
{
	Creature::onAttacked();
	addInFightTicks(false);
}

bool Player::checkLoginDelay() const
{
	return hasLoginProtection() && !hasCustomFlag(PlayerCustomFlag_IgnoreLoginDelay);
}

void Player::onIdleStatus()
{
	Creature::onIdleStatus();

	if (party)
		party->clearPlayerPoints(this);
}

void Player::onPlacedCreature()
{
	if (!g_creatureEvents->playerLogin(this))
		kick(true, true);
}

void Player::onTargetDrain(Creature* target, int32_t points)
{
	if (points < 0)
		return;

	Creature::onTargetDrain(target, points);

	if (party && target && (!target->getMaster() || !target->getMaster()->getPlayer()) && target->getMonster() &&
		target->getMonster()->isHostile())
	{
		party->addPlayerDamageMonster(this, points);
	}
}

void Player::onSummonTargetDrain(Creature* summon, Creature* target, int32_t points)
{
	if (points < 0)
		return;

	Creature::onSummonTargetDrain(summon, target, points);

	if (party && target && (!target->getMaster() || !target->getMaster()->getPlayer()) && target->getMonster() &&
		target->getMonster()->isHostile())
	{
		party->addPlayerDamageMonster(this, points);
	}
}

void Player::onTargetGain(Creature* target, int32_t points)
{
	Creature::onTargetGain(target, points);

	if (!target || !party)
		return;

	Player* tmpPlayer = nullptr;

	if (target->getPlayer())
		tmpPlayer = target->getPlayer();
	else if (target->getMaster() && target->getMaster()->getPlayer())
		tmpPlayer = target->getMaster()->getPlayer();

	if (isPartner(tmpPlayer))
		party->addPlayerHealedMember(this, points);
}

void Player::onUpdateQuest()
{
	sendTextMessage(MSG_EVENT_ADVANCE, "Your quest log has been updated.");
}

GuildEmblems_t Player::getGuildEmblem(const Creature* creature) const
{
	const Player* player = creature->getPlayer();

	if (!player || !player->hasEnemy())
		return Creature::getGuildEmblem(creature);

	if (player->isEnemy(this, false))
		return GUILDEMBLEM_ENEMY;

	return (player->getGuildId() == guildId ? GUILDEMBLEM_ALLY : GUILDEMBLEM_NEUTRAL);
}

bool Player::getEnemy(const Player* player, War_t& data) const
{
	if (!guildId || !player || player->isRemoved())
		return false;

	uint32_t guild = player->getGuildId();
	if (!guild)
		return false;

	auto it = warMap.find(guild);
	if (it == warMap.end())
		return false;

	data = it->second;
	return true;
}

bool Player::isEnemy(const Player* player, bool allies) const
{
	if (!guildId || !player || player->isRemoved())
		return false;

	uint32_t guild = player->getGuildId();
	if (!guild)
		return false;

	return !warMap.empty() &&
		(((g_game.getWorldType(this, player) != WORLDTYPE_OPTIONAL || g_config.getBool(ConfigManager::OPTIONAL_WAR_ATTACK_ALLY)) &&
			allies && guildId == guild) ||
			warMap.find(guild) != warMap.end());
}

bool Player::isAlly(const Player* player) const
{
	return !warMap.empty() && player && player->getGuildId() == guildId;
}

bool Player::onKilledCreature(Creature* target, DeathEntry& entry)
{
	if (!Creature::onKilledCreature(target, entry))
		return false;

	if (hasFlag(PlayerFlag_NotGenerateLoot))
		target->setDropLoot(LOOT_DROP_NONE);

	Condition* condition = nullptr;

	if (target->getMonster() && !target->isPlayerSummon() && !hasFlag(PlayerFlag_HasInfiniteStamina) &&
		(condition =
			Condition::createCondition(CONDITIONID_DEFAULT, CONDITION_HUNTING, g_config.getNumber(ConfigManager::HUNTING_DURATION))))
	{
		addCondition(condition);
	}

	if (hasFlag(PlayerFlag_NotGainInFight) || getZone() != target->getZone())
		return true;

	Player* targetPlayer = target->getPlayer();

	if (!targetPlayer || Combat::isInPvpZone(this, targetPlayer) || isPartner(targetPlayer) || isAlly(targetPlayer))
	{
		return true;
	}

	War_t enemy;

	if (targetPlayer->getEnemy(this, enemy))
	{
		if (entry.isLast())
			IOGuild::getInstance()->updateWar(enemy);

		entry.setWar(enemy);
	}

	if (targetPlayer)
	{
		CreatureEventList killEvents = getCreatureEvents(CREATURE_EVENT_NOCOUNTFRAG);

		for (const auto& event : killEvents)
		{
			if (!event->executeNoCountFragArea(this, target))
				return true;
		}

		if (!g_config.getBool(ConfigManager::ADD_FRAG_SAMEIP))
		{
			if (this->getIP() == targetPlayer->getIP())
				return true;
		}
	}

	if (!entry.isJustify() || !hasCondition(CONDITION_INFIGHT))
		return true;

	WorldType_t worldType = g_game.getWorldType(this, targetPlayer);

	// OPTIONAL PVP no skulls, no frags
	if (worldType == WORLDTYPE_OPTIONAL)
		return true;

	// HARDCORE PVP no frags, only white skull if kill was unprovoked
	if (worldType == WORLDTYPE_HARDCORE)
	{
		if (!targetPlayer->hasAttacked(this) && getSkull() == SKULL_NONE)
		{
			setSkull(SKULL_WHITE);
			g_game.updateCreatureSkull(this);
		}

		return true;
	}

	if (!targetPlayer->hasAttacked(this) && target->getSkull() == SKULL_NONE && targetPlayer != this &&
		(addUnjustifiedKill(targetPlayer, !enemy.war) || entry.isLast()))
	{
		entry.setUnjustified();
	}

	if (entry.isLast())
		addInFightTicks(true, g_config.getNumber(ConfigManager::WHITE_SKULL_TIME));

	return true;
}

bool Player::gainExperience(double& gainExp, Creature* target)
{
	if (!rateExperience(gainExp, target))
		return false;

	if (Spectators::rewardsConfig.enabled && client->getBonusMode() == CAST_BONUS_EXPERIENCE)
	{
		if (client->isBroadcasting())
		{
			gainExp *= client->getOwnerExperienceMultiplier();
		}
	}

	if (g_config.getBool(ConfigManager::RESET_SYSTEM_ENABLE) && getReset() > 0)
		gainExp *= 1 + ((getReset() / 100.0) * 2);

	if (gainExp >= level)
	{
		if (Condition* condition = Condition::createCondition(CONDITIONID_DEFAULT, CONDITION_SOUL, 4 * 60 * 1000))
		{
			condition->setParam(CONDITIONPARAM_SOULGAIN, vocation->getGainAmount(GAIN_SOUL));
			condition->setParam(CONDITIONPARAM_SOULTICKS, vocation->getGainTicks(GAIN_SOUL) * 1000);
			addCondition(condition);
		}
	}

	addExperience((uint64_t)gainExp);
	return true;
}

bool Player::rateExperience(double& gainExp, Creature* target)
{
	if (hasFlag(PlayerFlag_NotGainExperience) || gainExp <= 0)
		return false;

	if (target->getPlayer())
		return true;

	gainExp *= rates[SKILL__LEVEL] * g_game.getExperienceStage(level, vocation->getExperienceMultiplier());

	if (!hasFlag(PlayerFlag_HasInfiniteStamina))
	{
		int32_t minutes = getStaminaMinutes();

		if (minutes >= g_config.getNumber(ConfigManager::STAMINA_LIMIT_TOP))
		{
			if (isPremium() || !g_config.getBool(ConfigManager::STAMINA_BONUS_PREMIUM))
				gainExp *= g_config.getDouble(ConfigManager::RATE_STAMINA_ABOVE);
		}
		else if (minutes < g_config.getNumber(ConfigManager::STAMINA_LIMIT_BOTTOM) && minutes > 0)
		{
			gainExp *= g_config.getDouble(ConfigManager::RATE_STAMINA_UNDER);
		}
		else if (minutes <= 0)
		{
			gainExp = 0;
		}
	}
	else if (isPremium() || !g_config.getBool(ConfigManager::STAMINA_BONUS_PREMIUM))
	{
		gainExp *= g_config.getDouble(ConfigManager::RATE_STAMINA_ABOVE);
	}

	return true;
}

void Player::onGainExperience(double& gainExp, Creature* target, bool multiplied)
{
	uint64_t tmp = experience;

	if (party && party->isSharedExperienceEnabled() && party->isSharedExperienceActive())
	{
		party->shareExperience(gainExp, target, multiplied);
		rateExperience(gainExp, target);
		return;
	}

	if (gainExperience(gainExp, target))
		Creature::onGainExperience(gainExp, target, true);

	CreatureEventList advanceEvents = getCreatureEvents(CREATURE_EVENT_ADVANCE);
	for (auto it = advanceEvents.begin(); it != advanceEvents.end(); ++it)
		(*it)->executeAdvance(this, SKILL__EXPERIENCE, tmp, experience);
}

void Player::onGainSharedExperience(double& gainExp, Creature* target, bool)
{
	if (gainExperience(gainExp, target))
		Creature::onGainSharedExperience(gainExp, target, true);
}

bool Player::isImmune(CombatType_t type) const
{
	return hasCustomFlag(PlayerCustomFlag_IsImmune) || Creature::isImmune(type);
}

bool Player::isImmune(ConditionType_t type) const
{
	return hasCustomFlag(PlayerCustomFlag_IsImmune) || Creature::isImmune(type);
}

bool Player::isProtected() const
{
	return (vocation && vocation->isProtected()) || hasCustomFlag(PlayerCustomFlag_IsProtected) ||
		level < g_config.getNumber(ConfigManager::PROTECTION_LEVEL);
}

bool Player::isAttackable() const
{
	return !hasFlag(PlayerFlag_CannotBeAttacked) && !isAccountManager();
}

void Player::changeHealth(int32_t healthChange)
{
	Creature::changeHealth(healthChange);
	sendStats();
}

void Player::changeMana(int32_t manaChange)
{
	if (!hasFlag(PlayerFlag_HasInfiniteMana))
		Creature::changeMana(manaChange);

	sendStats();
}

void Player::changeSoul(int32_t soulChange)
{
	if (!hasFlag(PlayerFlag_HasInfiniteSoul))
		soul = static_cast<int32_t>(std::max<int64_t>(std::numeric_limits<int32_t>::min(),
			std::min<int64_t>(soulMax, static_cast<int64_t>(soul) + soulChange)));

	sendStats();
}

bool Player::removeOutfitAttributes()
{
	if (!outfitAttributes)
		return true;

	const uint32_t outfitId = Outfits::getInstance()->getOutfitId(defaultOutfit.lookType);
	if (!Outfits::getInstance()->removeAttributes(getID(), outfitId, sex, defaultOutfit.lookAddons))
	{
		std::clog << "[Error - Player::removeOutfitAttributes] Cannot remove outfit attributes for " << getName() << std::endl;
		return false;
	}

	outfitAttributes = false;
	return true;
}

void Player::applyOutfitAttributes()
{
	const uint32_t outfitId = Outfits::getInstance()->getOutfitId(defaultOutfit.lookType);
	outfitAttributes = Outfits::getInstance()->addAttributes(getID(), outfitId, sex, defaultOutfit.lookAddons);
}

bool Player::changeOutfit(Outfit_t outfit, bool checkList)
{
	uint32_t outfitId = Outfits::getInstance()->getOutfitId(outfit.lookType);

	if (checkList && (!canWearOutfit(outfitId, outfit.lookAddons) || !requestedOutfit))
		return false;

	requestedOutfit = false;

	if (!removeOutfitAttributes())
		return false;

	defaultOutfit = outfit;
	outfitAttributes = Outfits::getInstance()->addAttributes(getID(), outfitId, sex, defaultOutfit.lookAddons);

	return true;
}

bool Player::canWearOutfit(uint32_t outfitId, uint32_t addons)
{
	auto it = outfits.find(outfitId);

	if (it == outfits.end() || (it->second.isPremium && !isPremium()) || getAccess() < it->second.accessLevel ||
		(!it->second.groups.empty() && std::find(it->second.groups.begin(), it->second.groups.end(), groupId) == it->second.groups.end()) ||
		((it->second.addons & addons) != addons && !hasCustomFlag(PlayerCustomFlag_CanWearAllAddons)))
	{
		return false;
	}

	if (it->second.storageId.empty())
		return true;

	std::string value;
	getStorage(it->second.storageId, value);

	if (value == it->second.storageValue)
		return true;

	int32_t intValue = atoi(value.c_str());
	if (!intValue && value != "0")
		return false;

	int32_t tmp = atoi(it->second.storageValue.c_str());
	if (!tmp && it->second.storageValue != "0")
		return false;

	return intValue >= tmp;
}

bool Player::addOutfit(uint32_t outfitId, uint32_t addons)
{
	Outfit outfit;

	if (!Outfits::getInstance()->getOutfit(outfitId, sex, outfit))
		return false;

	auto it = outfits.find(outfitId);

	if (it != outfits.end())
		outfit.addons |= it->second.addons;

	outfit.addons |= addons;
	outfits[outfitId] = outfit;

	return true;
}

bool Player::removeOutfit(uint32_t outfitId, uint32_t addons)
{
	auto it = outfits.find(outfitId);

	if (it == outfits.end())
		return false;

	bool update = false;

	if (addons == 0xFF)
	{
		if (it->second.lookType == defaultOutfit.lookType)
		{
			outfits.erase(it);

			if ((it = outfits.begin()) != outfits.end())
				defaultOutfit.lookType = it->second.lookType;

			update = true;
		}
		else
		{
			outfits.erase(it);
		}
	}
	else
	{
		update = it->second.lookType == defaultOutfit.lookType;
		it->second.addons &= ~addons;
	}

	if (update)
		g_game.internalCreatureChangeOutfit(this, defaultOutfit, true);

	return true;
}

void Player::generateReservedStorage()
{
	uint32_t key = PSTRG_OUTFITSID_RANGE_START + 1;
	const OutfitMap& defaultOutfits = Outfits::getInstance()->getOutfits(sex);

	for (auto it = outfits.begin(); it != outfits.end(); ++it)
	{
		auto dit = defaultOutfits.find(it->first);

		if (dit == defaultOutfits.end() || (dit->second.isDefault && ((dit->second.addons & it->second.addons) == it->second.addons)))
		{
			continue;
		}

		std::ostringstream k, v;
		k << key++;
		v << ((it->first << 16) | (it->second.addons & 0xFF));

		storageMap[k.str()] = v.str();

		if (key <= PSTRG_OUTFITSID_RANGE_START + PSTRG_OUTFITSID_RANGE_SIZE)
			continue;

		std::clog << "[Warning - Player::genReservedStorageRange] Player " << getName() << " with more than 500 outfits!" << std::endl;
		break;
	}
}

void Player::setSex(uint16_t newSex)
{
	sex = newSex;
	const OutfitMap& defaultOutfits = Outfits::getInstance()->getOutfits(sex);

	for (auto it = defaultOutfits.begin(); it != defaultOutfits.end(); ++it)
	{
		if (it->second.isDefault)
			addOutfit(it->first, it->second.addons);
	}
}

Skulls_t Player::getSkull() const
{
	if (hasFlag(PlayerFlag_NotGainInFight) || hasCustomFlag(PlayerCustomFlag_NotGainSkull))
	{
		return SKULL_NONE;
	}

	return skull;
}

Skulls_t Player::getSkullType(const Creature* creature) const
{
	if (const Player* player = creature->getPlayer())
	{
		WorldType_t worldType = g_game.getWorldType(this, player);

		// OPTIONAL PVP no skulls at all
		if (worldType == WORLDTYPE_OPTIONAL)
			return SKULL_NONE;

		// HARDCORE PVP only white skull if player attacked you
		if (worldType == WORLDTYPE_HARDCORE)
		{
			if (player->hasAttacked(this) && !this->hasAttacked(player) && !player->isEnemy(this, false))
			{
				return SKULL_WHITE;
			}

			// No other skulls exist in Hardcore
			return Creature::getSkullType(creature);
		}

		if ((player == this || (skull != SKULL_NONE && player->getSkull() < SKULL_RED)) && player->hasAttacked(this) &&
			!player->isEnemy(this, false))
		{
			return SKULL_YELLOW;
		}

		if (player->getSkull() == SKULL_NONE && (isPartner(player) || isAlly(player)))
		{
			return SKULL_GREEN;
		}
	}

	return Creature::getSkullType(creature);
}

bool Player::hasAttacked(const Player* attacked) const
{
	if (hasFlag(PlayerFlag_NotGainInFight) || !attacked)
		return false;

	uint32_t attackedId = attacked->getID();
	return attackedSet.find(attackedId) != attackedSet.end();
}

void Player::addAttacked(const Player* attacked)
{
	// Original restrictions
	if (hasFlag(PlayerFlag_NotGainInFight) || !attacked || attacked == this)
		return;

	// GM/GOD flags do NOT register aggression
	if (hasCustomFlag(PlayerCustomFlag_GamemasterPrivileges) || hasCustomFlag(PlayerCustomFlag_NotGainSkull))
	{
		return;
	}

	// Target has GM/GOD privileges do NOT register aggression
	if (attacked->hasCustomFlag(PlayerCustomFlag_GamemasterPrivileges))
		return;

	// Higher access do NOT register aggression
	if (attacked->getAccess() > getAccess())
		return;

	// Allies / partners do NOT register aggression
	if (isAlly(attacked) || isPartner(attacked))
		return;

	// PvP mode logic
	WorldType_t worldType = g_game.getWorldType(this, attacked);

	// OPTIONAL PVP do NOT register aggression
	if (worldType == WORLDTYPE_OPTIONAL)
		return;

	// HARDCORE PVP register aggression (needed for white skull logic)
	// but does NOT generate frags later
	// so we allow addAttacked() here
	// (no return)

	// OPEN PVP full aggression tracking
	uint32_t attackedId = attacked->getID();
	if (attackedSet.find(attackedId) == attackedSet.end())
		attackedSet.insert(attackedId);
}

void Player::setSkullEnd(time_t _time, bool login, Skulls_t _skull)
{
	if (g_game.getWorldType(this) != WORLDTYPE_OPEN || hasFlag(PlayerFlag_NotGainInFight) || hasCustomFlag(PlayerCustomFlag_NotGainSkull))
	{
		return;
	}

	bool requireUpdate = false;

	if (_time > time(nullptr))
	{
		requireUpdate = true;
		setSkull(_skull);
	}
	else if (skull == _skull)
	{
		requireUpdate = true;
		setSkull(SKULL_NONE);
		_time = 0;
	}

	if (requireUpdate)
	{
		skullEnd = _time;
		if (!login)
			g_game.updateCreatureSkull(this);
	}
}

bool Player::addUnjustifiedKill(const Player* attacked, bool countNow)
{
	if (!g_config.getBool(ConfigManager::USE_FRAG_HANDLER) || hasFlag(PlayerFlag_NotGainInFight) ||
		g_game.getWorldType(this, attacked) != WORLDTYPE_OPEN || hasCustomFlag(PlayerCustomFlag_NotGainUnjustified) ||
		hasCustomFlag(PlayerCustomFlag_NotGainSkull))
	{
		return false;
	}

	if (countNow)
	{
		char buffer[90];
		sprintf(buffer, "Warning! The murder of %s was not justified.", attacked->getName().c_str());
		sendTextMessage(MSG_STATUS_WARNING, buffer);
	}

	time_t now = time(nullptr);
	time_t first = now - g_config.getNumber(ConfigManager::FRAG_LIMIT);
	time_t second = now - g_config.getNumber(ConfigManager::FRAG_SECOND_LIMIT);

	std::vector<time_t> dateList;
	IOLoginData::getInstance()->getUnjustifiedDates(guid, dateList, now);

	if (countNow)
		dateList.push_back(now);

	uint32_t fc = 0, sc = 0, tc = dateList.size();

	for (auto it = dateList.begin(); it != dateList.end(); ++it)
	{
		if (second > 0 && *it > second)
			sc++;

		if (first > 0 && *it > first)
			fc++;
	}

	uint32_t f = g_config.getNumber(ConfigManager::RED_LIMIT);
	uint32_t s = g_config.getNumber(ConfigManager::RED_SECOND_LIMIT);
	uint32_t t = g_config.getNumber(ConfigManager::RED_THIRD_LIMIT);

	if (skull < SKULL_RED && ((f > 0 && fc >= f) || (s > 0 && sc >= s) || (t > 0 && tc >= t)))
	{
		setSkullEnd(now + g_config.getNumber(ConfigManager::RED_SKULL_LENGTH), false, SKULL_RED);
	}

	if (!g_config.getBool(ConfigManager::USE_BLACK_SKULL))
	{
		f += g_config.getNumber(ConfigManager::BAN_LIMIT);
		s += g_config.getNumber(ConfigManager::BAN_SECOND_LIMIT);
		t += g_config.getNumber(ConfigManager::BAN_THIRD_LIMIT);

		if ((f <= 0 || fc < f) && (s <= 0 || sc < s) && (t <= 0 || tc < t))
		{
			return true;
		}

		if (!IOBan::getInstance()->addAccountBanishment(accountId, now + g_config.getNumber(ConfigManager::KILLS_BAN_LENGTH), 28,
				ACTION_BANISHMENT, "Player Killing (automatic)", 0, guid))
		{
			return true;
		}

		sendTextMessage(MSG_INFO_DESCR, "You have been banished.");
		g_game.addMagicEffect(getPosition(), MAGIC_EFFECT_WRAPS_GREEN);

		auto kickPlayer = [playerId = getID()]()
		{
			g_game.kickPlayer(playerId, false);
		};
		g_scheduler.addEvent(createSchedulerTask(1000, std::move(kickPlayer)));
	}
	else
	{
		f += g_config.getNumber(ConfigManager::BLACK_LIMIT);
		s += g_config.getNumber(ConfigManager::BLACK_SECOND_LIMIT);
		t += g_config.getNumber(ConfigManager::BLACK_THIRD_LIMIT);

		if (skull < SKULL_BLACK && ((f > 0 && fc >= f) || (s > 0 && sc >= s) || (t > 0 && tc >= t)))
		{
			setSkullEnd(now + g_config.getNumber(ConfigManager::BLACK_SKULL_LENGTH), false, SKULL_BLACK);

			setAttackedCreature(nullptr);
			destroySummons();
		}
	}

	return true;
}

bool Player::setPromotionLevel(uint32_t pLevel)
{
	uint32_t newVocationId = vocationId;
	uint32_t newPromotionLevel = promotionLevel;
	if (pLevel > promotionLevel)
	{
		uint32_t tmpLevel = 0;
		uint32_t currentVoc = vocationId;
		std::set<uint32_t> visited{currentVoc};

		for (uint32_t i = promotionLevel; i < pLevel; ++i)
		{
			const int32_t promotedVocation = Vocations::getInstance()->getPromotedVocation(currentVoc);
			if (promotedVocation < 1)
				break;
			currentVoc = static_cast<uint32_t>(promotedVocation);
			if (!visited.insert(currentVoc).second)
			{
				std::clog << "[Error - Player::setPromotionLevel] Cyclic promotion chain for " << getName() << "." << std::endl;
				return false;
			}

			tmpLevel++;

			if (!Vocations::getInstance()->hasVocation(currentVoc))
			{
				std::clog << "[Error - Player::setPromotionLevel] Invalid vocation " << currentVoc << " for " << getName() << "." << std::endl;
				return false;
			}
			Vocation* voc = Vocations::getInstance()->getVocation(currentVoc);

			if (voc->isPremiumNeeded() && !isPremium() && g_config.getBool(ConfigManager::PREMIUM_FOR_PROMOTION))
			{
				continue;
			}

			newVocationId = currentVoc;
		}

		newPromotionLevel += tmpLevel;
	}
	else if (pLevel < promotionLevel)
	{
		uint32_t tmpLevel = 0;
		uint32_t currentVoc = vocationId;
		std::set<uint32_t> visited{currentVoc};

		for (uint32_t i = pLevel; i < promotionLevel; ++i)
		{
			if (currentVoc != VOCATION_NONE && !Vocations::getInstance()->hasVocation(currentVoc))
			{
				std::clog << "[Error - Player::setPromotionLevel] Invalid vocation " << currentVoc << " for " << getName() << "." << std::endl;
				return false;
			}
			Vocation* voc = Vocations::getInstance()->getVocation(currentVoc);

			if (voc->getFromVocation() == currentVoc)
				break;

			tmpLevel++;
			currentVoc = voc->getFromVocation();
			if (!visited.insert(currentVoc).second)
			{
				std::clog << "[Error - Player::setPromotionLevel] Cyclic demotion chain for " << getName() << "." << std::endl;
				return false;
			}

			if (voc->isPremiumNeeded() && !isPremium() && g_config.getBool(ConfigManager::PREMIUM_FOR_PROMOTION))
			{
				continue;
			}

			newVocationId = currentVoc;
		}

		newPromotionLevel -= tmpLevel;
	}

	if (!setVocation(newVocationId))
		return false;
	promotionLevel = newPromotionLevel;
	return true;
}

uint16_t Player::getBlessings() const
{
	if (!g_config.getBool(ConfigManager::BLESSINGS) || (!isPremium() && g_config.getBool(ConfigManager::BLESSING_ONLY_PREMIUM)))
	{
		return 0;
	}

	uint16_t blessingCount = 0;
	for (int16_t i = 0; i < 16; ++i)
	{
		if (hasBlessing(i))
			blessingCount++;
	}

	return blessingCount;
}

uint64_t Player::getLostExperience() const
{
	int32_t blessingCount = getBlessings();
	int32_t deathLosePercentCFG = lossPercent[LOSS_EXPERIENCE];
	int32_t deathLossPercent = 100;

	int64_t lossTotalExp = (((double)(level + 50) / 100) * 50) * ((level * level) - (5 * level) + 8);

	const int32_t blessingReduction = g_config.getNumber(ConfigManager::BLESS_REDUCTION);
	deathLossPercent = std::max<int32_t>(14, deathLossPercent - (blessingCount * blessingReduction));

	if (isPromoted())
		deathLossPercent = std::max<int32_t>(14, deathLossPercent - 30);

	if (level <= 23)
	{
		return (int64_t)((((double)experience * 0.10) * ((double)deathLossPercent / 100.0)) * ((double)deathLosePercentCFG / 100.0));
	}
	else
	{
		return (int64_t)((lossTotalExp * ((double)deathLossPercent / 100.0)) * ((double)deathLosePercentCFG / 100.0));
	}
}

uint32_t Player::getAttackSpeed() const
{
	int32_t modifiers = 0;

	if (outfitAttributes)
	{
		const int32_t attackSpeed = Outfits::getInstance()->getOutfitAttackSpeed(
			defaultOutfit.lookType, sex, defaultOutfit.lookAddons, vocation->getId());
		if (attackSpeed == -1)
			return 0;

		modifiers += attackSpeed;
	}

	Item* _weapon = weapon;

	if (!_weapon || _weapon->getWeaponType() == WEAPON_AMMO)
		_weapon = const_cast<Player*>(this)->getWeapon(true);

	uint32_t calculatedBaseSpeed = (_weapon && _weapon->getAttackSpeed() != 0)
		? _weapon->getAttackSpeed()
		: static_cast<uint32_t>(vocation->getAttackSpeed() / std::max<size_t>(1, getWeapons().size()));

	return calculatedBaseSpeed + modifiers;
}

void Player::learnInstantSpell(const std::string& spellName)
{
	if (!hasLearnedInstantSpell(spellName))
		learnedInstantSpellList.push_back(spellName);
}

void Player::unlearnInstantSpell(const std::string& spellName)
{
	if (!hasLearnedInstantSpell(spellName))
		return;

	auto it = std::find(learnedInstantSpellList.begin(), learnedInstantSpellList.end(), spellName);

	if (it != learnedInstantSpellList.end())
		learnedInstantSpellList.erase(it);
}

bool Player::hasLearnedInstantSpell(const std::string& spellName) const
{
	if (hasFlag(PlayerFlag_CannotUseSpells))
		return false;

	if (hasFlag(PlayerFlag_IgnoreSpellCheck))
		return true;

	for (const auto& spell : learnedInstantSpellList)
	{
		if (iequals(spell, spellName))
			return true;
	}

	return false;
}

bool Player::isGuildInvited(uint32_t invitedGuildId) const
{
	for (const auto& invitationId : invitationsList)
	{
		if (invitationId == invitedGuildId)
			return true;
	}
	return false;
}

void Player::leaveGuild()
{
	warMap.clear();
	g_game.updateCreatureEmblem(this);
	g_chat.removeUserFromChannel(this, CHANNEL_GUILD);
	sendClosePrivate(CHANNEL_GUILD);

	guildLevel = GUILDLEVEL_NONE;
	guildId = rankId = 0;
	guildName.clear();
	rankName.clear();
	guildNick.clear();
}

bool Player::isPremium() const
{
	if (g_config.getBool(ConfigManager::FREE_PREMIUM) || hasFlag(PlayerFlag_IsAlwaysPremium))
	{
		return true;
	}

	return premiumDays != 0;
}

void Player::addPremiumDays(int32_t days)
{
	if (premiumDays < GRATIS_PREMIUM)
	{
		Account accountData = IOLoginData::getInstance()->loadAccount(accountId);

		const auto adjustedDays = [days](int32_t current)
		{
			return static_cast<int32_t>(std::max<int64_t>(0, std::min<int64_t>(GRATIS_PREMIUM - 1, static_cast<int64_t>(current) + days)));
		};
		accountData.premiumDays = static_cast<uint16_t>(adjustedDays(accountData.premiumDays));
		premiumDays = adjustedDays(premiumDays);

		IOLoginData::getInstance()->saveAccount(accountData);
	}
}

bool Player::setGuildLevel(GuildLevel_t newLevel, uint32_t rank /*= 0*/)
{
	std::string rankNameValue;

	if (!IOGuild::getInstance()->getRankEx(rank, rankNameValue, guildId, newLevel))
		return false;

	guildLevel = newLevel;
	rankName = rankNameValue;
	rankId = rank;
	return true;
}

void Player::setGroupId(int32_t newId)
{
	if (newId >= 0 && Groups::getInstance()->hasGroup(static_cast<uint32_t>(newId)))
	{
		groupId = newId;
		group = Groups::getInstance()->getGroup(static_cast<uint32_t>(newId));
	}
	else
	{
		groupId = 0;
		group = Groups::getInstance()->getGroup(0);
	}
}

void Player::setGroup(Group* newGroup)
{
	if (!newGroup)
		return;

	group = newGroup;
	groupId = group->getId();
}

PartyShields_t Player::getPartyShield(const Creature* creature) const
{
	const Player* player = creature->getPlayer();
	if (!player)
		return Creature::getPartyShield(creature);

	if (party)
	{
		if (party->getLeader() == player)
		{
			if (!party->isSharedExperienceActive())
				return SHIELD_YELLOW;

			if (party->isSharedExperienceEnabled())
				return SHIELD_YELLOW_SHAREDEXP;

			if (party->canUseSharedExperience(player))
				return SHIELD_YELLOW_NOSHAREDEXP;

			return SHIELD_YELLOW_NOSHAREDEXP_BLINK;
		}

		if (party->isPlayerMember(player))
		{
			if (!party->isSharedExperienceActive())
				return SHIELD_BLUE;

			if (party->isSharedExperienceEnabled())
				return SHIELD_BLUE_SHAREDEXP;

			if (party->canUseSharedExperience(player))
				return SHIELD_BLUE_NOSHAREDEXP;

			return SHIELD_BLUE_NOSHAREDEXP_BLINK;
		}

		if (isInviting(player))
			return SHIELD_WHITEBLUE;
	}

	if (player->isInviting(this))
		return SHIELD_WHITEYELLOW;

	if (g_game.getWorldType(nullptr) != g_game.getWorldType(player) && player != this)
		return SHIELD_YELLOW;

	return SHIELD_NONE;
}

bool Player::isInviting(const Player* player) const
{
	if (!player || player->isRemoved() || !party || party->getLeader() != this)
		return false;

	return party->isPlayerInvited(player);
}

bool Player::isPartner(const Player* player) const
{
	return player && player->getParty() && player->getParty() == party;
}

bool Player::getHideHealth() const
{
	if (hasFlag(PlayerFlag_HideHealth))
		return true;

	return hideHealth;
}

void Player::sendPlayerIcons(Player* player)
{
	sendCreatureShield(player);
	sendCreatureSkull(player);
}

bool Player::addPartyInvitation(Party* invitedParty)
{
	if (!invitedParty)
		return false;

	auto it = std::find(invitePartyList.begin(), invitePartyList.end(), invitedParty);
	if (it != invitePartyList.end())
		return false;

	invitePartyList.push_back(invitedParty);
	return true;
}

bool Player::removePartyInvitation(Party* invitedParty)
{
	if (!invitedParty)
		return false;

	auto it = std::find(invitePartyList.begin(), invitePartyList.end(), invitedParty);
	if (it != invitePartyList.end())
	{
		invitePartyList.erase(it);
		return true;
	}
	return false;
}

void Player::clearPartyInvitations()
{
	if (invitePartyList.empty())
		return;

	PartyList invitedParties(invitePartyList.begin(), invitePartyList.end());
	invitePartyList.clear();

	for (Party* p : invitedParties)
		p->removeInvite(this);
}

void Player::increaseCombatValues(int32_t& min, int32_t& max, bool useCharges, bool countWeapon)
{
	if (min > 0)
		min = (int32_t)(min * vocation->getMultiplier(MULTIPLIER_HEALING));
	else
		min = (int32_t)(min * vocation->getMultiplier(MULTIPLIER_MAGIC));

	if (max > 0)
		max = (int32_t)(max * vocation->getMultiplier(MULTIPLIER_HEALING));
	else
		max = (int32_t)(max * vocation->getMultiplier(MULTIPLIER_MAGIC));

	int32_t minValue = 0, maxValue = 0;

	for (int32_t i = SLOT_FIRST; i < SLOT_LAST; ++i)
	{
		Item* item = getInventoryItem((slots_t)i);

		if (!item || item->isRemoved() || isInactiveModernHandItem(static_cast<slots_t>(i), item) ||
			(g_equipment->hasEquipEvent(item) && !isItemAbilityEnabled((slots_t)i)))
		{
			continue;
		}

		const ItemType& it = Item::items[item->getID()];
		if (!it.hasAbilities())
			continue;

		if (min > 0)
		{
			minValue += it.abilities->increment[HEALING_VALUE];

			if (it.abilities->increment[HEALING_PERCENT])
				min = (int32_t)std::ceil((double)min * it.abilities->increment[HEALING_PERCENT] / 100.0);
		}
		else
		{
			minValue -= it.abilities->increment[MAGIC_VALUE];

			if (it.abilities->increment[MAGIC_PERCENT])
				min = (int32_t)std::ceil((double)min * it.abilities->increment[MAGIC_PERCENT] / 100.0);
		}

		if (max > 0)
		{
			maxValue += it.abilities->increment[HEALING_VALUE];

			if (it.abilities->increment[HEALING_PERCENT])
				max = (int32_t)std::ceil((double)max * it.abilities->increment[HEALING_PERCENT] / 100.0);
		}
		else
		{
			maxValue -= it.abilities->increment[MAGIC_VALUE];

			if (it.abilities->increment[MAGIC_PERCENT])
				max = (int32_t)std::ceil((double)max * it.abilities->increment[MAGIC_PERCENT] / 100.0);
		}

		bool removeCharges = false;

		for (int32_t j = INCREMENT_FIRST; j <= INCREMENT_LAST; ++j)
		{
			if (it.abilities->increment[(Increment_t)j])
			{
				removeCharges = true;
				break;
			}
		}

		if (useCharges && removeCharges && (countWeapon || item != weapon) && item->hasCharges())
		{
			g_game.transformItem(item, item->getID(), std::max<int32_t>(0, item->getCharges() - 1));
		}
	}

	min += minValue;
	max += maxValue;
}

bool Player::transferMoneyTo(const std::string& targetName, uint64_t amount)
{
	if (!g_config.getBool(ConfigManager::BANK_SYSTEM) || amount > balance)
		return false;

	Player* target = g_game.getPlayerByNameEx(targetName);
	if (!target)
		return false;

	balance -= amount;
	target->balance += amount;

	if (target->isVirtual())
	{
		IOLoginData::getInstance()->savePlayer(target);
		delete target;
	}

	return true;
}

void Player::sendCritical() const
{
	if (g_config.getBool(ConfigManager::DISPLAY_CRITICAL_HIT))
		g_game.addAnimatedText(getPosition(), COLOR_DARKRED, "CRITICAL!");
}

void Player::addAutoLoot(uint16_t itemId)
{
	if (!g_config.getBool(ConfigManager::AUTOLOOT_ENABLE_SYSTEM))
		return;

	if (checkAutoLoot(itemId))
		return;

	AutoLoot.emplace_back(itemId);
}

void Player::removeAutoLoot(uint16_t itemId)
{
	if (!g_config.getBool(ConfigManager::AUTOLOOT_ENABLE_SYSTEM))
		return;

	if (!checkAutoLoot(itemId))
		return;

	auto it = std::find(AutoLoot.begin(), AutoLoot.end(), itemId);
	if (it != AutoLoot.end())
		AutoLoot.erase(it);
}

bool Player::limitAutoLoot()
{
	if (!g_config.getBool(ConfigManager::AUTOLOOT_ENABLE_SYSTEM))
		return false;

	uint16_t max_items = g_config.getNumber(ConfigManager::AUTOLOOT_MAXITEM);
	uint16_t max_allowed =
		isPremium() ? g_config.getNumber(ConfigManager::AUTOLOOT_MAXPREMIUM) : g_config.getNumber(ConfigManager::AUTOLOOT_MAXFREE);

	std::list<uint16_t> lootList = getAutoLoot();
	uint16_t lootsize = lootList.size();

	std::string moneyIds = g_config.getString(ConfigManager::AUTOLOOT_MONEYIDS);
	StringVec strVector = explodeString(moneyIds, ";");
	lootsize -= strVector.size();

	if (max_allowed > 0)
		return lootsize >= max_allowed;

	return lootsize >= max_items;
}

bool Player::checkAutoLoot(uint16_t itemId)
{
	if (!g_config.getBool(ConfigManager::AUTOLOOT_ENABLE_SYSTEM))
		return false;

	if (Item::items[itemId].isContainer())
		return false;

	std::string blockIds = g_config.getString(ConfigManager::AUTOLOOT_BLOCKIDS);
	StringVec blockStrVector = explodeString(blockIds, ";");
	std::unordered_set<int> blockIdSet;

	for (const auto& str : blockStrVector)
	{
		if (!blockIds.empty() && !str.empty())
			blockIdSet.insert(std::stoi(str));
	}

	if (blockIdSet.find(itemId) != blockIdSet.end())
		return false;

	for (const auto& lootId : AutoLoot)
	{
		if (lootId == itemId)
			return true;
	}

	return false;
}

void Player::clearAutoLoot()
{
	if (!g_config.getBool(ConfigManager::AUTOLOOT_ENABLE_SYSTEM))
		return;

	std::string moneyIds = g_config.getString(ConfigManager::AUTOLOOT_MONEYIDS);
	StringVec strVector = explodeString(moneyIds, ";");
	std::unordered_set<int> moneyIdSet;

	for (const auto& str : strVector)
		moneyIdSet.insert(std::stoi(str));

	for (auto it = AutoLoot.begin(); it != AutoLoot.end();)
	{
		if (moneyIdSet.find(*it) != moneyIdSet.end())
		{
			++it;
			continue;
		}

		it = AutoLoot.erase(it);
	}
}

bool Player::isMoneyAutoLoot(Item* item, uint32_t& lootCount)
{
	if (!g_config.getBool(ConfigManager::AUTOLOOT_ENABLE_SYSTEM))
		return false;

	bool isMoney = false;

	std::string moneyIds = g_config.getString(ConfigManager::AUTOLOOT_MONEYIDS);
	StringVec strVector = explodeString(moneyIds, ";");
	std::unordered_set<int> moneyIdSet;

	for (const auto& str : strVector)
		moneyIdSet.insert(std::stoi(str));

	if (moneyIdSet.find(item->getID()) != moneyIdSet.end())
		isMoney = true;

	if (!isMoney)
		return false;

	lootCount += item->getWorth();
	return true;
}

bool Player::addOfflineTrainingTries(skills_t skill, int32_t tries)
{
	if (tries <= 0 || skill == SKILL__LEVEL || skill == SKILL__EXPERIENCE)
		return false;

	uint32_t oldSkillValue, newSkillValue;
	long double oldPercentToNextLevel, newPercentToNextLevel;

	std::ostringstream ss;

	if (skill == SKILL__MAGLEVEL)
	{
		uint64_t currReqMana = vocation->getReqMana(magLevel);
		uint64_t nextReqMana = vocation->getReqMana(magLevel + 1);

		if (currReqMana >= nextReqMana)
			return false;

		oldSkillValue = magLevel;
		oldPercentToNextLevel = (long double)(manaSpent * 100) / nextReqMana;

		tries *= g_config.getDouble(ConfigManager::RATE_MAGIC_OFFLINE);

		while ((manaSpent + tries) >= nextReqMana)
		{
			tries -= nextReqMana - manaSpent;
			manaSpent = 0;
			magLevel++;

			CreatureEventList advanceEvents = getCreatureEvents(CREATURE_EVENT_ADVANCE);
			for (auto& event : advanceEvents)
				event->executeAdvance(this, SKILL__MAGLEVEL, magLevel - 1, magLevel);

			currReqMana = nextReqMana;
			nextReqMana = vocation->getReqMana(magLevel + 1);

			if (currReqMana >= nextReqMana)
			{
				tries = 0;
				break;
			}
		}

		if (tries)
			manaSpent += tries;

		uint32_t newPercent;

		if (nextReqMana > currReqMana)
		{
			newPercent = Player::getPercentLevel(manaSpent, nextReqMana);
			newPercentToNextLevel = (long double)(manaSpent * 100) / nextReqMana;
		}
		else
		{
			newPercent = 0;
			newPercentToNextLevel = 0;
		}

		if (newPercent != magLevelPercent)
		{
			magLevelPercent = newPercent;
			sendStats();
		}

		newSkillValue = magLevel;

		ss << "You advanced to magic level " << magLevel << ".";
		sendTextMessage(MSG_EVENT_ADVANCE, ss.str().c_str());
		ss.str("");
	}
	else
	{
		uint64_t currReqTries = vocation->getReqSkillTries(skill, skills[skill][SKILL_LEVEL]);
		uint64_t nextReqTries = vocation->getReqSkillTries(skill, skills[skill][SKILL_LEVEL] + 1);

		if (currReqTries >= nextReqTries)
			return false;

		oldSkillValue = skills[skill][SKILL_LEVEL];
		oldPercentToNextLevel = (long double)(skills[skill][SKILL_TRIES] * 100) / nextReqTries;

		tries *= g_config.getDouble(ConfigManager::RATE_SKILL_OFFLINE);

		while ((skills[skill][SKILL_TRIES] + tries) >= nextReqTries)
		{
			tries -= nextReqTries - skills[skill][SKILL_TRIES];
			skills[skill][SKILL_LEVEL]++;
			skills[skill][SKILL_TRIES] = skills[skill][SKILL_PERCENT] = 0;

			CreatureEventList advanceEvents = getCreatureEvents(CREATURE_EVENT_ADVANCE);
			for (auto& event : advanceEvents)
				event->executeAdvance(this, skill, skills[skill][SKILL_LEVEL] - 1, skills[skill][SKILL_LEVEL]);

			currReqTries = nextReqTries;
			nextReqTries = vocation->getReqSkillTries(skill, skills[skill][SKILL_LEVEL] + 1);

			if (currReqTries >= nextReqTries)
			{
				tries = 0;
				break;
			}
		}

		if (tries)
			skills[skill][SKILL_TRIES] += tries;

		uint32_t newPercent;

		if (nextReqTries > currReqTries)
		{
			newPercent = Player::getPercentLevel(skills[skill][SKILL_TRIES], nextReqTries);
			newPercentToNextLevel = (long double)(skills[skill][SKILL_TRIES] * 100) / nextReqTries;
		}
		else
		{
			newPercent = 0;
			newPercentToNextLevel = 0;
		}

		if (skills[skill][SKILL_PERCENT] != newPercent)
		{
			skills[skill][SKILL_PERCENT] = newPercent;
			sendStats();
		}

		newSkillValue = skills[skill][SKILL_LEVEL];

		ss << "You advanced to " << getSkillName(skill) << " level " << skills[skill][SKILL_LEVEL] << ".";
		sendTextMessage(MSG_EVENT_ADVANCE, ss.str().c_str());
		ss.str("");
	}

	ss << std::fixed << std::setprecision(2) << "Your " << ucwords(getSkillName(skill)) << " skill changed from level " << oldSkillValue
		<< " (with " << oldPercentToNextLevel << "% progress towards level " << (oldSkillValue + 1) << ") to level " << newSkillValue
		<< " (with " << newPercentToNextLevel << "% progress towards level " << (newSkillValue + 1) << ")";

	sendTextMessage(MSG_EVENT_ADVANCE, ss.str().c_str());
	return true;
}

void Player::setPlayerExtraAttackSpeed(uint32_t speed)
{
	extraAttackSpeed = speed;
}
