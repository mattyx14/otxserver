/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * TrashHolder: Special cylinder that destroys items or applies effects
 * when items or creatures interact with swimming pools or trash tiles.
 */

#ifndef OTX_TRASHHOLDER_H
#define OTX_TRASHHOLDER_H

#include "tile.h"
#include "const.h"

class TrashHolder : public Item, public Cylinder
{
	public:
		explicit TrashHolder(uint16_t type, MagicEffect_t _effect = MAGIC_EFFECT_NONE) : Item(type), effect(_effect) {}

		~TrashHolder() override = default;

		TrashHolder* getTrashHolder() override { return this; }
		const TrashHolder* getTrashHolder() const override { return this; }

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

		ReturnValue __queryAdd(int32_t, const Thing*, uint32_t, uint32_t, Creature* = nullptr) const override { return RET_NOERROR; }

		ReturnValue __queryMaxCount(int32_t, const Thing*, uint32_t, uint32_t&, uint32_t) const override { return RET_NOERROR; }

		ReturnValue __queryRemove(const Thing*, uint32_t, uint32_t, Creature* = nullptr) const override { return RET_NOTPOSSIBLE; }

		Cylinder* __queryDestination(int32_t&, const Thing*, Item**, uint32_t&) override { return this; }

		void __addThing(Creature* actor, Thing* thing) override { __addThing(actor, 0, thing); }

		void __addThing(Creature* actor, int32_t index, Thing* thing) override;

		void __updateThing(Thing*, uint16_t, uint32_t) override {}
		void __updateStackCount(Thing*, uint32_t) override {}
		void __replaceThing(uint32_t, Thing*) override {}
		void __removeThing(Thing*, uint32_t) override {}

		void postAddNotification(Creature* actor, Thing* thing, const Cylinder* oldParent, int32_t index, CylinderLink_t) override
		{
			if (getParent())
				getParent()->postAddNotification(actor, thing, oldParent, index, LINK_PARENT);
		}

		void postRemoveNotification(Creature* actor, Thing* thing, const Cylinder* newParent, int32_t index, bool isCompleteRemoval,
			CylinderLink_t) override
		{
			if (getParent())
			{
				getParent()->postRemoveNotification(actor, thing, newParent, index, isCompleteRemoval, LINK_PARENT);
			}
		}

		MagicEffect_t getEffect() const { return effect; }

	private:
		MagicEffect_t effect;
};

#endif // OTX_TRASHHOLDER_H
