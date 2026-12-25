/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * IOMap system: file-backed map and tile management.
 * Handles loading and saving of game maps (OTBM/XML), including tiles, items,
 * spawns, and houses. Ensures persistence, legacy compatibility, and integrity
 * of world data across sessions.
 */

#include "otpch.h"
#include "iomap.h"

#include "map.h"
#include "town.h"
#include "tile.h"
#include "item.h"
#include "container.h"
#include "depot.h"
#include "teleport.h"
#include "beds.h"

#include "fileloader.h"
#include "configmanager.h"
#include "game.h"

extern ConfigManager g_config;
extern Game g_game;

std::string IOMap::getBaseFolder(const std::string& path)
{
	size_t posSlash = path.find_last_of("/\\");
	if (posSlash == std::string::npos)
	{
		return std::string();
	}

	return path.substr(0, posSlash + 1);
}

uint32_t IOMap::mapTileFlags(uint32_t srcFlags, House* house, uint16_t px, uint16_t py, uint16_t pz)
{
	uint32_t flags = 0;

	if ((srcFlags & TILESTATE_PROTECTIONZONE) == TILESTATE_PROTECTIONZONE)
	{
		flags |= TILESTATE_PROTECTIONZONE;
	}
	else if ((srcFlags & TILESTATE_OPTIONALZONE) == TILESTATE_OPTIONALZONE)
	{
		flags |= TILESTATE_OPTIONALZONE;
	}
	else if ((srcFlags & TILESTATE_HARDCOREZONE) == TILESTATE_HARDCOREZONE)
	{
		flags |= TILESTATE_HARDCOREZONE;
	}

	if ((srcFlags & TILESTATE_NOLOGOUT) == TILESTATE_NOLOGOUT)
	{
		flags |= TILESTATE_NOLOGOUT;
	}

	if ((srcFlags & TILESTATE_REFRESH) == TILESTATE_REFRESH)
	{
		if (house)
		{
			std::clog << "[x:" << px << ", y:" << py << ", z:" << pz << "] House tile flagged as refreshing!" << std::endl;
		}

		flags |= TILESTATE_REFRESH;
	}

	return flags;
}

Tile* IOMap::createTile(Item*& ground, Item* item, uint16_t px, uint16_t py, uint16_t pz)
{
	std::unique_ptr<Tile> tile;

	if (ground)
	{
		if ((item && item->isBlocking(nullptr)) || ground->isBlocking(nullptr))
		{
			tile = std::make_unique<StaticTile>(px, py, pz);
		}
		else
		{
			tile = std::make_unique<DynamicTile>(px, py, pz);
		}

		tile->__internalAddThing(ground);
		if (ground->getDecaying() != DECAYING_TRUE)
			ground->__startDecaying();

		ground->setLoadedFromMap(true);
		ground = nullptr;
	}
	else
	{
		tile = std::make_unique<StaticTile>(px, py, pz);
	}

	return tile.release();
}

void IOMap::placeItemOnTileOrGround(Item* item, Tile*& tile, Item*& ground, House* house, uint16_t px, uint16_t py, uint16_t pz)
{
	if (house && item->isMovable())
	{
		std::clog << "[Warning - IOMap::loadMap] Movable item in house: " << house->getId() << ", item type: " << item->getID()
			<< ", at position " << px << "/" << py << "/" << pz << std::endl;
		delete item;
		return;
	}

	if (tile)
	{
		tile->__internalAddThing(item);
		if (item->getDecaying() != DECAYING_TRUE)
			item->__startDecaying();

		item->setLoadedFromMap(true);
		return;
	}

	if (item->isGroundTile())
	{
		if (ground)
		{
			delete ground;
		}

		ground = item;
		return;
	}

	std::unique_ptr<Tile> newTile(IOMap::createTile(ground, item, px, py, pz));
	tile = newTile.release();
	tile->__internalAddThing(item);
	if (item->getDecaying() != DECAYING_TRUE)
		item->__startDecaying();

	item->setLoadedFromMap(true);
}

bool IOMap::loadMap(Map* map, const std::string& identifier)
{
	FileLoader f;
	if (!f.openFile(identifier.c_str(), "OTBM", false, true))
	{
		setLastErrorString("Could not open the file " + identifier + ".");
		return false;
	}

	uint32_t type = 0;
	NODE root = f.getChildNode(static_cast<NODE>(nullptr), type);
	if (root == NO_NODE)
	{
		setLastErrorString("Could not get root node.");
		return false;
	}

	PropStream propStream;
	if (!f.getProps(root, propStream))
	{
		setLastErrorString("Could not read root property.");
		return false;
	}

	OTBM_root_header* rootHeader;
	if (!propStream.getStruct(rootHeader))
	{
		setLastErrorString("Could not read header.");
		return false;
	}

	uint32_t headerVersion = rootHeader->version;
	if (headerVersion <= 0)
	{
		setLastErrorString("This map needs to be upgraded by using the latest map editor version.");
		return false;
	}

	if (headerVersion > 3)
	{
		setLastErrorString("Unknown OTBM version detected.");
		return false;
	}

	uint32_t headerMajorItems = rootHeader->majorVersionItems;
	if (headerMajorItems < 3)
	{
		setLastErrorString("This map needs to be upgraded by using the latest map editor version.");
		return false;
	}

	if (headerMajorItems > static_cast<uint32_t>(Items::dwMajorVersion))
	{
		setLastErrorString("The map was saved with a different items.otb version.");
		return false;
	}

	uint32_t headerMinorItems = rootHeader->minorVersionItems;
	if (headerMinorItems < CLIENT_VERSION_810)
	{
		setLastErrorString("This map needs an updated items.otb.");
		return false;
	}

	if (headerMinorItems > static_cast<uint32_t>(Items::dwMinorVersion))
	{
		setLastErrorString("This map needs an updated items.otb.");
	}

	std::clog << "[MAP] Size: " << rootHeader->width << "x" << rootHeader->height << "\n";
	map->mapWidth = rootHeader->width;
	map->mapHeight = rootHeader->height;

	NODE nodeMap = f.getChildNode(root, type);
	if (type != OTBM_MAP_DATA || nodeMap == NO_NODE)
	{
		setLastErrorString("Could not read data node.");
		return false;
	}

	if (!parseMapDataAttributes(f, nodeMap, *map, identifier))
	{
		return false;
	}

	for (const auto& desc : map->descriptions)
	{
		std::clog << "[MAP] Description: \"" << desc << "\"\n";
	}

	NODE nodeMapData = f.getChildNode(nodeMap, type);

	while (nodeMapData != NO_NODE)
	{
		if (f.getError() != ERROR_NONE)
		{
			setLastErrorString("Invalid map node.");
			return false;
		}

		if (type == OTBM_TILE_AREA)
		{
			if (!parseTileArea(f, nodeMapData, *map, headerVersion))
			{
				return false;
			}
		}
		else if (type == OTBM_TOWNS)
		{
			if (!parseTowns(f, nodeMapData, *map))
			{
				return false;
			}
		}
		else if (type == OTBM_WAYPOINTS && headerVersion > 1)
		{
			if (!parseWaypoints(f, nodeMapData, *map, headerVersion))
			{
				return false;
			}
		}
		else
		{
			setLastErrorString("Unknown map node.");
			return false;
		}

		nodeMapData = f.getNextNode(nodeMapData, type);
	}

	return true;
}

bool IOMap::parseMapDataAttributes(FileLoader& f, NODE nodeMap, Map& map, const std::string& identifier)
{
	PropStream propStream;
	if (!f.getProps(nodeMap, propStream))
	{
		setLastErrorString("Could not read map data attributes.");
		return false;
	}

	std::string tmp;
	uint8_t attribute;
	while (propStream.getByte(attribute))
	{
		switch (attribute)
		{
			case OTBM_ATTR_DESCRIPTION:
				if (!propStream.getString(tmp))
				{
					setLastErrorString("Invalid description tag.");
					return false;
				}

				map.descriptions.push_back(tmp);
				break;

			case OTBM_ATTR_EXT_SPAWN_FILE:
				if (!propStream.getString(tmp))
				{
					setLastErrorString("Invalid spawnfile tag.");
					return false;
				}

				map.spawnfile = getBaseFolder(identifier) + tmp;
				break;

			case OTBM_ATTR_EXT_HOUSE_FILE:
				if (!propStream.getString(tmp))
				{
					setLastErrorString("Invalid housefile tag.");
					return false;
				}

				map.housefile = getBaseFolder(identifier) + tmp;
				break;

			default:
				setLastErrorString("Unknown header node.");
				return false;
		}
	}

	return true;
}

bool IOMap::parseTileArea(FileLoader& f, NODE nodeMapData, Map& map, uint32_t)
{
	PropStream propStream;
	if (!f.getProps(nodeMapData, propStream))
	{
		setLastErrorString("Invalid map node.");
		return false;
	}

	OTBM_Destination_coords* areaCoord;
	if (!propStream.getStruct(areaCoord))
	{
		setLastErrorString("Invalid map node.");
		return false;
	}

	int32_t baseX = areaCoord->_x;
	int32_t baseY = areaCoord->_y;
	int32_t baseZ = areaCoord->_z;

	uint32_t type = 0;
	NODE nodeTile = f.getChildNode(nodeMapData, type);
	while (nodeTile != NO_NODE)
	{
		if (f.getError() != ERROR_NONE)
		{
			setLastErrorString("Could not read node data.");
			return false;
		}

		if (type == OTBM_TILE || type == OTBM_HOUSETILE)
		{
			if (!f.getProps(nodeTile, propStream))
			{
				setLastErrorString("Could not read node data.");
				return false;
			}

			OTBM_Tile_coords* tileCoord;
			if (!propStream.getStruct(tileCoord))
			{
				setLastErrorString("Could not read tile position.");
				return false;
			}

			Tile* tile = nullptr;
			Item* ground = nullptr;
			uint32_t rawFlags = 0;

			uint16_t px = baseX + tileCoord->_x;
			uint16_t py = baseY + tileCoord->_y;
			uint16_t pz = baseZ;

			House* house = nullptr;
			if (type == OTBM_HOUSETILE)
			{
				uint32_t houseId;
				if (!propStream.getLong(houseId))
				{
					setLastErrorString("Could not read house id.");
					return false;
				}

				house = Houses::getInstance()->getHouse(houseId, true);
				if (!house)
				{
					setLastErrorString("Could not create house id: " + std::to_string(houseId));
					return false;
				}

				tile = new HouseTile(px, py, pz, house);
				house->addTile(static_cast<HouseTile*>(tile));
			}

			uint8_t attribute = 0;
			while (propStream.getByte(attribute))
			{
				switch (attribute)
				{
					case OTBM_ATTR_TILE_FLAGS:
					{
						uint32_t _flags;
						if (!propStream.getLong(_flags))
						{
							setLastErrorString("Failed to read tile flags.");
							return false;
						}

						rawFlags = _flags;
						break;
					}

					case OTBM_ATTR_ITEM:
					{
						Item* item = Item::CreateItem(propStream);
						if (!item)
						{
							setLastErrorString("Failed to create inline item.");
							return false;
						}

						if (item->getItemCount() <= 0)
						{
							item->setItemCount(1);
						}

						placeItemOnTileOrGround(item, tile, ground, house, px, py, pz);
						break;
					}

					default:
						std::clog << "[Warning] Unknown tile attribute at " << px << "/" << py << "/" << pz << std::endl;
						break;
				}
			}

			NODE nodeItem = f.getChildNode(nodeTile, type);
			while (nodeItem)
			{
				if (type == OTBM_ITEM)
				{
					PropStream itemStream;
					f.getProps(nodeItem, itemStream);

					Item* item = Item::CreateItem(itemStream);
					if (!item)
					{
						setLastErrorString("Failed to create item from node.");
						return false;
					}

					if (item->unserializeItemNode(f, nodeItem, itemStream))
					{
						if (item->getItemCount() <= 0)
						{
							item->setItemCount(1);
						}

						placeItemOnTileOrGround(item, tile, ground, house, px, py, pz);
					}
					else
					{
						setLastErrorString("Failed to unserialize item " + std::to_string(item->getID()));
						delete item;
						return false;
					}
				}

				nodeItem = f.getNextNode(nodeItem, type);
			}

			if (!tile)
			{
				tile = createTile(ground, nullptr, px, py, pz);
			}

			tile->setFlag(static_cast<tileflags_t>(mapTileFlags(rawFlags, house, px, py, pz)));
			map.setTile(px, py, pz, tile);
		}
		else
		{
			setLastErrorString("Unknown tile node.");
			return false;
		}

		nodeTile = f.getNextNode(nodeTile, type);
	}

	return true;
}

bool IOMap::parseTowns(FileLoader& f, NODE nodeMapData, Map&)
{
	PropStream propStream;
	uint32_t type = 0;
	NODE nodeTown = f.getChildNode(nodeMapData, type);
	while (nodeTown != NO_NODE)
	{
		if (type == OTBM_TOWN)
		{
			if (!f.getProps(nodeTown, propStream))
			{
				setLastErrorString("Could not read town data.");
				return false;
			}

			uint32_t townId = 0;
			if (!propStream.getLong(townId))
			{
				setLastErrorString("Could not read town id.");
				return false;
			}

			Town* town = Towns::getInstance()->getTown(townId);
			if (!town)
			{
				town = new Town(townId);
				Towns::getInstance()->addTown(townId, town);
			}

			std::string townName;
			if (!propStream.getString(townName))
			{
				setLastErrorString("Could not read town name.");
				return false;
			}

			town->setName(townName);

			OTBM_Destination_coords* townCoords;
			if (!propStream.getStruct(townCoords))
			{
				setLastErrorString("Could not read town coordinates.");
				return false;
			}

			town->setPosition(Position(townCoords->_x, townCoords->_y, townCoords->_z));
		}
		else
		{
			std::clog << "[Warning] Unknown town node ignored." << std::endl;
		}

		nodeTown = f.getNextNode(nodeTown, type);
	}

	return true;
}

bool IOMap::parseWaypoints(FileLoader& f, NODE nodeMapData, Map& map, uint32_t headerVersion)
{
	if (headerVersion <= 1)
	{
		return true;
	}

	PropStream propStream;
	uint32_t type = 0;
	NODE nodeWaypoint = f.getChildNode(nodeMapData, type);
	while (nodeWaypoint != NO_NODE)
	{
		if (type == OTBM_WAYPOINT)
		{
			if (!f.getProps(nodeWaypoint, propStream))
			{
				setLastErrorString("Could not read waypoint data.");
				return false;
			}

			std::string name;
			if (!propStream.getString(name))
			{
				setLastErrorString("Could not read waypoint name.");
				return false;
			}

			OTBM_Destination_coords* waypointCoords;
			if (!propStream.getStruct(waypointCoords))
			{
				setLastErrorString("Could not read waypoint coordinates.");
				return false;
			}

			map.waypoints.addWaypoint(
				WaypointPtr(new Waypoint(name, Position(waypointCoords->_x, waypointCoords->_y, waypointCoords->_z))));
		}
		else
		{
			std::clog << "[Warning] Unknown waypoint node ignored." << std::endl;
		}

		nodeWaypoint = f.getNextNode(nodeWaypoint, type);
	}

	return true;
}

bool IOMap::loadSpawns(Map* map)
{
	if (map->spawnfile.empty())
	{
		map->spawnfile = g_config.getString(ConfigManager::MAP_NAME) + "-spawn.xml";
	}

	std::ifstream checkFile(map->spawnfile);
	if (!checkFile.good())
	{
		setLastErrorString("Spawn file not found: " + map->spawnfile);
		std::clog << "[Error] Spawn file not found: " << map->spawnfile << std::endl;
		return false;
	}

	bool ok = Spawns::getInstance()->loadFromXml(map->spawnfile);
	if (!ok)
	{
		setLastErrorString("Failed to load spawns from: " + map->spawnfile);
		std::clog << "[Error] Spawns::loadFromXml failed for: " << map->spawnfile << std::endl;
	}

	return ok;
}

bool IOMap::loadHouses(Map* map)
{
	if (map->housefile.empty())
	{
		map->housefile = g_config.getString(ConfigManager::MAP_NAME) + "-house.xml";
	}

	std::ifstream checkFile(map->housefile);
	if (!checkFile.good())
	{
		setLastErrorString("House file not found: " + map->housefile);
		std::clog << "[Error] House file not found: " << map->housefile << std::endl;
		return false;
	}

	bool ok = Houses::getInstance()->loadFromXml(map->housefile);
	if (!ok)
	{
		setLastErrorString("Failed to load houses from: " + map->housefile);
		std::clog << "[Error] Houses::loadFromXml failed for: " << map->housefile << std::endl;
	}

	return ok;
}
