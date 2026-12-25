/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Depot system: player-specific storage, 
 * depot limits enforcement, stacking logic, 
 * and integration with container hierarchy.
 */

#ifndef OTX_DEPOT_H
#define OTX_DEPOT_H

#include "container.h"

class Depot : public Container
{
	public:
		explicit Depot(uint16_t type);
		~Depot() override = default;

		Depot* getDepot() override { return this; }
		const Depot* getDepot() const override { return this; }

		Attr_ReadValue readAttr(AttrTypes_t attr, PropStream& propStream) override;

		uint32_t getDepotId() const;

		void setMaxDepotLimit(uint32_t depotCount) { depotLimit = depotCount; }
		uint32_t getMaxDepotLimit() const { return depotLimit; }
		void setInbox(bool value) { inbox = value; }
		bool isInbox() const { return inbox; }

		Cylinder* getParent() override { return Item::getParent(); }
		const Cylinder* getParent() const override { return Item::getParent(); }
		bool isRemoved() const override { return Item::isRemoved(); }
		Position getPosition() const override { return Item::getPosition(); }
		Tile* getTile() override { return Item::getTile(); }
		const Tile* getTile() const override { return Item::getTile(); }
		Item* getItem() override { return this; }
		const Item* getItem() const override { return this; }
		Creature* getCreature() override { return nullptr; }
		const Creature* getCreature() const override { return nullptr; }

		ReturnValue __queryAdd(int32_t index, const Thing* thing, uint32_t count, uint32_t flags, Creature* actor = nullptr) const override;

		ReturnValue __queryMaxCount(int32_t index, const Thing* thing, uint32_t count, uint32_t& maxQueryCount,
			uint32_t flags) const override;

		void postAddNotification(Creature* actor, Thing* thing, const Cylinder* oldParent, int32_t index,
			CylinderLink_t link = LINK_OWNER) override;
		void postRemoveNotification(Creature* actor, Thing* thing, const Cylinder* newParent, int32_t index, bool isCompleteRemoval,
			CylinderLink_t link = LINK_OWNER) override;

		bool canRemove() const override { return false; }

	private:
		uint32_t depotLimit;
		bool inbox = false;
};

inline uint32_t Depot::getDepotId() const
{
	bool ok;
	int32_t v = getIntegerAttribute("depotid", ok);
	if (ok)
	{
		return static_cast<uint32_t>(v);
	}

	return 0;
}

#endif // OTX_DEPOT_H
