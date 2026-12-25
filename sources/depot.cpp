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

#include "otpch.h"
#include "depot.h"
#include "tools.h"

Depot::Depot(uint16_t type) : Container(type), depotLimit(1000) {}

Attr_ReadValue Depot::readAttr(AttrTypes_t attr, PropStream& propStream)
{
	if (attr != ATTR_DEPOT_ID)
	{
		return Item::readAttr(attr, propStream);
	}

	uint16_t depotId;
	if (!propStream.getShort(depotId))
	{
		return ATTR_READ_ERROR;
	}

	setAttribute("depotid", static_cast<int32_t>(depotId));
	return ATTR_READ_CONTINUE;
}

ReturnValue Depot::__queryAdd(int32_t index, const Thing* thing, uint32_t itemCount, uint32_t flags, Creature*) const
{
	if ((flags & FLAG_CHILDISOWNER) == FLAG_CHILDISOWNER)
	{
		return RET_NOERROR;
	}

	const Item* item = thing->getItem();
	if (!item)
	{
		return RET_NOTPOSSIBLE;
	}

	if (inbox && (flags & FLAG_MAIL) == 0)
	{
		return RET_NOTPOSSIBLE;
	}

	if ((flags & FLAG_NOLIMIT) == FLAG_NOLIMIT)
	{
		return Container::__queryAdd(index, thing, itemCount, flags, nullptr);
	}

	uint64_t addCount = 0;
	if (item->isStackable() && item->getItemCount() != itemCount)
	{
		addCount = 1;
	}

	if (item->getTopParent() != this)
	{
		if (const Container* container = item->getContainer())
		{
			addCount = static_cast<uint64_t>(container->getItemHoldingCount()) + 1;
		}
		else
		{
			addCount = 1;
		}
	}

	uint64_t holding = getItemHoldingCount();
	if (holding + addCount > static_cast<uint64_t>(depotLimit))
	{
		return RET_DEPOTISFULL;
	}

	return Container::__queryAdd(index, thing, itemCount, flags, nullptr);
}

ReturnValue Depot::__queryMaxCount(int32_t index, const Thing* thing, uint32_t itemCount, uint32_t& maxQueryCount, uint32_t flags) const
{
	ReturnValue ret = Container::__queryMaxCount(index, thing, itemCount, maxQueryCount, flags);
	if (ret != RET_NOERROR)
	{
		return ret;
	}

	if ((flags & FLAG_NOLIMIT) == FLAG_NOLIMIT)
	{
		return RET_NOERROR;
	}

	const Item* item = thing ? thing->getItem() : nullptr;
	if (!item)
	{
		maxQueryCount = 0;
		return RET_NOTPOSSIBLE;
	}

	uint64_t holding = getItemHoldingCount();
	uint64_t freeSlots = depotLimit > holding ? (depotLimit - holding) : 0;

	uint64_t stackFree = 0;
	if (item->isStackable())
	{
		if (index == INDEX_WHEREEVER && !hasBitSet(FLAG_IGNOREAUTOSTACK, flags))
		{
			uint32_t slotIndex = 0;
			for (const Item* it : itemlist)
			{
				if (it != item && it->canStackWith(*item) && it->getItemCount() < 100)
				{
					uint32_t rem = 100 - it->getItemCount();
					if (Container::__queryAdd(slotIndex, item, rem, flags, nullptr) == RET_NOERROR)
					{
						stackFree += rem;
					}
				}

				++slotIndex;
			}
		}
		else if (index != INDEX_WHEREEVER)
		{
			const Thing* destThing = __getThing(index);
			const Item* destItem = destThing ? destThing->getItem() : nullptr;
			if (destItem && destItem != item && destItem->canStackWith(*item) && destItem->getItemCount() < 100)
			{
				uint32_t rem = 100 - destItem->getItemCount();
				if (Container::__queryAdd(index, item, rem, flags, nullptr) == RET_NOERROR)
				{
					stackFree = rem;
				}
			}
		}
	}

	uint64_t cap = item->isStackable() ? (freeSlots * 100ull + stackFree) : freeSlots;

	if (maxQueryCount > cap)
	{
		maxQueryCount = static_cast<uint32_t>(std::min<uint64_t>(cap, UINT32_MAX));
		if (maxQueryCount == 0)
		{
			return RET_CONTAINERNOTENOUGHROOM;
		}
	}

	return RET_NOERROR;
}

void Depot::postAddNotification(Creature* actor, Thing* thing, const Cylinder* oldParent, int32_t index, CylinderLink_t)
{
	if (Cylinder* parentCylinder = getParent())
	{
		parentCylinder->postAddNotification(actor, thing, oldParent, index, LINK_PARENT);
	}
}

void Depot::postRemoveNotification(
	Creature* actor, Thing* thing, const Cylinder* newParent, int32_t index, bool isCompleteRemoval, CylinderLink_t)
{
	if (Cylinder* parentCylinder = getParent())
	{
		parentCylinder->postRemoveNotification(actor, thing, newParent, index, isCompleteRemoval, LINK_PARENT);
	}
}
