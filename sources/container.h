/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Container system: hierarchical item storage, capacity management,
 * weight propagation and nested container iteration.
 */

#ifndef OTX_CONTAINER_H
#define OTX_CONTAINER_H

#include "otsystem.h"

#include <queue>
#include <unordered_map>

#include "cylinder.h"
#include "item.h"

class Depot;
class Container;
class Player;

class ContainerIterator
{
	public:
		ContainerIterator();
		ContainerIterator(const ContainerIterator& rhs);
		virtual ~ContainerIterator() {}

		ContainerIterator& operator=(const ContainerIterator& rhs);
		bool operator==(const ContainerIterator& rhs);
		bool operator!=(const ContainerIterator& rhs);

		ContainerIterator& operator++();
		ContainerIterator operator++(int32_t);

		Item* operator*();
		Item* operator->();

	protected:
		explicit ContainerIterator(Container* _base);

		Container* base;
		std::queue<Container*> over;
		ItemList::iterator current;

		friend class Container;
};

class Container : public Item, public Cylinder
{
	public:
		explicit Container(uint16_t type);
		virtual ~Container();
		virtual Item* clone() const override;

		virtual Container* getContainer() override { return this; }
		virtual const Container* getContainer() const override { return this; }

		virtual Depot* getDepot() { return nullptr; }
		virtual const Depot* getDepot() const { return nullptr; }

		Attr_ReadValue readAttr(AttrTypes_t attr, PropStream& propStream) override;
		bool unserializeItemNode(FileLoader& f, NODE node, PropStream& propStream);

		std::string getContentDescription() const;
		uint32_t getItemHoldingCount() const;
		virtual double getWeight() const override;

		uint32_t capacity() const { return maxSize ? maxSize : std::min(255, static_cast<int32_t>(itemlist.size()) + 1); }
		uint32_t configuredCapacity() const { return maxSize; }
		void setCapacity(uint32_t capacity) { maxSize = capacity; }

		uint32_t size() const { return static_cast<uint32_t>(itemlist.size()); }
		bool full() const
		{
			if (maxSize)
			{
				return itemlist.size() >= maxSize;
			}

			return true;
		}
		bool empty() const { return itemlist.empty(); }

		void addItem(Item* item);
		Item* getItem(uint32_t index);
		bool isHoldingItem(const Item* item) const;
		bool isItemNotificationRecipient(const Player* player, bool adding) const;

		ContainerIterator begin();
		ContainerIterator end();

		ContainerIterator begin() const;
		ContainerIterator end() const;

		const ItemList& getItemList() const { return itemlist; }

		ItemList::const_iterator getItems() const { return itemlist.begin(); }
		ItemList::const_iterator getEnd() const { return itemlist.end(); }

		ItemList::const_reverse_iterator getReversedItems() const { return itemlist.rbegin(); }
		ItemList::const_reverse_iterator getReversedEnd() const { return itemlist.rend(); }

		virtual Cylinder* getParent() override { return Thing::getParent(); }
		virtual const Cylinder* getParent() const override { return Thing::getParent(); }
		virtual bool isRemoved() const override { return Thing::isRemoved(); }
		virtual Position getPosition() const override { return Thing::getPosition(); }
		virtual Tile* getTile() override { return Thing::getTile(); }
		virtual const Tile* getTile() const override { return Thing::getTile(); }
		virtual Item* getItem() override { return this; }
		virtual const Item* getItem() const override { return this; }
		virtual Creature* getCreature() override { return nullptr; }
		virtual const Creature* getCreature() const override { return nullptr; }

		virtual ReturnValue __queryAdd(int32_t index, const Thing* thing, uint32_t count, uint32_t flags,
			Creature* actor = nullptr) const override;
		virtual ReturnValue __queryMaxCount(int32_t index, const Thing* thing, uint32_t count, uint32_t& maxQueryCount,
			uint32_t flags) const override;
		virtual ReturnValue __queryRemove(const Thing* thing, uint32_t count, uint32_t flags, Creature* actor = nullptr) const override;
		virtual Cylinder* __queryDestination(int32_t& index, const Thing* thing, Item** destItem, uint32_t& flags) override;

		virtual void __addThing(Creature* actor, Thing* thing) override;
		virtual void __addThing(Creature* actor, int32_t index, Thing* thing) override;

		virtual void __updateThing(Thing* thing, uint16_t itemId, uint32_t count) override;
		virtual void __updateStackCount(Thing* thing, uint32_t count) override;
		virtual void __replaceThing(uint32_t index, Thing* thing) override;

		virtual void __removeThing(Thing* thing, uint32_t count) override;

		virtual int32_t __getIndexOfThing(const Thing* thing) const override;
		virtual Thing* __getThing(uint32_t index) const override;

		virtual int32_t __getFirstIndex() const override;
		virtual int32_t __getLastIndex() const override;

		virtual uint32_t __getItemTypeCount(uint16_t itemId, int32_t subType = -1) const override;
		virtual std::map<uint32_t, uint32_t>& __getAllItemTypeCount(std::map<uint32_t, uint32_t>& countMap) const override;

		virtual void postAddNotification(Creature* actor, Thing* thing, const Cylinder* oldParent, int32_t index,
			CylinderLink_t link = LINK_OWNER) override;
		virtual void postRemoveNotification(Creature* actor, Thing* thing, const Cylinder* newParent, int32_t index, bool isCompleteRemoval,
			CylinderLink_t link = LINK_OWNER) override;

		virtual void __internalAddThing(Thing* thing) override;
		virtual void __internalAddThing(uint32_t index, Thing* thing) override;
		virtual void __startDecaying() override;

		int32_t getThingIndex(const Thing* thing) const;
		void rebuildIndexCache();
		void swapItems(uint32_t firstIndex, uint32_t secondIndex);
		void normalizePartialStack(Item* item);
		void transferContentsTo(Container* destination);
		void transferNonDepotContentsTo(Container* destination);

	private:
		void onAddContainerItem(Item* item);
		void onUpdateContainerItem(uint32_t index, Item* oldItem, const ItemType& oldType, Item* newItem, const ItemType& newType);
		void onRemoveContainerItem(uint32_t index, Item* item);

		Container* getParentContainer();
		void updateItemWeight(double diff);
		std::ostringstream& getContentDescription(std::ostringstream& s) const;

	protected:
		uint32_t maxSize, serializationCount;
		double totalWeight;

		ItemList itemlist;

		std::unordered_map<const Thing*, int32_t> indexCache;

		friend class ContainerIterator;
		friend class IOMapSerialize;
};

#endif // OTX_CONTAINER_H
