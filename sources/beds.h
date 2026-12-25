/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Beds system: player rest mechanics, house integration, and regeneration logic.
 */

#ifndef OTX_BEDS_H
#define OTX_BEDS_H

#include "item.h"

class House;
class Player;

class BedItem : public Item
{
	public:
		BedItem(uint16_t _type) : Item(_type), house(nullptr) { internalRemoveSleeper(); }
		virtual ~BedItem() {}

		virtual BedItem* getBed() { return this; }
		virtual const BedItem* getBed() const { return this; }

		virtual Attr_ReadValue readAttr(AttrTypes_t attr, PropStream& propStream);
		virtual bool serializeAttr(PropWriteStream& propWriteStream) const;
		void onRemoved() override;

		virtual bool canRemove() const { return house != nullptr; }

		uint32_t getSleeper() const { return sleeper; }
		void setSleeper(uint32_t guid) { sleeper = guid; }

		House* getHouse() const { return house; }
		void setHouse(House* h) { house = h; }

		bool canUse(Player* player);

		void sleep(Player* player);
		void wakeUp();

		BedItem* getNextBedItem();

	protected:
		void updateAppearance(const Player* player);
		void regeneratePlayer(Player* player) const;
		void internalSetSleeper(const Player* player);
		void internalRemoveSleeper();

		uint32_t sleeper;
		House* house;
};

class Beds
{
	public:
		virtual ~Beds() {}
		static Beds* getInstance()
		{
			static Beds instance;
			return &instance;
		}

		BedItem* getBedBySleeper(uint32_t guid);

		void setBedSleeper(BedItem* bed, uint32_t guid)
		{
			if (guid == 0 || bed == nullptr)
				BedSleepersMap.erase(guid);
			else
				BedSleepersMap[guid] = bed;
		}

	protected:
		Beds() { BedSleepersMap.clear(); }
		std::map<uint32_t, BedItem*> BedSleepersMap;
};

#endif // OTX_BEDS_H
