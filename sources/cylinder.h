/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Cylinder system: abstract base for containers, tiles, 
 * and virtual holders. Defines the interface for adding, 
 * removing, querying, and notifying about things inside 
 * a positional context in the game world.
 */

#ifndef OTX_CYLINDER_H
#define OTX_CYLINDER_H

#include "otsystem.h"

#define INDEX_WHEREEVER -1

class Item;
class Creature;
class Tile;
class Thing;
class Position;

enum CylinderFlags_t
{
	FLAG_NOLIMIT = 1,
	FLAG_IGNOREBLOCKITEM = 2,
	FLAG_IGNOREBLOCKCREATURE = 4,
	FLAG_CHILDISOWNER = 8,
	FLAG_PATHFINDING = 16,
	FLAG_IGNOREFIELDDAMAGE = 32,
	FLAG_IGNORENOTMOVABLE = 64,
	FLAG_IGNOREAUTOSTACK = 128,
	FLAG_MAIL = 256
};

enum CylinderLink_t
{
	LINK_OWNER,
	LINK_PARENT,
	LINK_TOPPARENT,
	LINK_NEAR
};

class Cylinder
{
	public:
		virtual ~Cylinder() = default;

		virtual Cylinder* getParent() = 0;
		virtual const Cylinder* getParent() const = 0;
		virtual bool isRemoved() const = 0;
		virtual Position getPosition() const = 0;
		virtual Tile* getTile() = 0;
		virtual const Tile* getTile() const = 0;
		virtual Item* getItem() = 0;
		virtual const Item* getItem() const = 0;
		virtual Creature* getCreature() = 0;
		virtual const Creature* getCreature() const = 0;

		virtual ReturnValue __queryAdd(int32_t index, const Thing* thing, uint32_t count, uint32_t flags,
			Creature* actor = nullptr) const = 0;

		virtual ReturnValue __queryMaxCount(int32_t index, const Thing* thing, uint32_t count, uint32_t& maxQueryCount,
			uint32_t flags) const = 0;

		virtual ReturnValue __queryRemove(const Thing* thing, uint32_t count, uint32_t flags, Creature* actor = nullptr) const = 0;

		virtual Cylinder* __queryDestination(int32_t& index, const Thing* thing, Item** destItem, uint32_t& flags) = 0;

		virtual void __addThing(Creature* actor, Thing* thing) = 0;
		virtual void __addThing(Creature* actor, int32_t index, Thing* thing) = 0;
		virtual void __updateThing(Thing* thing, uint16_t itemId, uint32_t count) = 0;
		virtual void __updateStackCount(Thing* thing, uint32_t count) = 0;
		virtual void __replaceThing(uint32_t index, Thing* thing) = 0;
		virtual void __removeThing(Thing* thing, uint32_t count) = 0;

		virtual void postAddNotification(Creature* actor, Thing* thing, const Cylinder* oldParent, int32_t index,
			CylinderLink_t link = LINK_OWNER) = 0;

		virtual void postRemoveNotification(Creature* actor, Thing* thing, const Cylinder* newParent, int32_t index, bool isCompleteRemoval,
			CylinderLink_t link = LINK_OWNER) = 0;

		virtual int32_t __getIndexOfThing(const Thing*) const { return -1; }
		virtual int32_t __getFirstIndex() const { return -1; }
		virtual int32_t __getLastIndex() const { return -1; }
		virtual Thing* __getThing(uint32_t) const { return nullptr; }
		virtual uint32_t __getItemTypeCount(uint16_t, int32_t = -1) const { return 0; }

		virtual std::map<uint32_t, uint32_t>& __getAllItemTypeCount(std::map<uint32_t, uint32_t>& countMap) const { return countMap; }

		virtual void __internalAddThing(Thing*) {}
		virtual void __internalAddThing(uint32_t, Thing*) {}
		virtual void __startDecaying() {}
};

class VirtualCylinder : public Cylinder
{
	public:
		static VirtualCylinder* virtualCylinder;
		~VirtualCylinder() override = default;

		Cylinder* getParent() override { return nullptr; }
		const Cylinder* getParent() const override { return nullptr; }
		bool isRemoved() const override { return false; }
		Position getPosition() const override { return Position(); }
		Tile* getTile() override { return nullptr; }
		const Tile* getTile() const override { return nullptr; }
		Item* getItem() override { return nullptr; }
		const Item* getItem() const override { return nullptr; }
		Creature* getCreature() override { return nullptr; }
		const Creature* getCreature() const override { return nullptr; }

		ReturnValue __queryAdd(int32_t, const Thing*, uint32_t, uint32_t, Creature* = nullptr) const override { return RET_NOTPOSSIBLE; }

		ReturnValue __queryMaxCount(int32_t, const Thing*, uint32_t, uint32_t&, uint32_t) const override { return RET_NOTPOSSIBLE; }

		ReturnValue __queryRemove(const Thing* thing, uint32_t, uint32_t, Creature* = nullptr) const override
		{
			return (thing->getParent() == this ? RET_NOERROR : RET_NOTPOSSIBLE);
		}

		Cylinder* __queryDestination(int32_t&, const Thing*, Item**, uint32_t&) override { return nullptr; }

		void __addThing(Creature*, Thing*) override {}
		void __addThing(Creature*, int32_t, Thing*) override {}
		void __updateThing(Thing*, uint16_t, uint32_t) override {}
		void __updateStackCount(Thing*, uint32_t) override {}
		void __replaceThing(uint32_t, Thing*) override {}
		void __removeThing(Thing*, uint32_t) override {}

		void postAddNotification(Creature*, Thing*, const Cylinder*, int32_t, CylinderLink_t) override {}

		void postRemoveNotification(Creature*, Thing*, const Cylinder*, int32_t, bool, CylinderLink_t) override {}
};

#endif // OTX_CYLINDER_H
