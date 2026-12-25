/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * House system: manages ownership, rent, access lists, and item persistence
 */

#include "otpch.h"
#include "house.h"
#include "gameservers.h"

#include "tools.h"
#include "database.h"
#include "beds.h"
#include "town.h"
#include "iologindata.h"
#include "ioguild.h"
#include "iomapserialize.h"
#include "configmanager.h"
#include "game.h"

extern ConfigManager g_config;
extern Game g_game;

House::House(uint32_t houseId)
	: guild(false), pendingTransfer(false), isprotected(false), paidUntil(0), lastWarning(0), id(houseId), owner(0), ownerAccountId(0),
		rentWarnings(0), rent(0), price(0), townId(0), name("OTX headquarter (Flat 1, Area 42)"), entry()
{
	syncFlags = HOUSE_SYNC_NAME | HOUSE_SYNC_TOWN | HOUSE_SYNC_SIZE | HOUSE_SYNC_PRICE | HOUSE_SYNC_RENT | HOUSE_SYNC_GUILD;
}

void House::addTile(HouseTile* tile)
{
	if (!tile)
		return;

	tile->setFlag(TILESTATE_PROTECTIONZONE);
	houseTiles.push_back(tile);
}

void House::addBed(BedItem* bed)
{
	if (!bed)
		return;

	const uint32_t sleeper = bed->getSleeper();
	Beds* beds = Beds::getInstance();
	const bool registered = sleeper && beds->getBedBySleeper(sleeper) == bed;
	if (bed->getHouse() && bed->getHouse() != this)
		bed->getHouse()->removeBed(bed);

	bedsList.push_back(bed);
	bed->setHouse(this);

	if (registered && !beds->getBedBySleeper(sleeper))
		beds->setBedSleeper(bed, sleeper);
}

void House::removeBed(BedItem* bed)
{
	if (!bed)
		return;

	auto it = std::find(bedsList.begin(), bedsList.end(), bed);
	if (it == bedsList.end())
		return;

	bedsList.erase(it);
	const uint32_t sleeper = bed->getSleeper();
	Beds* beds = Beds::getInstance();
	if (sleeper && beds->getBedBySleeper(sleeper) == bed)
	{
		BedItem* replacement = nullptr;
		for (BedItem* candidate : bedsList)
		{
			if (candidate->getSleeper() == sleeper)
			{
				replacement = candidate;
				break;
			}
		}

		beds->setBedSleeper(replacement, sleeper);
	}

	bed->setHouse(nullptr);
}

void House::addDoor(Door* door)
{
	if (!door)
		return;

	door->addRef();
	doorList.push_back(door);
	door->setHouse(this);
	updateDoorDescription("", door);
}

void House::removeDoor(Door* door)
{
	if (!door)
		return;

	auto it = std::find(doorList.begin(), doorList.end(), door);
	if (it != doorList.end())
	{
		(*it)->unRef();
		doorList.erase(it);
	}
}

Door* House::getDoorByNumber(uint8_t doorId) const
{
	for (const auto& d : doorList)
	{
		if (d && d->getDoorId() == doorId)
			return d;
	}

	return nullptr;
}

Door* House::getDoorByPosition(const Position& pos)
{
	for (auto& d : doorList)
	{
		if (d && d->getPosition() == pos)
			return d;
	}

	return nullptr;
}

void House::setOwner(uint32_t guid)
{
	owner = guid;
	updateDoorDescription();
}

bool House::setOwnerEx(uint32_t guid, bool transfer)
{
	if (owner == guid)
		return true;

	Database* db = Database::getInstance();
	std::ostringstream offerQuery;
	offerQuery << "SELECT COUNT(*) AS `offers` FROM `house_sale_offers` WHERE `world_id` = " << g_config.getNumber(ConfigManager::WORLD_ID)
		<< " AND `house_id` = " << id;
	DBResult* offerResult = db->storeQuery(offerQuery.str());
	if (!offerResult)
	{
		std::clog << "[Error - House::setOwnerEx] Failed to check pending sale offers for house " << id << "; ownership was not changed."
			<< std::endl;
		return false;
	}

	const bool hasOffer = offerResult->getDataInt("offers") != 0;
	offerResult->free();

	if (hasOffer)
		return false;

	if (isGuild() && guid)
	{
		Player* player = g_game.getPlayerByGuidEx(guid);
		if (!player)
			return false;

		guid = player->getGuildId();
		if (player->isVirtual())
			delete player;
	}

	if (owner)
	{
		ownerAccountId = 0;
		rentWarnings = 0;
		paidUntil = 0;

		if (transfer)
			clean();

		setAccessList(SUBOWNER_LIST, "", !transfer);
		setAccessList(GUEST_LIST, "", !transfer);
		for (auto& d : doorList)
			if (d)
				d->setAccessList("");
	}

	setOwner(guid);
	lastWarning = guid ? time(nullptr) : 0;

	DBTransaction trans(db);
	if (!trans.begin())
		return false;

	if (!IOMapSerialize::getInstance()->saveHouse(db, this))
	{
		std::clog << "[Error - House::setOwnerEx] Failed to save house " << id << std::endl;
		return false;
	}

	return trans.commit();
}

bool House::isGuild() const
{
	return g_config.getBool(ConfigManager::GUILD_HALLS) && guild;
}

bool House::isBidded() const
{
	Database* db = Database::getInstance();
	std::ostringstream query;
	query << "SELECT `house_id` FROM `house_auctions` WHERE `house_id` = " << id
		<< " AND `world_id` = " << g_config.getNumber(ConfigManager::WORLD_ID) << " LIMIT 1";

	if (DBResult* result = db->storeQuery(query.str()))
	{
		result->free();
		return true;
	}

	return false;
}

bool House::finishSale(uint32_t newOwner, time_t paid, time_t warning, const ItemList& roots)
{
	ownerAccountId = 0;
	rentWarnings = 0;
	paidUntil = paid;
	lastWarning = warning;
	setAccessList(SUBOWNER_LIST, "", false);
	setAccessList(GUEST_LIST, "", false);
	for (Door* door : doorList)
	{
		if (door)
			door->setAccessList("");
	}

	setOwner(newOwner);
	removePlayers(true);
	for (Item* item : roots)
	{
		if (!item || g_game.internalRemoveItem(nullptr, item, item->getItemCount(), false, FLAG_NOLIMIT) != RET_NOERROR)
		{
			std::clog << "[Error - House::finishSale] Cannot synchronize committed sale for house " << id << std::endl;
			return false;
		}
	}

	return true;
}

void House::updateDoorDescription(std::string _name, Door* door)
{
	std::string tmp = isGuild() ? "hall" : "house";
	char houseDescription[200];

	if (owner)
	{
		if (isGuild())
			IOGuild::getInstance()->getGuildById(_name, owner);
		else if (_name.empty())
			IOLoginData::getInstance()->getNameByGuid(owner, _name);

		ownerAccountId = IOLoginData::getInstance()->getAccountIdByName(_name);
		if (ownerAccountId == 0)
		{
			ownerAccountId = 0;
		}

		std::snprintf(houseDescription, sizeof(houseDescription), "It belongs to %s '%s'. %s owns this %s.", tmp.c_str(), name.c_str(),
			_name.c_str(), tmp.c_str());
	}
	else
	{
		std::snprintf(houseDescription, sizeof(houseDescription), "It belongs to %s '%s'. Nobody owns this %s. It costs %d gold coins.",
			tmp.c_str(), name.c_str(), tmp.c_str(), price);
	}

	if (!door)
	{
		for (auto& d : doorList)
			if (d)
				d->setSpecialDescription(houseDescription);
	}
	else
	{
		door->setSpecialDescription(houseDescription);
	}
}

void House::removePlayer(Player* player, bool ignoreRights)
{
	if (!player)
		return;

	if (!ignoreRights && player->hasFlag(PlayerFlag_CanEditHouses))
		return;

	Position curPos = player->getPosition();
	Position newPos = g_game.getClosestFreeTile(player, entry, false, false);
	if (g_game.internalTeleport(player, newPos, false) == RET_NOERROR && !player->isGhost())
	{
		g_game.addMagicEffect(curPos, MAGIC_EFFECT_POFF);
		g_game.addMagicEffect(newPos, MAGIC_EFFECT_TELEPORT);
	}
}

void House::removePlayers(bool ignoreInvites)
{
	PlayerVector kickList;
	for (auto& tile : houseTiles)
	{
		if (!tile)
			continue;

		if (CreatureVector* creatures = tile->getCreatures())
		{
			for (auto& creature : *creatures)
			{
				if (Player* player = creature->getPlayer())
				{
					if (!player->isRemoved() && (ignoreInvites || !isInvited(player)))
						kickList.push_back(player);
				}
			}
		}
	}

	for (auto& p : kickList)
		removePlayer(p, false);
}

bool House::kickPlayer(Player* player, Player* target)
{
	if (!target || target->isRemoved())
		return false;

	HouseTile* houseTile = target->getTile()->getHouseTile();
	if (!houseTile || houseTile->getHouse() != this)
		return false;

	bool self = (player == target);
	if (getHouseAccessLevel(player) < getHouseAccessLevel(target) && !self)
		return false;

	removePlayer(target, self);
	return true;
}

void House::clean()
{
	for (auto& bed : bedsList)
	{
		if (bed && bed->getSleeper())
			bed->wakeUp();
	}

	removePlayers(true);
	transferToDepot();
}

ItemList House::getTransferItems() const
{
	ItemList itemsToMove;
	for (HouseTile* tile : houseTiles)
	{
		if (!tile)
			continue;

		if (TileItemVector* items = tile->getItemList())
		{
			for (Item* item : *items)
			{
				if (!item)
					continue;

				if (item->isPickupable())
				{
					itemsToMove.push_back(item);
				}
				else if (Container* container = item->getContainer())
				{
					for (Item* child : container->getItemList())
					{
						if (child)
							itemsToMove.push_back(child);
					}
				}
			}
		}
	}

	return itemsToMove;
}

HouseSaleItemPlan House::getSaleItemPlan() const
{
	HouseSaleItemPlan plan;
	std::function<void(Item*, bool, bool)> classify = [&](Item* item, bool carried, bool parentRemoved)
	{
		if (!item)
			return;

		const bool protectedItem = item->isLoadedFromMap() || item->isScriptProtected() || item->getUniqueId() || item->getActionId() ||
			item->isGroundTile() || item->getDoor() || item->getBed() || item->isTeleport() || item->isMagicField() || !item->canRemove();
		if (protectedItem)
		{
			if (carried || parentRemoved)
			{
				plan.blocked.push_back(item);
				return;
			}

			if (item->isLoadedFromMap() && !item->isScriptProtected())
			{
				if (Container* container = item->getContainer())
				{
					for (Item* child : container->getItemList())
						classify(child, false, false);
				}
			}

			return;
		}

		const bool deliver = item->isMovable() && item->isPickupable();
		if (deliver && !carried)
			plan.deliveries.push_back(item);

		if (Container* container = item->getContainer())
		{
			for (Item* child : container->getItemList())
				classify(child, deliver, !deliver);
		}

		if (!deliver)
			plan.removals.push_back(item);
	};

	for (HouseTile* tile : houseTiles)
	{
		if (!tile)
			continue;

		if (TileItemVector* items = tile->getItemList())
		{
			for (Item* item : *items)
				classify(item, false, false);
		}
	}

	return plan;
}

bool House::prepareSaleDelivery(HouseSaleDeliveryPlan& plan) const
{
	plan.items = getSaleItemPlan();
	plan.backpacks.clear();
	if (!plan.items.blocked.empty())
	{
		std::clog << "[Error - House::prepareSaleDelivery] Protected items block house " << id << std::endl;
		return false;
	}

	if (plan.items.deliveries.empty())
		return true;

	constexpr uint16_t deliveryBackpackId = 1988;
	Item* item = Item::CreateItem(deliveryBackpackId);
	Container* backpack = item ? item->getContainer() : nullptr;
	const bool validBackpack = backpack && item->isMovable() && item->isPickupable() && !backpack->full();
	const uint32_t capacity = validBackpack ? backpack->capacity() : 0;
	if (item)
		item->unRef();

	if (!capacity)
	{
		std::clog << "[Error - House::prepareSaleDelivery] Invalid delivery backpack for house " << id << std::endl;
		return false;
	}

	std::unordered_set<Item*> seen;
	for (Item* delivery : plan.items.deliveries)
	{
		if (!delivery || !delivery->getParent() || !seen.insert(delivery).second)
		{
			std::clog << "[Error - House::prepareSaleDelivery] Invalid delivery item for house " << id << std::endl;
			plan.backpacks.clear();
			return false;
		}

		if (plan.backpacks.empty() || plan.backpacks.back().size() == capacity)
			plan.backpacks.emplace_back();

		plan.backpacks.back().push_back(delivery);
	}

	return true;
}

bool House::transferToDepot()
{
	if (!townId)
		return false;

	Player* player = nullptr;
	if (owner)
	{
		uint32_t tmp = owner;
		if (isGuild() && !IOGuild::getInstance()->swapGuildIdToOwner(tmp))
			tmp = 0;

		if (tmp)
			player = g_game.getPlayerByGuidEx(tmp);
	}

	ItemList moveList = getTransferItems();

	if (player)
	{
		Depot* depot = player->getDepot(townId, true);
		for (auto& item : moveList)
		{
			if (item && item->getParent())
			{
				g_game.internalMoveItem(
					nullptr, item->getParent(), depot, INDEX_WHEREEVER, item, item->getItemCount(), nullptr, FLAG_NOLIMIT);
			}
		}

		if (player->isVirtual())
		{
			IOLoginData::getInstance()->savePlayer(player);
			delete player;
		}
	}
	else
	{
		for (auto& item : moveList)
		{
			if (item)
				g_game.internalRemoveItem(nullptr, item, item->getItemCount(), false, FLAG_NOLIMIT);
		}
	}

	return true;
}

static Item* copyHouseSaleItem(Item* source, const std::unordered_set<Item*>& removals, std::unordered_set<Item*>& copied)
{
	if (!source || !source->getParent() || !copied.insert(source).second)
		return nullptr;

	std::unique_ptr<Item, HouseDeliveryItemDeleter> copy(source->copyForHouseDelivery());
	if (!copy)
		return nullptr;

	if (Container* original = source->getContainer())
	{
		Container* destination = copy->getContainer();
		if (!destination)
			return nullptr;

		for (auto it = original->getReversedItems(); it != original->getReversedEnd(); ++it)
		{
			Item* child = *it;
			if (removals.count(child))
				continue;

			std::unique_ptr<Item, HouseDeliveryItemDeleter> childCopy(copyHouseSaleItem(child, removals, copied));
			if (!childCopy)
				return nullptr;

			destination->__internalAddThing(childCopy.get());
			if (childCopy->getParent() != destination)
				return nullptr;

			childCopy.release();
		}
	}

	return copy.release();
}

bool House::stageSaleDelivery(HouseSaleDeliveryPlan& plan, HouseDeliveryBags& bags) const
{
	bags.clear();
	if (!prepareSaleDelivery(plan))
		return false;

	const std::unordered_set<Item*> removals(plan.items.removals.begin(), plan.items.removals.end());
	std::unordered_set<Item*> copied;
	HouseDeliveryBags staged;
	for (const ItemList& batch : plan.backpacks)
	{
		std::unique_ptr<Item, HouseDeliveryItemDeleter> item(Item::CreateItem(1988));
		Container* backpack = item ? item->getContainer() : nullptr;
		if (!backpack || !item->isMovable() || !item->isPickupable() || backpack->full() || batch.size() > backpack->capacity())
		{
			std::clog << "[Error - House::stageSaleDelivery] Invalid delivery backpack for house " << id << std::endl;
			return false;
		}

		for (auto it = batch.rbegin(); it != batch.rend(); ++it)
		{
			std::unique_ptr<Item, HouseDeliveryItemDeleter> copy(copyHouseSaleItem(*it, removals, copied));
			if (!copy)
			{
				std::clog << "[Error - House::stageSaleDelivery] Cannot copy delivery items for house " << id << std::endl;
				return false;
			}

			backpack->__internalAddThing(copy.get());
			if (copy->getParent() != backpack)
			{
				std::clog << "[Error - House::stageSaleDelivery] Cannot fill delivery backpack for house " << id << std::endl;
				return false;
			}

			copy.release();
		}

		staged.emplace_back(backpack);
		item.release();
	}

	bags = std::move(staged);
	return true;
}

bool House::prepareSaleRemoval(const HouseSaleItemPlan& plan, ItemList& roots) const
{
	roots.clear();
	const HouseSaleItemPlan current = getSaleItemPlan();
	if (!plan.blocked.empty() || !current.blocked.empty() || current.deliveries != plan.deliveries || current.removals != plan.removals)
	{
		std::clog << "[Error - House::prepareSaleRemoval] Sale items changed for house " << id << std::endl;
		return false;
	}

	std::unordered_set<Item*> selected;
	for (Item* item : plan.deliveries)
	{
		if (!item || !selected.insert(item).second)
		{
			std::clog << "[Error - House::prepareSaleRemoval] Invalid delivery for house " << id << std::endl;
			return false;
		}
	}

	for (Item* item : plan.removals)
	{
		if (!item || !selected.insert(item).second)
		{
			std::clog << "[Error - House::prepareSaleRemoval] Invalid removal for house " << id << std::endl;
			return false;
		}
	}

	auto appendRoot = [&](Item* item)
	{
		Cylinder* parent = item->getParent();
		Tile* tile = item->getTile();
		if (!parent || !tile || !tile->getHouseTile() || tile->getHouseTile()->getHouse() != this)
			return false;

		std::unordered_set<Cylinder*> visited;
		for (Cylinder* currentParent = parent; currentParent; currentParent = currentParent->getParent())
		{
			if (!visited.insert(currentParent).second)
				return false;

			if (Item* parentItem = currentParent->getItem())
			{
				if (selected.count(parentItem))
					return true;
			}
		}

		if (!item->canRemove() || parent->__queryRemove(item, item->getItemCount(), FLAG_IGNORENOTMOVABLE, nullptr) != RET_NOERROR)
			return false;

		roots.push_back(item);
		return true;
	};

	for (Item* item : plan.deliveries)
	{
		if (!appendRoot(item))
		{
			std::clog << "[Error - House::prepareSaleRemoval] Cannot remove delivery from house " << id << std::endl;
			roots.clear();
			return false;
		}
	}

	for (Item* item : plan.removals)
	{
		if (!appendRoot(item))
		{
			std::clog << "[Error - House::prepareSaleRemoval] Cannot remove object from house " << id << std::endl;
			roots.clear();
			return false;
		}
	}

	return true;
}

bool House::isInvited(const Player* player)
{
	return getHouseAccessLevel(player) != HOUSE_NO_INVITED;
}

AccessHouseLevel_t House::getHouseAccessLevel(const Player* player)
{
	if (!player)
		return HOUSE_NO_INVITED;

	if (g_config.getBool(ConfigManager::HOUSE_OWNED_BY_ACCOUNT) && player->getAccount() == ownerAccountId)
		return HOUSE_OWNER;

	if (player->hasFlag(PlayerFlag_CanEditHouses))
		return HOUSE_OWNER;

	if (!owner)
		return HOUSE_NO_INVITED;

	AccessHouseLevel_t tmp = HOUSE_NO_INVITED;
	if (isGuild())
	{
		if (player->getGuildId() == owner)
		{
			switch (player->getGuildLevel())
			{
				case GUILDLEVEL_LEADER:
					return HOUSE_OWNER;
				case GUILDLEVEL_VICE:
					return HOUSE_SUBOWNER;
				default:
					tmp = HOUSE_GUEST;
			}
		}
	}
	else if (player->getGUID() == owner || player->marriage == owner)
		return HOUSE_OWNER;

	if (subOwnerList.isInList(player))
		return HOUSE_SUBOWNER;

	if (guestList.isInList(player))
		return HOUSE_GUEST;

	return tmp;
}

bool House::canEditAccessList(uint32_t listId, const Player* player)
{
	switch (getHouseAccessLevel(player))
	{
		case HOUSE_OWNER:
			return true;
		case HOUSE_SUBOWNER:
			return listId == GUEST_LIST;
		default:
			return false;
	}
}

bool House::getAccessList(uint32_t listId, std::string& list) const
{
	if (listId == GUEST_LIST)
	{
		guestList.getList(list);
		return true;
	}

	if (listId == SUBOWNER_LIST)
	{
		subOwnerList.getList(list);
		return true;
	}

	if (listId > std::numeric_limits<uint8_t>::max())
		return false;
	if (Door* door = getDoorByNumber(static_cast<uint8_t>(listId)))
		return door->getAccessList(list);

	return false;
}

bool House::setAccessList(uint32_t listId, const std::string& textlist, bool teleport)
{
	if (listId == GUEST_LIST)
		guestList.parseList(textlist);
	else if (listId == SUBOWNER_LIST)
		subOwnerList.parseList(textlist);
	else
	{
		if (listId > std::numeric_limits<uint8_t>::max())
			return false;
		Door* door = getDoorByNumber(static_cast<uint8_t>(listId));
		if (!door)
			return false;
		door->setAccessList(textlist);
		return true;
	}

	if (teleport)
		removePlayers(false);
	return true;
}

bool House::updateAccessListInDB(uint32_t listId)
{
	std::string list;
	if (!getAccessList(listId, list))
	{
		std::clog << "[Error - House::updateAccessListInDB] Access list not found for house " << getId() << "." << std::endl;
		return false;
	}

	Database* db = Database::getInstance();
	if (!db)
	{
		std::clog << "[Error - House::updateAccessListInDB] Database is unavailable for house " << getId() << "." << std::endl;
		return false;
	}
	std::ostringstream query;

	query << "REPLACE INTO house_lists (house_id, world_id, listid, list) VALUES (" << getId() << ", "
		<< g_config.getNumber(ConfigManager::WORLD_ID) << ", " << listId << ", " << db->escapeString(list) << ");";

	if (!db->query(query.str()))
	{
		std::clog << "[Error - House::updateAccessListInDB] Saving access list " << listId << " for house " << getId() << " could not be confirmed." << std::endl;
		return false;
	}
	return true;
}

TransferItem* TransferItem::createTransferItem(House* house)
{
	if (!house)
		return nullptr;

	TransferItem* transferItem = new TransferItem(house);
	transferItem->addRef();
	transferItem->setID(ITEM_HOUSE_TRANSFER);

	char buffer[150];
	std::snprintf(buffer, sizeof(buffer), "It is a %s transfer document for '%s'.", house->isGuild() ? "guild hall" : "house",
		house->getName().c_str());

	transferItem->setSpecialDescription(buffer);
	transferItem->setSubType(1);
	return transferItem;
}

bool TransferItem::onTradeEvent(TradeEvents_t event, Player* owner, Player* seller)
{
	switch (event)
	{
		case ON_TRADE_TRANSFER:
		{
			if (house)
				house->setOwnerEx(owner->getGUID(), true);

			g_game.internalRemoveItem(nullptr, this, getItemCount());
			seller->transferContainer.setParent(nullptr);
			break;
		}
		case ON_TRADE_CANCEL:
		{
			owner->transferContainer.setParent(nullptr);
			owner->transferContainer.__removeThing(this, getItemCount());
			g_game.freeThing(this);
			break;
		}
		default:
			return false;
	}

	return true;
}

void AccessList::getList(std::string& _list) const
{
	std::stringstream ss(list);
	std::string line;
	std::set<std::string> uniqueLines;
	std::ostringstream out;

	while (std::getline(ss, line))
	{
		trimString(line);
		trim_left(line, "\t");
		trim_right(line, "\t");
		trimString(line);

		if (line.empty())
			continue;

		if (uniqueLines.find(line) != uniqueLines.end())
			continue;

		uniqueLines.insert(line);
		out << line << "\n";
	}

	_list = out.str();

	while (!_list.empty() && (_list.back() == '\n' || _list.back() == '\r'))
	{
		_list.pop_back();
	}
}

bool AccessList::parseList(const std::string& _list)
{
	playerList.clear();
	guildList.clear();
	expressionList.clear();
	regexList.clear();

	list = _list;
	if (_list.empty())
		return true;

	std::stringstream listStream(_list);
	std::string line;
	while (std::getline(listStream, line))
	{
		trimString(line);
		trim_left(line, "\t");
		trim_right(line, "\t");
		trimString(line);

		toLowerCaseString(line);
		if (line.substr(0, 1) == "#" || line.length() > 100)
			continue;

		if (line.find("@") != std::string::npos)
		{
			auto pos = line.find("@");
			if (pos != std::string::npos && pos > 0)
				addGuild(line.substr(pos + 1), line.substr(0, pos));
		}
		else if (line.find("!") != std::string::npos || line.find("*") != std::string::npos || line.find("?") != std::string::npos)
			addExpression(line);
		else
			addPlayer(line);
	}

	return true;
}

bool AccessList::isInList(const Player* player)
{
	if (!player)
		return false;

	std::string name = player->getName();
	std::cmatch what;
	try
	{
		toLowerCaseString(name);
		for (auto& rx : regexList)
		{
			if (std::regex_match(name.c_str(), what, rx.first))
				return rx.second;
		}
	}
	catch (...)
	{
		// Security: ignore regex errors safely
	}

	if (playerList.find(player->getGUID()) != playerList.end())
		return true;

	for (auto& g : guildList)
	{
		if (g.first == player->getGuildId() && (static_cast<uint32_t>(g.second) == player->getRankId() || g.second == -1))
			return true;
	}

	return false;
}

bool AccessList::addPlayer(const std::string& name)
{
	if (name.empty())
		return false;

	std::string tmp = name;
	uint32_t guid;
	if (!IOLoginData::getInstance()->getGuidByName(guid, tmp) || playerList.find(guid) != playerList.end())
		return false;

	playerList.insert(guid);
	return true;
}

bool AccessList::addGuild(const std::string& guildName, const std::string& rankName)
{
	if (guildName.empty())
		return false;

	uint32_t guildId;
	if (!IOGuild::getInstance()->getGuildId(guildId, guildName))
		return false;

	std::string tmp = rankName;
	int32_t rankId = IOGuild::getInstance()->getRankIdByName(guildId, tmp);

	if (rankId == 0)
	{
		if (tmp.find("?") != std::string::npos || tmp.find("!") != std::string::npos || tmp.find("*") != std::string::npos)
			rankId = -1;
	}

	if (rankId == 0)
		return false;

	for (auto& g : guildList)
	{
		if (g.first == guildId && g.second == rankId)
			return true;
	}

	guildList.emplace_back(guildId, rankId);
	return true;
}

bool AccessList::addExpression(const std::string& expression)
{
	if (expression.empty())
		return false;

	for (const auto& expr : expressionList)
	{
		if (expr == expression)
			return false;
	}

	std::string out;
	const std::string meta = ".[{}()\\+|^$";
	for (char c : expression)
	{
		if (meta.find(c) != std::string::npos)
			out += "\\";

		out += c;
	}

	replaceString(out, "**", "");
	replaceString(out, "*", ".*");
	replaceString(out, "?", ".?");

	try
	{
		if (!out.empty())
		{
			expressionList.push_back(out);
			if (out.front() == '!')
			{
				if (out.size() > 1)
					regexList.emplace_front(std::regex(out.substr(1)), false);
			}
			else
			{
				regexList.emplace_back(std::regex(out), true);
			}
		}
	}
	catch (...)
	{
		// Defensive: ignore invalid regex
	}

	return true;
}

Door::~Door()
{
	delete accessList;
}

Attr_ReadValue Door::readAttr(AttrTypes_t attr, PropStream& propStream)
{
	if (attr != ATTR_HOUSEDOORID)
		return Item::readAttr(attr, propStream);

	uint8_t _doorId = 0;
	if (!propStream.getByte(_doorId))
		return ATTR_READ_ERROR;

	doorId = _doorId;
	return ATTR_READ_CONTINUE;
}

void Door::copyAttributes(Item* item)
{
	Item::copyAttributes(item);
	if (Door* door = item->getDoor())
	{
		doorId = door->getDoorId();
		std::string list;
		if (door->getAccessList(list))
			setAccessList(list);
	}
}

void Door::onRemoved()
{
	Item::onRemoved();
	if (house)
		house->removeDoor(this);
}

bool Door::canUse(const Player* player)
{
	if (!player)
		return false;

	if (!house || house->getHouseAccessLevel(player) >= HOUSE_SUBOWNER)
		return true;

	return accessList ? accessList->isInList(player) : false;
}

void Door::setHouse(House* _house)
{
	if (house)
		return;

	house = _house;
	if (!accessList)
		accessList = new AccessList();
}

bool Door::getAccessList(std::string& list) const
{
	if (!house || !accessList)
		return false;

	accessList->getList(list);
	return true;
}

void Door::setAccessList(const std::string& textlist)
{
	if (!accessList)
		accessList = new AccessList();

	accessList->parseList(textlist);
}

Houses::Houses()
{
	rentPeriod = RENTPERIOD_NEVER;
	std::string strValue = asLowerCaseString(g_config.getString(ConfigManager::HOUSE_RENT_PERIOD));
	if (strValue == "yearly")
		rentPeriod = RENTPERIOD_YEARLY;
	else if (strValue == "monthly")
		rentPeriod = RENTPERIOD_MONTHLY;
	else if (strValue == "weekly")
		rentPeriod = RENTPERIOD_WEEKLY;
	else if (strValue == "daily")
		rentPeriod = RENTPERIOD_DAILY;
}

bool Houses::loadFromXml(std::string filename)
{
	pugi::xml_document doc;
	if (!doc.load_file(filename.c_str()))
	{
		std::clog << "[Warning - Houses::loadFromXml] Cannot load houses file." << std::endl;
		std::clog << getLastXMLError() << std::endl;
		return false;
	}

	pugi::xml_node root = doc.child("houses");
	if (!root)
	{
		std::clog << "[Error - Houses::loadFromXml] Malformed houses file." << std::endl;
		return false;
	}

	int32_t intValue;
	std::string strValue;
	for (pugi::xml_node houseNode = root.child("house"); houseNode; houseNode = houseNode.next_sibling("house"))
	{
		int32_t houseId = 0;
		if (!readXMLInteger(houseNode, "houseid", houseId))
		{
			std::clog << "[Error - Houses::loadFromXml] Could not read houseId" << std::endl;
			return false;
		}

		House* house = Houses::getInstance()->getHouse(houseId);
		if (!house)
		{
			std::clog << "[Error - Houses::loadFromXml] Unknown house with id: " << houseId << std::endl;
			return false;
		}

		Position entry(0, 0, 0);
		if (readXMLInteger(houseNode, "entryx", intValue))
			entry.x = intValue;

		if (readXMLInteger(houseNode, "entryy", intValue))
			entry.y = intValue;

		if (readXMLInteger(houseNode, "entryz", intValue))
			entry.z = intValue;

		if (readXMLString(houseNode, "name", strValue))
			house->setName(strValue);
		else
			house->resetSyncFlag(House::HOUSE_SYNC_NAME);

		house->setEntry(entry);
		if (!entry.x || !entry.y)
		{
			std::clog << "[Warning - Houses::loadFromXml] House entry not set for: " << house->getName() << " (" << houseId << ")"
				<< std::endl;
		}

		if (readXMLInteger(houseNode, "townid", intValue))
			house->setTownId(intValue);
		else
			house->resetSyncFlag(House::HOUSE_SYNC_TOWN);

		if (readXMLInteger(houseNode, "size", intValue))
			house->setSize(intValue);
		else
			house->resetSyncFlag(House::HOUSE_SYNC_SIZE);

		if (readXMLString(houseNode, "guildhall", strValue))
			house->setGuild(booleanString(strValue));
		else
			house->resetSyncFlag(House::HOUSE_SYNC_GUILD);

		uint32_t rent = 0;
		if (readXMLInteger(houseNode, "rent", intValue))
			rent = intValue;

		uint32_t price = (house->getSize() + house->getBedsCount()) * g_config.getNumber(ConfigManager::HOUSE_PRICE);
		if (g_config.getBool(ConfigManager::HOUSE_RENTASPRICE) && rent)
			price = rent;

		house->setPrice(price);
		if (g_config.getBool(ConfigManager::HOUSE_PRICEASRENT))
			house->setRent(price);
		else
			house->setRent(rent);

		house->setOwner(0);
	}

	return true;
}

void Houses::check()
{
	uint64_t start = OTSYS_TIME();
	std::clog << "> Checking houses..." << std::endl;

	time_t currentTime = time(nullptr);
	for (auto& it : houseMap)
		payHouse(it.second, currentTime, 0);

	std::clog << "Houses checked in " << (OTSYS_TIME() - start) / 1000.0 << " seconds." << std::endl;
}

bool Houses::payRent(Player* player, House* house, uint32_t bid, time_t _time)
{
	if (!player || !house)
		return false;

	if (rentPeriod == RENTPERIOD_NEVER || !house->getOwner() || house->getPaidUntil() > _time || !house->getRent() ||
		player->hasCustomFlag(PlayerCustomFlag_IgnoreHouseRent))
		return true;

	Town* town = Towns::getInstance()->getTown(house->getTownId());
	if (!town)
		return false;

	bool paid = false;
	uint32_t amount = house->getRent() + bid;
	if (g_config.getBool(ConfigManager::BANK_SYSTEM) && player->balance >= amount)
	{
		player->balance -= amount;
		paid = true;
	}
	else if (Depot* depot = player->getDepot(town->getID(), true))
	{
		paid = g_game.removeMoney(depot, amount, FLAG_NOLIMIT);
	}

	if (!paid)
		return false;

	if (!_time)
		_time = time(nullptr);

	uint32_t paidUntil = _time;
	switch (rentPeriod)
	{
		case RENTPERIOD_DAILY:
			paidUntil += 86400;
			break;
		case RENTPERIOD_WEEKLY:
			paidUntil += 7 * 86400;
			break;
		case RENTPERIOD_MONTHLY:
			paidUntil += 30 * 86400;
			break;
		case RENTPERIOD_YEARLY:
			paidUntil += 365 * 86400;
			break;
		default:
			break;
	}

	house->setLastWarning(0);
	house->setRentWarnings(0);
	house->setPaidUntil(paidUntil);
	return true;
}

static bool evictHouse(House* house)
{
	Database* db = Database::getInstance();
	std::ostringstream query;
	query << "DELETE FROM `house_sale_offers` WHERE `world_id` = " << g_config.getNumber(ConfigManager::WORLD_ID)
		<< " AND `house_id` = " << house->getId() << " AND `state` = 0";

	if (!db->query(query.str()))
	{
		std::clog << "[Error - Houses::payHouse] Cannot cancel unaccepted offer for house " << house->getId() << std::endl;
		return false;
	}

	if (!house->setOwnerEx(0, true))
	{
		std::clog << "[Warning - Houses::payHouse] Cannot evict house " << house->getId()
			<< "; check for an accepted sale or a database error." << std::endl;
		return false;
	}

	return true;
}

bool Houses::payHouse(House* house, time_t _time, uint32_t bid)
{
	if (!house)
		return false;

	if (rentPeriod == RENTPERIOD_NEVER || !house->getOwner() || house->getPaidUntil() > _time || !house->getRent())
		return true;

	Town* town = Towns::getInstance()->getTown(house->getTownId());
	if (!town)
		return false;

	uint32_t owner = house->getOwner();
	if (house->isGuild() && !IOGuild::getInstance()->swapGuildIdToOwner(owner))
	{
		evictHouse(house);
		return false;
	}

	std::string name;
	if (!IOLoginData::getInstance()->getNameByGuid(owner, name))
	{
		evictHouse(house);
		return false;
	}

	Player* player = g_game.getPlayerByNameEx(name);
	if (!player)
		return false;

	if (!player->isPremium() && g_config.getBool(ConfigManager::HOUSE_NEED_PREMIUM))
	{
		evictHouse(house);
		if (player->isVirtual())
			delete player;

		return false;
	}

	int32_t loginClean = g_config.getNumber(ConfigManager::HOUSE_CLEAN_OLD);
	if (loginClean && _time >= (player->getLastLogin() + loginClean))
	{
		evictHouse(house);
		if (player->isVirtual())
			delete player;
		return false;
	}

	if (payRent(player, house, bid, _time) || _time < (house->getLastWarning() + 86400))
	{
		if (player->isVirtual())
		{
			IOLoginData::getInstance()->savePlayer(player);
			delete player;
		}
		return true;
	}

	uint32_t warningsLimit = 7;
	switch (rentPeriod)
	{
		case RENTPERIOD_DAILY:
			warningsLimit = 1;
			break;
		case RENTPERIOD_WEEKLY:
			warningsLimit = 3;
			break;
		case RENTPERIOD_YEARLY:
			warningsLimit = 14;
			break;
		default:
			break;
	}

	uint32_t warnings = house->getRentWarnings();
	if (warnings >= warningsLimit)
	{
		evictHouse(house);
		if (player->isVirtual())
			delete player;
		return false;
	}

	if (Depot* depot = player->getDepot(town->getID(), true))
	{
		if (Item* letter = Item::CreateItem(ITEM_LETTER_STAMPED))
		{
			if (g_game.internalAddItem(nullptr, depot, letter, INDEX_WHEREEVER, FLAG_NOLIMIT) == RET_NOERROR)
			{
				letter->setWriter(g_config.getString(ConfigManager::SERVER_NAME));
				letter->setDate(std::time(nullptr));
				std::ostringstream s;
				s << "Warning!\nThe ";
				switch (rentPeriod)
				{
					case RENTPERIOD_DAILY:
						s << "daily";
						break;
					case RENTPERIOD_WEEKLY:
						s << "weekly";
						break;
					case RENTPERIOD_MONTHLY:
						s << "monthly";
						break;
					case RENTPERIOD_YEARLY:
						s << "annual";
						break;
					default:
						break;
				}

				s << " rent of " << house->getRent() << " gold for your " << (house->isGuild() ? "guild hall" : "house") << " \""
					<< house->getName() << "\" has to be paid. Have it within " << (warningsLimit - warnings)
					<< " days or you will lose your " << (house->isGuild() ? "guild hall" : "house") << ".";

				letter->setText(s.str().c_str());
				if (player->isVirtual())
					IOLoginData::getInstance()->savePlayer(player);
			}
			else
			{
				g_game.freeThing(letter);
			}
		}
	}

	house->setLastWarning(_time);
	house->setRentWarnings(++warnings);
	if (player->isVirtual())
		delete player;

	return false;
}

House* Houses::getHouse(uint32_t houseId, bool add)
{
	auto it = houseMap.find(houseId);
	if (it != houseMap.end())
		return it->second;

	if (!add)
		return nullptr;

	houseMap[houseId] = new House(houseId);
	return houseMap[houseId];
}

House* Houses::getHouseByPlayer(Player* player)
{
	if (!player || player->isRemoved())
		return nullptr;

	if (HouseTile* houseTile = player->getTile()->getHouseTile())
	{
		if (House* house = houseTile->getHouse())
			return house;
	}
	return nullptr;
}

House* Houses::getHouseByPlayerId(uint32_t playerId)
{
	for (auto& it : houseMap)
	{
		if (!it.second->isGuild() && it.second->getOwner() == playerId)
			return it.second;
	}
	return nullptr;
}

House* Houses::getHouseByGuildId(uint32_t guildId)
{
	for (auto& it : houseMap)
	{
		if (it.second->isGuild() && it.second->getOwner() == guildId)
			return it.second;
	}
	return nullptr;
}

uint32_t Houses::getHousesCount(uint32_t accId)
{
	Account account = IOLoginData::getInstance()->loadAccount(accId);
	uint32_t guid, count = 0;
	for (auto& ch : account.charList)
	{
		std::string characterName = g_loginServerMode ? ch.first : ch.second.name;
		if (IOLoginData::getInstance()->getGuidByName(guid, characterName) && getHouseByPlayerId(guid))
			++count;
	}
	return count;
}

static bool countPurchaseAccountHouses(Database* db, const HouseMap& houses, uint32_t accountId, uint32_t& count);

static bool saleEnabled(Player* player)
{
	const int64_t hour = g_config.getNumber(ConfigManager::GLOBALSAVE_H);
	const int64_t minute = g_config.getNumber(ConfigManager::GLOBALSAVE_M);
	return player && !player->isRemoved() && player->isSaving() && g_config.getBool(ConfigManager::SAVE_PLAYER_DATA) &&
		g_config.getBool(ConfigManager::HOUSE_BUY_AND_SELL) && g_config.getBool(ConfigManager::BANK_SYSTEM) &&
		g_config.getBool(ConfigManager::GLOBALSAVE_ENABLED) && hour >= 0 && hour <= 23 && minute >= 0 && minute <= 59;
}

static bool salePrice(DBResult* result, uint64_t& price)
{
	const std::string text = result->getDataString("price");
	if (text.empty() || text.find_first_not_of("0123456789") != std::string::npos)
		return false;
	try
	{
		size_t end = 0;
		price = std::stoull(text, &end);
		return end == text.size();
	}
	catch (const std::exception&)
	{
		return false;
	}
}

// Checks both persisted and live ownership. The caller owns the database transaction.
static HouseSaleResult validateSale(Database* db, Houses* houses, const HouseMap& houseMap, House* house, uint32_t sellerId, Player* buyer,
	bool existingOffer, bool applying = false)
{
	if (!house || !house->getOwner() || !sellerId)
		return HOUSE_SALE_CONFLICT;
	const uint32_t world = static_cast<uint32_t>(g_config.getNumber(ConfigManager::WORLD_ID));
	const uint32_t guild = buyer && house->isGuild() ? buyer->getGuildId() : 0;
	if (buyer)
	{
		if (!saleEnabled(buyer) || buyer->getGUID() == sellerId)
			return HOUSE_SALE_INVALID;
		if (house->isGuild())
		{
			if (!guild || buyer->getGuildLevel() != GUILDLEVEL_LEADER || houses->getHouseByGuildId(guild))
				return HOUSE_SALE_INVALID;
		}
		else if (houses->getHouseByPlayerId(buyer->getGUID()) ||
			(g_config.getBool(ConfigManager::HOUSE_NEED_PREMIUM) && !buyer->isPremium()) ||
			buyer->getLevel() < static_cast<uint32_t>(g_config.getNumber(ConfigManager::LEVEL_TO_BUY_HOUSE)))
		{
			return HOUSE_SALE_INVALID;
		}
	}

	std::ostringstream query;
	query << "SELECT (SELECT COUNT(*) FROM `houses` WHERE `id` = " << house->getId() << " AND `world_id` = " << world
		<< " AND `owner` = " << house->getOwner() << " AND `guild` = " << (house->isGuild() ? 1 : 0) << ") AS `house`, "
		<< "(SELECT COUNT(*) FROM `players` AS p WHERE p.`id` = " << sellerId << " AND p.`world_id` = " << world
		<< " AND p.`deleted` = 0";
	if (house->isGuild())
		query << " AND EXISTS (SELECT 1 FROM `guild_ranks` AS r WHERE r.`id` = p.`rank_id` AND r.`guild_id` = " << house->getOwner()
			<< " AND r.`level` = " << GUILDLEVEL_LEADER << ')';
	else
		query << " AND p.`id` = " << house->getOwner();
	query << ") AS `seller`, (SELECT COUNT(*) FROM `house_auctions` WHERE `world_id` = " << world << " AND `house_id` = " << house->getId()
		<< ") AS `auctions`, "
		<< "(SELECT COUNT(*) FROM `house_purchase_reservations` WHERE `world_id` = " << world << " AND (`house_id` = " << house->getId();
	if (buyer)
	{
		query << " OR `buyer_id` = " << buyer->getGUID();
		if (guild)
			query << " OR `guild_id` = " << guild;
	}
	query << ")) AS `purchases`, (SELECT COUNT(*) FROM `house_sale_offers` WHERE `world_id` = " << world
		<< " AND (`house_id` = " << house->getId() << " OR `seller_id` = " << sellerId << ")";
	if (existingOffer)
		query << " AND `house_id` <> " << house->getId();
	query << ") AS `offers`";
	if (buyer)
	{
		query << ", (SELECT COUNT(*) FROM `players` AS b WHERE b.`id` = " << buyer->getGUID()
			<< " AND b.`account_id` = " << buyer->getAccount() << " AND b.`world_id` = " << world << " AND b.`deleted` = 0";
		if (guild)
			query << " AND EXISTS (SELECT 1 FROM `guild_ranks` AS br WHERE br.`id` = b.`rank_id` AND br.`guild_id` = " << guild
				<< " AND br.`level` = " << GUILDLEVEL_LEADER << ')';
		query << ") AS `buyer`, "
			<< "(SELECT COUNT(*) FROM `house_sale_offers` AS s JOIN `players` AS p ON p.`id` = s.`buyer_id` "
			<< "JOIN `houses` AS h ON h.`id` = s.`house_id` AND h.`world_id` = s.`world_id` "
			<< "LEFT JOIN `guild_ranks` AS r ON r.`id` = p.`rank_id` WHERE s.`world_id` = " << world
			<< " AND s.`state` = 1 AND (s.`buyer_id` = " << buyer->getGUID();
		if (guild)
			query << " OR (h.`guild` = 1 AND r.`guild_id` = " << guild << ')';
		query << ')';
		if (applying)
			query << " AND s.`house_id` <> " << house->getId();
		query << ") AS `accepted`, "
			<< "(SELECT COUNT(*) FROM `house_purchase_reservations` WHERE `world_id` = " << world
			<< " AND `account_id` = " << buyer->getAccount() << " AND `guild_id` = 0) + "
			<< "(SELECT COUNT(*) FROM `house_sale_offers` AS s JOIN `players` AS p ON p.`id` = s.`buyer_id` "
			<< "JOIN `houses` AS h ON h.`id` = s.`house_id` AND h.`world_id` = s.`world_id` WHERE s.`world_id` = " << world
			<< " AND s.`state` = 1 AND h.`guild` = 0 AND p.`account_id` = " << buyer->getAccount();
		if (applying)
			query << " AND s.`house_id` <> " << house->getId();
		query << ") AS `pending`";
	}
	DBResult* result = db->storeQuery(query.str());
	if (!result)
		return HOUSE_SALE_DATABASE_ERROR;
	const bool conflict = result->getDataInt("house") != 1 || result->getDataInt("seller") != 1 || result->getDataInt("auctions") ||
		result->getDataInt("purchases") || result->getDataInt("offers") ||
		(buyer && (result->getDataInt("buyer") != 1 || result->getDataInt("accepted")));
	const uint32_t pending = buyer ? static_cast<uint32_t>(result->getDataInt("pending")) : 0;
	result->free();
	if (conflict)
		return HOUSE_SALE_CONFLICT;
	const uint32_t limit = static_cast<uint16_t>(g_config.getNumber(ConfigManager::HOUSES_PER_ACCOUNT));
	if (buyer && !house->isGuild() && limit)
	{
		uint32_t count = 0;
		if (!countPurchaseAccountHouses(db, houseMap, buyer->getAccount(), count))
			return HOUSE_SALE_DATABASE_ERROR;
		if (count >= limit || pending >= limit - count)
			return HOUSE_SALE_CONFLICT;
	}
	return HOUSE_SALE_SUCCESS;
}

HouseSaleResult Houses::createSaleOffer(Player* seller, Player* buyer, uint64_t price)
{
	if (!saleEnabled(seller) || (buyer ? (!price || !saleEnabled(buyer)) : price != 0))
		return HOUSE_SALE_INVALID;
	Tile* tile = g_game.getTile(seller->getPosition());
	House* house = tile && tile->getHouseTile() ? tile->getHouseTile()->getHouse() : nullptr;
	if (!house || !house->getOwner() ||
		(house->isGuild() ? (seller->getGuildId() != house->getOwner() || seller->getGuildLevel() != GUILDLEVEL_LEADER)
			: (seller->getGUID() != house->getOwner())))
		return HOUSE_SALE_INVALID;
	if (!buyer)
	{
		const int64_t commission = g_config.getNumber(ConfigManager::HOUSE_SALE_COMMISSION);
		if (commission < 0 || commission > 100)
			return HOUSE_SALE_INVALID;
		price = static_cast<uint64_t>(house->getPrice()) * static_cast<uint64_t>(100 - commission) / 100;
	}
	Database* db = Database::getInstance();
	DBTransaction transaction(db);
	if (!transaction.begin())
		return HOUSE_SALE_DATABASE_ERROR;
	const HouseSaleResult checked = validateSale(db, this, houseMap, house, seller->getGUID(), buyer, false);
	if (checked != HOUSE_SALE_SUCCESS)
		return checked;
	const uint32_t world = static_cast<uint32_t>(g_config.getNumber(ConfigManager::WORLD_ID));
	std::ostringstream query;
	query << "INSERT INTO `house_sale_offers` (`world_id`,`house_id`,`seller_id`,`buyer_id`,`price`,`state`) VALUES (" << world << ','
		<< house->getId() << ',' << seller->getGUID() << ',';
	if (buyer)
		query << buyer->getGUID();
	else
		query << "NULL";
	query << ',' << price << ',' << (buyer ? 0 : 1) << ')';
	if (!db->query(query.str()))
		return HOUSE_SALE_DATABASE_ERROR;
	bool rolledBack = false;
	if (transaction.commit(&rolledBack))
		return HOUSE_SALE_SUCCESS;
	return HOUSE_SALE_UNCERTAIN;
}

HouseSaleResult Houses::acceptSaleOffer(Player* buyer, const std::string& sellerName)
{
	if (!saleEnabled(buyer) || sellerName.empty())
		return HOUSE_SALE_INVALID;
	Database* db = Database::getInstance();
	DBTransaction transaction(db);
	if (!transaction.begin())
		return HOUSE_SALE_DATABASE_ERROR;
	const uint32_t world = static_cast<uint32_t>(g_config.getNumber(ConfigManager::WORLD_ID));
	std::ostringstream query;
	query << "SELECT COUNT(*) AS `offers` FROM `house_sale_offers` AS s JOIN `players` AS p ON p.`id` = s.`seller_id` "
		<< "WHERE s.`world_id` = " << world << " AND s.`buyer_id` = " << buyer->getGUID()
		<< " AND p.`name` = " << db->escapeString(sellerName);
	DBResult* result = db->storeQuery(query.str());
	if (!result)
		return HOUSE_SALE_DATABASE_ERROR;
	const int32_t count = result->getDataInt("offers");
	result->free();
	if (count != 1)
		return HOUSE_SALE_CONFLICT;
	query.str("");
	query.clear();
	query << "SELECT s.`house_id`,s.`seller_id`,s.`price`,s.`state` FROM `house_sale_offers` AS s "
		<< "JOIN `players` AS p ON p.`id` = s.`seller_id` WHERE s.`world_id` = " << world << " AND s.`buyer_id` = " << buyer->getGUID()
		<< " AND p.`name` = " << db->escapeString(sellerName) << " FOR UPDATE";
	result = db->storeQuery(query.str());
	if (!result)
		return HOUSE_SALE_DATABASE_ERROR;
	const int64_t houseId = result->getDataLong("house_id"), sellerId = result->getDataLong("seller_id");
	const int32_t state = result->getDataInt("state");
	uint64_t price = 0;
	const bool validPrice = salePrice(result, price);
	result->free();
	if (houseId <= 0 || houseId > std::numeric_limits<uint32_t>::max() || sellerId <= 0 || sellerId > std::numeric_limits<int32_t>::max() ||
		!validPrice || !price || state != 0)
		return HOUSE_SALE_CONFLICT;
	House* house = getHouse(static_cast<uint32_t>(houseId));
	const HouseSaleResult checked = validateSale(db, this, houseMap, house, static_cast<uint32_t>(sellerId), buyer, true);
	if (checked != HOUSE_SALE_SUCCESS)
		return checked;
	if (buyer->balance < price)
		return HOUSE_SALE_INSUFFICIENT;
	query.str("");
	query.clear();
	query << "UPDATE `house_sale_offers` SET `state` = 1 WHERE `world_id` = " << world << " AND `house_id` = " << houseId
		<< " AND `buyer_id` = " << buyer->getGUID() << " AND `state` = 0";
	if (!db->query(query.str()))
		return HOUSE_SALE_DATABASE_ERROR;
	const uint64_t original = buyer->balance;
	buyer->balance -= price;
	if (!IOLoginData::getInstance()->saveOnlinePlayerInTransaction(buyer))
	{
		buyer->balance = original;
		return HOUSE_SALE_DATABASE_ERROR;
	}
	bool rolledBack = false;
	if (transaction.commit(&rolledBack))
		return HOUSE_SALE_SUCCESS;
	if (buyer->isSaving())
		buyer->switchSaving();
	return HOUSE_SALE_UNCERTAIN;
}

HouseSaleResult Houses::cancelSaleOffer(Player* seller)
{
	if (!saleEnabled(seller))
		return HOUSE_SALE_INVALID;
	Database* db = Database::getInstance();
	const uint32_t world = static_cast<uint32_t>(g_config.getNumber(ConfigManager::WORLD_ID));
	std::ostringstream query;
	query << "SELECT COUNT(*) AS `offers`, COALESCE(MIN(`house_id`), 0) AS `house_id` FROM `house_sale_offers` WHERE `world_id` = " << world
		<< " AND `seller_id` = " << seller->getGUID();
	DBResult* result = db->storeQuery(query.str());
	if (!result)
		return HOUSE_SALE_DATABASE_ERROR;
	const int32_t count = result->getDataInt("offers");
	const int64_t houseId = result->getDataLong("house_id");
	result->free();
	if (count != 1 || houseId <= 0 || houseId > std::numeric_limits<uint32_t>::max())
		return HOUSE_SALE_CONFLICT;
	return refundSaleOffer(static_cast<uint32_t>(houseId), seller->getGUID());
}

HouseSaleResult Houses::refundSaleOffer(uint32_t houseId, uint32_t expectedSellerId)
{
	Database* db = Database::getInstance();
	DBTransaction transaction(db);
	if (!transaction.begin())
		return HOUSE_SALE_DATABASE_ERROR;
	const uint32_t world = static_cast<uint32_t>(g_config.getNumber(ConfigManager::WORLD_ID));
	std::ostringstream query;
	query << "SELECT `seller_id`, `buyer_id`, `price`, `state` FROM `house_sale_offers` WHERE `world_id` = " << world
		<< " AND `house_id` = " << houseId << " FOR UPDATE";
	DBResult* result = db->storeQuery(query.str());
	if (!result)
		return HOUSE_SALE_DATABASE_ERROR;
	const int64_t sellerId = result->getDataLong("seller_id"), buyerId = result->getDataLong("buyer_id");
	const int32_t state = result->getDataInt("state");
	uint64_t price = 0;
	const bool validPrice = salePrice(result, price);
	result->free();
	if (!houseId || sellerId <= 0 || sellerId > std::numeric_limits<int32_t>::max() || buyerId < 0 ||
		buyerId > std::numeric_limits<int32_t>::max() || !validPrice || (state != 0 && state != 1))
		return HOUSE_SALE_DATABASE_ERROR;
	if (!buyerId && state != 1)
		return HOUSE_SALE_DATABASE_ERROR;
	if (buyerId && !price)
		return HOUSE_SALE_DATABASE_ERROR;
	if (expectedSellerId && static_cast<uint32_t>(sellerId) != expectedSellerId)
		return HOUSE_SALE_CONFLICT;
	Player* buyer = state == 1 && buyerId ? g_game.getPlayerByGUID(static_cast<uint32_t>(buyerId)) : nullptr;
	uint64_t original = 0;
	if (state == 1 && buyerId)
	{
		if (buyer)
		{
			if (!buyer->isSaving() || buyer->balance > std::numeric_limits<uint64_t>::max() - price)
				return HOUSE_SALE_INVALID;

			original = buyer->balance;
			buyer->balance += price;
			if (!IOLoginData::getInstance()->saveOnlinePlayerInTransaction(buyer))
			{
				buyer->balance = original;
				return HOUSE_SALE_DATABASE_ERROR;
			}
		}
		else
		{
			query.str("");
			query.clear();
			query << "SELECT `id` FROM `players` WHERE `id` = " << buyerId
				<< " AND `balance` <= " << (std::numeric_limits<uint64_t>::max() - price) << " FOR UPDATE";
			result = db->storeQuery(query.str());
			if (!result)
				return HOUSE_SALE_DATABASE_ERROR;

			result->free();
			query.str("");
			query.clear();
			query << "UPDATE `players` SET `balance` = `balance` + " << price << " WHERE `id` = " << buyerId;
			if (!db->query(query.str()))
				return HOUSE_SALE_DATABASE_ERROR;
		}
	}

	query.str("");
	query.clear();
	query << "DELETE FROM `house_sale_offers` WHERE `world_id` = " << world << " AND `house_id` = " << houseId
		<< " AND `seller_id` = " << sellerId;
	if (!db->query(query.str()))
	{
		if (buyer)
			buyer->balance = original;

		return HOUSE_SALE_DATABASE_ERROR;
	}

	bool rolledBack = false;
	if (transaction.commit(&rolledBack))
		return HOUSE_SALE_SUCCESS;

	if (buyer && buyer->isSaving())
		buyer->switchSaving();

	return HOUSE_SALE_UNCERTAIN;
}

static bool relocateSoldHouseOccupants(Database* db, House* house, uint32_t world)
{
	uint16_t minX = std::numeric_limits<uint16_t>::max(), minY = minX, minZ = minX;
	uint16_t maxX = 0, maxY = 0, maxZ = 0;
	bool hasTiles = false;
	for (auto it = house->beginTiles(); it != house->endTiles(); ++it)
	{
		if (!*it)
			continue;

		const Position pos = (*it)->getPosition();
		minX = std::min(minX, pos.x);
		maxX = std::max(maxX, pos.x);
		minY = std::min(minY, pos.y);
		maxY = std::max(maxY, pos.y);
		minZ = std::min(minZ, pos.z);
		maxZ = std::max(maxZ, pos.z);
		hasTiles = true;
	}
	if (!hasTiles)
	{
		std::clog << "[Error - Houses::applySale] House has no tiles: " << house->getId() << std::endl;
		return false;
	}

	std::ostringstream where;
	where << " FROM `players` WHERE `world_id` = " << world << " AND `posx` BETWEEN " << minX << " AND " << maxX << " AND `posy` BETWEEN "
		<< minY << " AND " << maxY << " AND `posz` BETWEEN " << minZ << " AND " << maxZ;
	DBResult* result = db->storeQuery("SELECT COUNT(*) AS `count`" + where.str());
	if (!result)
	{
		std::clog << "[Error - Houses::applySale] Cannot count occupants for house " << house->getId() << std::endl;
		return false;
	}
	const int64_t count = result->getDataLong("count");
	result->free();
	if (count < 0)
	{
		std::clog << "[Error - Houses::applySale] Invalid occupant count for house " << house->getId() << std::endl;
		return false;
	}
	if (!count)
		return true;

	result = db->storeQuery("SELECT `id`, `town_id`, `posx`, `posy`, `posz`" + where.str() + " FOR UPDATE");
	if (!result)
	{
		std::clog << "[Error - Houses::applySale] Cannot load occupants for house " << house->getId() << std::endl;
		return false;
	}

	std::vector<std::pair<uint32_t, Position>> occupants;
	int64_t seen = 0;
	bool valid = true;
	do
	{
		++seen;
		const int64_t id = result->getDataLong("id");
		const Position pos(static_cast<uint16_t>(result->getDataInt("posx")), static_cast<uint16_t>(result->getDataInt("posy")),
			static_cast<uint16_t>(result->getDataInt("posz")));
		Tile* tile = g_game.getTile(pos);
		HouseTile* houseTile = tile ? tile->getHouseTile() : nullptr;
		if (!houseTile || houseTile->getHouse() != house)
			continue;

		const int64_t townId = result->getDataLong("town_id");
		Town* town = townId > 0 && townId <= std::numeric_limits<uint32_t>::max()
			? Towns::getInstance()->getTown(static_cast<uint32_t>(townId))
			: nullptr;
		if (id <= 0 || id > std::numeric_limits<uint32_t>::max() || g_game.getPlayerByGUID(static_cast<uint32_t>(id)) || !town ||
			!town->getPosition().x || !town->getPosition().y || !g_game.getTile(town->getPosition()))
		{
			std::clog << "[Error - Houses::applySale] Cannot relocate occupant " << id << " of house " << house->getId() << std::endl;
			valid = false;
			break;
		}

		occupants.emplace_back(static_cast<uint32_t>(id), town->getPosition());
	} while (result->next());
	result->free();
	if (!valid || seen != count)
	{
		std::clog << "[Error - Houses::applySale] Cannot verify occupants for house " << house->getId() << std::endl;
		return false;
	}

	for (const auto& occupant : occupants)
	{
		std::ostringstream update;
		update << "UPDATE `players` SET `posx` = " << occupant.second.x << ", `posy` = " << occupant.second.y
			<< ", `posz` = " << occupant.second.z << " WHERE `id` = " << occupant.first << " AND `world_id` = " << world;
		if (!db->query(update.str()))
		{
			std::clog << "[Error - Houses::applySale] Cannot save temple position for player " << occupant.first << std::endl;
			return false;
		}
	}

	return true;
}

HousePurchaseApplyResult Houses::applySale(uint32_t houseId)
{
	Database* db = Database::getInstance();
	DBTransaction transaction(db);
	if (!transaction.begin())
		return HOUSE_PURCHASE_APPLY_FAILED;

	const uint32_t world = static_cast<uint32_t>(g_config.getNumber(ConfigManager::WORLD_ID));
	std::ostringstream query;
	query << "SELECT `seller_id`, `buyer_id`, `price`, `state` FROM `house_sale_offers` WHERE `world_id` = " << world
		<< " AND `house_id` = " << houseId << " FOR UPDATE";
	DBResult* result = db->storeQuery(query.str());
	if (!result)
		return HOUSE_PURCHASE_APPLY_FAILED;

	const int64_t sellerValue = result->getDataLong("seller_id");
	const int64_t buyerValue = result->getDataLong("buyer_id");
	const int32_t state = result->getDataInt("state");
	uint64_t price = 0;
	const bool validPrice = salePrice(result, price);
	result->free();
	if (sellerValue <= 0 || sellerValue > std::numeric_limits<int32_t>::max() || buyerValue < 0 ||
		buyerValue > std::numeric_limits<int32_t>::max() || state != 1 || !validPrice || (buyerValue && !price))
		return HOUSE_PURCHASE_APPLY_FAILED;

	const uint32_t sellerId = static_cast<uint32_t>(sellerValue);
	const uint32_t buyerId = static_cast<uint32_t>(buyerValue);
	House* house = getHouse(houseId);
	if (!house || !house->getOwner())
		return HOUSE_PURCHASE_APPLY_CONFLICT;

	if (g_game.getPlayerByGUID(sellerId))
	{
		std::clog << "[Error - Houses::applySale] Seller must be offline: " << sellerId << std::endl;
		return HOUSE_PURCHASE_APPLY_FAILED;
	}

	query.str("");
	query.clear();
	query << "SELECT `owner` FROM `houses` WHERE `id` = " << houseId << " AND `world_id` = " << world << " FOR UPDATE";
	result = db->storeQuery(query.str());
	if (!result)
		return HOUSE_PURCHASE_APPLY_FAILED;
	const bool sameOwner = result->getDataLong("owner") == house->getOwner();
	result->free();
	if (!sameOwner)
		return HOUSE_PURCHASE_APPLY_CONFLICT;

	std::unique_ptr<Player> virtualBuyer;
	Player* buyer = nullptr;
	if (buyerId)
	{
		buyer = g_game.getPlayerByGuidEx(buyerId);
		if (!buyer)
		{
			std::clog << "[Error - Houses::applySale] Cannot load buyer " << buyerId << std::endl;
			return HOUSE_PURCHASE_APPLY_FAILED;
		}
		if (buyer->isVirtual())
			virtualBuyer.reset(buyer);
	}

	const HouseSaleResult checked = validateSale(db, this, houseMap, house, sellerId, buyer, true, true);
	if (checked == HOUSE_SALE_CONFLICT || checked == HOUSE_SALE_INVALID)
		return HOUSE_PURCHASE_APPLY_CONFLICT;

	if (checked != HOUSE_SALE_SUCCESS)
		return HOUSE_PURCHASE_APPLY_FAILED;

	query.str("");
	query.clear();
	query << "SELECT `name` FROM `players` WHERE `id` = " << sellerId << " AND `world_id` = " << world
		<< " AND `deleted` = 0 AND `balance` <= " << (std::numeric_limits<uint64_t>::max() - price) << " FOR UPDATE";
	result = db->storeQuery(query.str());
	if (!result)
	{
		std::clog << "[Error - Houses::applySale] Seller missing, unreadable or balance too large: " << sellerId << std::endl;
		return HOUSE_PURCHASE_APPLY_FAILED;
	}
	const std::string sellerName = result->getDataString("name");
	result->free();
	std::unique_ptr<Player> seller(new Player(sellerName, nullptr));
	if (!IOLoginData::getInstance()->loadPlayer(seller.get(), sellerName, false, true) || seller->getGUID() != sellerId)
	{
		std::clog << "[Error - Houses::applySale] Cannot safely load seller " << sellerId << std::endl;
		return HOUSE_PURCHASE_APPLY_FAILED;
	}
	HouseSaleDeliveryPlan plan;
	HouseDeliveryBags bags;
	ItemList roots, deliveries;
	if (!house->stageSaleDelivery(plan, bags) || !house->prepareSaleRemoval(plan.items, roots))
		return HOUSE_PURCHASE_APPLY_FAILED;

	for (const auto& bag : bags)
		deliveries.push_back(bag.get());

	const uint32_t newOwner = buyer ? (house->isGuild() ? buyer->getGuildId() : buyerId) : 0;
	time_t paid = 0;
	time_t warning = newOwner ? std::time(nullptr) : 0;
	if (newOwner && g_config.getBool(ConfigManager::HOUSE_SKIP_INIT_RENT))
	{
		paid = warning;
		switch (rentPeriod)
		{
			case RENTPERIOD_DAILY:
				paid += 86400;
				break;
			case RENTPERIOD_WEEKLY:
				paid += 7 * 86400;
				break;
			case RENTPERIOD_MONTHLY:
				paid += 30 * 86400;
				break;
			case RENTPERIOD_YEARLY:
				paid += 365 * 86400;
				break;
			default:
				break;
		}
		warning = 0;
	}

	query.str("");
	query.clear();
	query << "UPDATE `players` SET `balance` = `balance` + " << price << " WHERE `id` = " << sellerId;
	if (!db->query(query.str()) || !IOLoginData::getInstance()->saveHouseDeliveryDepotInTransaction(seller.get(), deliveries) ||
		!IOMapSerialize::getInstance()->saveHouseItems(db, house, &plan.items) || !relocateSoldHouseOccupants(db, house, world))
		return HOUSE_PURCHASE_APPLY_FAILED;

	query.str("");
	query.clear();
	query << "DELETE FROM `house_lists` WHERE `world_id` = " << world << " AND `house_id` = " << houseId;
	if (!db->query(query.str()))
		return HOUSE_PURCHASE_APPLY_FAILED;

	query.str("");
	query.clear();
	query << "UPDATE `houses` SET `owner` = " << newOwner << ", `paid` = " << paid << ", `warnings` = 0, `lastwarning` = " << warning
		<< ", `clear` = 0 WHERE `id` = " << houseId << " AND `world_id` = " << world << " AND `owner` = " << house->getOwner();
	if (!db->query(query.str()))
		return HOUSE_PURCHASE_APPLY_FAILED;

	query.str("");
	query.clear();
	query << "DELETE FROM `house_sale_offers` WHERE `world_id` = " << world << " AND `house_id` = " << houseId
		<< " AND `seller_id` = " << sellerId << " AND `state` = 1";
	if (!db->query(query.str()))
		return HOUSE_PURCHASE_APPLY_FAILED;

	bool rolledBack = false;
	if (!transaction.commit(&rolledBack))
	{
		std::clog << "[Error - Houses::applySale] Commit outcome uncertain for house " << houseId << std::endl;
		return HOUSE_PURCHASE_APPLY_UNCERTAIN;
	}

	if (!house->finishSale(newOwner, paid, warning, roots))
		return HOUSE_PURCHASE_APPLY_UNCERTAIN;

	return HOUSE_PURCHASE_APPLIED;
}

HousePurchaseBatchResult Houses::processSales()
{
	Database* db = Database::getInstance();
	const uint32_t world = static_cast<uint32_t>(g_config.getNumber(ConfigManager::WORLD_ID));
	std::ostringstream query;
	query << "SELECT COUNT(*) AS `pending` FROM `house_sale_offers` WHERE `world_id` = " << world << " AND `state` = 1";
	DBResult* result = db->storeQuery(query.str());
	if (!result)
		return HOUSE_PURCHASE_BATCH_FAILED;

	const int64_t pending = result->getDataLong("pending");
	result->free();
	if (!pending)
		return HOUSE_PURCHASE_BATCH_COMPLETE;

	if (pending < 0)
		return HOUSE_PURCHASE_BATCH_FAILED;

	query.str("");
	query.clear();
	query << "SELECT `house_id` FROM `house_sale_offers` WHERE `world_id` = " << world << " AND `state` = 1 ORDER BY `house_id`";
	result = db->storeQuery(query.str());
	if (!result)
		return HOUSE_PURCHASE_BATCH_FAILED;

	std::vector<uint32_t> houses;
	do
	{
		const int64_t id = result->getDataLong("house_id");
		if (id <= 0 || static_cast<uint64_t>(id) > std::numeric_limits<uint32_t>::max())
		{
			result->free();
			return HOUSE_PURCHASE_BATCH_FAILED;
		}
		houses.push_back(static_cast<uint32_t>(id));
	} while (result->next());
	result->free();
	if (static_cast<uint64_t>(pending) != houses.size())
		return HOUSE_PURCHASE_BATCH_FAILED;

	for (uint32_t id : houses)
	{
		const HousePurchaseApplyResult applied = applySale(id);
		if (applied == HOUSE_PURCHASE_APPLIED)
		{
			std::clog << "> Completed deferred sale for house " << id << '.' << std::endl;
			continue;
		}
		if (applied == HOUSE_PURCHASE_APPLY_UNCERTAIN)
			return HOUSE_PURCHASE_BATCH_UNCERTAIN;

		if (applied != HOUSE_PURCHASE_APPLY_CONFLICT)
		{
			std::clog << "[Error - Houses::processSales] Sale remains pending for house " << id << std::endl;
			return HOUSE_PURCHASE_BATCH_FAILED;
		}

		const HouseSaleResult refunded = refundSaleOffer(id);
		if (refunded == HOUSE_SALE_UNCERTAIN)
			return HOUSE_PURCHASE_BATCH_UNCERTAIN;

		if (refunded != HOUSE_SALE_SUCCESS)
		{
			std::clog << "[Error - Houses::processSales] Cannot refund conflicting sale for house " << id << std::endl;
			return HOUSE_PURCHASE_BATCH_FAILED;
		}

		std::clog << "> Refunded conflicting sale for house " << id << '.' << std::endl;
	}

	return HOUSE_PURCHASE_BATCH_COMPLETE;
}

static bool countPurchaseAccountHouses(Database* db, const HouseMap& houses, uint32_t accountId, uint32_t& count)
{
	std::ostringstream owners;
	for (const auto& entry : houses)
	{
		const House* house = entry.second;
		if (house && !house->isGuild() && house->getOwner())
		{
			if (owners.tellp() > 0)
				owners << ',';
			owners << house->getOwner();
		}
	}
	count = 0;
	if (owners.tellp() <= 0)
		return true;

	std::ostringstream query;
	query << "SELECT COUNT(*) AS `owned` FROM `players` WHERE `account_id` = " << accountId << " AND `deleted` = 0 AND `id` IN ("
		<< owners.str() << ')';
	DBResult* result = db->storeQuery(query.str());
	if (!result)
		return false;
	count = static_cast<uint32_t>(result->getDataInt("owned"));
	result->free();
	return true;
}

HousePurchaseResult Houses::reservePurchase(Player* player, uint32_t houseId)
{
	if (!player || player->isRemoved() || !player->isSaving() || !g_config.getBool(ConfigManager::SAVE_PLAYER_DATA) ||
		!g_config.getBool(ConfigManager::HOUSE_BUY_AND_SELL) || !g_config.getBool(ConfigManager::BANK_SYSTEM) ||
		!g_config.getBool(ConfigManager::GLOBALSAVE_ENABLED))
		return HOUSE_PURCHASE_FAILED;

	const int64_t saveHour = g_config.getNumber(ConfigManager::GLOBALSAVE_H);
	const int64_t saveMinute = g_config.getNumber(ConfigManager::GLOBALSAVE_M);
	if (saveHour < 0 || saveHour > 23 || saveMinute < 0 || saveMinute > 59)
	{
		std::clog << "[Error - Houses::reservePurchase] Global Save has an invalid schedule." << std::endl;
		return HOUSE_PURCHASE_FAILED;
	}

	House* house = getHouse(houseId);
	const Position position = getNextPosition(player->getDirection(), player->getPosition());
	Tile* tile = g_game.getTile(position);
	if (!house || !tile || tile->getHouse() != house || !house->getDoorByPosition(position) || house->getOwner())
		return HOUSE_PURCHASE_FAILED;

	const bool guildHall = house->isGuild();
	const uint32_t guildId = guildHall ? player->getGuildId() : 0;
	if (guildHall)
	{
		if (!guildId || player->getGuildLevel() != GUILDLEVEL_LEADER || getHouseByGuildId(guildId))
			return HOUSE_PURCHASE_FAILED;
	}
	else if (getHouseByPlayerId(player->getGUID()) || (g_config.getBool(ConfigManager::HOUSE_NEED_PREMIUM) && !player->isPremium()) ||
		player->getLevel() < static_cast<uint32_t>(g_config.getNumber(ConfigManager::LEVEL_TO_BUY_HOUSE)))
	{
		return HOUSE_PURCHASE_FAILED;
	}

	const uint64_t originalBalance = player->balance;
	const uint32_t price = house->getPrice();
	if (originalBalance < price)
		return HOUSE_PURCHASE_INSUFFICIENT_FUNDS;

	Database* db = Database::getInstance();
	DBTransaction transaction(db);
	if (!transaction.begin())
		return HOUSE_PURCHASE_FAILED;

	const uint32_t worldId = static_cast<uint32_t>(g_config.getNumber(ConfigManager::WORLD_ID));
	std::ostringstream query;
	query << "SELECT (SELECT COUNT(*) FROM `houses` WHERE `id` = " << houseId << " AND `world_id` = " << worldId
		<< " AND `owner` = 0) AS `available`, "
		<< "(SELECT COUNT(*) FROM `house_auctions` WHERE `house_id` = " << houseId << " AND `world_id` = " << worldId
		<< ") AS `auctions`, "
		<< "(SELECT COUNT(*) FROM `house_purchase_reservations` WHERE `world_id` = " << worldId << " AND (`house_id` = " << houseId
		<< " OR `buyer_id` = " << player->getGUID();
	if (guildId)
		query << " OR `guild_id` = " << guildId;
	query << ")) + (SELECT COUNT(*) FROM `house_sale_offers` AS s LEFT JOIN `players` AS p ON p.`id` = s.`buyer_id` "
		<< "LEFT JOIN `guild_ranks` AS r ON r.`id` = p.`rank_id` WHERE s.`world_id` = " << worldId << " AND (s.`house_id` = " << houseId
		<< " OR (s.`state` = 1 AND (s.`buyer_id` = " << player->getGUID();
	if (guildId)
		query << " OR r.`guild_id` = " << guildId;
	query << ")))) AS `conflicts`, (SELECT COUNT(*) FROM `house_purchase_reservations` WHERE `world_id` = " << worldId
		<< " AND `account_id` = " << player->getAccount() << " AND `guild_id` = 0) + "
		<< "(SELECT COUNT(*) FROM `house_sale_offers` AS s JOIN `players` AS p ON p.`id` = s.`buyer_id` "
		<< "JOIN `houses` AS h ON h.`id` = s.`house_id` AND h.`world_id` = s.`world_id` WHERE s.`world_id` = " << worldId
		<< " AND s.`state` = 1 AND h.`guild` = 0 AND p.`account_id` = " << player->getAccount() << ") AS `pending`";
	DBResult* result = db->storeQuery(query.str());
	if (!result)
	{
		std::clog << "[Error - Houses::reservePurchase] Failed to check reservation for house " << houseId << std::endl;
		return HOUSE_PURCHASE_FAILED;
	}
	const bool available = result->getDataInt("available") == 1;
	const bool conflict = result->getDataInt("auctions") != 0 || result->getDataInt("conflicts") != 0;
	const uint32_t pending = static_cast<uint32_t>(result->getDataInt("pending"));
	result->free();
	if (!available || conflict)
		return HOUSE_PURCHASE_CONFLICT;

	const uint32_t accountLimit = static_cast<uint16_t>(g_config.getNumber(ConfigManager::HOUSES_PER_ACCOUNT));
	if (!guildHall && accountLimit)
	{
		uint32_t existing = 0;
		if (!countPurchaseAccountHouses(db, houseMap, player->getAccount(), existing))
		{
			std::clog << "[Error - Houses::reservePurchase] Failed to check account house limit." << std::endl;
			return HOUSE_PURCHASE_FAILED;
		}
		if (existing >= accountLimit || pending >= accountLimit - existing)
			return HOUSE_PURCHASE_CONFLICT;
	}

	query.str("");
	query.clear();
	query << "INSERT INTO `house_purchase_reservations` (`world_id`,`house_id`,`buyer_id`,`account_id`,`guild_id`,`amount`) VALUES ("
		<< worldId << ',' << houseId << ',' << player->getGUID() << ',' << player->getAccount() << ',' << guildId << ',' << price << ')';
	if (!db->query(query.str()))
	{
		std::clog << "[Error - Houses::reservePurchase] Failed to create reservation for house " << houseId << std::endl;
		return HOUSE_PURCHASE_FAILED;
	}

	player->balance = originalBalance - price;
	if (!IOLoginData::getInstance()->saveOnlinePlayerInTransaction(player))
	{
		player->balance = originalBalance;
		std::clog << "[Error - Houses::reservePurchase] Failed to save buyer " << player->getGUID() << std::endl;
		return HOUSE_PURCHASE_FAILED;
	}

	bool rolledBack = false;
	if (transaction.commit(&rolledBack))
		return HOUSE_PURCHASE_RESERVED;

	if (rolledBack)
	{
		query.str("");
		query.clear();
		query << "SELECT COUNT(*) AS `reserved` FROM `house_purchase_reservations` WHERE `world_id` = " << worldId
			<< " AND `house_id` = " << houseId << " AND `buyer_id` = " << player->getGUID()
			<< " AND `account_id` = " << player->getAccount() << " AND `guild_id` = " << guildId << " AND `amount` = " << price;
		result = db->storeQuery(query.str());
		if (result)
		{
			const bool reserved = result->getDataInt("reserved") == 1;
			result->free();
			if (reserved)
				return HOUSE_PURCHASE_RESERVED;
			player->balance = originalBalance;
			return HOUSE_PURCHASE_FAILED;
		}
	}

	player->switchSaving();
	std::clog << "[Error - Houses::reservePurchase] Commit outcome uncertain for buyer " << player->getGUID() << " and house " << houseId
		<< "; stop the world and verify the database before further saves." << std::endl;
	return HOUSE_PURCHASE_UNCERTAIN;
}

HousePurchaseRefundResult Houses::refundPurchase(uint32_t houseId, uint32_t expectedBuyerId)
{
	Database* db = Database::getInstance();
	DBTransaction transaction(db);
	if (!transaction.begin())
		return HOUSE_PURCHASE_REFUND_FAILED;

	const uint32_t worldId = static_cast<uint32_t>(g_config.getNumber(ConfigManager::WORLD_ID));
	std::ostringstream query;
	query << "SELECT `buyer_id`, `amount` FROM `house_purchase_reservations` WHERE `world_id` = " << worldId
		<< " AND `house_id` = " << houseId << " FOR UPDATE";
	DBResult* result = db->storeQuery(query.str());
	if (!result)
	{
		std::clog << "[Error - Houses::refundPurchase] Reservation missing or unreadable for house " << houseId << std::endl;
		return HOUSE_PURCHASE_REFUND_FAILED;
	}
	const int64_t buyerValue = result->getDataLong("buyer_id");
	const int64_t amountValue = result->getDataLong("amount");
	result->free();
	if (buyerValue <= 0 || buyerValue > std::numeric_limits<int32_t>::max() || amountValue < 0 ||
		static_cast<uint64_t>(amountValue) > std::numeric_limits<uint32_t>::max())
	{
		std::clog << "[Error - Houses::refundPurchase] Invalid reservation for house " << houseId << std::endl;
		return HOUSE_PURCHASE_REFUND_FAILED;
	}

	const uint32_t buyerId = static_cast<uint32_t>(buyerValue);
	if (expectedBuyerId && buyerId != expectedBuyerId)
		return HOUSE_PURCHASE_REFUND_NOT_OWNER;

	const uint64_t amount = static_cast<uint64_t>(amountValue);
	Player* player = g_game.getPlayerByGUID(buyerId);
	uint64_t originalBalance = 0;
	if (player)
	{
		if (!player->isSaving() || !g_config.getBool(ConfigManager::SAVE_PLAYER_DATA) ||
			player->balance > std::numeric_limits<uint64_t>::max() - amount)
		{
			std::clog << "[Error - Houses::refundPurchase] Cannot safely refund online buyer " << buyerId << std::endl;
			return HOUSE_PURCHASE_REFUND_FAILED;
		}
		originalBalance = player->balance;
		player->balance += amount;
		if (!IOLoginData::getInstance()->saveOnlinePlayerInTransaction(player))
		{
			player->balance = originalBalance;
			std::clog << "[Error - Houses::refundPurchase] Failed to save online buyer " << buyerId << std::endl;
			return HOUSE_PURCHASE_REFUND_FAILED;
		}
	}
	else
	{
		query.str("");
		query.clear();
		query << "SELECT `id` FROM `players` WHERE `id` = " << buyerId
			<< " AND `balance` <= " << (std::numeric_limits<uint64_t>::max() - amount) << " FOR UPDATE";
		result = db->storeQuery(query.str());
		if (!result)
		{
			std::clog << "[Error - Houses::refundPurchase] Offline buyer missing, unreadable or balance too large: " << buyerId
				<< std::endl;
			return HOUSE_PURCHASE_REFUND_FAILED;
		}
		result->free();
		query.str("");
		query.clear();
		query << "UPDATE `players` SET `balance` = `balance` + " << amount << " WHERE `id` = " << buyerId;
		if (!db->query(query.str()))
		{
			std::clog << "[Error - Houses::refundPurchase] Failed to refund offline buyer " << buyerId << std::endl;
			return HOUSE_PURCHASE_REFUND_FAILED;
		}
	}

	query.str("");
	query.clear();
	query << "DELETE FROM `house_purchase_reservations` WHERE `world_id` = " << worldId << " AND `house_id` = " << houseId
		<< " AND `buyer_id` = " << buyerId;
	if (!db->query(query.str()))
	{
		if (player)
			player->balance = originalBalance;
		std::clog << "[Error - Houses::refundPurchase] Failed to remove reservation for house " << houseId << std::endl;
		return HOUSE_PURCHASE_REFUND_FAILED;
	}

	bool rolledBack = false;
	if (transaction.commit(&rolledBack))
		return HOUSE_PURCHASE_REFUNDED;

	if (player)
		player->switchSaving();

	std::clog << "[Error - Houses::refundPurchase] Commit outcome uncertain for buyer " << buyerId << " and house " << houseId
		<< "; stop the world and verify the database before further saves." << std::endl;
	return HOUSE_PURCHASE_REFUND_UNCERTAIN;
}

HousePurchaseApplyResult Houses::applyPurchase(uint32_t houseId)
{
	Database* db = Database::getInstance();
	DBTransaction transaction(db);
	if (!transaction.begin())
		return HOUSE_PURCHASE_APPLY_FAILED;

	const uint32_t worldId = static_cast<uint32_t>(g_config.getNumber(ConfigManager::WORLD_ID));
	std::ostringstream query;
	query << "SELECT `buyer_id`, `account_id`, `guild_id` FROM `house_purchase_reservations` WHERE `world_id` = " << worldId
		<< " AND `house_id` = " << houseId << " FOR UPDATE";
	DBResult* result = db->storeQuery(query.str());
	if (!result)
	{
		std::clog << "[Error - Houses::applyPurchase] Reservation missing or unreadable for house " << houseId << std::endl;
		return HOUSE_PURCHASE_APPLY_FAILED;
	}
	const int64_t buyerValue = result->getDataLong("buyer_id");
	const int64_t accountValue = result->getDataLong("account_id");
	const int64_t guildValue = result->getDataLong("guild_id");
	result->free();
	if (buyerValue <= 0 || buyerValue > std::numeric_limits<int32_t>::max() || accountValue <= 0 ||
		accountValue > std::numeric_limits<int32_t>::max() || guildValue < 0 || guildValue > std::numeric_limits<int32_t>::max())
	{
		std::clog << "[Error - Houses::applyPurchase] Invalid reservation for house " << houseId << std::endl;
		return HOUSE_PURCHASE_APPLY_FAILED;
	}
	const uint32_t buyerId = static_cast<uint32_t>(buyerValue);
	const uint32_t accountId = static_cast<uint32_t>(accountValue);
	const uint32_t guildId = static_cast<uint32_t>(guildValue);
	House* house = getHouse(houseId);
	if (!house || house->getOwner() || house->isGuild() != (guildId != 0) ||
		(guildId ? getHouseByGuildId(guildId) : getHouseByPlayerId(buyerId)))
		return HOUSE_PURCHASE_APPLY_CONFLICT;

	query.str("");
	query.clear();
	query << "SELECT `owner` FROM `houses` WHERE `id` = " << houseId << " AND `world_id` = " << worldId << " FOR UPDATE";
	result = db->storeQuery(query.str());
	if (!result)
	{
		std::clog << "[Error - Houses::applyPurchase] House missing or unreadable: " << houseId << std::endl;
		return HOUSE_PURCHASE_APPLY_FAILED;
	}
	const bool available = result->getDataLong("owner") == 0;
	result->free();
	if (!available)
		return HOUSE_PURCHASE_APPLY_CONFLICT;

	query.str("");
	query.clear();
	query << "SELECT (SELECT COUNT(*) FROM `players` AS p WHERE p.`id` = " << buyerId << " AND p.`account_id` = " << accountId
		<< " AND p.`world_id` = " << worldId << " AND p.`deleted` = 0";
	if (guildId)
		query << " AND EXISTS (SELECT 1 FROM `guild_ranks` AS r WHERE r.`id` = p.`rank_id` AND r.`guild_id` = " << guildId
			<< " AND r.`level` = " << GUILDLEVEL_LEADER << ')';
	query << ") AS `buyer`, (SELECT COUNT(*) FROM `house_auctions` WHERE `world_id` = " << worldId << " AND `house_id` = " << houseId
		<< ") AS `auctions`";
	result = db->storeQuery(query.str());
	if (!result)
	{
		std::clog << "[Error - Houses::applyPurchase] Failed to check buyer or auction for house " << houseId << std::endl;
		return HOUSE_PURCHASE_APPLY_FAILED;
	}
	const bool validBuyer = result->getDataInt("buyer") == 1;
	const bool auction = result->getDataInt("auctions") != 0;
	result->free();
	if (!validBuyer || auction)
		return HOUSE_PURCHASE_APPLY_CONFLICT;

	if (!guildId)
	{
		Player* buyer = g_game.getPlayerByGuidEx(buyerId);
		if (!buyer)
		{
			std::clog << "[Error - Houses::applyPurchase] Cannot load buyer " << buyerId << std::endl;
			return HOUSE_PURCHASE_APPLY_FAILED;
		}
		std::unique_ptr<Player> virtualBuyer;
		if (buyer->isVirtual())
			virtualBuyer.reset(buyer);
		if ((g_config.getBool(ConfigManager::HOUSE_NEED_PREMIUM) && !buyer->isPremium()) ||
			buyer->getLevel() < static_cast<uint32_t>(g_config.getNumber(ConfigManager::LEVEL_TO_BUY_HOUSE)))
			return HOUSE_PURCHASE_APPLY_CONFLICT;
	}

	const uint32_t accountLimit = static_cast<uint16_t>(g_config.getNumber(ConfigManager::HOUSES_PER_ACCOUNT));
	if (!guildId && accountLimit)
	{
		uint32_t existing = 0;
		if (!countPurchaseAccountHouses(db, houseMap, accountId, existing))
		{
			std::clog << "[Error - Houses::applyPurchase] Failed to check account house limit." << std::endl;
			return HOUSE_PURCHASE_APPLY_FAILED;
		}
		if (existing >= accountLimit)
			return HOUSE_PURCHASE_APPLY_CONFLICT;
	}

	uint32_t paidUntil = static_cast<uint32_t>(house->getPaidUntil());
	time_t lastWarning = std::time(nullptr);
	if (g_config.getBool(ConfigManager::HOUSE_SKIP_INIT_RENT))
	{
		paidUntil = static_cast<uint32_t>(lastWarning);
		switch (rentPeriod)
		{
			case RENTPERIOD_DAILY:
				paidUntil += 86400;
				break;
			case RENTPERIOD_WEEKLY:
				paidUntil += 7 * 86400;
				break;
			case RENTPERIOD_MONTHLY:
				paidUntil += 30 * 86400;
				break;
			case RENTPERIOD_YEARLY:
				paidUntil += 365 * 86400;
				break;
			default:
				break;
		}
		lastWarning = 0;
	}

	const uint32_t owner = guildId ? guildId : buyerId;
	query.str("");
	query.clear();
	query << "UPDATE `houses` SET `owner` = " << owner << ", `paid` = " << paidUntil << ", `lastwarning` = " << lastWarning
		<< ", `clear` = 0 WHERE `id` = " << houseId << " AND `world_id` = " << worldId << " AND `owner` = 0";
	if (!db->query(query.str()))
	{
		std::clog << "[Error - Houses::applyPurchase] Failed to update house " << houseId << std::endl;
		return HOUSE_PURCHASE_APPLY_FAILED;
	}
	query.str("");
	query.clear();
	query << "DELETE FROM `house_purchase_reservations` WHERE `world_id` = " << worldId << " AND `house_id` = " << houseId
		<< " AND `buyer_id` = " << buyerId;
	if (!db->query(query.str()))
	{
		std::clog << "[Error - Houses::applyPurchase] Failed to remove reservation for house " << houseId << std::endl;
		return HOUSE_PURCHASE_APPLY_FAILED;
	}

	bool rolledBack = false;
	if (!transaction.commit(&rolledBack))
	{
		std::clog << "[Error - Houses::applyPurchase] Commit outcome uncertain for house " << houseId
			<< "; stop the world and verify the database before further saves." << std::endl;
		return HOUSE_PURCHASE_APPLY_UNCERTAIN;
	}
	if (g_config.getBool(ConfigManager::HOUSE_SKIP_INIT_RENT))
	{
		house->setPaidUntil(paidUntil);
		house->setLastWarning(0);
	}
	else
	{
		house->setLastWarning(lastWarning);
	}

	house->setOwner(owner);
	return HOUSE_PURCHASE_APPLIED;
}

HousePurchaseBatchResult Houses::processPurchases()
{
	Database* db = Database::getInstance();
	const uint32_t worldId = static_cast<uint32_t>(g_config.getNumber(ConfigManager::WORLD_ID));
	std::ostringstream query;
	query << "SELECT COUNT(*) AS `pending` FROM `house_purchase_reservations` WHERE `world_id` = " << worldId;
	DBResult* result = db->storeQuery(query.str());
	if (!result)
	{
		std::clog << "[Error - Houses::processPurchases] Failed to count pending house purchases." << std::endl;
		return HOUSE_PURCHASE_BATCH_FAILED;
	}
	const int64_t pending = result->getDataLong("pending");
	result->free();
	if (pending == 0)
		return HOUSE_PURCHASE_BATCH_COMPLETE;
	if (pending < 0)
	{
		std::clog << "[Error - Houses::processPurchases] Invalid pending purchase count." << std::endl;
		return HOUSE_PURCHASE_BATCH_FAILED;
	}

	query.str("");
	query.clear();
	query << "SELECT `house_id` FROM `house_purchase_reservations` WHERE `world_id` = " << worldId << " ORDER BY `house_id`";
	result = db->storeQuery(query.str());
	if (!result)
	{
		std::clog << "[Error - Houses::processPurchases] Failed to load pending house purchases." << std::endl;
		return HOUSE_PURCHASE_BATCH_FAILED;
	}
	std::vector<uint32_t> houseIds;
	do
	{
		const int64_t houseId = result->getDataLong("house_id");
		if (houseId <= 0 || static_cast<uint64_t>(houseId) > std::numeric_limits<uint32_t>::max())
		{
			result->free();
			std::clog << "[Error - Houses::processPurchases] Invalid house ID in reservation." << std::endl;
			return HOUSE_PURCHASE_BATCH_FAILED;
		}
		houseIds.push_back(static_cast<uint32_t>(houseId));
	} while (result->next());
	result->free();
	if (static_cast<uint64_t>(pending) != houseIds.size())
	{
		std::clog << "[Error - Houses::processPurchases] Reservations changed while being loaded." << std::endl;
		return HOUSE_PURCHASE_BATCH_FAILED;
	}

	for (uint32_t houseId : houseIds)
	{
		const HousePurchaseApplyResult applied = applyPurchase(houseId);
		if (applied == HOUSE_PURCHASE_APPLIED)
		{
			std::clog << "> Completed reserved purchase for house " << houseId << '.' << std::endl;
			continue;
		}
		if (applied == HOUSE_PURCHASE_APPLY_UNCERTAIN)
			return HOUSE_PURCHASE_BATCH_UNCERTAIN;

		if (applied != HOUSE_PURCHASE_APPLY_CONFLICT)
		{
			std::clog << "[Error - Houses::processPurchases] Purchase remains pending for house " << houseId << std::endl;
			return HOUSE_PURCHASE_BATCH_FAILED;
		}

		const HousePurchaseRefundResult refunded = refundPurchase(houseId);
		if (refunded == HOUSE_PURCHASE_REFUND_UNCERTAIN)
			return HOUSE_PURCHASE_BATCH_UNCERTAIN;

		if (refunded != HOUSE_PURCHASE_REFUNDED)
		{
			std::clog << "[Error - Houses::processPurchases] Conflicting purchase remains pending for house " << houseId << std::endl;
			return HOUSE_PURCHASE_BATCH_FAILED;
		}

		std::clog << "> Refunded conflicting reserved purchase for house " << houseId << '.' << std::endl;
	}

	return HOUSE_PURCHASE_BATCH_COMPLETE;
}
