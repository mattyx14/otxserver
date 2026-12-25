/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * IOMapSerialize system: database-backed persistence for houses and tiles.
 */

#ifndef OTX_IOMAPSERIALIZE_H
#define OTX_IOMAPSERIALIZE_H

#include "otsystem.h"
#include "database.h"
#include "map.h"
#include <unordered_set>

typedef std::map<int32_t, std::pair<Item*, int32_t>> ItemMap;
typedef std::list<std::pair<Container*, int32_t>> ContainerStackList;

class House;
struct HouseSaleItemPlan;
class IOMapSerialize
{
	public:
		virtual ~IOMapSerialize() {}

		static IOMapSerialize* getInstance()
		{
			static IOMapSerialize instance;
			return &instance;
		}

		bool loadMap(Map* map);
		bool saveMap(Map* map);

		bool updateAuctions();

		bool loadHouses();
		bool updateHouses();
		bool saveHouses();

		bool saveHouse(Database* db, House* house);
		// The caller must own the transaction covering the house and player saves.
		bool saveHouseItems(Database* db, House* house, const HouseSaleItemPlan* salePlan = nullptr);

	protected:
		IOMapSerialize() {}

		bool loadMapRelational(Map* map);
		bool saveMapRelational(Map* map);
		bool saveHouseRelational(Database* db, House* house, uint32_t& tileId, const std::unordered_set<Item*>* excluded = nullptr);

		bool loadItems(DBResult* result, Cylinder* parent, bool depotTransfer);
		bool saveItems(Database* db, uint32_t& tileId, uint32_t houseId, const Tile* tile,
			const std::unordered_set<Item*>* excluded = nullptr);

		bool loadItem(PropStream& propStream, Cylinder* parent, bool depotTransfer);
		bool loadContainer(PropStream& propStream, Container* container);

		bool saveTile(PropWriteStream& stream, const Tile* tile);
		bool saveItem(PropWriteStream& stream, const Item* item);

		void loadItemRow(DBResult* result, Tile* tile, bool depotTransfer);
};

#endif // OTX_IOMAPSERIALIZE_H
