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

#ifndef OTX_IOMAP_H
#define OTX_IOMAP_H

#include "status.h"

#include "map.h"
#include "house.h"
#include "spawn.h"
#include "item.h"
#include "tile.h"
#include "game.h"

#include <string>
#include <cstdint>

enum OTBM_AttrTypes_t
{
	OTBM_ATTR_DESCRIPTION = 1,
	OTBM_ATTR_EXT_FILE = 2,
	OTBM_ATTR_TILE_FLAGS = 3,
	OTBM_ATTR_ACTION_ID = 4,
	OTBM_ATTR_UNIQUE_ID = 5,
	OTBM_ATTR_TEXT = 6,
	OTBM_ATTR_DESC = 7,
	OTBM_ATTR_TELE_DEST = 8,
	OTBM_ATTR_ITEM = 9,
	OTBM_ATTR_DEPOT_ID = 10,
	OTBM_ATTR_EXT_SPAWN_FILE = 11,
	OTBM_ATTR_RUNE_CHARGES = 12,
	OTBM_ATTR_EXT_HOUSE_FILE = 13,
	OTBM_ATTR_HOUSEDOORID = 14,
	OTBM_ATTR_COUNT = 15,
	OTBM_ATTR_DURATION = 16,
	OTBM_ATTR_DECAYING_STATE = 17,
	OTBM_ATTR_WRITTENDATE = 18,
	OTBM_ATTR_WRITTENBY = 19,
	OTBM_ATTR_SLEEPERGUID = 20,
	OTBM_ATTR_SLEEPSTART = 21,
	OTBM_ATTR_CHARGES = 22,
	OTBM_ATTR_CONTAINER_ITEMS = 23,
	OTBM_ATTR_ATTRIBUTE_MAP = 128
};

enum OTBM_NodeTypes_t
{
	OTBM_ROOTV2 = 1,
	OTBM_MAP_DATA = 2,
	OTBM_ITEM_DEF = 3,
	OTBM_TILE_AREA = 4,
	OTBM_TILE = 5,
	OTBM_ITEM = 6,
	OTBM_TILE_SQUARE = 7,
	OTBM_TILE_REF = 8,
	OTBM_SPAWNS = 9,
	OTBM_SPAWN_AREA = 10,
	OTBM_MONSTER = 11,
	OTBM_TOWNS = 12,
	OTBM_TOWN = 13,
	OTBM_HOUSETILE = 14,
	OTBM_WAYPOINTS = 15,
	OTBM_WAYPOINT = 16
};

#pragma pack(1)
struct OTBM_root_header
{
	uint32_t version;
	uint16_t width, height;
	uint32_t majorVersionItems, minorVersionItems;
};

struct OTBM_Destination_coords
{
	uint16_t _x, _y;
	uint8_t _z;
};

struct OTBM_Tile_coords
{
	uint8_t _x, _y;
};

struct OTBM_HouseTile_coords
{
	uint8_t _x, _y;
	uint32_t _houseid;
};
#pragma pack()

enum class LogLevel
{
	Info,
	Warning,
	Error
};

class IOMap
{
	public:
		IOMap() = default;
		virtual ~IOMap() = default;

		static Tile* createTile(Item*& ground, Item* item, uint16_t px, uint16_t py, uint16_t pz);
		static void placeItemOnTileOrGround(Item* item, Tile*& tile, Item*& ground, House* house, uint16_t px, uint16_t py, uint16_t pz);
		static uint32_t mapTileFlags(uint32_t srcFlags, House* house, uint16_t px, uint16_t py, uint16_t pz);

		static std::string getBaseFolder(const std::string& path);

		bool loadMap(Map* map, const std::string& identifier);
		bool loadSpawns(Map* map);
		bool loadHouses(Map* map);

		const std::string& getLastErrorString() const { return errorString; }
		void setLastErrorString(const std::string& _errorString) { errorString = _errorString; }

		static void logMessage(LogLevel level, uint16_t x, uint16_t y, uint16_t z, const std::string& msg);

		bool parseMapDataAttributes(FileLoader& f, NODE nodeMap, Map& map, const std::string& identifier);
		bool parseTileArea(FileLoader& f, NODE nodeMapData, Map& map, uint32_t headerVersion);
		bool parseTowns(FileLoader& f, NODE nodeMapData, Map& map);
		bool parseWaypoints(FileLoader& f, NODE nodeMapData, Map& map, uint32_t headerVersion);

	protected:
		std::string errorString;
};

#endif // OTX_IOMAP_H
