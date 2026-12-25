/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * IOLoginData system: database-backed account and character management.
 * Provides queries and operations for accounts, players, and login validation.
 * Supports creation, loading, updating, and removal of account/character data,
 * ensuring persistence, security, and consistency across the server.
 */

#ifndef OTX_IOLOGINDATA_H
#define OTX_IOLOGINDATA_H

#include "otsystem.h"
#include "database.h"
#include "creature.h"
#include "player.h"
#include "account.h"
#include "group.h"

#ifndef __OTPCH__
#include <map>
#include <list>
#include <string>
#include <vector>
#include <utility>
#include <ctime>
#endif

enum DeleteCharacter_t
{
	DELETE_INTERNAL,
	DELETE_LEADER,
	DELETE_HOUSE,
	DELETE_ONLINE,
	DELETE_SUCCESS
};

typedef std::pair<int32_t, Item*> itemBlock;
typedef std::list<itemBlock> ItemBlockList;

class IOLoginData
{
	public:
		virtual ~IOLoginData() {}

		static IOLoginData* getInstance()
		{
			static IOLoginData instance;
			return &instance;
		}

		// Accounts
		Account loadAccount(uint32_t accountId, bool preLoad = false);
		bool loadAccount(Account& account, const std::string& name);
		bool saveAccount(const Account& account);

		bool getAccountId(const std::string& name, uint32_t& number);
		bool getAccountName(uint32_t number, std::string& name);

		bool hasFlag(uint32_t accountId, PlayerFlags value);
		bool hasCustomFlag(uint32_t accountId, PlayerCustomFlags value);
		bool hasFlag(PlayerFlags value, const std::string& accName);
		bool hasCustomFlag(PlayerCustomFlags value, const std::string& accName);

		bool accountIdExists(uint32_t accountId);
		bool accountNameExists(const std::string& name);

		bool getPassword(uint32_t accountId, std::string& password, std::string& salt, std::string name = "");
		bool setPassword(uint32_t accountId, const std::string& newPassword);
		bool validRecoveryKey(uint32_t accountId, const std::string& recoveryKey);
		bool setRecoveryKey(uint32_t accountId, const std::string& newRecoveryKey);

		uint64_t createAccount(const std::string& name, const std::string& password);
		void removePremium(Account& account);

		const Group* getPlayerGroupByAccount(uint32_t accountId);

		// Players
		bool deletePlayer(Player* player);
		bool setName(Player* player, const std::string& newName);

		bool loadPlayer(Player* player, const std::string& name, bool preLoad = false, bool requireCompleteDepot = false);
		bool savePlayer(Player* player, bool preSave = true, bool shallow = false);
		// The caller owns the database transaction and must commit or roll it back.
		bool savePlayerInTransaction(Player* player, bool shallow = false);
		bool saveOnlinePlayerInTransaction(Player* player);
		bool savePlayerItems(Player* player);
		// The caller owns the transaction, loads the offline player with requireCompleteDepot
		// within that transaction, and discards the player after commit.
		bool saveHouseDeliveryDepotInTransaction(Player* player, const ItemList& deliveries);

		bool playerStatement(Player* _player, uint16_t channelId, const std::string& text, uint32_t& statementId);
		bool playerDeath(Player* _player, const DeathList& dl);
		bool playerMail(Creature* actor, const std::string& name, Item* item);

		bool hasFlag(const std::string& name, PlayerFlags value);
		bool hasCustomFlag(const std::string& name, PlayerCustomFlags value);
		bool hasFlag(PlayerFlags value, uint32_t guid);
		bool hasCustomFlag(PlayerCustomFlags value, uint32_t guid);

		bool isPremium(uint32_t guid);

		bool playerExists(uint32_t guid, bool multiworld = false, bool checkCache = true);
		bool playerExists(std::string& name, bool multiworld = false, bool checkCache = true);
		bool getNameByGuid(uint32_t guid, std::string& name, bool multiworld = false);
		bool getGuidByName(uint32_t& guid, std::string& name, bool multiworld = false);
		bool getGuidByNameEx(uint32_t& guid, bool& specialVip, std::string& name);

		bool changeName(uint32_t guid, const std::string& newName, const std::string& oldName);
		bool createCharacter(uint32_t accountId, const std::string& characterName, int32_t vocationId, uint16_t sex, uint32_t worldId);
		DeleteCharacter_t deleteCharacter(uint32_t accountId, const std::string& characterName);

		uint32_t getLevel(uint32_t guid) const;
		uint32_t getLastIP(uint32_t guid) const;

		uint32_t getLastIPByName(const std::string& name) const;
		uint32_t getAccountIdByName(const std::string& name) const;

		bool getUnjustifiedDates(uint32_t guid, std::vector<time_t>& dateList, time_t _time);
		bool getDefaultTownByName(const std::string& name, uint32_t& townId);

		bool updatePremiumDays();
		bool updateOnlineStatus(uint32_t guid, bool login);
		bool beginXLogSession(uint32_t guid, uint64_t& sessionId, bool& recovery);
		bool endXLogSession(uint64_t sessionId, bool unexpected);

		void increaseBankBalance(uint32_t guid, uint64_t bankBalance);

	protected:
		IOLoginData() {}

		// Player loading helpers
		void loadPlayerBasics(Player* player, DBResult* result, Group* group);
		void loadPlayerConditions(Player* player, DBResult* result);
		bool loadPlayerOutfit(Player* player, DBResult* result, Group* group);
		void loadPlayerGuild(Player* player, const Account& account, DBResult* result);
		bool loadPlayerSkills(Player* player);
		void loadPlayerSpells(Player* player);
		void loadPlayerItems(Player* player);
		bool loadPlayerDepot(Player* player, const std::string& name, bool requireComplete = false);
		void loadPlayerStorage(Player* player);
		void loadPlayerAutoloot(Player* player);
		void loadPlayerVIP(Player* player, const Account& account);
		void loadRecentUnjustifiedKillsWindow(Player* player);

		// Saving helpers
		void handlePreSaveDeath(Player* player);
		bool savePlayerBasics(Player* player);
		bool savePlayerConditions(Player* player);
		bool savePlayerSkills(Player* player);
		bool savePlayerSpells(Player* player);
		bool savePlayerInventory(Player* player);
		bool savePlayerDepot(Player* player);
		bool writePlayerDepot(Player* player, const ItemList& deliveries);
		bool savePlayerStorage(Player* player);
		bool savePlayerGuildInvites(Player* player);
		bool savePlayerVIP(Player* player);
		bool savePlayerAutoloot(Player* player);

		// Cache maps
		struct StringCompareCase
		{
			bool operator()(const std::string& l, const std::string& r) const
			{
				return asLowerCaseString(l).compare(asLowerCaseString(r)) < 0;
			}
		};

		typedef std::map<std::string, uint32_t, StringCompareCase> GuidCacheMap;
		GuidCacheMap guidCacheMap;

		typedef std::map<uint32_t, std::string> NameCacheMap;
		NameCacheMap nameCacheMap;

		// Item map
		typedef std::map<int32_t, std::pair<Item*, int32_t>> ItemMap;

		bool saveItems(const Player* player, const ItemBlockList& itemList, DBInsert& query_insert);
		bool loadItems(ItemMap& itemMap, DBResult* result);

		void loadCharacters(Account& account);
		bool storeNameByGuid(uint32_t guid);
};

#endif // OTX_IOLOGINDATA_H
