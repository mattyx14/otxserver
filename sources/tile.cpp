/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Tile: Core map structure representing a single coordinate on the game world.
 * Handles ground, items, creatures, movement rules, stacking order,
 * visibility, and tile-state logic (protection zones, magic fields, ramps).
 */

#include "otpch.h"

#include "tile.h"
#include "housetile.h"

#include "player.h"
#include "creature.h"

#include "teleport.h"
#include "trashholder.h"
#include "mailbox.h"

#include "combat.h"
#include "movement.h"

#include "game.h"
#include "configmanager.h"

extern ConfigManager g_config;
extern Game g_game;
extern MoveEvents* g_moveEvents;

StaticTile reallyNullTile(0xFFFF, 0xFFFF, 0xFFFF);
Tile& Tile::nullTile = reallyNullTile;

bool Tile::hasProperty(ITEMPROPERTY prop) const
{
	if (ground && ground->hasProperty(prop))
		return true;

	const TileItemVector* items = getItemList();
	if (!items)
		return false;

	for (Item* it : *items)
	{
		if (it && it->hasProperty(prop))
			return true;
	}

	return false;
}

bool Tile::hasProperty(Item* exclude, ITEMPROPERTY prop) const
{
	if (!exclude)
		return false;

	if (ground && ground != exclude && ground->hasProperty(prop))
		return true;

	const TileItemVector* items = getItemList();
	if (!items)
		return false;

	for (Item* it : *items)
	{
		if (!it || it == exclude)
			continue;

		if (it->hasProperty(prop))
			return true;
	}

	return false;
}

bool Tile::hasBlockingPropertyForCreature(ITEMPROPERTY prop, const Creature* creature) const
{
	const auto blocks = [prop, creature](const Item* item)
	{
		if (!item || !item->hasProperty(prop))
			return false;

		const MagicField* field = item->getMagicField();
		return !field || !field->canPlayerPassThrough(creature) || (prop == BLOCKPROJECTILE && !field->isPlayerField());
	};

	if (blocks(ground))
		return true;

	const TileItemVector* items = getItemList();
	if (items)
	{
		for (const Item* item : *items)
		{
			if (blocks(item))
				return true;
		}
	}

	return false;
}

bool Tile::hasPropertyExceptOtherPlayersWalls(ITEMPROPERTY prop, const std::string& playerGuid) const
{
	const auto blocks = [prop, &playerGuid](const Item* item)
	{
		if (!item || !item->hasProperty(prop))
			return false;

		const MagicField* field = item->getMagicField();
		if (field && field->isWall())
		{
			const std::string owner = field->getFieldPlayerGuid();
			if (!owner.empty() && owner != playerGuid)
				return false;
		}

		return true;
	};

	if (blocks(ground))
		return true;

	const TileItemVector* items = getItemList();
	if (items)
	{
		for (const Item* item : *items)
		{
			if (blocks(item))
				return true;
		}
	}

	return false;
}

bool Tile::canStackPlayerWall(const Creature* creature) const
{
	const Player* player = creature ? creature->getPlayer() : nullptr;
	if (!player || !player->getGUID())
		return false;

	const std::string playerGuid = std::to_string(player->getGUID());
	auto isOtherPlayerWall = [&playerGuid](const MagicField* field)
	{
		return field->isWall() && !field->getFieldPlayerGuid().empty() && field->getFieldPlayerGuid() != playerGuid;
	};
	const bool hasOtherWall = hasFieldMatching(std::move(isOtherPlayerWall));
	auto isOwnOrUnclaimedWall = [&playerGuid](const MagicField* field)
	{
		return field->isWall() && (field->getFieldPlayerGuid().empty() || field->getFieldPlayerGuid() == playerGuid);
	};
	if (!hasOtherWall || hasFieldMatching(std::move(isOwnOrUnclaimedWall)))
		return false;

	return !hasPropertyExceptOtherPlayersWalls(BLOCKSOLID, playerGuid) && !hasPropertyExceptOtherPlayersWalls(BLOCKPROJECTILE, playerGuid);
}

bool Tile::hasHeight(uint32_t n) const
{
	uint32_t height = 0;

	if (ground && ground->hasProperty(HASHEIGHT))
	{
		if (++height == n)
			return true;
	}

	const TileItemVector* items = getItemList();
	if (!items)
		return false;

	for (Item* it : *items)
	{
		if (it && it->hasProperty(HASHEIGHT))
		{
			if (++height == n)
				return true;
		}
	}

	return false;
}

bool Tile::isFull() const
{
	uint32_t limit = hasFlag(TILESTATE_PROTECTIONZONE) ? g_config.getNumber(ConfigManager::PROTECTION_TILE_LIMIT)
		: g_config.getNumber(ConfigManager::TILE_LIMIT);

	if (!limit)
		limit = 0xFFFF;

	const TileItemVector* items = getItemList();
	return items && items->size() >= limit;
}

uint32_t Tile::getCreatureCount() const
{
	const CreatureVector* creatures = getCreatures();
	return creatures ? static_cast<uint32_t>(creatures->size()) : 0;
}

uint32_t Tile::getItemCount() const
{
	const TileItemVector* items = getItemList();
	return items ? static_cast<uint32_t>(items->size()) : 0;
}

uint32_t Tile::getTopItemCount() const
{
	const TileItemVector* items = getItemList();
	return items ? items->getTopItemCount() : 0;
}

uint32_t Tile::getDownItemCount() const
{
	const TileItemVector* items = getItemList();
	return items ? items->getDownItemCount() : 0;
}

Teleport* Tile::getTeleportItem() const
{
	if (!hasFlag(TILESTATE_TELEPORT))
		return nullptr;

	if (ground && ground->getTeleport())
		return ground->getTeleport();

	const TileItemVector* items = getItemList();
	if (!items)
		return nullptr;

	for (auto it = items->rbegin(); it != items->rend(); ++it)
	{
		Item* item = *it;
		if (item && item->getTeleport())
			return item->getTeleport();
	}

	return nullptr;
}

bool Tile::canReplaceFields(const MagicField* newField) const
{
	const TileItemVector* items = getItemList();
	if (items)
	{
		for (const Item* existing : *items)
		{
			const MagicField* oldField = existing->getMagicField();
			if (oldField && oldField != newField && !newField->canCoexistWith(oldField) &&
				((!oldField->isReplacable() && !newField->canReplaceNonPlayerField(oldField)) || !existing->canRemove()))
				return false;
		}
	}

	return true;
}

ReturnValue Tile::replaceFields(Creature* actor, MagicField* newField)
{
	if (!canReplaceFields(newField))
		return RET_NOTPOSSIBLE;

	std::vector<MagicField*> replacedFields;
	if (const TileItemVector* items = getItemList())
	{
		for (Item* existing : *items)
		{
			MagicField* oldField = existing->getMagicField();
			if (oldField && oldField != newField && !newField->canCoexistWith(oldField))
				replacedFields.push_back(oldField);
		}
	}

	for (MagicField* oldField : replacedFields)
	{
		const ReturnValue ret = g_game.internalRemoveItem(actor, oldField, 1);
		if (ret != RET_NOERROR)
		{
			std::clog << "[Error - Tile::replaceFields] Failed to replace magic field " << oldField->getID() << ", error "
				<< static_cast<int32_t>(ret) << std::endl;
			return ret;
		}
	}

	return RET_NOERROR;
}

MagicField* Tile::getFieldItem() const
{
	if (!hasFlag(TILESTATE_MAGICFIELD))
		return nullptr;

	if (ground && ground->getMagicField())
		return ground->getMagicField();

	const TileItemVector* items = getItemList();
	if (!items)
		return nullptr;

	for (auto it = items->rbegin(); it != items->rend(); ++it)
	{
		Item* item = *it;
		if (item && item->getMagicField())
			return item->getMagicField();
	}

	return nullptr;
}

TrashHolder* Tile::getTrashHolder() const
{
	if (!hasFlag(TILESTATE_TRASHHOLDER))
		return nullptr;

	if (ground && ground->getTrashHolder())
		return ground->getTrashHolder();

	const TileItemVector* items = getItemList();
	if (!items)
		return nullptr;

	for (auto it = items->rbegin(); it != items->rend(); ++it)
	{
		Item* item = *it;
		if (item && item->getTrashHolder())
			return item->getTrashHolder();
	}

	return nullptr;
}

Mailbox* Tile::getMailbox() const
{
	if (!hasFlag(TILESTATE_MAILBOX))
		return nullptr;

	if (ground && ground->getMailbox())
		return ground->getMailbox();

	const TileItemVector* items = getItemList();
	if (!items)
		return nullptr;

	for (auto it = items->rbegin(); it != items->rend(); ++it)
	{
		Item* item = *it;
		if (item && item->getMailbox())
			return item->getMailbox();
	}

	return nullptr;
}

BedItem* Tile::getBedItem() const
{
	if (!hasFlag(TILESTATE_BED))
		return nullptr;

	if (ground && ground->getBed())
		return ground->getBed();

	const TileItemVector* items = getItemList();
	if (!items)
		return nullptr;

	for (auto it = items->rbegin(); it != items->rend(); ++it)
	{
		Item* item = *it;
		if (item && item->getBed())
			return item->getBed();
	}

	return nullptr;
}

Creature* Tile::getTopCreature()
{
	CreatureVector* creatures = getCreatures();
	return (creatures && !creatures->empty()) ? creatures->front() : nullptr;
}

Creature* Tile::getBottomCreature()
{
	CreatureVector* creatures = getCreatures();
	return (creatures && !creatures->empty()) ? creatures->back() : nullptr;
}

Item* Tile::getTopDownItem()
{
	TileItemVector* items = getItemList();
	if (!items)
		return nullptr;

	if (items->getDownItemCount() > 0)
		return *items->getBeginDownItem();

	return nullptr;
}

Item* Tile::getTopTopItem()
{
	TileItemVector* items = getItemList();
	if (!items)
		return nullptr;

	if (items->getTopItemCount() > 0)
		return *(items->getEndTopItem() - 1);

	return nullptr;
}

Item* Tile::getItemByTopOrder(uint32_t topOrder)
{
	TileItemVector* items = getItemList();
	if (!items)
		return nullptr;

	for (auto it = items->getEndTopItem(); it != items->getBeginTopItem();)
	{
		--it;
		const ItemType& iType = Item::items[(*it)->getID()];
		if (iType.alwaysOnTopOrder == static_cast<int32_t>(topOrder))
			return *it;
	}

	return nullptr;
}

Thing* Tile::getTopVisibleThing(const Creature* creature)
{
	if (Creature* c = getTopVisibleCreature(creature))
		return c;

	TileItemVector* items = getItemList();
	if (items)
	{
		for (auto it = items->getBeginDownItem(); it != items->getEndDownItem(); ++it)
		{
			const ItemType& iType = Item::items[(*it)->getID()];
			if (!iType.lookThrough)
				return *it;
		}

		for (auto it = items->getEndTopItem(); it != items->getBeginTopItem();)
		{
			--it;
			const ItemType& iType = Item::items[(*it)->getID()];
			if (!iType.lookThrough)
				return *it;
		}
	}

	return ground ? ground : nullptr;
}

Creature* Tile::getTopVisibleCreature(const Creature* creature)
{
	CreatureVector* creatures = getCreatures();
	if (!creatures)
		return nullptr;

	for (Creature* c : *creatures)
	{
		if (creature->canSeeCreature(c))
			return c;
	}

	return nullptr;
}

const Creature* Tile::getTopVisibleCreature(const Creature* creature) const
{
	const CreatureVector* creatures = getCreatures();
	if (!creatures)
		return nullptr;

	for (const Creature* c : *creatures)
	{
		if (creature->canSeeCreature(c))
			return c;
	}

	return nullptr;
}

Creature* Tile::getBottomVisibleCreature(const Creature* creature)
{
	CreatureVector* creatures = getCreatures();
	if (!creatures)
		return nullptr;

	for (auto it = creatures->rbegin(); it != creatures->rend(); ++it)
	{
		if (creature->canSeeCreature(*it))
			return *it;
	}

	return nullptr;
}

const Creature* Tile::getBottomVisibleCreature(const Creature* creature) const
{
	const CreatureVector* creatures = getCreatures();
	if (!creatures)
		return nullptr;

	for (auto it = creatures->rbegin(); it != creatures->rend(); ++it)
	{
		if (creature->canSeeCreature(*it))
			return *it;
	}

	return nullptr;
}

void Tile::onAddTileItem(Item* item)
{
	updateTileFlags(item, false);

	const SpectatorVec& list = g_game.getSpectators(pos);

	for (Creature* spectator : list)
	{
		if (Player* player = spectator->getPlayer())
			player->sendAddTileItem(this, pos, item);
	}

	for (Creature* spectator : list)
		spectator->onAddTileItem(this, pos, item);
}

void Tile::onUpdateTileItem(Item* oldItem, const ItemType& oldType, Item* newItem, const ItemType& newType)
{
	const SpectatorVec& list = g_game.getSpectators(pos);

	for (Creature* spectator : list)
	{
		if (Player* player = spectator->getPlayer())
			player->sendUpdateTileItem(this, pos, oldItem, newItem);
	}

	for (Creature* spectator : list)
		spectator->onUpdateTileItem(this, pos, oldItem, oldType, newItem, newType);
}

void Tile::onRemoveTileItem(const SpectatorVec& list, std::vector<int32_t>& oldStackposVector, Item* item)
{
	updateTileFlags(item, true);

	const ItemType& iType = Item::items[item->getID()];

	uint32_t i = 0;

	for (Creature* spectator : list)
	{
		if (Player* player = spectator->getPlayer())
			player->sendRemoveTileItem(this, pos, oldStackposVector[i++], item);
	}

	for (Creature* spectator : list)
		spectator->onRemoveTileItem(this, pos, iType, item);
}

void Tile::onUpdateTile()
{
	const SpectatorVec& list = g_game.getSpectators(pos);

	for (Creature* spectator : list)
	{
		if (Player* player = spectator->getPlayer())
			player->sendUpdateTile(this, pos);
	}

	for (Creature* spectator : list)
		spectator->onUpdateTile(this, pos);
}

void Tile::moveCreature(Creature* actor, Creature* creature, Cylinder* toCylinder, bool forceTeleport)
{
	Tile* newTile = toCylinder->getTile();
	if (!newTile)
		return;

	SpectatorVec list;
	g_game.getSpectators(list, pos, true, false);

	const Position newPos = newTile->getPosition();
	g_game.getSpectators(list, newPos, true, false);

	const bool teleport = forceTeleport || !newTile->ground || !Position::areInRange<1, 1, 0>(pos, newPos);

	std::vector<int32_t> oldStackposVector;
	oldStackposVector.reserve(list.size());

	for (Creature* spectator : list)
	{
		if (Player* player = spectator->getPlayer())
			oldStackposVector.push_back(getClientIndexOfThing(player, creature));
	}

	const int32_t oldStackpos = __getIndexOfThing(creature);

	__removeThing(creature, 0);

	if (qt_node != newTile->qt_node)
	{
		qt_node->removeCreature(creature);
		newTile->qt_node->addCreature(creature);
	}

	newTile->__addThing(actor, creature);
	const int32_t newStackpos = newTile->__getIndexOfThing(creature);

	if (!teleport)
	{
		if (pos.y > newPos.y)
			creature->setDirection(NORTH);
		else if (pos.y < newPos.y)
			creature->setDirection(SOUTH);

		if (pos.x < newPos.x)
			creature->setDirection(EAST);
		else if (pos.x > newPos.x)
			creature->setDirection(WEST);
	}

	uint32_t i = 0;
	for (Creature* spectator : list)
	{
		if (Player* player = spectator->getPlayer())
		{
			player->sendCreatureMove(creature, newTile, newPos, this, pos, oldStackposVector[i++], teleport);
		}
	}

	for (Creature* spectator : list)
		spectator->onCreatureMove(creature, newTile, newPos, this, pos, teleport);

	postRemoveNotification(actor, creature, toCylinder, oldStackpos, true);
	newTile->postAddNotification(actor, creature, this, newStackpos);
}

ReturnValue Tile::__queryAdd(int32_t index, const Thing* thing, uint32_t, uint32_t flags, Creature*) const
{
	const CreatureVector* creatures = getCreatures();
	const TileItemVector* items = getItemList();

	if (const Creature* creature = thing->getCreature())
	{
		if (hasBitSet(FLAG_NOLIMIT, flags))
			return RET_NOERROR;

		if (hasBitSet(FLAG_PATHFINDING, flags))
		{
			if (floorChange() || positionChange())
				return RET_NOTPOSSIBLE;
		}

		if (!ground)
			return RET_NOTPOSSIBLE;

		if (creature->getPlayer() && creature->getPlayer()->isNpc())
			return RET_NOTPOSSIBLE;

		if (const Monster* monster = creature->getMonster())
		{
			if (hasFlag(TILESTATE_PROTECTIONZONE))
				return RET_NOTPOSSIBLE;

			if (floorChange() || positionChange())
				return RET_NOTPOSSIBLE;

			if (monster->canPushCreatures() && !monster->isSummon())
			{
				if (creatures && !creatures->empty())
				{
					for (auto tmp : *creatures)
					{
						if (creature->canWalkthrough(tmp))
							continue;

						if (!tmp->getMonster() || !tmp->isPushable() || tmp->isPlayerSummon())
							return RET_NOTENOUGHROOM;
					}
				}
			}
			else if (creatures && !creatures->empty())
			{
				for (auto cit : *creatures)
				{
					if (!creature->canWalkthrough(cit))
						return RET_NOTENOUGHROOM;
				}
			}

			if (hasFlag(TILESTATE_IMMOVABLEBLOCKSOLID))
				return RET_NOTPOSSIBLE;

			if (hasBitSet(FLAG_PATHFINDING, flags) && hasFlag(TILESTATE_IMMOVABLENOFIELDBLOCKPATH))
				return RET_NOTPOSSIBLE;

			if ((hasFlag(TILESTATE_BLOCKSOLID) || (hasBitSet(FLAG_PATHFINDING, flags) && hasFlag(TILESTATE_NOFIELDBLOCKPATH))) &&
				!(monster->canPushItems() || hasBitSet(FLAG_IGNOREBLOCKITEM, flags)))
			{
				return RET_NOTPOSSIBLE;
			}

			auto blocksMonster = [&](const MagicField* field)
			{
				return !monster->canEnterField(field);
			};
			if (hasFieldMatching(std::move(blocksMonster)))
				return RET_NOTPOSSIBLE;
		}

		if (const Player* player = creature->getPlayer())
		{
			const bool privilegedPlayer = player->getGroup()->getId() >= 3 ||
				player->hasCustomFlag(PlayerCustomFlag_GamemasterPrivileges) || player->hasFlag(PlayerFlag_CanPassThroughAllCreatures);

			if (!privilegedPlayer && creatures && !creatures->empty() && !hasBitSet(FLAG_IGNOREBLOCKCREATURE, flags))
			{
				for (auto cit : *creatures)
				{
					// Another player on the tile
					if (const Player* otherPlayer = cit->getPlayer())
					{
						// GOD actor
						if (player->getGroup()->getId() >= 3 || player->hasCustomFlag(PlayerCustomFlag_GamemasterPrivileges) ||
							player->hasFlag(PlayerFlag_CanPassThroughAllCreatures))
							continue;

						// GOD as "Other"
						if (otherPlayer->getGroup()->getId() >= 3 || otherPlayer->hasCustomFlag(PlayerCustomFlag_GamemasterPrivileges) ||
							otherPlayer->hasFlag(PlayerFlag_CanPassThroughAllCreatures))
							continue;

						if (!player->canWalkthroughEx(otherPlayer))
							return RET_NOTENOUGHROOM;

						const bool protectedPlayer = player->isProtected() || otherPlayer->isProtected();
						const bool otherPrivilegedPlayer = player->getGroup()->getId() >= 3 || otherPlayer->getGroup()->getId() >= 3 ||
							player->hasCustomFlag(PlayerCustomFlag_GamemasterPrivileges) ||
							otherPlayer->hasCustomFlag(PlayerCustomFlag_GamemasterPrivileges) ||
							player->hasFlag(PlayerFlag_CanPassThroughAllCreatures) ||
							otherPlayer->hasFlag(PlayerFlag_CanPassThroughAllCreatures);
						if (!protectedPlayer && !otherPrivilegedPlayer && !player->canWalkthrough(otherPlayer))
							return RET_WALKTHROUGHDELAY;
					}
					else
					{
						// Monsters / NPCs - delay
						if (!creature->canWalkthrough(cit))
							return RET_NOTENOUGHROOM;
					}
				}
			}

			if (!player->getParent() && hasFlag(TILESTATE_NOLOGOUT))
				return RET_NOTPOSSIBLE;

			if (player->isPzLocked() && !player->getTile()->hasFlag(TILESTATE_HARDCOREZONE) && hasFlag(TILESTATE_HARDCOREZONE))
			{
				return RET_PLAYERISPZLOCKEDENTERPVPZONE;
			}

			if (player->isPzLocked() && player->getTile()->hasFlag(TILESTATE_HARDCOREZONE) && !hasFlag(TILESTATE_HARDCOREZONE))
			{
				return RET_PLAYERISPZLOCKEDLEAVEPVPZONE;
			}

			if (hasFlag(TILESTATE_OPTIONALZONE) && player->isPzLocked())
				return RET_PLAYERISPZLOCKED;

			if (hasFlag(TILESTATE_PROTECTIONZONE) && player->isPzLocked())
				return RET_PLAYERISPZLOCKED;

			if (hasBitSet(FLAG_PATHFINDING, flags))
			{
				auto isBlockingOrHarmful = [&](const MagicField* field)
				{
					if (field->isBlocking(creature))
						return true;

					const ConditionDamage* condition = dynamic_cast<const ConditionDamage*>(Item::items[field->getID()].condition);
					return condition && condition->getTotalDamage() > 0 && !creature->isImmune(field->getCombatType());
				};
				if (hasFieldMatching(std::move(isBlockingOrHarmful)))
					return RET_NOTPOSSIBLE;

				if (hasBlockingPropertyForCreature(BLOCKPATH, creature))
					return RET_NOTPOSSIBLE;
			}
		}
		else if (creatures && !creatures->empty() && !hasBitSet(FLAG_IGNOREBLOCKCREATURE, flags))
		{
			for (auto cit : *creatures)
			{
				if (!creature->canWalkthrough(cit))
					return RET_NOTENOUGHROOM;
			}
		}

		if (items)
		{
			auto isBlocking = [&](const MagicField* field)
			{
				return field->isBlocking(creature);
			};
			if (hasFieldMatching(std::move(isBlocking)))
				return RET_NOTPOSSIBLE;

			if (hasBitSet(FLAG_IGNOREBLOCKITEM, flags))
			{
				if (ground)
				{
					const ItemType& iType = Item::items[ground->getID()];
					if (ground->isBlocking(nullptr) &&
						(!iType.movable ||
							(ground->isLoadedFromMap() && (ground->getUniqueId() || (ground->getActionId() && ground->getContainer())))))
					{
						return RET_NOTPOSSIBLE;
					}
				}

				for (Item* it : *items)
				{
					const ItemType& iType = Item::items[it->getID()];
					const MagicField* field = it->getMagicField();
					if (!(field && field->canPlayerPassThrough(creature)) && it->isBlocking(nullptr) &&
						(!iType.movable || (it->isLoadedFromMap() && (it->getUniqueId() || (it->getActionId() && it->getContainer())))))
					{
						return RET_NOTPOSSIBLE;
					}
				}
			}
			else if (hasFlag(TILESTATE_BLOCKSOLID) && (!creature->getPlayer() || hasBlockingPropertyForCreature(BLOCKSOLID, creature)))
				return RET_NOTPOSSIBLE;
		}
	}
	else if (const Item* item = thing->getItem())
	{
		const MagicField* newField = item->getMagicField();
		if (newField)
		{
			if (!canReplaceFields(newField))
				return RET_NOTPOSSIBLE;
		}

		if (hasBitSet(FLAG_NOLIMIT, flags))
			return RET_NOERROR;

		if (isFull() && !item->isMagicField())
		{
			const Item* destination = items && items->getDownItemCount() ? *items->getBeginDownItem() : nullptr;
			if ((index == INDEX_WHEREEVER && hasBitSet(FLAG_IGNOREAUTOSTACK, flags)) || !destination || destination == item ||
				!destination->canStackWith(*item) || destination->getItemCount() >= 100)
			{
				return RET_TILEISFULL;
			}
		}

		const std::string fieldPlayerGuid = newField && newField->isWall() ? newField->getFieldPlayerGuid() : std::string();
		if (item->isMagicField() && hasFlag(TILESTATE_BLOCKSOLID) &&
			(fieldPlayerGuid.empty() || hasPropertyExceptOtherPlayersWalls(BLOCKSOLID, fieldPlayerGuid)))
			return RET_NOTPOSSIBLE;

		bool isHangable = item->isHangable();
		if (!ground && !isHangable)
			return RET_NOTPOSSIBLE;

		if (creatures && !creatures->empty() && !hasBitSet(FLAG_IGNOREBLOCKCREATURE, flags))
		{
			for (auto cit : *creatures)
			{
				if (!cit->isGhost() && item->isBlocking(cit))
					return RET_NOTENOUGHROOM;
			}
		}

		if (ground)
		{
			const ItemType& iType = Item::items[ground->getID()];
			if (ground->isBlocking(nullptr))
			{
				if (!iType.allowPickupable || item->isBlocking(nullptr))
				{
					if (!item->isPickupable())
						return RET_NOTENOUGHROOM;

					if (!iType.hasHeight || iType.pickupable || iType.isBed())
						return RET_NOTENOUGHROOM;
				}
			}
		}

		if (items)
		{
			if (isHangable)
			{
				bool hasHangable = false;
				bool supportHangable = false;

				for (Item* it : *items)
				{
					const ItemType& iType = Item::items[it->getID()];

					if (it->getCorpseOwner() && !iType.movable)
						return RET_NOTPOSSIBLE;

					if (iType.isHangable)
						hasHangable = true;

					if (iType.isHorizontal || iType.isVertical)
					{
						supportHangable = true;
						continue;
					}

					if (!it->isBlocking(nullptr) || iType.allowPickupable)
						continue;

					if (!item->isPickupable())
						return RET_NOTPOSSIBLE;

					if (!iType.hasHeight || iType.pickupable || iType.isBed())
						return RET_NOTPOSSIBLE;
				}

				if (hasHangable && supportHangable)
					return RET_NEEDEXCHANGE;
			}
			else
			{
				for (Item* it : *items)
				{
					const ItemType& iType = Item::items[it->getID()];
					const MagicField* existingField = it->getMagicField();
					if (newField && existingField && newField->isWall() && newField->canCoexistWith(existingField))
						continue;

					if (g_config.getBool(ConfigManager::ALLOW_CORPSE_BLOCK))
					{
						if (it->getCorpseOwner() && !iType.movable)
							return RET_NOTPOSSIBLE;
					}

					if (!it->isBlocking(nullptr) || iType.allowPickupable)
						continue;

					if (!item->isPickupable())
						return RET_NOTPOSSIBLE;

					if (!iType.hasHeight || iType.pickupable || iType.isBed())
						return RET_NOTPOSSIBLE;
				}
			}
		}
	}

	return RET_NOERROR;
}

ReturnValue Tile::__queryMaxCount(int32_t index, const Thing* thing, uint32_t count, uint32_t& maxQueryCount, uint32_t flags) const
{
	const Item* item = thing ? thing->getItem() : nullptr;
	const uint32_t houseLimit = getHouseTile() ? g_config.getNumber(ConfigManager::HOUSE_TILE_LIMIT) : 0;
	const bool houseFull = houseLimit && getItemCount() >= houseLimit;
	const bool tileFull = item && !item->isMagicField() && !hasBitSet(FLAG_NOLIMIT, flags) && isFull();
	if (item && (houseFull || tileFull))
	{
		const TileItemVector* items = getItemList();
		const Item* destination = items && items->getDownItemCount() ? *items->getBeginDownItem() : nullptr;
		maxQueryCount = !(index == INDEX_WHEREEVER && hasBitSet(FLAG_IGNOREAUTOSTACK, flags)) && destination && destination != item &&
			destination->canStackWith(*item) && destination->getItemCount() < 100
			? 100 - destination->getItemCount() : 0;
		return maxQueryCount >= count ? RET_NOERROR : RET_TILEISFULL;
	}

	maxQueryCount = std::max<uint32_t>(1, count);
	return RET_NOERROR;
}

ReturnValue Tile::__queryRemove(const Thing* thing, uint32_t count, uint32_t flags, Creature*) const
{
	int32_t index = __getIndexOfThing(thing);
	if (index == -1)
		return RET_NOTPOSSIBLE;

	const Item* item = thing->getItem();
	if (!item || !count || (item->isStackable() && count > item->getItemCount()) ||
		(!item->isMovable() && !hasBitSet(FLAG_IGNORENOTMOVABLE, flags)))
	{
		return RET_NOTPOSSIBLE;
	}

	return RET_NOERROR;
}

Cylinder* Tile::__queryDestination(int32_t& index, const Thing*, Item** destItem, uint32_t& flags)
{
	Tile* destTile = nullptr;
	Position destPosition = pos;

	*destItem = nullptr;

	if (floorChange(CHANGE_DOWN))
	{
		++destPosition.z;

		for (int32_t i = CHANGE_FIRST_EX; i < CHANGE_LAST; ++i)
		{
			Position tmpPosition = destPosition;
			Tile* tmpTile = nullptr;

			switch (i)
			{
				case CHANGE_NORTH_EX:
					++tmpPosition.y;
					if ((tmpTile = g_game.getTile(tmpPosition)))
						++tmpPosition.y;
					break;

				case CHANGE_SOUTH_EX:
					--tmpPosition.y;
					if ((tmpTile = g_game.getTile(tmpPosition)))
						--tmpPosition.y;
					break;

				case CHANGE_EAST_EX:
					--tmpPosition.x;
					if ((tmpTile = g_game.getTile(tmpPosition)))
						--tmpPosition.x;
					break;

				case CHANGE_WEST_EX:
					++tmpPosition.x;
					if ((tmpTile = g_game.getTile(tmpPosition)))
						++tmpPosition.x;
					break;

				default:
					break;
			}

			if (!tmpTile || !tmpTile->floorChange(static_cast<FloorChange_t>(i)))
				continue;

			destTile = g_game.getTile(tmpPosition);
			break;
		}

		if (!destTile)
		{
			if (Tile* downTile = g_game.getTile(destPosition))
			{
				if (downTile->floorChange(CHANGE_NORTH) || downTile->floorChange(CHANGE_NORTH_EX))
					++destPosition.y;

				if (downTile->floorChange(CHANGE_SOUTH) || downTile->floorChange(CHANGE_SOUTH_EX))
					--destPosition.y;

				if (downTile->floorChange(CHANGE_EAST) || downTile->floorChange(CHANGE_EAST_EX))
					--destPosition.x;

				if (downTile->floorChange(CHANGE_WEST) || downTile->floorChange(CHANGE_WEST_EX))
					++destPosition.x;

				destTile = g_game.getTile(destPosition);
			}
		}
	}
	else if (floorChange())
	{
		--destPosition.z;
		Position tmpPosition = destPosition;

		if (floorChange(CHANGE_NORTH_EX))
		{
			--tmpPosition.y;
			if ((destTile = g_game.getTile(tmpPosition)))
				--tmpPosition.y;
		}
		else if (floorChange(CHANGE_SOUTH_EX))
		{
			++tmpPosition.y;
			if ((destTile = g_game.getTile(tmpPosition)))
				++tmpPosition.y;
		}
		else if (floorChange(CHANGE_EAST_EX))
		{
			++tmpPosition.x;
			if ((destTile = g_game.getTile(tmpPosition)))
				++tmpPosition.x;
		}
		else if (floorChange(CHANGE_WEST_EX))
		{
			--tmpPosition.x;
			if ((destTile = g_game.getTile(tmpPosition)))
				--tmpPosition.x;
		}

		if (!destTile)
		{
			if (floorChange(CHANGE_NORTH))
				--destPosition.y;

			if (floorChange(CHANGE_SOUTH))
				++destPosition.y;

			if (floorChange(CHANGE_EAST))
				++destPosition.x;

			if (floorChange(CHANGE_WEST))
				--destPosition.x;

			destTile = g_game.getTile(destPosition);
		}
		else if (destTile->floorChange(CHANGE_DOWN))
		{
			if (Tile* tmpTile = g_game.getTile(tmpPosition))
				destTile = tmpTile;
		}
	}

	if (!destTile)
		destTile = this;
	else
		flags |= FLAG_NOLIMIT;

	if (destTile && !(index == INDEX_WHEREEVER && hasBitSet(FLAG_IGNOREAUTOSTACK, flags)))
	{
		if (Item* item = destTile->getTopDownItem())
			*destItem = item;
	}

	return destTile;
}

void Tile::__addThing(Creature* actor, int32_t, Thing* thing)
{
	if (Creature* creature = thing->getCreature())
	{
		g_game.clearSpectatorCache();
		creature->setParent(this);

		CreatureVector* creatures = makeCreatures();
		creatures->insert(creatures->begin(), creature);

		++thingCount;
		return;
	}

	Item* item = thing->getItem();
	if (!item)
		return;

	TileItemVector* items = getItemList();
	if (items && items->size() >= 0xFFFF)
		return;

	if (MagicField* newField = item->getMagicField())
	{
		if (replaceFields(actor, newField) != RET_NOERROR)
			return;
	}

	item->setParent(this);

	if (g_config.getBool(ConfigManager::STORE_TRASH) && !hasFlag(TILESTATE_TRASHED))
	{
		g_game.addTrash(pos);
		setFlag(TILESTATE_TRASHED);
	}

	if (item->isGroundTile())
	{
		if (ground)
		{
			int32_t oldGroundIndex = __getIndexOfThing(ground);
			Item* oldGround = ground;

			updateTileFlags(oldGround, true);
			updateTileFlags(item, false);
			ground = item;

			oldGround->setParent(nullptr);
			g_game.freeThing(oldGround);

			postRemoveNotification(actor, oldGround, nullptr, oldGroundIndex, true);
			onUpdateTile();
		}
		else
		{
			ground = item;
			++thingCount;
			onAddTileItem(item);
		}

		return;
	}

	if (item->isAlwaysOnTop())
	{
		if (item->isSplash() && items)
		{
			for (auto it = items->getBeginTopItem(); it != items->getEndTopItem(); ++it)
			{
				if (!(*it)->isSplash())
					continue;

				int32_t oldSplashIndex = __getIndexOfThing(*it);
				Item* oldSplash = *it;

				__removeThing(oldSplash, 1);
				oldSplash->setParent(nullptr);
				g_game.freeThing(oldSplash);

				postRemoveNotification(actor, oldSplash, nullptr, oldSplashIndex, true);
				break;
			}
		}

		bool inserted = false;
		const ItemType& newType = Item::items[item->getID()];

		if (!items)
			items = makeItemList();

		for (auto it = items->getBeginTopItem(); it != items->getEndTopItem(); ++it)
		{
			const ItemType& curType = Item::items[(*it)->getID()];
			if (newType.alwaysOnTopOrder > curType.alwaysOnTopOrder)
				continue;

			items->insert(it, item);
			++thingCount;
			inserted = true;
			break;
		}

		if (!inserted)
		{
			items->push_back(item);
			++thingCount;
		}

		onAddTileItem(item);
		return;
	}

	if (item->getID() == ITEM_WATERBALL_SPLASH && !hasFlag(TILESTATE_TRASHHOLDER))
		item->setID(ITEM_WATERBALL);

	if (!items)
		items = makeItemList();

	items->insert(items->getBeginDownItem(), item);
	++items->downItemCount;
	++thingCount;

	onAddTileItem(item);
}

void Tile::__updateThing(Thing* thing, uint16_t itemId, uint32_t count)
{
	int32_t index = __getIndexOfThing(thing);
	if (index == -1)
		return;

	Item* item = thing->getItem();
	if (!item)
		return;

	const uint16_t oldId = item->getID();
	updateTileFlags(item, true);

	item->setID(itemId);
	item->setSubType(count);

	updateTileFlags(item, false);
	onUpdateTileItem(item, Item::items[oldId], item, Item::items[itemId]);
}

void Tile::__updateStackCount(Thing* thing, uint32_t count)
{
	if (!thing)
	{
		std::clog << "[Error - Tile::__updateStackCount] Missing item." << std::endl;
		return;
	}
	const int32_t index = __getIndexOfThing(thing);
	Item* item = thing->getItem();
	if (index == -1 || !item || !item->isStackable() || count == 0 || count > 100)
	{
		std::clog << "[Error - Tile::__updateStackCount] Invalid item or count." << std::endl;
		return;
	}

	const ItemType& type = Item::items[item->getID()];
	item->setItemCount(static_cast<uint16_t>(count));
	onUpdateTileItem(item, type, item, type);
}

void Tile::__replaceThing(uint32_t index, Thing* thing)
{
	Item* item = thing->getItem();
	if (!item)
		return;

	int32_t itemPosition = static_cast<int32_t>(index);
	Item* oldItem = nullptr;

	if (ground)
	{
		if (itemPosition == 0)
		{
			oldItem = ground;
			ground = item;
		}
		--itemPosition;
	}

	TileItemVector* items = (!oldItem ? getItemList() : nullptr);
	if (!oldItem && items)
	{
		const int32_t topCount = getTopItemCount();
		if (itemPosition < topCount)
		{
			auto it = items->getBeginTopItem() + itemPosition;
			oldItem = *it;

			it = items->erase(it);
			items->insert(it, item);
		}
		itemPosition -= topCount;
	}

	if (!oldItem)
	{
		if (CreatureVector* creatures = getCreatures())
		{
			const int32_t creatureCount = static_cast<int32_t>(creatures->size());
			if (itemPosition < creatureCount)
			{
				return;
			}
			itemPosition -= creatureCount;
		}
	}

	if (!oldItem && items)
	{
		const int32_t downCount = getDownItemCount();
		if (itemPosition < downCount)
		{
			auto it = items->begin() + itemPosition;
			oldItem = *it;

			it = items->erase(it);
			items->insert(it, item);
		}
	}

	if (!oldItem)
		return;

	item->setParent(this);

	updateTileFlags(oldItem, true);
	updateTileFlags(item, false);

	onUpdateTileItem(oldItem, Item::items[oldItem->getID()], item, Item::items[item->getID()]);

	oldItem->setParent(nullptr);
}

void Tile::__removeThing(Thing* thing, uint32_t count)
{
	if (Creature* creature = thing->getCreature())
	{
		if (CreatureVector* creatures = getCreatures())
		{
			auto it = std::find(creatures->begin(), creatures->end(), creature);
			if (it == creatures->end())
				return;

			g_game.clearSpectatorCache();
			creatures->erase(it);
			--thingCount;
		}
		return;
	}

	Item* item = thing->getItem();
	if (!item)
		return;

	int32_t index = __getIndexOfThing(item);
	if (index == -1)
		return;

	if (item == ground)
	{
		const SpectatorVec& list = g_game.getSpectators(pos);
		std::vector<int32_t> oldStackposVector;

		for (Creature* spectator : list)
		{
			if (Player* tmpPlayer = spectator->getPlayer())
				oldStackposVector.push_back(getClientIndexOfThing(tmpPlayer, ground));
		}

		ground->setParent(nullptr);
		g_game.freeThing(ground);
		ground = nullptr;
		--thingCount;

		onRemoveTileItem(list, oldStackposVector, item);
		return;
	}

	TileItemVector* items = getItemList();
	if (!items)
		return;

	// REMOVE ALWAYS ON TOP
	if (item->isAlwaysOnTop())
	{
		auto it = std::find(items->getBeginTopItem(), items->getEndTopItem(), item);
		if (it != items->end())
		{
			const SpectatorVec& list = g_game.getSpectators(pos);
			std::vector<int32_t> oldStackposVector;

			for (Creature* spectator : list)
			{
				if (Player* tmpPlayer = spectator->getPlayer())
					oldStackposVector.push_back(getClientIndexOfThing(tmpPlayer, item));
			}

			item->setParent(nullptr);
			items->erase(it);

			--thingCount;
			onRemoveTileItem(list, oldStackposVector, item);
			return;
		}
	}

	// REMOVE DOWN ITEMS
	{
		auto it = std::find(items->getBeginDownItem(), items->getEndDownItem(), item);
		if (it != items->end())
		{
			if (item->isStackable() && count != item->getItemCount())
			{
				uint8_t newCount = static_cast<uint8_t>(std::max<int32_t>(0, item->getItemCount() - count));

				updateTileFlags(item, true);
				item->setItemCount(newCount);
				updateTileFlags(item, false);

				const ItemType& iType = Item::items[item->getID()];
				onUpdateTileItem(item, iType, item, iType);
				return;
			}

			const SpectatorVec& list = g_game.getSpectators(pos);
			std::vector<int32_t> oldStackposVector;

			for (Creature* spectator : list)
			{
				if (Player* tmpPlayer = spectator->getPlayer())
					oldStackposVector.push_back(getClientIndexOfThing(tmpPlayer, item));
			}

			updateTileFlags(item, true);

			item->setParent(nullptr);
			items->erase(it);
			items->removeDownItem();

			--thingCount;

			onRemoveTileItem(list, oldStackposVector, item);
			return;
		}
	}
}

int32_t Tile::getClientIndexOfThing(const Player* player, const Thing* thing) const
{
	if (ground && ground == thing)
		return 0;

	int32_t n = 0;
	if (!ground)
		--n;

	const TileItemVector* items = getItemList();
	if (items)
	{
		if (thing && thing->getItem())
		{
			for (auto it = items->getBeginTopItem(); it != items->getEndTopItem(); ++it)
			{
				++n;
				if (*it == thing)
					return n;
			}
		}
		else
		{
			n += items->getTopItemCount();
		}
	}

	if (const CreatureVector* creatures = getCreatures())
	{
		int32_t visible = 0;
		for (auto it : *creatures)
		{
			if (player->canSeeCreature(it))
				++visible;
		}

		int32_t downItemSlot = (items && items->getDownItemCount() > 0) ? 1 : 0;
		int32_t slotsForCreatures = std::max<int32_t>(0, 9 - n - downItemSlot);
		int32_t skip = std::max<int32_t>(0, visible - slotsForCreatures);

		for (auto cit = creatures->rbegin(); cit != creatures->rend(); ++cit)
		{
			if (*cit == thing)
			{
				if (skip > 0 && player->canSeeCreature(*cit))
					return -1;
				return ++n;
			}

			if (player->canSeeCreature(*cit))
			{
				if (skip > 0)
					--skip;
				else
					++n;
			}
		}
	}

	if (items)
	{
		if (thing && thing->getItem())
		{
			for (auto it = items->getBeginDownItem(); it != items->getEndDownItem(); ++it)
			{
				++n;
				if (*it == thing)
					return n;
			}
		}
		else
		{
			n += items->getDownItemCount();
		}
	}

	return -1;
}

int32_t Tile::__getIndexOfThing(const Thing* thing) const
{
	if (ground && ground == thing)
		return 0;

	int32_t n = 0;
	if (!ground)
		--n;

	const TileItemVector* items = getItemList();
	if (items)
	{
		if (thing && thing->getItem())
		{
			for (auto it = items->getBeginTopItem(); it != items->getEndTopItem(); ++it)
			{
				++n;
				if (*it == thing)
					return n;
			}
		}
		else
		{
			n += items->getTopItemCount();
		}
	}

	if (const CreatureVector* creatures = getCreatures())
	{
		if (thing && thing->getCreature())
		{
			for (auto cit : *creatures)
			{
				++n;
				if (cit == thing)
					return n;
			}
		}
		else
		{
			n += static_cast<int32_t>(creatures->size());
		}
	}

	if (items)
	{
		if (thing && thing->getItem())
		{
			for (auto it = items->getBeginDownItem(); it != items->getEndDownItem(); ++it)
			{
				++n;
				if (*it == thing)
					return n;
			}
		}
		else
		{
			n += items->getDownItemCount();
		}
	}

	return -1;
}

uint32_t Tile::__getItemTypeCount(uint16_t itemId, int32_t subType) const
{
	const TileItemVector* items = getItemList();
	if (!items)
		return 0;

	uint32_t count = 0;

	for (Item* it : *items)
	{
		if (it->getID() == itemId)
			count += Item::countByType(it, subType);
	}

	return count;
}

Thing* Tile::__getThing(uint32_t index) const
{
	if (ground)
	{
		if (index == 0)
			return ground;

		--index;
	}

	const TileItemVector* items = getItemList();

	if (items)
	{
		const uint32_t topCount = items->getTopItemCount();

		if (index < topCount)
			return items->at(items->downItemCount + index);

		index -= topCount;
	}

	if (const CreatureVector* creatures = getCreatures())
	{
		if (index < creatures->size())
			return creatures->at(index);

		index -= creatures->size();
	}

	if (items && index < items->getDownItemCount())
		return items->at(index);

	return nullptr;
}

void Tile::postAddNotification(
	Creature* actor, Thing* thing, const Cylinder* oldParent, int32_t index, CylinderLink_t link /* = LINK_OWNER*/)
{
	SpectatorVec list;
	g_game.getSpectators(list, pos, true, true);

	for (Creature* spectator : list)
	{
		if (Player* player = spectator->getPlayer())
			player->postAddNotification(actor, thing, oldParent, index, LINK_NEAR);
	}

	thing->addRef();

	if (link == LINK_OWNER)
	{
		if (Creature* creature = thing->getCreature())
		{
			const Tile* fromTile = oldParent ? oldParent->getTile() : nullptr;
			g_moveEvents->onCreatureMove(actor, creature, fromTile, this, true);
		}
		else if (Item* item = thing->getItem())
		{
			g_moveEvents->onAddTileItem(this, item);
			g_moveEvents->onItemMove(actor, item, this, true);
		}

		if (hasFlag(TILESTATE_TELEPORT))
		{
			if (Teleport* tp = getTeleportItem())
				tp->__addThing(actor, thing);
		}
		else if (hasFlag(TILESTATE_TRASHHOLDER))
		{
			if (TrashHolder* th = getTrashHolder())
				th->__addThing(actor, thing);
		}
	}

	g_game.freeThing(thing);
}

void Tile::postRemoveNotification(
	Creature* actor, Thing* thing, const Cylinder* newParent, int32_t index, bool isCompleteRemoval, CylinderLink_t /* link = LINK_OWNER*/)
{
	SpectatorVec list;
	g_game.getSpectators(list, pos, true, true);

	if (thingCount > 8)
		onUpdateTile();

	for (Creature* spectator : list)
	{
		if (Player* player = spectator->getPlayer())
			player->postRemoveNotification(actor, thing, newParent, index, isCompleteRemoval, LINK_NEAR);
	}

	if (Creature* creature = thing->getCreature())
	{
		const Tile* toTile = newParent ? newParent->getTile() : nullptr;
		g_moveEvents->onCreatureMove(actor, creature, this, toTile, false);
	}
	else if (Item* item = thing->getItem())
	{
		g_moveEvents->onRemoveTileItem(this, item);
		g_moveEvents->onItemMove(actor, item, this, false);
	}
}

void Tile::__internalAddThing(uint32_t, Thing* thing)
{
	thing->setParent(this);

	if (Creature* creature = thing->getCreature())
	{
		g_game.clearSpectatorCache();
		CreatureVector* creatures = makeCreatures();
		creatures->insert(creatures->begin(), creature);

		++thingCount;
		return;
	}

	Item* item = thing->getItem();
	if (!item)
		return;

	TileItemVector* items = makeItemList();
	if (items && items->size() >= 0xFFFF)
		return;

	if (item->isGroundTile())
	{
		if (!ground)
		{
			ground = item;
			++thingCount;
		}
	}
	else if (item->isAlwaysOnTop())
	{
		bool inserted = false;
		const ItemType& newType = Item::items[item->getID()];

		for (auto it = items->getBeginTopItem(); it != items->getEndTopItem(); ++it)
		{
			const ItemType& curType = Item::items[(*it)->getID()];
			if (curType.alwaysOnTopOrder > newType.alwaysOnTopOrder)
			{
				items->insert(it, item);
				++thingCount;
				inserted = true;
				break;
			}
		}

		if (!inserted)
		{
			items->push_back(item);
			++thingCount;
		}
	}
	else
	{
		items->insert(items->getBeginDownItem(), item);
		++items->downItemCount;
		++thingCount;
	}

	updateTileFlags(item, false);
}

void Tile::updateTileFlags(Item* item, bool remove)
{
	if (!remove)
	{
		if (!hasFlag(TILESTATE_FLOORCHANGE))
		{
			if (item->floorChange(CHANGE_DOWN))
			{
				setFlag(TILESTATE_FLOORCHANGE);
				setFlag(TILESTATE_FLOORCHANGE_DOWN);
			}
			if (item->floorChange(CHANGE_NORTH))
			{
				setFlag(TILESTATE_FLOORCHANGE);
				setFlag(TILESTATE_FLOORCHANGE_NORTH);
			}
			if (item->floorChange(CHANGE_SOUTH))
			{
				setFlag(TILESTATE_FLOORCHANGE);
				setFlag(TILESTATE_FLOORCHANGE_SOUTH);
			}
			if (item->floorChange(CHANGE_EAST))
			{
				setFlag(TILESTATE_FLOORCHANGE);
				setFlag(TILESTATE_FLOORCHANGE_EAST);
			}
			if (item->floorChange(CHANGE_WEST))
			{
				setFlag(TILESTATE_FLOORCHANGE);
				setFlag(TILESTATE_FLOORCHANGE_WEST);
			}
			if (item->floorChange(CHANGE_NORTH_EX))
			{
				setFlag(TILESTATE_FLOORCHANGE);
				setFlag(TILESTATE_FLOORCHANGE_NORTH_EX);
			}
			if (item->floorChange(CHANGE_SOUTH_EX))
			{
				setFlag(TILESTATE_FLOORCHANGE);
				setFlag(TILESTATE_FLOORCHANGE_SOUTH_EX);
			}
			if (item->floorChange(CHANGE_EAST_EX))
			{
				setFlag(TILESTATE_FLOORCHANGE);
				setFlag(TILESTATE_FLOORCHANGE_EAST_EX);
			}
			if (item->floorChange(CHANGE_WEST_EX))
			{
				setFlag(TILESTATE_FLOORCHANGE);
				setFlag(TILESTATE_FLOORCHANGE_WEST_EX);
			}
		}

		if (item->getTeleport())
			setFlag(TILESTATE_TELEPORT);
		if (item->getMagicField())
			setFlag(TILESTATE_MAGICFIELD);
		if (item->getMailbox())
			setFlag(TILESTATE_MAILBOX);
		if (item->getTrashHolder())
			setFlag(TILESTATE_TRASHHOLDER);
		if (item->getBed())
			setFlag(TILESTATE_BED);
		if (item->getContainer() && item->getContainer()->getDepot())
			setFlag(TILESTATE_DEPOT);

		if (item->hasProperty(BLOCKSOLID))
			setFlag(TILESTATE_BLOCKSOLID);
		if (item->hasProperty(IMMOVABLEBLOCKSOLID))
			setFlag(TILESTATE_IMMOVABLEBLOCKSOLID);
		if (item->hasProperty(BLOCKPATH))
			setFlag(TILESTATE_BLOCKPATH);
		if (item->hasProperty(NOFIELDBLOCKPATH))
			setFlag(TILESTATE_NOFIELDBLOCKPATH);
		if (item->hasProperty(IMMOVABLENOFIELDBLOCKPATH))
			setFlag(TILESTATE_IMMOVABLENOFIELDBLOCKPATH);
	}
	else
	{
		if (item->floorChange(CHANGE_DOWN))
		{
			resetFlag(TILESTATE_FLOORCHANGE);
			resetFlag(TILESTATE_FLOORCHANGE_DOWN);
		}
		if (item->floorChange(CHANGE_NORTH))
		{
			resetFlag(TILESTATE_FLOORCHANGE);
			resetFlag(TILESTATE_FLOORCHANGE_NORTH);
		}
		if (item->floorChange(CHANGE_SOUTH))
		{
			resetFlag(TILESTATE_FLOORCHANGE);
			resetFlag(TILESTATE_FLOORCHANGE_SOUTH);
		}
		if (item->floorChange(CHANGE_EAST))
		{
			resetFlag(TILESTATE_FLOORCHANGE);
			resetFlag(TILESTATE_FLOORCHANGE_EAST);
		}
		if (item->floorChange(CHANGE_WEST))
		{
			resetFlag(TILESTATE_FLOORCHANGE);
			resetFlag(TILESTATE_FLOORCHANGE_WEST);
		}
		if (item->floorChange(CHANGE_NORTH_EX))
		{
			resetFlag(TILESTATE_FLOORCHANGE);
			resetFlag(TILESTATE_FLOORCHANGE_NORTH_EX);
		}
		if (item->floorChange(CHANGE_SOUTH_EX))
		{
			resetFlag(TILESTATE_FLOORCHANGE);
			resetFlag(TILESTATE_FLOORCHANGE_SOUTH_EX);
		}
		if (item->floorChange(CHANGE_EAST_EX))
		{
			resetFlag(TILESTATE_FLOORCHANGE);
			resetFlag(TILESTATE_FLOORCHANGE_EAST_EX);
		}
		if (item->floorChange(CHANGE_WEST_EX))
		{
			resetFlag(TILESTATE_FLOORCHANGE);
			resetFlag(TILESTATE_FLOORCHANGE_WEST_EX);
		}

		if (item->getTeleport())
			resetFlag(TILESTATE_TELEPORT);
		if (item->getMagicField())
		{
			bool hasMagicField = ground && ground != item && ground->getMagicField();
			const TileItemVector* tileItems = getItemList();
			if (!hasMagicField && tileItems)
			{
				for (Item* tileItem : *tileItems)
				{
					if (tileItem != item && tileItem->getMagicField())
					{
						hasMagicField = true;
						break;
					}
				}
			}

			if (!hasMagicField)
				resetFlag(TILESTATE_MAGICFIELD);
		}
		if (item->getMailbox())
			resetFlag(TILESTATE_MAILBOX);
		if (item->getTrashHolder())
		{
			bool hasTrashHolder = ground && ground != item && ground->getTrashHolder();
			const TileItemVector* tileItems = getItemList();
			if (!hasTrashHolder && tileItems)
			{
				for (Item* tileItem : *tileItems)
				{
					if (tileItem != item && tileItem->getTrashHolder())
					{
						hasTrashHolder = true;
						break;
					}
				}
			}

			if (!hasTrashHolder)
				resetFlag(TILESTATE_TRASHHOLDER);
		}
		if (item->getBed())
			resetFlag(TILESTATE_BED);
		if (item->getContainer() && item->getContainer()->getDepot())
			resetFlag(TILESTATE_DEPOT);

		if (item->hasProperty(BLOCKSOLID) && !hasProperty(item, BLOCKSOLID))
			resetFlag(TILESTATE_BLOCKSOLID);

		if (item->hasProperty(IMMOVABLEBLOCKSOLID) && !hasProperty(item, IMMOVABLEBLOCKSOLID))
			resetFlag(TILESTATE_IMMOVABLEBLOCKSOLID);

		if (item->hasProperty(BLOCKPATH) && !hasProperty(item, BLOCKPATH))
			resetFlag(TILESTATE_BLOCKPATH);

		if (item->hasProperty(NOFIELDBLOCKPATH) && !hasProperty(item, NOFIELDBLOCKPATH))
			resetFlag(TILESTATE_NOFIELDBLOCKPATH);

		if (item->hasProperty(IMMOVABLEBLOCKPATH) && !hasProperty(item, IMMOVABLEBLOCKPATH))
			resetFlag(TILESTATE_IMMOVABLEBLOCKPATH);

		if (item->hasProperty(IMMOVABLENOFIELDBLOCKPATH) && !hasProperty(item, IMMOVABLENOFIELDBLOCKPATH))
			resetFlag(TILESTATE_IMMOVABLENOFIELDBLOCKPATH);
	}
}
