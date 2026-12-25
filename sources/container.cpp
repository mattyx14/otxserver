/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Container system: hierarchical item storage, capacity management,
 * weight propagation and nested container iteration.
 */

#include "otpch.h"
#include "container.h"
#include "game.h"
#include "iomap.h"
#include "player.h"
#include "tile.h"
#include "housetile.h"

extern Game g_game;

Container::Container(uint16_t type) : Item(type)
{
	maxSize = items[type].maxItems;
	serializationCount = 0;
	totalWeight = 0.0;
}

void Container::transferContentsTo(Container* destination)
{
	if (!destination || destination == this)
		return;

	while (!itemlist.empty())
	{
		Item* item = itemlist.front();
		itemlist.pop_front();
		item->setParent(nullptr);
		destination->__internalAddThing(item);
	}

	totalWeight = 0.0;
	rebuildIndexCache();
}

void Container::transferNonDepotContentsTo(Container* destination)
{
	if (!destination || destination == this)
		return;

	for (auto it = itemlist.begin(); it != itemlist.end();)
	{
		Item* item = *it;
		bool isDynamicDepotBox = false;
		if (item->getID() == 1738)
		{
			bool hasDepotId = false;
			const int32_t depotId = item->getIntegerAttribute("depotid", hasDepotId);
			const std::string expectedName = "depot " + std::to_string(depotId);
			isDynamicDepotBox = hasDepotId && depotId > 0 && asLowerCaseString(item->getName()) == expectedName;
		}

		if (isDynamicDepotBox)
		{
			++it;
			continue;
		}

		it = itemlist.erase(it);
		item->setParent(nullptr);
		destination->__internalAddThing(item);
	}

	rebuildIndexCache();
}

void Container::normalizePartialStack(Item* item)
{
	if (!item || !item->isStackable() || item->getItemCount() >= 100)
		return;

	const int32_t itemIndex = __getIndexOfThing(item);
	if (itemIndex < 0)
		return;

	for (Item* candidate : itemlist)
	{
		if (candidate->canStackWith(*item))
		{
			const int32_t candidateIndex = __getIndexOfThing(candidate);
			if (candidateIndex >= 0 && candidateIndex < itemIndex)
			{
				swapItems(static_cast<uint32_t>(itemIndex), static_cast<uint32_t>(candidateIndex));
			}

			return;
		}
	}
}

void Container::swapItems(uint32_t firstIndex, uint32_t secondIndex)
{
	if (firstIndex == secondIndex || firstIndex >= size() || secondIndex >= size())
		return;

	auto first = itemlist.begin();
	std::advance(first, firstIndex);
	auto second = itemlist.begin();
	std::advance(second, secondIndex);

	Item* firstItem = *first;
	Item* secondItem = *second;
	std::iter_swap(first, second);
	rebuildIndexCache();

	if (getParent())
	{
		onUpdateContainerItem(firstIndex, firstItem, Item::items[firstItem->getID()], secondItem, Item::items[secondItem->getID()]);
		onUpdateContainerItem(secondIndex, secondItem, Item::items[secondItem->getID()], firstItem, Item::items[firstItem->getID()]);
	}
}

Container::~Container()
{
	for (ItemList::iterator cit = itemlist.begin(); cit != itemlist.end(); ++cit)
	{
		(*cit)->setParent(nullptr);
		(*cit)->unRef();
	}

	itemlist.clear();
	indexCache.clear();
}

void Container::rebuildIndexCache()
{
	indexCache.clear();
	int32_t idx = 0;
	for (Item* it : itemlist)
	{
		indexCache[static_cast<const Thing*>(it)] = idx++;
	}
}

Item* Container::clone() const
{
	Container* _item = static_cast<Container*>(Item::clone());
	for (ItemList::const_iterator it = itemlist.begin(); it != itemlist.end(); ++it)
	{
		_item->addItem((*it)->clone());
	}

	_item->totalWeight = totalWeight;
	return _item;
}

Container* Container::getParentContainer()
{
	if (Cylinder* cylinder = getParent())
	{
		if (Item* item = cylinder->getItem())
		{
			return item->getContainer();
		}
	}

	return nullptr;
}

void Container::addItem(Item* item)
{
	itemlist.push_back(item);
	item->setParent(this);
	rebuildIndexCache();
}

Attr_ReadValue Container::readAttr(AttrTypes_t attr, PropStream& propStream)
{
	switch (attr)
	{
		case ATTR_CONTAINER_ITEMS:
		{
			uint32_t serializedCount;
			if (!propStream.getLong(serializedCount))
			{
				return ATTR_READ_ERROR;
			}

			serializationCount = serializedCount;
			return ATTR_READ_END;
		}

		default:
			break;
	}

	return Item::readAttr(attr, propStream);
}

bool Container::unserializeItemNode(FileLoader& f, NODE node, PropStream& propStream)
{
	if (!Item::unserializeItemNode(f, node, propStream))
	{
		return false;
	}

	uint32_t type;
	for (NODE nodeItem = f.getChildNode(node, type); nodeItem; nodeItem = f.getNextNode(nodeItem, type))
	{
		if (type != OTBM_ITEM)
		{
			return false;
		}

		PropStream itemPropStream;
		f.getProps(nodeItem, itemPropStream);

		Item* item = Item::CreateItem(itemPropStream);
		if (!item)
		{
			return false;
		}

		if (!item->unserializeItemNode(f, nodeItem, itemPropStream))
		{
			return false;
		}

		addItem(item);
		updateItemWeight(item->getWeight());
	}

	rebuildIndexCache();
	return true;
}

void Container::updateItemWeight(double diff)
{
	totalWeight += diff;
	if (Container* parentContainer = getParentContainer())
	{
		parentContainer->updateItemWeight(diff);
	}
}

double Container::getWeight() const
{
	return Item::getWeight() + totalWeight;
}

std::string Container::getContentDescription() const
{
	std::ostringstream s;
	return getContentDescription(s).str();
}

std::ostringstream& Container::getContentDescription(std::ostringstream& s) const
{
	bool begin = true;
	Container* evil = const_cast<Container*>(this);
	for (ContainerIterator it = evil->begin(); it != evil->end(); ++it)
	{
		Container* tmp = (*it)->getContainer();
		if (tmp && !tmp->empty())
		{
			continue;
		}

		if (!begin)
		{
			s << ", ";
		}
		else
		{
			begin = false;
		}

		s << (*it)->getNameDescription();
	}

	if (begin)
	{
		s << "nothing";
	}

	return s;
}

Item* Container::getItem(uint32_t index)
{
	size_t n = 0;
	for (ItemList::const_iterator cit = getItems(); cit != getEnd(); ++cit)
	{
		if (n == index)
		{
			return *cit;
		}

		++n;
	}

	return nullptr;
}

uint32_t Container::getItemHoldingCount() const
{
	uint32_t counter = 0;
	for (ContainerIterator it = begin(); it != end(); ++it)
	{
		++counter;
	}

	return counter;
}

bool Container::isHoldingItem(const Item* item) const
{
	for (ContainerIterator it = begin(); it != end(); ++it)
	{
		if ((*it) == item)
		{
			return true;
		}
	}

	return false;
}

bool Container::isItemNotificationRecipient(const Player* player, bool adding) const
{
	const Cylinder* parentCylinder = getParent();
	if (!player || !parentCylinder || (adding && parentCylinder == VirtualCylinder::virtualCylinder))
		return false;

	if (getHoldingPlayer() == player)
		return true;

	SpectatorVec list;
	g_game.getSpectators(list, getPosition(), false, true, 2, 2, 2, 2);
	return std::find(list.begin(), list.end(), player) != list.end();
}

void Container::onAddContainerItem(Item* item)
{
	SpectatorVec list;
	const Position pos = getPosition();
	Player* holdingPlayer = getHoldingPlayer();
	bool holdingPlayerNotified = false;
	g_game.getSpectators(list, pos, false, true, 2, 2, 2, 2);

	for (Creature* spectator : list)
	{
		Player* player = spectator->getPlayer();
		if (!player)
			continue;

		holdingPlayerNotified = holdingPlayerNotified || player == holdingPlayer;
		player->sendAddContainerItem(this, item);
		player->onAddContainerItem(this, item);
	}

	if (holdingPlayer && !holdingPlayerNotified)
	{
		holdingPlayer->sendAddContainerItem(this, item);
		holdingPlayer->onAddContainerItem(this, item);
	}
}

void Container::onUpdateContainerItem(uint32_t index, Item* oldItem, const ItemType& oldType, Item* newItem, const ItemType& newType)
{
	SpectatorVec list;
	const Position pos = getPosition();
	Player* holdingPlayer = getHoldingPlayer();
	bool holdingPlayerNotified = false;
	g_game.getSpectators(list, pos, false, true, 2, 2, 2, 2);

	for (Creature* spectator : list)
	{
		Player* player = spectator->getPlayer();
		if (!player)
			continue;

		holdingPlayerNotified = holdingPlayerNotified || player == holdingPlayer;
		player->sendUpdateContainerItem(this, index, oldItem, newItem);
		player->onUpdateContainerItem(this, index, oldItem, oldType, newItem, newType);
	}

	if (holdingPlayer && !holdingPlayerNotified)
	{
		holdingPlayer->sendUpdateContainerItem(this, index, oldItem, newItem);
		holdingPlayer->onUpdateContainerItem(this, index, oldItem, oldType, newItem, newType);
	}
}

void Container::onRemoveContainerItem(uint32_t index, Item* item)
{
	SpectatorVec list;
	const Position pos = getPosition();
	Player* holdingPlayer = getHoldingPlayer();
	bool holdingPlayerNotified = false;
	g_game.getSpectators(list, pos, false, true, 2, 2, 2, 2);

	for (Creature* spectator : list)
	{
		Player* player = spectator->getPlayer();
		if (!player)
			continue;

		holdingPlayerNotified = holdingPlayerNotified || player == holdingPlayer;
		player->sendRemoveContainerItem(this, index, item);
		player->onRemoveContainerItem(this, index, item);
	}

	if (holdingPlayer && !holdingPlayerNotified)
	{
		holdingPlayer->sendRemoveContainerItem(this, index, item);
		holdingPlayer->onRemoveContainerItem(this, index, item);
	}
}

ReturnValue Container::__queryAdd(int32_t index, const Thing* thing, uint32_t itemCount, uint32_t flags, Creature* actor) const
{
	for (const Cylinder* cylinder = this; cylinder; cylinder = cylinder->getParent())
	{
		const Item* parentItem = cylinder->getItem();
		bool houseInbox = false;
		if (parentItem && parentItem->getBooleanAttribute("houseinbox", houseInbox) && houseInbox)
			return RET_NOTPOSSIBLE;
	}

	if ((flags & FLAG_CHILDISOWNER) == FLAG_CHILDISOWNER)
	{
		return RET_NOERROR;
	}

	const Item* item = thing->getItem();
	if (!item)
	{
		return RET_NOTPOSSIBLE;
	}

	if (isCorpse())
	{
		return RET_NOTPOSSIBLE;
	}

	bool mailReadOnly = false;
	if (getBooleanAttribute("mailreadonly", mailReadOnly) && mailReadOnly)
	{
		return RET_NOTPOSSIBLE;
	}

	if (!item->isPickupable())
	{
		return RET_CANNOTPICKUP;
	}

	if (item == this)
	{
		return RET_THISISIMPOSSIBLE;
	}

	if (getName() == "Quiver" && item->getAmmoType() == AMMO_NONE)
	{
		return RET_NOTENOUGHROOM;
	}

	if (const Container* container = item->getContainer())
	{
		for (const Cylinder* cylinder = getParent(); cylinder; cylinder = cylinder->getParent())
		{
			if (cylinder == container)
			{
				return RET_THISISIMPOSSIBLE;
			}
		}
	}

	const bool freesSlot = item->getParent() == this && itemCount == item->getItemCount();
	if (!freesSlot && !hasBitSet(FLAG_NOLIMIT, flags) && size() >= capacity())
	{
		const Thing* destThing = index >= 0 ? __getThing(index) : nullptr;
		const Item* destItem = destThing ? destThing->getItem() : nullptr;
		if (!destItem || destItem == item || !destItem->canStackWith(*item) || destItem->getItemCount() >= 100)
			return RET_CONTAINERNOTENOUGHROOM;
	}

	for (const Cylinder* ancestor = getParent(); ancestor; ancestor = ancestor->getParent())
	{
		if (dynamic_cast<const Player*>(ancestor))
		{
			return ancestor->__queryAdd(index, thing, itemCount, flags | FLAG_CHILDISOWNER, actor);
		}
	}

	const Cylinder* topParent = getTopParent();
	if (topParent != this)
	{
		return topParent->__queryAdd(INDEX_WHEREEVER, item, itemCount, flags | FLAG_CHILDISOWNER, actor);
	}

	return RET_NOERROR;
}

ReturnValue Container::__queryMaxCount(int32_t index, const Thing* thing, uint32_t itemCount, uint32_t& maxQueryCount, uint32_t flags) const
{
	const Item* item = thing->getItem();
	if (!item)
	{
		maxQueryCount = 0;
		return RET_NOTPOSSIBLE;
	}

	if ((flags & FLAG_NOLIMIT) == FLAG_NOLIMIT)
	{
		maxQueryCount = std::max<uint32_t>(1, itemCount);
		return RET_NOERROR;
	}

	int32_t freeSlots = std::max<int32_t>(capacity() - size(), 0);
	if (item->getParent() == this && itemCount == item->getItemCount())
		++freeSlots;

	if (item->isStackable())
	{
		uint32_t n = 0;

		if (index == INDEX_WHEREEVER && !hasBitSet(FLAG_IGNOREAUTOSTACK, flags))
		{
			uint32_t slotIndex = 0;
			for (auto cit = itemlist.begin(); cit != itemlist.end(); ++cit, ++slotIndex)
			{
				if ((*cit) != item && (*cit)->canStackWith(*item) && (*cit)->getItemCount() < 100)
				{
					uint32_t remainder = 100 - (*cit)->getItemCount();
					if (__queryAdd(slotIndex, item, remainder, flags) == RET_NOERROR)
					{
						n += remainder;
					}
				}
			}
		}
		else if (index != INDEX_WHEREEVER)
		{
			const Thing* destThing = __getThing(index);
			const Item* destItem = destThing ? destThing->getItem() : nullptr;
			if (destItem && destItem != item && destItem->canStackWith(*item) && destItem->getItemCount() < 100)
			{
				uint32_t remainder = 100 - destItem->getItemCount();
				if (__queryAdd(index, item, remainder, flags) == RET_NOERROR)
				{
					n = remainder;
				}
			}
		}

		maxQueryCount = freeSlots * 100 + n;
		if (maxQueryCount < itemCount)
		{
			return RET_CONTAINERNOTENOUGHROOM;
		}
	}
	else
	{
		maxQueryCount = freeSlots;
		if (!maxQueryCount)
		{
			return RET_CONTAINERNOTENOUGHROOM;
		}
	}

	return RET_NOERROR;
}

ReturnValue Container::__queryRemove(const Thing* thing, uint32_t itemCount, uint32_t flags, Creature* actor) const
{
	int32_t index = __getIndexOfThing(thing);
	if (index == -1)
	{
		return RET_NOTPOSSIBLE;
	}

	const Item* item = thing->getItem();
	if (!item)
	{
		return RET_NOTPOSSIBLE;
	}

	bool depotBox = false;
	if (item->getBooleanAttribute("depotbox", depotBox) && depotBox && !hasBitSet(FLAG_IGNORENOTMOVABLE, flags))
	{
		return RET_NOTMOVABLE;
	}

	if (!itemCount || (item->isStackable() && itemCount > item->getItemCount() && item->getItemCount() != 0))
	{
		return RET_NOTPOSSIBLE;
	}

	if (!item->isMovable() && !hasBitSet(FLAG_IGNORENOTMOVABLE, flags))
	{
		return RET_NOTMOVABLE;
	}

	if (actor)
	{
		if (const Tile* tile = dynamic_cast<const Tile*>(getTopParent()))
		{
			if (const HouseTile* houseTile = tile->getHouseTile())
			{
				const ReturnValue access = houseTile->queryItemAccess(actor);
				if (access != RET_NOERROR)
					return access;
			}
		}
	}

	return RET_NOERROR;
}

Cylinder* Container::__queryDestination(int32_t& index, const Thing* thing, Item** destItem, uint32_t& flags)
{
	if (index == 254)
	{
		index = INDEX_WHEREEVER;
		*destItem = nullptr;
		if (auto parentContainer = dynamic_cast<Container*>(getParent()))
		{
			return parentContainer;
		}

		return this;
	}

	if (index == 255)
	{
		index = INDEX_WHEREEVER;
		*destItem = nullptr;
	}
	else if (index >= static_cast<int32_t>(capacity()))
	{
		index = INDEX_WHEREEVER;
		*destItem = nullptr;
	}

	const Item* item = thing->getItem();
	if (!item)
	{
		return this;
	}

	const bool autoStack = !hasBitSet(FLAG_IGNOREAUTOSTACK, flags);
	if (index != INDEX_WHEREEVER)
	{
		*destItem = nullptr;
		Thing* destThing = __getThing(index);
		if (destThing)
		{
			*destItem = destThing->getItem();
		}

		if (auto subCylinder = dynamic_cast<Cylinder*>(*destItem))
		{
			index = INDEX_WHEREEVER;
			*destItem = nullptr;
			return subCylinder;
		}

		if (*destItem && *destItem != item && item->isStackable() && !(*destItem)->canStackWith(*item))
		{
			if (!item->getParent() || item->getParent() == VirtualCylinder::virtualCylinder)
				*destItem = nullptr;
			return this;
		}
		if (*destItem && item->isStackable() && (*destItem)->canStackWith(*item))
			return this;

		if (autoStack && item->isStackable() && item->getParent() && dynamic_cast<const Tile*>(item->getParent()))
		{
			for (auto cit = itemlist.begin(); cit != itemlist.end(); ++cit)
			{
				Item* candidate = *cit;
				if (candidate != item && candidate->canStackWith(*item) && candidate->getItemCount() < 100)
				{
					*destItem = candidate;
					index = static_cast<int32_t>(std::distance(itemlist.begin(), cit));
					return this;
				}
			}
		}
	}

	if (autoStack && item->isStackable() && item->getParent() != this)
	{
		int32_t n = static_cast<int32_t>(itemlist.size()) - 1;
		for (auto cit = itemlist.rbegin(); cit != itemlist.rend(); ++cit, --n)
		{
			Item* cand = *cit;
			if (cand != item && cand->canStackWith(*item) && cand->getItemCount() < 100)
			{
				*destItem = cand;
				index = n;
				return this;
			}
		}
	}

	return this;
}

void Container::__addThing(Creature* actor, Thing* thing)
{
	__addThing(actor, 0, thing);
}

void Container::__addThing(Creature*, int32_t index, Thing* thing)
{
	if (index >= static_cast<int32_t>(capacity()))
	{
		return;
	}

	Item* item = thing->getItem();
	if (!item)
	{
		return;
	}

	item->setParent(this);
	itemlist.push_front(item);
	rebuildIndexCache();

	const double w = item->getWeight();
	totalWeight += w;
	if (Container* parentContainer = getParentContainer())
	{
		parentContainer->updateItemWeight(w);
	}

	Cylinder* parentCylinder = getParent();
	if (parentCylinder && parentCylinder != VirtualCylinder::virtualCylinder)
	{
		onAddContainerItem(item);
	}
}

void Container::__updateThing(Thing* thing, uint16_t itemId, uint32_t itemCount)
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
	const double oldWeight = item->getWeight();

	item->setID(itemId);
	item->setSubType(itemCount);

	const ItemType& newType = Item::items[itemId];
	const double diffWeight = item->getWeight() - oldWeight;
	if (diffWeight != 0.0)
	{
		totalWeight += diffWeight;
		if (Container* parentContainer = getParentContainer())
		{
			parentContainer->updateItemWeight(diffWeight);
		}
	}

	if (getParent())
	{
		onUpdateContainerItem(index, item, oldType, item, newType);
	}
}

void Container::__updateStackCount(Thing* thing, uint32_t itemCount)
{
	if (!thing)
	{
		std::clog << "[Error - Container::__updateStackCount] Missing item." << std::endl;
		return;
	}
	const int32_t index = __getIndexOfThing(thing);
	Item* item = thing->getItem();
	if (index == -1 || !item || !item->isStackable() || itemCount == 0 || itemCount > 100)
	{
		std::clog << "[Error - Container::__updateStackCount] Invalid item or count." << std::endl;
		return;
	}

	const ItemType& type = Item::items[item->getID()];
	const double oldWeight = item->getWeight();
	item->setItemCount(static_cast<uint16_t>(itemCount));
	const double diffWeight = item->getWeight() - oldWeight;
	if (diffWeight != 0.0)
	{
		totalWeight += diffWeight;
		if (Container* parentContainer = getParentContainer())
			parentContainer->updateItemWeight(diffWeight);
		if (Player* player = getHoldingPlayer())
			player->updateInventoryWeight();
	}

	if (getParent())
		onUpdateContainerItem(index, item, type, item, type);
}

void Container::__replaceThing(uint32_t index, Thing* thing)
{
	Item* item = thing->getItem();
	if (!item)
	{
		return;
	}

	uint32_t itemIndex = 0;
	auto cit = itemlist.end();
	for (cit = itemlist.begin(); cit != itemlist.end(); ++cit)
	{
		if (itemIndex == index)
			break;

		++itemIndex;
	}

	if (cit == itemlist.end())
	{
		return;
	}

	const double oldW = (*cit)->getWeight();
	const double newW = item->getWeight();
	const double diffW = newW - oldW;

	itemlist.insert(cit, item);
	item->setParent(this);

	if (getParent())
	{
		const ItemType& oldType = Item::items[(*cit)->getID()];
		const ItemType& newType = Item::items[item->getID()];
		onUpdateContainerItem(index, *cit, oldType, item, newType);
	}

	(*cit)->setParent(nullptr);
	itemlist.erase(cit);
	rebuildIndexCache();

	if (diffW != 0.0)
	{
		totalWeight += diffW;
		if (Container* parentContainer = getParentContainer())
		{
			parentContainer->updateItemWeight(diffW);
		}
	}
}

void Container::__removeThing(Thing* thing, uint32_t itemCount)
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

	auto cit = std::find(itemlist.begin(), itemlist.end(), thing);
	if (cit == itemlist.end())
	{
		return;
	}

	if (item->isStackable() && itemCount != item->getItemCount())
	{
		const double oldWeight = item->getWeight();
		const int32_t newCount = std::max(0, static_cast<int32_t>(item->getItemCount() - itemCount));
		item->setItemCount(newCount);
		const double newWeight = item->getWeight();
		const double diffWeight = newWeight - oldWeight;

		if (diffWeight != 0.0)
		{
			totalWeight += diffWeight;
			if (Container* parentContainer = getParentContainer())
			{
				parentContainer->updateItemWeight(diffWeight);
			}
		}

		if (getParent())
		{
			const ItemType& it = Item::items[item->getID()];
			onUpdateContainerItem(index, item, it, item, it);
		}
	}
	else
	{
		const double w = item->getWeight();

		if (getParent())
		{
			if (Container* parentContainer = getParentContainer())
			{
				parentContainer->updateItemWeight(-w);
			}

			onRemoveContainerItem(index, item);
		}

		totalWeight -= w;
		item->setParent(nullptr);
		itemlist.erase(cit);
		rebuildIndexCache();
	}
}

Thing* Container::__getThing(uint32_t index) const
{
	if (index > size())
	{
		return nullptr;
	}

	uint32_t itemIndex = 0;
	for (auto cit = itemlist.begin(); cit != itemlist.end(); ++cit)
	{
		if (itemIndex == index)
		{
			return *cit;
		}

		++itemIndex;
	}

	return nullptr;
}

int32_t Container::__getIndexOfThing(const Thing* thing) const
{
	auto it = indexCache.find(thing);
	if (it != indexCache.end())
	{
		return it->second;
	}

	return -1;
}

int32_t Container::__getFirstIndex() const
{
	return 0;
}

int32_t Container::__getLastIndex() const
{
	return size();
}

uint32_t Container::__getItemTypeCount(uint16_t itemId, int32_t subType) const
{
	uint32_t totalCount = 0;
	for (auto it = itemlist.begin(); it != itemlist.end(); ++it)
	{
		Item* i = *it;
		if (i && i->getID() == itemId && (subType == -1 || subType == i->getSubType()))
		{
			totalCount += i->getItemCount();
		}
	}

	return totalCount;
}

std::map<uint32_t, uint32_t>& Container::__getAllItemTypeCount(std::map<uint32_t, uint32_t>& countMap) const
{
	for (auto it = itemlist.begin(); it != itemlist.end(); ++it)
	{
		Item* i = *it;
		countMap[i->getID()] += i->getItemCount();
	}

	return countMap;
}

void Container::postAddNotification(Creature* actor, Thing* thing, const Cylinder* oldParent, int32_t index, CylinderLink_t)
{
	if (Player* player = getHoldingPlayer())
	{
		player->postAddNotification(actor, thing, oldParent, index, LINK_TOPPARENT);
		return;
	}

	Cylinder* topParent = getTopParent();
	if (!topParent->getCreature())
	{
		if (topParent == this)
		{
			if (topParent->getParent())
			{
				topParent->getParent()->postAddNotification(actor, thing, oldParent, index, LINK_NEAR);
			}
		}
		else
		{
			topParent->postAddNotification(actor, thing, oldParent, index, LINK_PARENT);
		}
	}
	else
	{
		topParent->postAddNotification(actor, thing, oldParent, index, LINK_TOPPARENT);
	}
}

void Container::postRemoveNotification(
	Creature* actor, Thing* thing, const Cylinder* newParent, int32_t index, bool isCompleteRemoval, CylinderLink_t)
{
	if (Player* player = getHoldingPlayer())
	{
		player->postRemoveNotification(actor, thing, newParent, index, isCompleteRemoval, LINK_TOPPARENT);
		return;
	}

	Cylinder* topParent = getTopParent();
	if (!topParent->getCreature())
	{
		if (topParent == this)
		{
			if (topParent->getParent())
			{
				topParent->getParent()->postRemoveNotification(actor, thing, newParent, index, isCompleteRemoval, LINK_NEAR);
			}
		}
		else
		{
			topParent->postRemoveNotification(actor, thing, newParent, index, isCompleteRemoval, LINK_PARENT);
		}
	}
	else
	{
		topParent->postRemoveNotification(actor, thing, newParent, index, isCompleteRemoval, LINK_TOPPARENT);
	}
}

void Container::__internalAddThing(Thing* thing)
{
	__internalAddThing(0, thing);
}

void Container::__internalAddThing(uint32_t, Thing* thing)
{
	if (!thing)
	{
		return;
	}

	Item* item = thing->getItem();
	if (!item)
	{
		return;
	}

	itemlist.push_front(item);
	item->setParent(this);

	const double w = item->getWeight();
	totalWeight += w;
	if (Container* parentContainer = getParentContainer())
	{
		parentContainer->updateItemWeight(w);
	}

	rebuildIndexCache();
}

void Container::__startDecaying()
{
	for (auto it = itemlist.begin(); it != itemlist.end(); ++it)
	{
		(*it)->__startDecaying();
	}
}

ContainerIterator Container::begin()
{
	ContainerIterator cit(this);
	if (!itemlist.empty())
	{
		cit.over.push(this);
		cit.current = itemlist.begin();
	}

	return cit;
}

ContainerIterator Container::end()
{
	ContainerIterator cit(this);
	return cit;
}

ContainerIterator Container::begin() const
{
	Container* evil = const_cast<Container*>(this);
	return evil->begin();
}

ContainerIterator Container::end() const
{
	Container* evil = const_cast<Container*>(this);
	return evil->end();
}

ContainerIterator::ContainerIterator() : base(nullptr) {}
ContainerIterator::ContainerIterator(Container* _base) : base(_base) {}
ContainerIterator::ContainerIterator(const ContainerIterator& rhs) : base(rhs.base), over(rhs.over), current(rhs.current) {}

bool ContainerIterator::operator==(const ContainerIterator& rhs)
{
	return !(*this != rhs);
}

bool ContainerIterator::operator!=(const ContainerIterator& rhs)
{
	assert(base);
	if (base != rhs.base)
		return true;

	if (over.empty() && rhs.over.empty())
		return false;

	if (over.empty())
		return true;

	if (rhs.over.empty())
		return true;

	if (over.front() != rhs.over.front())
		return true;

	return current != rhs.current;
}

ContainerIterator& ContainerIterator::operator=(const ContainerIterator& rhs)
{
	base = rhs.base;
	current = rhs.current;
	over = rhs.over;
	return *this;
}

Item* ContainerIterator::operator*()
{
	assert(base);
	return *current;
}

Item* ContainerIterator::operator->()
{
	return *(*this);
}

ContainerIterator& ContainerIterator::operator++()
{
	assert(base);

	Item* item = *current;
	if (item)
	{
		Container* container = item->getContainer();
		if (container && !container->empty())
		{
			over.push(container);
		}
	}

	++current;
	if (!over.empty() && current == over.front()->itemlist.end())
	{
		over.pop();
		if (over.empty())
		{
			return *this;
		}

		current = over.front()->itemlist.begin();
	}

	return *this;
}

ContainerIterator ContainerIterator::operator++(int32_t)
{
	ContainerIterator tmp(*this);
	++*this;
	return tmp;
}

int32_t Container::getThingIndex(const Thing* thing) const
{
	auto it = indexCache.find(thing);
	if (it != indexCache.end())
	{
		return it->second;
	}

	return -1;
}
