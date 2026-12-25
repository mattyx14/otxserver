/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Teleport: Defines teleport items, destination storage, serialization,
 * cylinder behavior, and movement handling for creatures and items.
 */

#ifndef OTX_TELEPORT_H
#define OTX_TELEPORT_H

#include "tile.h"
#include "item.h"
#include "cylinder.h"
#include "position.h"
#include "thing.h"
#include "creature.h"

class Teleport : public Item, public Cylinder
{
	public:
		explicit Teleport(uint16_t type) : Item(type) {}
		virtual ~Teleport() {}

		virtual Teleport* getTeleport() { return this; }
		virtual const Teleport* getTeleport() const { return this; }

		// Serialization
		virtual Attr_ReadValue readAttr(AttrTypes_t attr, PropStream& propStream) override;
		virtual bool serializeAttr(PropWriteStream& propWriteStream) const override;

		void setDestination(const Position& pos) { destination = pos; }
		Position getDestination() const { return destination; }

		// Cylinder implementations
		virtual Cylinder* getParent() override { return Item::getParent(); }
		virtual const Cylinder* getParent() const override { return Item::getParent(); }
		virtual bool isRemoved() const override { return Item::isRemoved(); }
		virtual Position getPosition() const override { return Item::getPosition(); }
		virtual Tile* getTile() override { return Item::getTile(); }
		virtual const Tile* getTile() const override { return Item::getTile(); }
		virtual Item* getItem() override { return this; }
		virtual const Item* getItem() const override { return this; }
		virtual Creature* getCreature() override { return nullptr; }
		virtual const Creature* getCreature() const override { return nullptr; }

		virtual ReturnValue __queryAdd(int32_t, const Thing*, uint32_t, uint32_t, Creature* = nullptr) const override
		{
			return RET_NOTPOSSIBLE;
		}

		virtual ReturnValue __queryMaxCount(int32_t, const Thing*, uint32_t, uint32_t& maxQueryCount, uint32_t) const override
		{
			maxQueryCount = 0;
			return RET_NOTPOSSIBLE;
		}

		virtual ReturnValue __queryRemove(const Thing*, uint32_t, uint32_t, Creature* = nullptr) const override { return RET_NOERROR; }

		virtual Cylinder* __queryDestination(int32_t&, const Thing*, Item**, uint32_t&) override { return this; }

		virtual void __addThing(Creature* actor, Thing* thing) override { __addThing(actor, 0, thing); }
		virtual void __addThing(Creature* actor, int32_t index, Thing* thing) override;

		virtual void __updateThing(Thing*, uint16_t, uint32_t) override {}
		virtual void __updateStackCount(Thing*, uint32_t) override {}
		virtual void __replaceThing(uint32_t, Thing*) override {}

		virtual void __removeThing(Thing*, uint32_t) override {}

		virtual void postAddNotification(Creature* actor, Thing* thing, const Cylinder* oldParent, int32_t index, CylinderLink_t) override
		{
			if (getParent())
				getParent()->postAddNotification(actor, thing, oldParent, index, LINK_PARENT);
		}

		virtual void postRemoveNotification(Creature* actor, Thing* thing, const Cylinder* newParent, int32_t index, bool isCompleteRemoval,
			CylinderLink_t) override
		{
			if (getParent())
				getParent()->postRemoveNotification(actor, thing, newParent, index, isCompleteRemoval, LINK_PARENT);
		}

	private:
		Position destination;
};
#endif // OTX_TELEPORT_H
