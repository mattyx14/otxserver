/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * HouseTile system: specialized dynamic tile for houses,
 * handling ownership, guest permissions, protection rules,
 * and automatic registration of doors and beds.
 */

#include "otpch.h"
#include "housetile.h"

#include "house.h"
#include "game.h"
#include "configmanager.h"

extern ConfigManager g_config;
extern Game g_game;

HouseTile::HouseTile(int32_t x, int32_t y, int32_t z, House* _house) : DynamicTile(x, y, z), house(_house)
{
	if (!house)
	{
		assert(house && "HouseTile constructed with null House*");
		return;
	}

	setFlag(TILESTATE_HOUSE);
}

void HouseTile::__addThing(Creature* actor, int32_t index, Thing* thing)
{
	Tile::__addThing(actor, index, thing);

	if (!thing || !thing->getParent() || !house)
	{
		return;
	}

	if (Item* item = thing->getItem())
	{
		updateHouse(item);
	}
}

void HouseTile::__internalAddThing(uint32_t index, Thing* thing)
{
	Tile::__internalAddThing(index, thing);

	if (!thing || !thing->getParent() || !house)
	{
		return;
	}

	if (Item* item = thing->getItem())
	{
		updateHouse(item);
	}
}

void HouseTile::updateHouse(Item* item)
{
	if (!item || !house)
	{
		return;
	}

	if (item->getTile() != this)
	{
		return;
	}

	if (Door* door = item->getDoor())
	{
		if (door->getDoorId() != 0)
		{
			const auto begin = house->getHouseDoorBegin();
			const auto end = house->getHouseDoorEnd();
			if (std::find(begin, end, door) == end)
			{
				house->addDoor(door);
			}
		}

		return;
	}

	if (BedItem* bed = item->getBed())
	{
		const auto begin = house->getHouseBedsBegin();
		const auto end = house->getHouseBedsEnd();
		if (std::find(begin, end, bed) == end)
		{
			house->addBed(bed);
		}

		bed->setHouse(house);

		return;
	}
}

ReturnValue HouseTile::queryItemAccess(Creature* actor) const
{
	if (!house)
		return RET_NOTPOSSIBLE;

	if (!actor || !g_config.getBool(ConfigManager::HOUSE_PROTECTION))
		return RET_NOERROR;

	const Player* player = actor->getPlayer();
	if (!player || player->hasCustomFlag(PlayerCustomFlag_CanThrowAnywhere))
		return RET_NOERROR;

	if (!house->isInvited(player))
		return RET_PLAYERISNOTINVITED;

	if (house->isProtected() && player->getGUID() != house->getOwner() && player->getAccount() != house->getOwnerAccountId())
		return RET_HOUSEPROTECTED;

	return RET_NOERROR;
}

ReturnValue HouseTile::__queryAdd(int32_t index, const Thing* thing, uint32_t count, uint32_t flags, Creature* actor) const
{
	if (!house)
	{
		return RET_NOTPOSSIBLE;
	}

	if (const Creature* creature = thing ? thing->getCreature() : nullptr)
	{
		if (const Player* player = creature->getPlayer())
		{
			if (!house->isInvited(player) && !player->hasCustomFlag(PlayerCustomFlag_CanMoveAnywhere))
			{
				return RET_PLAYERISNOTINVITED;
			}
		}
		else
		{
			return RET_NOTPOSSIBLE;
		}
	}
	else if (thing && thing->getItem())
	{
		const uint32_t itemLimit = g_config.getNumber(ConfigManager::HOUSE_TILE_LIMIT);
		if (itemLimit && getItemCount() >= itemLimit)
		{
			const TileItemVector* tileItems = getItemList();
			const Item* destination = tileItems && tileItems->getDownItemCount() ? *tileItems->getBeginDownItem() : nullptr;
			if ((index == INDEX_WHEREEVER && hasBitSet(FLAG_IGNOREAUTOSTACK, flags)) || !destination || destination == thing->getItem() ||
				!destination->canStackWith(*thing->getItem()) ||
				destination->getItemCount() >= 100)
			{
				return RET_TILEISFULL;
			}
		}

		const ReturnValue access = queryItemAccess(actor);
		if (access != RET_NOERROR)
			return access;
	}

	return Tile::__queryAdd(index, thing, count, flags, actor);
}

ReturnValue HouseTile::__queryRemove(const Thing* thing, uint32_t count, uint32_t flags, Creature* actor) const
{
	if (!house || !thing)
	{
		return RET_NOTPOSSIBLE;
	}

	if (thing->getItem())
	{
		const ReturnValue access = queryItemAccess(actor);
		if (access != RET_NOERROR)
			return access;
	}

	return Tile::__queryRemove(thing, count, flags, actor);
}

Cylinder* HouseTile::__queryDestination(int32_t& index, const Thing* thing, Item** destItem, uint32_t& flags)
{
	if (!house || !thing)
	{
		return Tile::__queryDestination(index, thing, destItem, flags);
	}

	if (const Creature* creature = thing->getCreature())
	{
		if (const Player* player = creature->getPlayer())
		{
			if (!house->isInvited(player) && !player->hasCustomFlag(PlayerCustomFlag_CanMoveAnywhere))
			{
				Tile* destTile = g_game.getTile(house->getEntry());
				if (!destTile)
				{
					std::clog << "[Error - HouseTile::__queryDestination] Missing entry tile for house: " << house->getName() << " ("
						<< house->getId() << ')' << std::endl;

					destTile = g_game.getTile(player->getMasterPosition());
					if (!destTile)
					{
						destTile = &(Tile::nullTile);
					}
				}

				index = -1;
				return destTile;
			}
		}
	}

	return Tile::__queryDestination(index, thing, destItem, flags);
}
