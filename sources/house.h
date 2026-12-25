/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * House system: manages ownership, rent, access lists, and item persistence
 */

#ifndef OTX_HOUSE_H
#define OTX_HOUSE_H

#include "otsystem.h"
#include <regex>

#include <unordered_set>
#include <list>
#include <map>
#include <memory>
#include <cmath>
#include <string>
#include <vector>

#include "position.h"
#include "housetile.h"
#include "player.h"
#include "item.h"
#include "const.h"
#include "tools.h"

class House;
class BedItem;
class Door;

enum AccessList_t
{
	GUEST_LIST = 0x100,
	SUBOWNER_LIST = 0x101
};

enum HouseSaleResult
{
	HOUSE_SALE_SUCCESS = 0,
	HOUSE_SALE_CONFLICT = 1,
	HOUSE_SALE_INVALID = 2,
	HOUSE_SALE_INSUFFICIENT = 3,
	HOUSE_SALE_DATABASE_ERROR = 4,
	HOUSE_SALE_UNCERTAIN = 5
};

enum AccessHouseLevel_t
{
	HOUSE_NO_INVITED = 0,
	HOUSE_GUEST = 1,
	HOUSE_SUBOWNER = 2,
	HOUSE_OWNER = 3
};

enum RentPeriod_t
{
	RENTPERIOD_DAILY,
	RENTPERIOD_WEEKLY,
	RENTPERIOD_MONTHLY,
	RENTPERIOD_YEARLY,
	RENTPERIOD_NEVER
};

enum HousePurchaseResult
{
	HOUSE_PURCHASE_RESERVED = 0,
	HOUSE_PURCHASE_INSUFFICIENT_FUNDS = 1,
	HOUSE_PURCHASE_FAILED = 2,
	HOUSE_PURCHASE_CONFLICT = 3,
	HOUSE_PURCHASE_UNCERTAIN = 4
};

enum HousePurchaseRefundResult
{
	HOUSE_PURCHASE_REFUNDED,
	HOUSE_PURCHASE_REFUND_FAILED,
	HOUSE_PURCHASE_REFUND_UNCERTAIN,
	HOUSE_PURCHASE_REFUND_NOT_OWNER
};

enum HousePurchaseApplyResult
{
	HOUSE_PURCHASE_APPLIED,
	HOUSE_PURCHASE_APPLY_CONFLICT,
	HOUSE_PURCHASE_APPLY_FAILED,
	HOUSE_PURCHASE_APPLY_UNCERTAIN
};

enum HousePurchaseBatchResult
{
	HOUSE_PURCHASE_BATCH_COMPLETE,
	HOUSE_PURCHASE_BATCH_FAILED,
	HOUSE_PURCHASE_BATCH_UNCERTAIN
};

using HouseTileList = std::list<HouseTile*>;
using HouseDoorList = std::list<Door*>;
using HouseBedList = std::list<BedItem*>;
using HouseMap = std::map<uint32_t, House*>;

struct HouseSaleItemPlan
{
	ItemList deliveries;
	ItemList removals;
	ItemList blocked;
};

struct HouseSaleDeliveryPlan
{
	HouseSaleItemPlan items;
	std::vector<ItemList> backpacks;
};

struct HouseDeliveryItemDeleter
{
	void operator()(Item* item) const
	{
		if (item)
			item->unRef();
	}
};

using HouseDeliveryBags = std::vector<std::unique_ptr<Container, HouseDeliveryItemDeleter>>;

class AccessList
{
	public:
		AccessList() = default;
		virtual ~AccessList() = default;

		bool parseList(const std::string& _list);
		bool addPlayer(const std::string& name);
		bool addGuild(const std::string& guildName, const std::string& rankName);
		bool addExpression(const std::string& expression);

		bool isInList(const Player* player);

		void getList(std::string& _list) const;

	private:
		using PlayerList = std::unordered_set<uint32_t>;
		using GuildList = std::list<std::pair<uint32_t, int32_t>>;
		using ExpressionList = std::list<std::string>;
		using RegexList = std::list<std::pair<std::regex, bool>>;

		std::string list;
		PlayerList playerList;
		GuildList guildList;
		ExpressionList expressionList;
		RegexList regexList;
};

class Door : public Item
{
	public:
		explicit Door(uint16_t type) : Item(type), doorId(0), house(nullptr), accessList(new AccessList()) {}
		virtual ~Door();

		virtual Door* getDoor() { return this; }
		virtual const Door* getDoor() const { return this; }

		virtual Attr_ReadValue readAttr(AttrTypes_t attr, PropStream& propStream) override;

		void setDoorId(uint8_t _doorId) { doorId = _doorId; }
		uint8_t getDoorId() const { return doorId; }

		House* getHouse() { return house; }
		void setHouse(House* _house);

		void setAccessList(const std::string& textList);
		bool getAccessList(std::string& list) const;
		void updateAccessListInDB(uint32_t listId);

		bool canUse(const Player* player);

		virtual void onRemoved() override;
		virtual void copyAttributes(Item* item) override;

	private:
		uint8_t doorId;
		House* house;
		AccessList* accessList;
};

class TransferItem : public Item
{
	public:
		static TransferItem* createTransferItem(House* house);

		explicit TransferItem(House* _house) : Item(0), house(_house) {}
		virtual ~TransferItem() = default;

		virtual bool onTradeEvent(TradeEvents_t event, Player* owner, Player* seller) override;
		virtual bool canTransform() const override { return false; }

		House* getHouse() { return house; }

	protected:
		House* house;
};

class House
{
	public:
		virtual ~House() = default;

		enum syncflags_t
		{
			HOUSE_SYNC_NONE = 0,
			HOUSE_SYNC_NAME = 1 << 0,
			HOUSE_SYNC_TOWN = 1 << 1,
			HOUSE_SYNC_SIZE = 1 << 2,
			HOUSE_SYNC_GUILD = 1 << 3,
			HOUSE_SYNC_PRICE = 1 << 4,
			HOUSE_SYNC_RENT = 1 << 5,
			HOUSE_SYNC_UPDATE = 1 << 6
		};

		explicit House(uint32_t houseId);
		uint32_t getId() const { return id; }

		void setEntry(const Position& pos) { entry = pos; }
		Position getEntry() const { return entry; }

		void setName(const std::string& houseName) { name = houseName; }
		std::string getName() const { return name; }

		void setOwner(uint32_t guid);
		bool setOwnerEx(uint32_t guid, bool transfer);
		uint32_t getOwner() const { return owner; }
		uint32_t getOwnerAccountId() const { return ownerAccountId; }

		void setPaidUntil(time_t paid) { paidUntil = paid; }
		time_t getPaidUntil() const { return paidUntil; }

		void setRent(uint32_t _rent) { rent = _rent; }
		uint32_t getRent() const { return rent; }

		void setPrice(uint32_t _price) { price = _price; }
		uint32_t getPrice() const { return price; }

		void setProtected(bool result) { isprotected = result; }
		bool isProtected() const { return isprotected; }

		void setLastWarning(time_t _lastWarning) { lastWarning = _lastWarning; }
		time_t getLastWarning() const { return lastWarning; }

		void setRentWarnings(uint32_t warnings) { rentWarnings = warnings; }
		uint32_t getRentWarnings() const { return rentWarnings; }

		void setTownId(uint32_t _town) { townId = _town; }
		uint32_t getTownId() const { return townId; }

		void setSize(uint32_t _size) { size = _size; }
		uint32_t getSize() const { return size; }

		void setPendingTransfer(bool transfer) { pendingTransfer = transfer; }
		bool hasPendingTransfer() const { return pendingTransfer; }

		void setGuild(bool _guild) { guild = _guild; }
		bool isGuild() const;

		uint32_t getDoorsCount() const { return static_cast<uint32_t>(doorList.size()); }
		uint32_t getBedsCount() const { return static_cast<uint32_t>(std::ceil(static_cast<double>(bedsList.size()) / 2.0)); }
		uint32_t getTilesCount() const { return static_cast<uint32_t>(houseTiles.size()); }

		bool hasSyncFlag(syncflags_t flag) const { return ((syncFlags & static_cast<uint32_t>(flag)) == static_cast<uint32_t>(flag)); }
		void setSyncFlag(syncflags_t flag) { syncFlags |= static_cast<uint32_t>(flag); }
		void resetSyncFlag(syncflags_t flag) { syncFlags &= ~static_cast<uint32_t>(flag); }

		bool canEditAccessList(uint32_t listId, const Player* player);
		bool setAccessList(uint32_t listId, const std::string& textlist, bool teleport = true);
		bool getAccessList(uint32_t listId, std::string& list) const;
		bool updateAccessListInDB(uint32_t listId);

		bool isBidded() const;
		bool isInvited(const Player* player);
		AccessHouseLevel_t getHouseAccessLevel(const Player* player);

		bool kickPlayer(Player* player, Player* target);
		void updateDoorDescription(std::string _name = "", Door* door = nullptr);
		void clean();
		ItemList getTransferItems() const;
		HouseSaleItemPlan getSaleItemPlan() const;
		bool prepareSaleDelivery(HouseSaleDeliveryPlan& plan) const;
		bool stageSaleDelivery(HouseSaleDeliveryPlan& plan, HouseDeliveryBags& bags) const;
		bool prepareSaleRemoval(const HouseSaleItemPlan& plan, ItemList& roots) const;
		bool finishSale(uint32_t newOwner, time_t paid, time_t warning, const ItemList& roots);

		void addDoor(Door* door);
		void removeDoor(Door* door);
		HouseDoorList::iterator getHouseDoorBegin() { return doorList.begin(); }
		HouseDoorList::iterator getHouseDoorEnd() { return doorList.end(); }

		void addBed(BedItem* bed);
		void removeBed(BedItem* bed);
		HouseBedList::iterator getHouseBedsBegin() { return bedsList.begin(); }
		HouseBedList::iterator getHouseBedsEnd() { return bedsList.end(); }

		void addTile(HouseTile* tile);
		HouseTileList::iterator getHouseTileBegin() { return houseTiles.begin(); }
		HouseTileList::iterator getHouseTileEnd() { return houseTiles.end(); }

		HouseDoorList::iterator beginDoors() { return doorList.begin(); }
		HouseDoorList::iterator endDoors() { return doorList.end(); }
		HouseBedList::iterator beginBeds() { return bedsList.begin(); }
		HouseBedList::iterator endBeds() { return bedsList.end(); }
		HouseTileList::iterator beginTiles() { return houseTiles.begin(); }
		HouseTileList::iterator endTiles() { return houseTiles.end(); }

		Door* getDoorByNumber(uint8_t doorId) const;
		Door* getDoorByPosition(const Position& pos);

	private:
		bool transferToDepot();

		void removePlayer(Player* player, bool ignoreRights);
		void removePlayers(bool ignoreInvites);

		bool guild;
		bool pendingTransfer;
		bool isprotected;
		time_t paidUntil;
		time_t lastWarning;
		uint32_t id;
		uint32_t owner;
		uint32_t ownerAccountId;
		uint32_t rentWarnings;
		uint32_t rent;
		uint32_t price;
		uint32_t townId;
		uint32_t size;
		uint32_t syncFlags;
		std::string name;
		Position entry;

		AccessList guestList;
		AccessList subOwnerList;
		HouseTileList houseTiles;
		HouseDoorList doorList;
		HouseBedList bedsList;
};

class Houses
{
	public:
		virtual ~Houses() = default;

		static Houses* getInstance()
		{
			static Houses instance;
			return &instance;
		}

		bool loadFromXml(std::string filename);

		void check();
		bool payHouse(House* house, time_t _time, uint32_t bid);
		bool payRent(Player* player, House* house, uint32_t bid, time_t _time = 0);
		// An uncertain result requires disconnecting the buyer and stopping the world before any further saves.
		HousePurchaseResult reservePurchase(Player* player, uint32_t houseId);
		HousePurchaseRefundResult refundPurchase(uint32_t houseId, uint32_t expectedBuyerId = 0);
		HousePurchaseApplyResult applyPurchase(uint32_t houseId);
		HousePurchaseBatchResult processPurchases();
		HouseSaleResult createSaleOffer(Player* seller, Player* buyer, uint64_t price);
		HouseSaleResult acceptSaleOffer(Player* buyer, const std::string& sellerName);
		HouseSaleResult cancelSaleOffer(Player* seller);
		HouseSaleResult refundSaleOffer(uint32_t houseId, uint32_t expectedSellerId = 0);
		HousePurchaseApplyResult applySale(uint32_t houseId);
		HousePurchaseBatchResult processSales();

		HouseMap::iterator getHouseBegin() { return houseMap.begin(); }
		HouseMap::iterator getHouseEnd() { return houseMap.end(); }

		HouseMap::iterator begin() { return houseMap.begin(); }
		HouseMap::iterator end() { return houseMap.end(); }

		House* getHouse(uint32_t houseId, bool add = false);
		House* getHouseByPlayer(Player* player);

		House* getHouseByPlayerId(uint32_t playerId);
		House* getHouseByGuildId(uint32_t guildId);

		uint32_t getHousesCount(uint32_t accId);
		RentPeriod_t getRentPeriod() const { return rentPeriod; }

	private:
		Houses();

		HouseMap houseMap;
		RentPeriod_t rentPeriod;

		friend class IOMapSerialize;
};

#endif // OTX_HOUSE_H
