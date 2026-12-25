/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * IOMapSerialize system: database-backed persistence for houses and tiles.
 */

#include "otpch.h"
#include "iomapserialize.h"
#include "house.h"
#include "iologindata.h"
#include "configmanager.h"
#include "game.h"

#include "utils.h"

extern ConfigManager g_config;
extern Game g_game;

static inline std::string getSerial(Item* item)
{
	ItemAttribute::Value value = item->getAttribute("serial");
	if (auto serial = otx::get<std::string>(&value))
	{
		if (!serial->empty())
			return *serial;
	}

	item->generateSerial();
	value = item->getAttribute("serial");
	if (auto serial = otx::get<std::string>(&value))
	{
		if (!serial->empty())
			return *serial;
	}
	std::clog << "[Error - IOMapSerialize::getSerial] Could not generate an item serial." << std::endl;
	return "";
}

static void applyStoredSerial(Item* item, const std::string& serial)
{
	if (serial.empty())
		return;
	bool found = false;
	const std::string previous = item->getStringAttribute("serial", found);
	if (found && !previous.empty() && previous != serial)
		std::clog << "[Warning - IOMapSerialize] Item serial in attributes differs from database column ["
			<< serial << "]; using the column." << std::endl;
	item->setAttribute("serial", serial);
}

bool IOMapSerialize::loadMap(Map* map)
{
	bool result = loadMapRelational(map);
	if (!result)
	{
		std::clog << "[Error - IOMapSerialize::loadMap] Failed to load relational map data." << std::endl;
		return false;
	}

	for (auto it = Houses::getInstance()->getHouseBegin(); it != Houses::getInstance()->getHouseEnd(); ++it)
	{
		if (!it->second->hasSyncFlag(House::HOUSE_SYNC_UPDATE))
			continue;

		it->second->resetSyncFlag(House::HOUSE_SYNC_UPDATE);
		it->second->updateDoorDescription();
	}

	return true;
}

bool IOMapSerialize::saveMap(Map* map)
{
	return saveMapRelational(map);
}

bool IOMapSerialize::updateAuctions()
{
	Database* db = Database::getInstance();
	DBTransaction trans(db);
	if (!trans.begin())
	{
		std::clog << "[Error - IOMapSerialize::updateAuctions] Failed to start transaction." << std::endl;
		return false;
	}

	std::ostringstream query;
	time_t now = time(nullptr);
	const uint32_t worldId = static_cast<uint32_t>(g_config.getNumber(ConfigManager::WORLD_ID));
	query << "SELECT COUNT(*) AS `conflicts` FROM `house_auctions` AS a JOIN `house_sale_offers` AS s "
		<< "ON s.`world_id` = a.`world_id` AND s.`house_id` = a.`house_id` WHERE a.`world_id` = " << worldId << " AND a.`endtime` < "
		<< now;
	DBResult* conflict = db->storeQuery(query.str());
	if (!conflict)
	{
		std::clog << "[Error - IOMapSerialize::updateAuctions] Cannot check pending sale conflicts." << std::endl;
		return false;
	}

	const bool hasConflict = conflict->getDataLong("conflicts") != 0;
	conflict->free();

	if (hasConflict)
	{
		std::clog << "[Error - IOMapSerialize::updateAuctions] Auction conflicts with a pending house sale." << std::endl;
		return false;
	}

	query.str("");
	query.clear();
	query << "SELECT `house_id`, `player_id`, `bid` FROM `house_auctions` WHERE `world_id` = " << worldId << " AND `endtime` < " << now;

	DBResult* result = db->storeQuery(query.str());
	if (!result)
	{
		return true;
	}

	bool success = true;
	do
	{
		const uint32_t houseId = result->getDataInt("house_id");
		const uint32_t playerId = result->getDataInt("player_id");
		const uint32_t bid = result->getDataInt("bid");

		House* house = Houses::getInstance()->getHouse(houseId);
		if (!house)
		{
			std::clog << "[Error - IOMapSerialize::updateAuctions] House not found: " << houseId << std::endl;
			success = false;
			continue;
		}

		query.str("");
		query << "DELETE FROM `house_auctions` WHERE `house_id` = " << houseId << " AND `world_id` = " << worldId;
		if (!db->query(query.str()))
		{
			std::clog << "[Error - IOMapSerialize::updateAuctions] Failed to delete auction for house " << houseId << std::endl;
			success = false;
			continue;
		}

		house->setOwner(playerId);
		Houses::getInstance()->payHouse(house, now, bid);
	} while (result->next());

	result->free();

	if (!success)
	{
		return false;
	}

	return trans.commit();
}

bool IOMapSerialize::loadHouses()
{
	Database* db = Database::getInstance();
	std::ostringstream query;
	query << "SELECT * FROM `houses` WHERE `world_id` = " << g_config.getNumber(ConfigManager::WORLD_ID);

	DBResult* result = db->storeQuery(query.str());
	if (!result)
	{
		std::clog << "[Error - IOMapSerialize::loadHouses] No houses found for world_id." << std::endl;
		return false;
	}

	do
	{
		House* house = Houses::getInstance()->getHouse(result->getDataInt("id"));
		if (!house)
			continue;

		house->setRentWarnings(result->getDataInt("warnings"));
		house->setLastWarning(result->getDataInt("lastwarning"));
		house->setPaidUntil(result->getDataInt("paid"));
		house->setProtected(result->getDataInt("isprotected") == 1);
		if (result->getDataInt("clear") == 1)
			house->setPendingTransfer(true);

		house->setOwner(result->getDataInt("owner"));
		if (house->getOwner() && house->hasSyncFlag(House::HOUSE_SYNC_UPDATE))
			house->resetSyncFlag(House::HOUSE_SYNC_UPDATE);
	} while (result->next());
	result->free();

	for (auto it = Houses::getInstance()->getHouseBegin(); it != Houses::getInstance()->getHouseEnd(); ++it)
	{
		House* house = it->second;
		if (!house || !house->getId() || !house->getOwner())
			continue;

		query.str("");
		query << "SELECT `listid`, `list` FROM `house_lists` WHERE `house_id` = " << house->getId()
			<< " AND `world_id` = " << g_config.getNumber(ConfigManager::WORLD_ID);
		result = db->storeQuery(query.str());
		if (!result)
			continue;

		do
		{
			const uint32_t listId = result->getDataInt("listid");
			if (!house->setAccessList(listId, result->getDataString("list")))
				std::clog << "[Warning - IOMapSerialize::loadHouses] Invalid access list " << listId << " for house " << house->getId() << "." << std::endl;
		} while (result->next());
		result->free();
	}

	return true;
}

bool IOMapSerialize::updateHouses()
{
	Database* db = Database::getInstance();
	DBTransaction trans(db);
	if (!trans.begin())
	{
		std::clog << "[Error - IOMapSerialize::updateHouses] Failed to start transaction." << std::endl;
		return false;
	}

	const uint32_t worldId = g_config.getNumber(ConfigManager::WORLD_ID);
	std::ostringstream query;

	for (auto it = Houses::getInstance()->getHouseBegin(); it != Houses::getInstance()->getHouseEnd(); ++it)
	{
		House* house = it->second;
		if (!house || house->getId() == 0)
		{
			std::clog << "[Warn - IOMapSerialize::updateHouses] Skipping invalid house id" << std::endl;
			continue;
		}

		query.str("");
		query << "INSERT INTO `houses` (`id`, `world_id`, `owner`, `name`, `town`, `size`, `price`, `rent`, "
			<< "`doors`, `beds`, `tiles`, `guild`) VALUES (" << house->getId() << ", " << worldId << ", " << 0 << ", "
			<< db->escapeString(house->getName()) << ", " << house->getTownId() << ", " << house->getSize() << ", " << house->getPrice()
			<< ", " << house->getRent() << ", " << house->getDoorsCount() << ", " << house->getBedsCount() << ", "
			<< house->getTilesCount() << ", " << house->isGuild() << ") "
			<< "ON DUPLICATE KEY UPDATE ";

		bool first = true;
		auto addSet = [&](const std::string& expr)
		{
			if (!first)
				query << ", ";

			query << expr;
			first = false;
		};

		if (house->hasSyncFlag(House::HOUSE_SYNC_NAME))
			addSet("`name` = VALUES(`name`)");

		if (house->hasSyncFlag(House::HOUSE_SYNC_TOWN))
			addSet("`town` = VALUES(`town`)");

		if (house->hasSyncFlag(House::HOUSE_SYNC_SIZE))
			addSet("`size` = VALUES(`size`)");

		if (house->hasSyncFlag(House::HOUSE_SYNC_PRICE))
			addSet("`price` = VALUES(`price`)");

		if (house->hasSyncFlag(House::HOUSE_SYNC_RENT))
			addSet("`rent` = VALUES(`rent`)");

		addSet("`doors` = VALUES(`doors`)");
		addSet("`beds` = VALUES(`beds`)");
		addSet("`tiles` = VALUES(`tiles`)");
		if (house->hasSyncFlag(House::HOUSE_SYNC_GUILD))
			addSet("`guild` = VALUES(`guild`)");

		if (!db->query(query.str()))
		{
			std::clog << "[Error - IOMapSerialize::updateHouses] Failed upsert for house " << house->getId() << " world " << worldId
				<< std::endl;
			return false;
		}
	}

	return trans.commit();
}

bool IOMapSerialize::saveHouses()
{
	Database* db = Database::getInstance();
	DBTransaction trans(db);
	if (!trans.begin())
	{
		std::clog << "[Error - IOMapSerialize::saveHouses] Failed to start transaction." << std::endl;
		return false;
	}

	for (auto it = Houses::getInstance()->getHouseBegin(); it != Houses::getInstance()->getHouseEnd(); ++it)
	{
		if (!saveHouse(db, it->second))
		{
			std::clog << "[Error - IOMapSerialize::saveHouses] Failed to save house " << (it->second ? it->second->getId() : 0)
				<< std::endl;
			return false;
		}
	}

	return trans.commit();
}

bool IOMapSerialize::saveHouse(Database* db, House* house)
{
	const uint32_t worldId = g_config.getNumber(ConfigManager::WORLD_ID);
	if (!house || house->getId() == 0)
	{
		return true;
	}

	std::ostringstream query;
	query << "UPDATE `houses` SET `owner` = " << house->getOwner() << ", `paid` = " << house->getPaidUntil()
		<< ", `isprotected` = " << house->isProtected() << ", `warnings` = " << house->getRentWarnings()
		<< ", `lastwarning` = " << house->getLastWarning() << ", `clear` = 0 WHERE `id` = " << house->getId()
		<< " AND `world_id` = " << worldId << db->getUpdateLimiter();
	if (!db->query(query.str()))
	{
		return false;
	}

	query.str("");
	query << "DELETE FROM `house_lists` WHERE `house_id` = " << house->getId() << " AND `world_id` = " << worldId;
	if (!db->query(query.str()))
	{
		return false;
	}

	DBInsert queryInsert(db);
	queryInsert.setQuery("INSERT INTO `house_lists` (`house_id`, `world_id`, `listid`, `list`) VALUES ");

	std::string listText;
	if (house->getAccessList(GUEST_LIST, listText))
	{
		trimString(listText);
		if (!listText.empty())
		{
			query.str("");
			query << house->getId() << ", " << worldId << ", " << GUEST_LIST << ", " << db->escapeString(listText);
			if (!queryInsert.addRow(query.str()))
				return false;
		}

		listText.clear();
	}

	if (house->getAccessList(SUBOWNER_LIST, listText))
	{
		trimString(listText);
		if (!listText.empty())
		{
			query.str("");
			query << house->getId() << ", " << worldId << ", " << SUBOWNER_LIST << ", " << db->escapeString(listText);
			if (!queryInsert.addRow(query.str()))
				return false;
		}

		listText.clear();
	}

	for (auto it = house->getHouseDoorBegin(); it != house->getHouseDoorEnd(); ++it)
	{
		const Door* door = *it;
		if (!door || !door->getAccessList(listText))
			continue;

		trimString(listText);

		if (!listText.empty())
		{
			query.str("");
			query << house->getId() << ", " << worldId << ", " << static_cast<int32_t>(door->getDoorId()) << ", "
				<< db->escapeString(listText);

			if (!queryInsert.addRow(query.str()))
			{
				return false;
			}
		}

		listText.clear();
	}

	if (!queryInsert.execute())
	{
		return false;
	}

	return true;
}

bool IOMapSerialize::saveHouseItems(Database* db, House* house, const HouseSaleItemPlan* salePlan)
{
	const uint32_t worldId = g_config.getNumber(ConfigManager::WORLD_ID);
	if (!db || !house || house->getId() == 0)
	{
		std::clog << "[Error - IOMapSerialize::saveHouseItems] Invalid database or house" << std::endl;
		return false;
	}

	std::unordered_set<Item*> excluded;
	if (salePlan)
	{
		if (!salePlan->blocked.empty())
		{
			std::clog << "[Error - IOMapSerialize::saveHouseItems] Protected items block house " << house->getId() << std::endl;
			return false;
		}

		const HouseSaleItemPlan current = house->getSaleItemPlan();
		if (!current.blocked.empty() || current.deliveries != salePlan->deliveries || current.removals != salePlan->removals)
		{
			std::clog << "[Error - IOMapSerialize::saveHouseItems] Sale items changed for house " << house->getId() << std::endl;
			return false;
		}

		for (Item* item : salePlan->deliveries)
		{
			if (!item || !item->getParent() || !excluded.insert(item).second)
			{
				std::clog << "[Error - IOMapSerialize::saveHouseItems] Invalid delivery for house " << house->getId() << std::endl;
				return false;
			}
		}

		for (Item* item : salePlan->removals)
		{
			if (!item || !item->getParent() || !excluded.insert(item).second)
			{
				std::clog << "[Error - IOMapSerialize::saveHouseItems] Invalid removal for house " << house->getId() << std::endl;
				return false;
			}
		}
	}

	if (!house->getTilesCount())
	{
		std::clog << "[Error - IOMapSerialize::saveHouseItems] House " << house->getId() << " has no map tiles" << std::endl;
		return false;
	}

	std::ostringstream query;
	query << "DELETE FROM `tiles` WHERE `world_id` = " << worldId << " AND `house_id` = " << house->getId();
	if (!db->query(query.str()))
	{
		std::clog << "[Error - IOMapSerialize::saveHouseItems] Failed to replace tiles for house " << house->getId() << std::endl;
		return false;
	}

	query.str("");
	query.clear();
	query << "SELECT COALESCE(MAX(`id`), 0) AS `maxid` FROM `tiles` WHERE `world_id` = " << worldId;
	DBResult* result = db->storeQuery(query.str());
	if (!result)
	{
		std::clog << "[Error - IOMapSerialize::saveHouseItems] Failed to find a tile ID for house " << house->getId() << std::endl;
		return false;
	}

	const int64_t maxId = result->getDataLong("maxid");
	result->free();
	if (maxId < 0 || static_cast<uint64_t>(maxId) + house->getTilesCount() > std::numeric_limits<uint32_t>::max())
	{
		std::clog << "[Error - IOMapSerialize::saveHouseItems] Tile IDs exhausted for house " << house->getId() << std::endl;
		return false;
	}

	uint32_t tileId = static_cast<uint32_t>(maxId) + 1;

	return saveHouseRelational(db, house, tileId, salePlan ? &excluded : nullptr);
}

void IOMapSerialize::loadItemRow(DBResult* result, Tile* tile, bool)
{
	int32_t pid = result->getDataInt("pid");
	int32_t id = result->getDataInt("itemtype");
	int32_t count = result->getDataInt("count");

	std::string serial;
	try
	{
		serial = result->getDataString("serial");
	}
	catch (...)
	{
		serial.clear();
	}

	uint64_t attrSize = 0;
	const char* attr = result->getDataStream("attributes", attrSize);
	PropStream propStream;
	propStream.init(attr, attrSize);

	const ItemType& iType = Item::items[id];
	Item* item = nullptr;

	if (iType.movable || iType.forceSerialize || pid)
	{
		item = Item::CreateItem(id, count);
		if (item)
			item->clearGeneratedAttributesForLoad();

		if (item && item->unserializeAttr(propStream))
		{
			if (item->getContainer())
			{
				if (!this->loadContainer(propStream, item->getContainer()))
				{
					delete item;
					return;
				}
			}

			if (!pid)
			{
				tile->__internalAddThing(item);
				g_game.startDecay(item);
			}
		}
	}
	else
	{
		if (TileItemVector* items = tile->getItemList())
		{
			for (auto it = items->begin(); it != items->end(); ++it)
			{
				if ((*it)->getID() == id || (iType.isBed() && (*it)->getBed()) || (iType.isDoor() && (*it)->getDoor()))
				{
					item = *it;
					break;
				}
			}
		}
	}

	if (item)
	{
		if (item->unserializeAttr(propStream))
		{
			if (item->getContainer())
			{
				if (!this->loadContainer(propStream, item->getContainer()))
					return;
			}

			if (!item->getDoor() || item->getID() == iType.transformUseTo)
			{
				item = g_game.transformItem(item, id);
			}

			applyStoredSerial(item, serial);
		}
	}
}

bool IOMapSerialize::loadMapRelational(Map* map)
{
	Database* db = Database::getInstance();
	std::ostringstream query;

	for (auto it = Houses::getInstance()->getHouseBegin(); it != Houses::getInstance()->getHouseEnd(); ++it)
	{
		House* house = it->second;
		if (!house || house->getId() == 0)
		{
			continue;
		}

		query.str("");
		query << "SELECT t.id AS tile_id, t.x, t.y, t.z, "
			<< "i.sid, i.pid, i.itemtype, i.count, i.attributes, i.serial "
			<< "FROM tiles t "
			<< "LEFT JOIN tile_items i ON t.id = i.tile_id AND t.world_id = i.world_id "
			<< "WHERE t.house_id = " << house->getId() << " AND t.world_id = " << g_config.getNumber(ConfigManager::WORLD_ID)
			<< " ORDER BY t.id, i.sid";

		DBResult* result = db->storeQuery(query.str());
		if (!result)
		{
			continue;
		}

		uint32_t lastTileId = 0;
		Tile* currentTile = nullptr;
		ItemMap itemMap;

		auto finalizeTile = [&]()
		{
			for (auto itemIt = itemMap.begin(); itemIt != itemMap.end(); ++itemIt)
			{
				Item* item = itemIt->second.first;
				if (!item)
					continue;

				int32_t pid = itemIt->second.second;
				auto pit = itemMap.find(pid);
				if (pit == itemMap.end())
					continue;

				if (Container* container = pit->second.first->getContainer())
				{
					container->__internalAddThing(item);
					g_game.startDecay(item);
				}
			}

			itemMap.clear();
		};

		do
		{
			uint32_t tileId = result->getDataInt("tile_id");
			if (tileId != lastTileId)
			{
				if (lastTileId != 0)
				{
					finalizeTile();
				}

				Position pos(result->getDataInt("x"), result->getDataInt("y"), result->getDataInt("z"));
				currentTile = map->getTile(pos);
				lastTileId = tileId;
			}

			if (!currentTile)
			{
				continue;
			}

			int32_t sid = result->getDataInt("sid");
			if (sid <= 0)
			{
				continue;
			}

			int32_t pid = result->getDataInt("pid");
			int32_t id = result->getDataInt("itemtype");
			int32_t count = result->getDataInt("count");

			std::string serial;
			try
			{
				serial = result->getDataString("serial");
			}
			catch (...)
			{
				serial.clear();
			}

			uint64_t attrSize = 0;
			const char* attr = result->getDataStream("attributes", attrSize);
			PropStream propStream;
			propStream.init(attr, attrSize);

			const ItemType& iType = Item::items[id];
			Item* item = nullptr;

			if (iType.movable || iType.forceSerialize || pid)
			{
				item = Item::CreateItem(id, count);
				if (item)
					item->clearGeneratedAttributesForLoad();

				if (item && item->unserializeAttr(propStream))
				{
					if (Container* container = item->getContainer())
					{
						if (!loadContainer(propStream, container))
						{
							delete item;
							continue;
						}
					}

					if (!pid)
					{
						currentTile->__internalAddThing(item);
						g_game.startDecay(item);
					}
				}
			}
			else
			{
				if (TileItemVector* items = currentTile->getItemList())
				{
					for (auto it2 = items->begin(); it2 != items->end(); ++it2)
					{
						if ((*it2)->getID() == id || (iType.isBed() && (*it2)->getBed()) || (iType.isDoor() && (*it2)->getDoor()))
						{
							item = *it2;
							break;
						}
					}
				}
			}

			if (item)
			{
				if (item->unserializeAttr(propStream))
				{
					if (Container* container = item->getContainer())
					{
						if (!loadContainer(propStream, container))
							continue;
					}

					if (!item->getDoor() || item->getID() == iType.transformUseTo)
					{
						item = g_game.transformItem(item, id);
					}

					applyStoredSerial(item, serial);

					itemMap[sid] = std::make_pair(item, pid);
				}
			}
		} while (result->next());

		finalizeTile();
		result->free();
	}

	return true;
}

bool IOMapSerialize::saveMapRelational(Map*)
{
	Database* db = Database::getInstance();
	DBTransaction trans(db);
	if (!trans.begin())
	{
		std::clog << "[Error - IOMapSerialize::saveMapRelational] Failed to start transaction." << std::endl;
		return false;
	}

	const uint32_t worldId = g_config.getNumber(ConfigManager::WORLD_ID);
	std::ostringstream query;

	query.str("");
	query << "DELETE FROM `tile_items` WHERE `world_id` = " << worldId;
	if (!db->query(query.str()))
	{
		return false;
	}

	query.str("");
	query << "DELETE FROM `tiles` WHERE `world_id` = " << worldId;
	if (!db->query(query.str()))
	{
		return false;
	}

	uint32_t tileId = 1;

	// Real optimization: MAX(id)
	DBResult* r = db->storeQuery("SELECT MAX(`id`) AS `maxid` FROM `tiles` WHERE `world_id` = " + std::to_string(worldId));
	if (r)
	{
		tileId = r->getDataInt("maxid") + 1;
		r->free();
	}

	for (auto it = Houses::getInstance()->getHouseBegin(); it != Houses::getInstance()->getHouseEnd(); ++it)
	{
		House* house = it->second;
		if (!house)
		{
			continue;
		}

		if (!saveHouseRelational(db, house, tileId))
		{
			std::clog << "[Error - IOMapSerialize::saveMapRelational] Failed to save house " << (house ? house->getId() : 0) << std::endl;
			return false;
		}
	}

	return trans.commit();
}

bool IOMapSerialize::saveHouseRelational(Database* db, House* house, uint32_t& tileId, const std::unordered_set<Item*>* excluded)
{
	if (!house || house->getId() == 0)
	{
		std::clog << "[Warn - IOMapSerialize::saveHouseRelational] Invalid house id" << std::endl;
		return true;
	}

	for (auto tit = house->getHouseTileBegin(); tit != house->getHouseTileEnd(); ++tit)
	{
		if (!saveItems(db, tileId, house->getId(), (*tit), excluded))
		{
			std::clog << "[Error - IOMapSerialize::saveHouseRelational] Failed to save items for house " << house->getId() << std::endl;
			return false;
		}
	}

	return true;
}

bool IOMapSerialize::loadItems(DBResult* result, Cylinder* parent, bool)
{
	ItemMap itemMap;
	Tile* tile = (!parent->getItem()) ? parent->getTile() : nullptr;

	Item* item = nullptr;
	int32_t sid, pid, id, count;

	do
	{
		sid = result->getDataInt("sid");
		pid = result->getDataInt("pid");
		id = result->getDataInt("itemtype");
		count = result->getDataInt("count");

		std::string serial;
		try
		{
			serial = result->getDataString("serial");
		}
		catch (...)
		{
			serial.clear();
		}

		uint64_t attrSize = 0;
		const char* attr = result->getDataStream("attributes", attrSize);
		PropStream propStream;
		propStream.init(attr, attrSize);

		const ItemType& iType = Item::items[id];
		item = nullptr;

		if (iType.movable || iType.forceSerialize || pid)
		{
			item = Item::CreateItem(id, count);
			if (item)
			{
				item->clearGeneratedAttributesForLoad();
				itemMap[sid] = std::make_pair(item, pid);

				if (item->unserializeAttr(propStream))
				{
					if (Container* container = item->getContainer())
					{
						if (!loadContainer(propStream, container))
						{
							delete item;
							return false;
						}
					}

					if (!pid)
					{
						parent->__internalAddThing(item);

						if (item->getAttribute("decay_started").empty())
						{
							item->setAttribute("decay_started", 1);
							g_game.startDecay(item);
						}
					}

					if (!item->getDoor() || item->getID() == iType.transformUseTo)
					{
						item = g_game.transformItem(item, id);
					}

					applyStoredSerial(item, serial);
				}
			}
		}
		else if (tile)
		{
			if (TileItemVector* items = tile->getItemList())
			{
				for (auto it2 = items->begin(); it2 != items->end(); ++it2)
				{
					if ((*it2)->getID() == id || (iType.isDoor() && (*it2)->getDoor()) || (iType.isBed() && (*it2)->getBed()))
					{
						item = *it2;
						itemMap[sid] = std::make_pair(item, pid);
						break;
					}
				}
			}

			if (item)
			{
				if (item->unserializeAttr(propStream))
				{
					if (Container* container = item->getContainer())
					{
						if (!loadContainer(propStream, container))
							return false;
					}

					if (!item->getDoor() || item->getID() == iType.transformUseTo)
					{
						item = g_game.transformItem(item, id);
					}

					applyStoredSerial(item, serial);
				}
			}
		}
	} while (result->next());

	for (auto it = itemMap.begin(); it != itemMap.end(); ++it)
	{
		item = it->second.first;
		if (!item)
			continue;

		int32_t parentId = it->second.second;
		auto pit = itemMap.find(parentId);
		if (pit == itemMap.end())
			continue;

		if (Container* container = pit->second.first->getContainer())
		{
			container->__internalAddThing(item);

			if (item->getAttribute("decay_started").empty())
			{
				item->setAttribute("decay_started", 1);
				g_game.startDecay(item);
			}
		}
	}

	return true;
}

bool IOMapSerialize::saveItems(
	Database* db, uint32_t& tileId, uint32_t houseId, const Tile* tile, const std::unordered_set<Item*>* excluded)
{
	const int64_t worldId = g_config.getNumber(ConfigManager::WORLD_ID);
	int32_t thingCount = tile->getThingCount();
	if (!thingCount)
	{
		return true;
	}

	int32_t runningId = 0;
	ContainerStackList containerStackList;
	bool stored = false;

	DBInsert stmtItems(db);
	stmtItems.setQuery(
		"INSERT INTO `tile_items` (`tile_id`, `world_id`, `sid`, `pid`, `itemtype`, `count`, `attributes`, `serial`) VALUES ");

	DBInsert stmtTiles(db);
	stmtTiles.setQuery("INSERT INTO `tiles` (`id`, `world_id`, `house_id`, `x`, `y`, `z`) VALUES ");

	std::ostringstream query;

	auto flushBatch = [&](DBInsert& stmt)
	{
		return stmt.execute();
	};

	const int64_t BATCH_LIMIT = std::max<int64_t>(1, g_config.getNumber(ConfigManager::BATCH_INSERT_LIMIT));

	for (int32_t i = thingCount; i > 0; --i)
	{
		Item* item = tile->__getThing(i - 1)->getItem();
		if (item && excluded && excluded->count(item))
			continue;

		if (!item || (!item->isMovable() && !item->forceSerialize() && !item->getDoor() && !item->getBed()))
		{
			continue;
		}

		if (!stored)
		{
			const Position pos = tile->getPosition();
			query.str("");
			query << tileId << ", " << worldId << ", " << houseId << ", " << pos.x << ", " << pos.y << ", " << pos.z;

			stmtTiles.addRow(query.str());
			stored = true;
			query.str("");
		}

		const std::string serial = getSerial(item);
		if (serial.empty())
			return false;
		PropWriteStream propWriteStream;
		item->serializeAttr(propWriteStream);
		uint32_t attributesSize = 0;
		const char* attributes = propWriteStream.getStream(attributesSize);

		const int32_t sid = ++runningId;

		query << tileId << ", " << worldId << ", " << sid << ", " << 0 << ", " << item->getID() << ", "
			<< static_cast<int32_t>(item->getPersistenceCount()) << ", " << db->escapeBlob(attributes, attributesSize) << ", "
			<< db->escapeString(serial);

		if (!stmtItems.addRow(query.str()))
		{
			return false;
		}

		query.str("");

		if (item->getContainer())
		{
			containerStackList.push_back(std::make_pair(item->getContainer(), sid));
		}

		if (runningId % BATCH_LIMIT == 0)
		{
			if (!flushBatch(stmtItems))
			{
				return false;
			}
		}
	}

	for (auto cit = containerStackList.begin(); cit != containerStackList.end(); ++cit)
	{
		Container* container = cit->first;
		int32_t parentId = cit->second;

		for (auto it = container->getItems(); it != container->getEnd(); ++it)
		{
			Item* item = *it;
			if (!item)
				continue;

			if (excluded && excluded->count(item))
				continue;

			const std::string serial = getSerial(item);
			if (serial.empty())
				return false;
			PropWriteStream propWriteStream;
			item->serializeAttr(propWriteStream);
			uint32_t attributesSize = 0;
			const char* attributes = propWriteStream.getStream(attributesSize);

			const int32_t sid = ++runningId;

			query << tileId << ", " << worldId << ", " << sid << ", " << parentId << ", " << item->getID() << ", "
				<< static_cast<int32_t>(item->getPersistenceCount()) << ", " << db->escapeBlob(attributes, attributesSize) << ", "
				<< db->escapeString(serial);

			if (!stmtItems.addRow(query.str()))
			{
				return false;
			}

			query.str("");

			if (item->getContainer())
			{
				containerStackList.push_back(std::make_pair(item->getContainer(), sid));
			}

			if (runningId % BATCH_LIMIT == 0)
			{
				if (!flushBatch(stmtItems))
				{
					return false;
				}
			}
		}
	}

	if (stored)
	{
		++tileId;
	}

	return flushBatch(stmtTiles) && flushBatch(stmtItems);
}

bool IOMapSerialize::loadContainer(PropStream& propStream, Container* container)
{
	while (container->serializationCount > 0)
	{
		if (!loadItem(propStream, container, false))
		{
			std::clog << "[Warning - IOMapSerialize::loadContainer] Unserialization error [0] for item in container " << container->getID()
				<< std::endl;
			return false;
		}

		container->serializationCount--;
	}

	uint8_t endAttr = ATTR_END;
	propStream.getByte(endAttr);
	if (endAttr == ATTR_END)
	{
		return true;
	}

	std::clog << "[Warning - IOMapSerialize::loadContainer] Unserialization error [1] for item in container " << container->getID()
		<< std::endl;
	return false;
}

bool IOMapSerialize::loadItem(PropStream& propStream, Cylinder* parent, bool depotTransfer)
{
	Tile* tile = nullptr;
	if (!parent->getItem())
	{
		tile = parent->getTile();
	}

	uint16_t id = 0;
	propStream.getShort(id);
	Item* item = nullptr;
	const ItemType& iType = Item::items[id];

	if (iType.movable || iType.forceSerialize || (!depotTransfer && !tile))
	{
		item = Item::CreateItem(id);
		if (!item)
			return true;

		item->clearGeneratedAttributesForLoad();

		if (!item->unserializeAttr(propStream))
		{
			std::clog << "[Warning - IOMapSerialize::loadItem] Unserialization error for item type " << id << std::endl;
			delete item;
			return false;
		}

		if (Container* container = item->getContainer())
		{
			if (!loadContainer(propStream, container))
			{
				delete item;
				return false;
			}
		}

		parent->__internalAddThing(item);
		g_game.startDecay(item);
		return true;
	}

	if (tile)
	{
		if (TileItemVector* items = tile->getItemList())
		{
			for (auto it = items->begin(); it != items->end(); ++it)
			{
				if ((*it)->getID() == id || (iType.isDoor() && (*it)->getDoor()) || (iType.isBed() && (*it)->getBed()))
				{
					item = *it;
					break;
				}
			}
		}
	}

	if (item)
	{
		if (item->unserializeAttr(propStream))
		{
			if (Container* container = item->getContainer())
			{
				if (!loadContainer(propStream, container))
					return false;
			}

			if (!item->getDoor() || item->getID() == iType.transformUseTo)
			{
				item = g_game.transformItem(item, id);
			}
		}
		else
		{
			std::clog << "[Warning - IOMapSerialize::loadItem] Unserialization error [1] for item type " << id << std::endl;
		}

		return true;
	}

	item = Item::CreateItem(id);
	if (!item)
		return true;

	item->clearGeneratedAttributesForLoad();

	item->unserializeAttr(propStream);
	if (Container* container = item->getContainer())
	{
		if (!loadContainer(propStream, container))
		{
			delete item;
			return false;
		}

		if (depotTransfer)
		{
			for (auto it = container->getItems(); it != container->getEnd(); ++it)
				parent->__addThing(nullptr, (*it));

			container->itemlist.clear();
		}
	}

	delete item;
	return true;
}

bool IOMapSerialize::saveTile(PropWriteStream& stream, const Tile* tile)
{
	int32_t tileCount = tile->getThingCount();
	if (!tileCount)
		return true;

	std::vector<Item*> items;
	for (int32_t i = tileCount; i > 0; --i)
	{
		Item* item = tile->__getThing(i - 1)->getItem();
		if (item && (item->isMovable() || item->forceSerialize()))
			items.push_back(item);
	}

	tileCount = static_cast<int32_t>(items.size());
	if (tileCount > 0)
	{
		const Position& pos = tile->getPosition();
		stream.addShort(pos.x);
		stream.addShort(pos.y);
		stream.addByte(pos.z);
		stream.addLong(tileCount);
		for (auto it = items.begin(); it != items.end(); ++it)
			saveItem(stream, *it);
	}

	return true;
}

bool IOMapSerialize::saveItem(PropWriteStream& stream, const Item* item)
{
	stream.addShort(item->getID());
	item->serializeAttr(stream);

	if (const Container* container = item->getContainer())
	{
		stream.addByte(ATTR_CONTAINER_ITEMS);
		stream.addLong(container->size());
		for (auto rit = container->getReversedItems(); rit != container->getReversedEnd(); ++rit)
			saveItem(stream, *rit);
	}

	stream.addByte(ATTR_END);
	return true;
}
