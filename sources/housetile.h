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

#ifndef OTX_HOUSETILE_H
#define OTX_HOUSETILE_H

#include "tile.h"
#include "beds.h"

class House;
class HouseTile : public DynamicTile
{
	public:
		HouseTile(int32_t x, int32_t y, int32_t z, House* _house);
		~HouseTile() override = default;

		HouseTile* getHouseTile() override { return this; }
		const HouseTile* getHouseTile() const override { return this; }

		House* getHouse() override { return house; }
		const House* getHouse() const override { return house; }

		ReturnValue queryItemAccess(Creature* actor) const;
		ReturnValue __queryAdd(int32_t index, const Thing* thing, uint32_t count, uint32_t flags, Creature* actor = nullptr) const override;
		Cylinder* __queryDestination(int32_t& index, const Thing* thing, Item** destItem, uint32_t& flags) override;
		ReturnValue __queryRemove(const Thing* thing, uint32_t count, uint32_t flags, Creature* actor = nullptr) const override;

		void __addThing(Creature* actor, int32_t index, Thing* thing) override;
		void __internalAddThing(uint32_t index, Thing* thing) override;

	private:
		void updateHouse(Item* item);
		House* house;
};

#endif // OTX_HOUSETILE_H
