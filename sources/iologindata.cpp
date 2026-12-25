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

#include "otpch.h"
#include <typeinfo>

#include "iologindata.h"
#include "tools.h"

#include "gameservers.h"
#include "town.h"
#include "house.h"

#include "item.h"
#include "vocation.h"

#include "configmanager.h"
#include "game.h"
#include "player.h"

#ifdef _WIN32
#define LOOTLIST_TYPE uint64_t
#else
#define LOOTLIST_TYPE unsigned long
#endif

extern ConfigManager g_config;
extern Game g_game;
static std::set<uint64_t> activeXLogSessions;

bool IOLoginData::beginXLogSession(uint32_t guid, uint64_t& sessionId, bool& recovery)
{
	Database* db = Database::getInstance();
	DBTransaction transaction(db);
	if (!transaction.begin())
		return false;

	std::ostringstream where;
	where << " WHERE `player_id` = " << guid << " AND `world_id` = " << g_config.getNumber(ConfigManager::WORLD_ID);
	if (!activeXLogSessions.empty())
	{
		where << " AND `id` NOT IN (";
		bool first = true;
		for (uint64_t id : activeXLogSessions)
		{
			if (!first)
				where << ',';

			where << id;
			first = false;
		}

		where << ')';
	}

	DBResult* result = db->storeQuery("SELECT COUNT(*) AS `count` FROM `player_xlog_sessions`" + where.str());
	if (!result)
		return false;

	recovery = result->getDataLong("count") > 0;
	result->free();

	if (!db->query("DELETE FROM `player_xlog_sessions`" + where.str()))
		return false;

	std::ostringstream insert;
	insert << "INSERT INTO `player_xlog_sessions` (`player_id`, `world_id`) VALUES (" << guid << ", "
		<< g_config.getNumber(ConfigManager::WORLD_ID) << ')';
	if (!db->query(insert.str()))
		return false;

	const uint64_t newSessionId = db->getLastInsertId();
	if (!transaction.commit())
		return false;

	sessionId = newSessionId;
	activeXLogSessions.insert(sessionId);
	return true;
}

bool IOLoginData::endXLogSession(uint64_t sessionId, bool unexpected)
{
	if (!sessionId)
		return true;

	const bool result =
		unexpected || Database::getInstance()->query("DELETE FROM `player_xlog_sessions` WHERE `id` = " + std::to_string(sessionId));
	activeXLogSessions.erase(sessionId);
	return result;
}

static void markMailReadOnly(Item* item)
{
	if (!item)
		return;

	item->setAttribute("mailreadonly", true);
	if (Container* container = item->getContainer())
	{
		for (Item* child : container->getItemList())
			markMailReadOnly(child);
	}
}

static inline std::string getSerial(Item* item)
{
	const char* key = "serial";
	ItemAttribute::Value value = item->getAttribute(key);
	if (auto serial = otx::get<std::string>(&value))
	{
		if (!serial->empty())
			return *serial;
	}
	item->generateSerial();
	value = item->getAttribute(key);
	if (auto serial = otx::get<std::string>(&value))
	{
		if (!serial->empty())
			return *serial;
	}
	std::clog << "[Error - IOLoginData::getSerial] Could not generate an item serial." << std::endl;
	return "";
}

#ifndef __GNUC__
#pragma warning(disable : 4005)
#pragma warning(disable : 4996)
#endif

class DBResultGuard
{
	DBResult* res;

	public:
		explicit DBResultGuard(DBResult* r) : res(r) {}
		~DBResultGuard()
		{
			if (res)
				res->free();
		}

		DBResult* get() const { return res; }
};

static Group* getGroupByQuery(const std::string& query)
{
	auto db = Database::getInstance();
	DBResultGuard result(db->storeQuery(query));
	if (!result.get())
		return nullptr;

	return Groups::getInstance()->getGroup(result.get()->getDataInt("group_id"));
}

Account IOLoginData::loadAccount(uint32_t accountId, bool preLoad)
{
	auto db = Database::getInstance();
	std::string query = "SELECT name, password, salt, premdays, lastday, `key`, warnings "
		"FROM accounts WHERE id = " +
		std::to_string(accountId) + " LIMIT 1";

	DBResultGuard result(db->storeQuery(query));
	if (!result.get())
		return Account();

	Account account;
	account.number = accountId;
	account.name = result.get()->getDataString("name");
	account.password = result.get()->getDataString("password");
	account.salt = result.get()->getDataString("salt");
	account.premiumDays = std::max<int32_t>(0, std::min<int32_t>(GRATIS_PREMIUM, result.get()->getDataInt("premdays")));
	account.lastDay = result.get()->getDataInt("lastday");
	account.recoveryKey = result.get()->getDataString("key");
	account.warnings = result.get()->getDataInt("warnings");

	if (!preLoad)
		loadCharacters(account);

	return account;
}

bool IOLoginData::loadAccount(Account& account, const std::string& name)
{
	auto db = Database::getInstance();
	std::string query = "SELECT id, password, salt, premdays, lastday, `key`, warnings "
		"FROM accounts WHERE name " +
		db->getStringComparer() + db->escapeString(name) + " LIMIT 1";

	DBResultGuard result(db->storeQuery(query));
	if (!result.get())
		return false;

	account.number = result.get()->getDataInt("id");
	account.name = name;
	account.password = result.get()->getDataString("password");
	account.salt = result.get()->getDataString("salt");
	account.premiumDays = std::max<int32_t>(0, std::min<int32_t>(GRATIS_PREMIUM, result.get()->getDataInt("premdays")));
	account.lastDay = result.get()->getDataInt("lastday");
	account.recoveryKey = result.get()->getDataString("key");
	account.warnings = result.get()->getDataInt("warnings");

	loadCharacters(account);
	return true;
}

void IOLoginData::loadCharacters(Account& account)
{
	auto db = Database::getInstance();
	std::string query;

	if (!g_loginServerMode)
	{
		query = "SELECT name FROM players WHERE account_id = " + std::to_string(account.number) +
			" AND world_id = " + std::to_string(g_config.getNumber(ConfigManager::WORLD_ID)) + " AND deleted = 0";
	}
	else
	{
		query = "SELECT id, name, world_id, online FROM players WHERE account_id = " + std::to_string(account.number) + " AND deleted = 0";
	}

	DBResultGuard result(db->storeQuery(query));
	if (!result.get())
		return;

	do
	{
		std::string name = result.get()->getDataString("name");
		if (!g_loginServerMode)
		{
			account.charList[name] = Character(name, nullptr, 0);
		}
		else if (GameServer* srv = GameServers::getInstance()->getServerById(result.get()->getDataInt("world_id")))
			account.charList[name] = Character(name, srv, result.get()->getDataInt("online"));
		else
			std::clog << "[Warning - IOLoginData::loadAccount] Invalid server for player '" << name << "'." << std::endl;
	} while (result.get()->next());
}

bool IOLoginData::saveAccount(const Account& account)
{
	auto db = Database::getInstance();
	std::string query = "UPDATE accounts SET premdays = " + std::to_string(account.premiumDays) +
		", warnings = " + std::to_string(account.warnings) + ", lastday = " + std::to_string(account.lastDay) +
		" WHERE id = " + std::to_string(account.number) + db->getUpdateLimiter();

	return db->query(query);
}

bool IOLoginData::getAccountId(const std::string& name, uint32_t& number)
{
	if (name.empty())
		return false;

	auto db = Database::getInstance();
	std::string query = "SELECT id FROM accounts WHERE name " + db->getStringComparer() + db->escapeString(name) + " LIMIT 1";

	DBResultGuard result(db->storeQuery(query));
	if (!result.get())
		return false;

	number = result.get()->getDataInt("id");
	return true;
}

bool IOLoginData::getAccountName(uint32_t number, std::string& name)
{
	// CACHE FIRST
	auto it = nameCacheMap.find(number);
	if (it != nameCacheMap.end())
	{
		name = it->second;
		return true;
	}

	if (number < 2)
	{
		name = number ? "1" : "";
		return true;
	}

	auto db = Database::getInstance();
	std::string query = "SELECT name FROM accounts WHERE id = " + std::to_string(number) + " LIMIT 1";

	DBResultGuard result(db->storeQuery(query));
	if (!result.get())
		return false;

	name = result.get()->getDataString("name");
	return true;
}

bool IOLoginData::hasFlag(uint32_t accountId, PlayerFlags value)
{
	std::string query = "SELECT group_id FROM accounts WHERE id = " + std::to_string(accountId) + " LIMIT 1";
	Group* group = getGroupByQuery(query);
	return group && group->hasFlag(value);
}

bool IOLoginData::hasCustomFlag(uint32_t accountId, PlayerCustomFlags value)
{
	std::string query = "SELECT group_id FROM accounts WHERE id = " + std::to_string(accountId) + " LIMIT 1";
	Group* group = getGroupByQuery(query);
	return group && group->hasCustomFlag(value);
}

bool IOLoginData::hasFlag(PlayerFlags value, const std::string& accName)
{
	auto db = Database::getInstance();
	std::string query = "SELECT group_id FROM accounts WHERE name " + db->getStringComparer() + db->escapeString(accName) + " LIMIT 1";

	Group* group = getGroupByQuery(query);
	return group && group->hasFlag(value);
}

bool IOLoginData::hasCustomFlag(PlayerCustomFlags value, const std::string& accName)
{
	auto db = Database::getInstance();
	std::string query = "SELECT group_id FROM accounts WHERE name " + db->getStringComparer() + db->escapeString(accName) + " LIMIT 1";

	Group* group = getGroupByQuery(query);
	return group && group->hasCustomFlag(value);
}

bool IOLoginData::accountIdExists(uint32_t accountId)
{
	auto db = Database::getInstance();
	std::string query = "SELECT 1 FROM accounts WHERE id = " + std::to_string(accountId) + " LIMIT 1";
	DBResultGuard result(db->storeQuery(query));
	return result.get() != nullptr;
}

bool IOLoginData::accountNameExists(const std::string& name)
{
	auto db = Database::getInstance();
	std::string query = "SELECT 1 FROM accounts WHERE name " + db->getStringComparer() + db->escapeString(name) + " LIMIT 1";
	DBResultGuard result(db->storeQuery(query));
	return result.get() != nullptr;
}

bool IOLoginData::getPassword(uint32_t accountId, std::string& password, std::string& salt, std::string name)
{
	auto db = Database::getInstance();
	std::string query = "SELECT password, salt FROM accounts WHERE id = " + std::to_string(accountId) + " LIMIT 1";

	DBResultGuard result(db->storeQuery(query));
	if (!result.get())
		return false;

	std::string tmpPassword = result.get()->getDataString("password");
	std::string tmpSalt = result.get()->getDataString("salt");

	if (name.empty() || name == "Account Manager")
	{
		password = tmpPassword;
		salt = tmpSalt;
		return true;
	}

	query = "SELECT 1 FROM players WHERE account_id = " + std::to_string(accountId) + " AND name " + db->getStringComparer() +
		db->escapeString(name) + " LIMIT 1";

	DBResultGuard result2(db->storeQuery(query));
	if (!result2.get())
		return false;

	password = tmpPassword;
	salt = tmpSalt;
	return true;
}

bool IOLoginData::setPassword(uint32_t accountId, const std::string& newPassword)
{
	std::string salt;
	std::string password = newPassword;

	if (g_config.getBool(ConfigManager::GENERATE_ACCOUNT_SALT))
	{
		salt = generateRecoveryKey(2, 19, true);
		password = salt + password;
	}

	auto db = Database::getInstance();
	_encrypt(password, false);

	std::string query = "UPDATE accounts SET password = " + db->escapeString(password) + ", salt = " + db->escapeString(salt) +
		" WHERE id = " + std::to_string(accountId) + db->getUpdateLimiter();

	return db->query(query);
}

bool IOLoginData::validRecoveryKey(uint32_t accountId, const std::string& recoveryKey)
{
	std::string key = recoveryKey;
	_encrypt(key, false);

	auto db = Database::getInstance();
	std::string query = "SELECT id FROM accounts WHERE id = " + std::to_string(accountId) + " AND `key` " + db->getStringComparer() +
		db->escapeString(key) + " LIMIT 1";

	DBResultGuard result(db->storeQuery(query));
	return result.get() != nullptr;
}

bool IOLoginData::setRecoveryKey(uint32_t accountId, const std::string& newRecoveryKey)
{
	std::string key = newRecoveryKey;
	_encrypt(key, false);

	auto db = Database::getInstance();
	std::string query =
		"UPDATE accounts SET `key` = " + db->escapeString(key) + " WHERE id = " + std::to_string(accountId) + db->getUpdateLimiter();

	return db->query(query);
}

uint64_t IOLoginData::createAccount(const std::string& name, const std::string& password)
{
	std::string salt = generateRecoveryKey(2, 19, true);
	std::string pwd = salt + password;
	_encrypt(pwd, false);

	auto db = Database::getInstance();
	std::string query = "INSERT INTO accounts (id, name, password, salt, `key`) VALUES (NULL, " + db->escapeString(name) + ", " +
		db->escapeString(pwd) + ", " + db->escapeString(salt) + ", '')";

	if (!db->query(query))
		return 0;

	return db->getLastInsertId();
}

void IOLoginData::removePremium(Account& account)
{
	bool save = false;
	uint64_t timeNow = static_cast<uint64_t>(time(nullptr));

	if (account.premiumDays != 0 && account.premiumDays != static_cast<uint16_t>(GRATIS_PREMIUM))
	{
		if (account.lastDay == 0)
		{
			account.lastDay = timeNow;
			save = true;
		}
		else
		{
			uint32_t days = static_cast<uint32_t>((timeNow - account.lastDay) / 86400);
			if (days > 0)
			{
				if (account.premiumDays >= days)
				{
					account.premiumDays -= days;
					uint32_t remainder = static_cast<uint32_t>((timeNow - account.lastDay) % 86400);
					account.lastDay = timeNow - remainder;
				}
				else
				{
					account.premiumDays = 0;
					account.lastDay = 0;
				}
				save = true;
			}
		}
	}
	else if (account.lastDay != 0)
	{
		account.lastDay = 0;
		save = true;
	}

	if (save && !saveAccount(account))
		std::clog << "> ERROR: Failed to save account: " << account.name << "!" << std::endl;
}

const Group* IOLoginData::getPlayerGroupByAccount(uint32_t accountId)
{
	auto db = Database::getInstance();
	std::string query = "SELECT group_id FROM accounts WHERE id = " + std::to_string(accountId) + " LIMIT 1";

	DBResultGuard result(db->storeQuery(query));
	if (!result.get())
		return nullptr;

	Group* group = Groups::getInstance()->getGroup(result.get()->getDataInt("group_id"));
	return group;
}

bool IOLoginData::loadPlayer(Player* player, const std::string& name, bool preLoad, bool requireCompleteDepot)
{
	auto db = Database::getInstance();
	std::string query = "SELECT id, account_id, group_id, world_id, sex, vocation, experience, level, "
		"maglevel, health, healthmax, blessings, pvp_blessing, mana, manamax, manaspent, soul, "
		"lookbody, lookfeet, lookhead, looklegs, looktype, lookaddons, posx, posy, "
		"posz, cap, lastlogin, lastlogout, lastip, conditions, skull, skulltime, guildnick, "
		"rank_id, town_id, balance, stamina, direction, loss_experience, loss_mana, loss_skills, "
		"loss_containers, loss_items, marriage, promotion, description, offlinetraining_time, offlinetraining_skill, "
		"save" +
		std::string(g_config.getBool(ConfigManager::RESET_SYSTEM_ENABLE) ? ", reset" : "") + " FROM players WHERE name " +
		db->getStringComparer() + db->escapeString(name) + " AND deleted = 0 LIMIT 1";

	DBResultGuard result(db->storeQuery(query));
	if (!result.get())
		return false;

	uint32_t accountId = result.get()->getDataInt("account_id");
	if (accountId < 1)
		return false;

	Group* group = Groups::getInstance()->getGroup(result.get()->getDataInt("group_id"));
	if (name != "Account Manager" && (!group || !group->hasCustomFlag(PlayerCustomFlag_GamemasterPrivileges)) &&
		result.get()->getDataInt("world_id") != g_config.getNumber(ConfigManager::WORLD_ID))
		return false;

	Account account = loadAccount(accountId, true);
	player->account = account.name;
	player->accountId = account.number;
	player->setGroup(group);
	player->setGUID(result.get()->getDataInt("id"));
	player->premiumDays = account.premiumDays;

	nameCacheMap[player->getGUID()] = name;
	guidCacheMap[name] = player->getGUID();

	// PRELOAD MODE: used during startup, anti-duplicate, guild checks, etc.
	// Do NOT load heavy player data here.
	if (preLoad)
	{
		player->setSex(result.get()->getDataInt("sex"));

		uint32_t lvl = static_cast<uint32_t>(result.get()->getDataInt("level"));
		player->level = std::max<uint32_t>(1u, lvl);

		player->vocationId = std::max<int32_t>(VOCATION_NONE, result.get()->getDataInt("vocation"));
		return true;
	}

	player->nameDescription += result.get()->getDataString("description");
	player->setSex(result.get()->getDataInt("sex"));

	loadPlayerBasics(player, result.get(), group);
	loadPlayerConditions(player, result.get());
	if (!loadPlayerOutfit(player, result.get(), group))
		return false;
	if (!preLoad && result.get()->getDataInt("rank_id") > 0)
	{
		loadPlayerGuild(player, account, result.get());
	}

	// Obtener password y nivel desde accounts
	std::string queryPass = "SELECT password FROM accounts WHERE id = " + std::to_string(account.number) + " LIMIT 1";
	DBResultGuard resultPass(db->storeQuery(queryPass));

	if (!resultPass.get())
		return false;

	player->password = resultPass.get()->getDataString("password");

	if (!loadPlayerSkills(player))
		return false;
	loadPlayerSpells(player);
	loadPlayerItems(player);
	if (!loadPlayerDepot(player, name, requireCompleteDepot))
		return false;

	loadPlayerStorage(player);
	loadPlayerAutoloot(player);
	loadPlayerVIP(player, account);
	loadRecentUnjustifiedKillsWindow(player);

	player->updateInventoryWeight();
	player->updateItemsLight(true);
	player->updateBaseSpeed();
	return true;
}

void IOLoginData::loadPlayerBasics(Player* player, DBResult* result, Group*)
{
	if (g_config.getBool(ConfigManager::STORE_DIRECTION))
	{
		player->setDirection(static_cast<Direction>(result->getDataInt("direction")));
	}

	player->level = std::max<uint32_t>(1u, static_cast<uint32_t>(result->getDataInt("level")));
	if (g_config.getBool(ConfigManager::RESET_SYSTEM_ENABLE))
	{
		player->reset = std::max<uint32_t>(0u, static_cast<uint32_t>(result->getDataInt("reset")));
	}

	uint64_t currExpCount = Player::getExpForLevel(player->level);
	uint64_t nextExpCount = Player::getExpForLevel(player->level + 1);
	uint64_t experience = static_cast<uint64_t>(result->getDataLong("experience"));
	if (experience < currExpCount || experience > nextExpCount)
	{
		experience = currExpCount;
	}

	player->experience = experience;
	player->levelPercent =
		(currExpCount < nextExpCount) ? Player::getPercentLevel(player->experience - currExpCount, nextExpCount - currExpCount) : 0;

	player->soul = result->getDataInt("soul");
	player->capacity = result->getDataInt("cap");
	player->setStamina(result->getDataLong("stamina"));
	player->marriage = result->getDataInt("marriage");
	player->balance = result->getDataLong("balance");

	if (g_config.getBool(ConfigManager::BLESSINGS) && (player->isPremium() || !g_config.getBool(ConfigManager::BLESSING_ONLY_PREMIUM)))
	{
		player->blessings = result->getDataInt("blessings");
		player->setPVPBlessing(result->getDataInt("pvp_blessing") != 0);
	}
}

void IOLoginData::loadPlayerConditions(Player* player, DBResult* result)
{
	uint64_t conditionsSize = 0;
	const char* conditions = result->getDataStream("conditions", conditionsSize);

	PropStream propStream;
	propStream.init(conditions, conditionsSize);

	Condition* condition;
	while ((condition = Condition::createCondition(propStream)))
	{
		if (condition->unserialize(propStream) && condition->getType() != CONDITION_LOGINPROTECTION)
		{
			if (condition->getId() == CONDITIONID_OUTFIT && condition->getType() == CONDITION_REGENERATION)
			{
				std::clog << "[Warning - IOLoginData::loadPlayerConditions] Discarding saved outfit regeneration for "
					<< player->getName() << "; outfit effects are rebuilt on login." << std::endl;
				delete condition;
				continue;
			}
			player->storedConditionList.push_back(condition);
		}
		else
		{
			delete condition;
		}
	}
}

bool IOLoginData::loadPlayerOutfit(Player* player, DBResult* result, Group* group)
{
	const int32_t vocationId = std::max<int32_t>(VOCATION_NONE, result->getDataInt("vocation"));
	if (!player->setVocation(static_cast<uint32_t>(vocationId)) ||
		!player->setPromotionLevel(result->getDataInt("promotion")))
	{
		std::clog << "[Error - IOLoginData::loadPlayerOutfit] Cannot load vocation and promotion for " << player->getName() << "." << std::endl;
		return false;
	}
	player->health = result->getDataInt("health");
	player->healthMax = result->getDataInt("healthmax");
	player->mana = result->getDataInt("mana");
	player->manaMax = result->getDataInt("manamax");

	player->magLevel = result->getDataInt("maglevel");
	uint64_t nextManaCount = player->vocation->getReqMana(player->magLevel + 1);
	uint64_t manaSpent = result->getDataLong("manaspent");
	if (manaSpent > nextManaCount)
	{
		manaSpent = 0;
	}

	player->manaSpent = manaSpent;
	player->magLevelPercent = Player::getPercentLevel(player->manaSpent, nextManaCount);

	if (!group || !group->getOutfit())
	{
		player->defaultOutfit.lookType = result->getDataInt("looktype");
		uint32_t outfitId = Outfits::getInstance()->getOutfitId(player->defaultOutfit.lookType);

		bool wearable = true;
		if (outfitId > 0)
		{
			Outfit outfit;
			wearable = Outfits::getInstance()->getOutfit(outfitId, player->getSex(true), outfit);
			if (wearable && player->defaultOutfit.lookType != outfit.lookType)
			{
				player->defaultOutfit.lookType = outfit.lookType;
			}
		}

		if (!wearable)
		{
			const OutfitMap& defaultOutfits = Outfits::getInstance()->getOutfits(player->getSex(true));
			if (!defaultOutfits.empty())
			{
				Outfit newOutfit = defaultOutfits.begin()->second;
				player->defaultOutfit.lookType = newOutfit.lookType;
			}
		}
	}
	else
	{
		player->defaultOutfit.lookType = group->getOutfit();
	}

	player->defaultOutfit.lookHead = result->getDataInt("lookhead");
	player->defaultOutfit.lookBody = result->getDataInt("lookbody");
	player->defaultOutfit.lookLegs = result->getDataInt("looklegs");
	player->defaultOutfit.lookFeet = result->getDataInt("lookfeet");
	player->defaultOutfit.lookAddons = result->getDataInt("lookaddons");

	player->currentOutfit = player->defaultOutfit;

	Skulls_t skull = g_config.getBool(ConfigManager::USE_BLACK_SKULL) ? static_cast<Skulls_t>(result->getDataInt("skull")) : SKULL_RED;
	player->setSkullEnd(static_cast<time_t>(result->getDataInt("skulltime")), true, skull);

	player->saving = result->getDataInt("save") != 0;
	player->town = result->getDataInt("town_id");

	if (Town* town = Towns::getInstance()->getTown(player->town))
	{
		player->setMasterPosition(town->getPosition());
	}

	player->setLossPercent(LOSS_EXPERIENCE, result->getDataInt("loss_experience"));
	player->setLossPercent(LOSS_MANA, result->getDataInt("loss_mana"));
	player->setLossPercent(LOSS_SKILLS, result->getDataInt("loss_skills"));
	player->setLossPercent(LOSS_CONTAINERS, result->getDataInt("loss_containers"));
	player->setLossPercent(LOSS_ITEMS, result->getDataInt("loss_items"));
	player->setLossPercent(LOSS_EXPERIENCE, static_cast<uint32_t>(std::max<int64_t>(
		0, std::min<int64_t>(100, g_config.getNumber(ConfigManager::DEATH_LOST_PERCENT) * 10))));

	player->lastLogin = result->getDataLong("lastlogin");
	player->lastLogout = result->getDataLong("lastlogout");
	player->lastIP = result->getDataInt("lastip");
	player->offlineTrainingTime = result->getDataInt("offlinetraining_time") * 1000;
	player->offlineTrainingSkill = result->getDataInt("offlinetraining_skill");
	player->loginPosition = Position(result->getDataInt("posx"), result->getDataInt("posy"), result->getDataInt("posz"));

	if (!player->loginPosition.x || !player->loginPosition.y)
	{
		player->loginPosition = player->getMasterPosition();
	}
	return true;
}

void IOLoginData::loadPlayerGuild(Player* player, const Account&, DBResult* result)
{
	auto db = Database::getInstance();
	std::string query;

	const uint32_t rankId = result->getDataInt("rank_id");
	const std::string nick = result->getDataString("guildnick");

	if (rankId > 0)
	{
		query = "SELECT guild_ranks.name AS `rank`, guild_ranks.guild_id AS guildid, guild_ranks.level AS level, "
			"guilds.name AS guildname FROM guild_ranks, guilds WHERE guild_ranks.id = " +
			std::to_string(rankId) + " AND guild_ranks.guild_id = guilds.id LIMIT 1";

		DBResultGuard result2(db->storeQuery(query));
		if (result2.get())
		{
			player->guildId = result2.get()->getDataInt("guildid");
			player->guildName = result2.get()->getDataString("guildname");
			player->guildLevel = static_cast<GuildLevel_t>(result2.get()->getDataInt("level"));
			player->rankId = rankId;
			player->rankName = result2.get()->getDataString("rank");
			player->guildNick = nick;

			std::string tmpStatus =
				g_config.getBool(ConfigManager::EXTERNAL_GUILD_WARS_MANAGEMENT) ? "AND status IN (1,4,9)" : "AND status IN (1,4)";

			query = "SELECT id, guild_id, enemy_id FROM guild_wars WHERE (guild_id = " + std::to_string(player->guildId) +
				" OR enemy_id = " + std::to_string(player->guildId) + ") " + tmpStatus;

			DBResultGuard result3(db->storeQuery(query));
			if (result3.get())
			{
				War_t war;
				do
				{
					uint32_t guild = result3.get()->getDataInt("guild_id");
					if (player->guildId == guild)
					{
						war.type = WAR_ENEMY;
						war.war = result3.get()->getDataInt("id");
						player->addEnemy(result3.get()->getDataInt("enemy_id"), war);
					}
					else
					{
						war.type = WAR_GUILD;
						war.war = result3.get()->getDataInt("id");
						player->addEnemy(guild, war);
					}
				} while (result3.get()->next());
			}
		}
	}
	else if (g_config.getBool(ConfigManager::INGAME_GUILD_MANAGEMENT))
	{
		query = "SELECT guild_id FROM guild_invites WHERE player_id = " + std::to_string(player->getGUID());
		DBResultGuard result2(db->storeQuery(query));
		if (result2.get())
		{
			do
			{
				player->invitationsList.push_back(static_cast<uint32_t>(result2.get()->getDataInt("guild_id")));
			} while (result2.get()->next());
		}
	}
}

bool IOLoginData::loadPlayerSkills(Player* player)
{
	if (player->isPreload())
		return true;

	auto db = Database::getInstance();
	std::string query = "SELECT skillid, value, count FROM player_skills WHERE player_id = " + std::to_string(player->getGUID());

	DBResultGuard resultSkills(db->storeQuery(query));
	if (resultSkills.get())
	{
		do
		{
			const int32_t skillId = resultSkills.get()->getDataInt("skillid");
			if (skillId < SKILL_FIRST || skillId > SKILL_LAST)
			{
				continue;
			}

			const int64_t rawSkillLevel = resultSkills.get()->getDataLong("value");
			if (rawSkillLevel < 0 || rawSkillLevel >= std::numeric_limits<int32_t>::max())
			{
				std::clog << "[Error - IOLoginData::loadPlayerSkills] Invalid skill level " << rawSkillLevel
					<< " for player " << player->getGUID() << "." << std::endl;
				return false;
			}
			const int32_t skillLevel = static_cast<int32_t>(rawSkillLevel);
			uint64_t nextSkillCount;
			if (!player->vocation->tryGetReqSkillTries(skillId, skillLevel + 1, nextSkillCount))
			{
				std::clog << "[Error - IOLoginData::loadPlayerSkills] Invalid requirement for skill level " << skillLevel
					<< " for player " << player->getGUID() << "." << std::endl;
				return false;
			}
			uint64_t skillCount = resultSkills.get()->getDataLong("count");
			if (skillCount > nextSkillCount)
			{
				skillCount = 0;
			}

			player->skills[skillId][SKILL_LEVEL] = skillLevel;
			player->skills[skillId][SKILL_TRIES] = skillCount;
			player->skills[skillId][SKILL_PERCENT] = Player::getPercentLevel(skillCount, nextSkillCount);
		} while (resultSkills.get()->next());
	}
	return true;
}

void IOLoginData::loadPlayerSpells(Player* player)
{
	if (player->isPreload())
		return;

	auto db = Database::getInstance();
	std::string query = "SELECT name FROM player_spells WHERE player_id = " + std::to_string(player->getGUID());
	DBResultGuard resultSpells(db->storeQuery(query));
	if (resultSpells.get())
	{
		do
		{
			player->learnedInstantSpellList.push_back(resultSpells.get()->getDataString("name"));
		} while (resultSpells.get()->next());
	}
}

void IOLoginData::loadPlayerItems(Player* player)
{
	if (player->isPreload())
		return;

	auto db = Database::getInstance();
	ItemMap itemMap;
	std::string query =
		"SELECT pid, sid, itemtype, count, attributes, serial FROM player_items WHERE player_id = " + std::to_string(player->getGUID()) +
		" ORDER BY sid DESC";
	DBResultGuard resultItems(db->storeQuery(query));
	if (resultItems.get())
	{
		loadItems(itemMap, resultItems.get());
		for (auto rit = itemMap.rbegin(); rit != itemMap.rend(); ++rit)
		{
			Item* item = rit->second.first;
			int32_t pid = rit->second.second;
			if (pid > 0 && pid < 11)
			{
				player->__internalAddThing(pid, item);
			}
			else
			{
				auto it = itemMap.find(pid);
				if (it != itemMap.end())
				{
					if (Container* container = it->second.first->getContainer())
					{
						container->__internalAddThing(item);
					}
				}
			}
		}

		itemMap.clear();
	}
}

bool IOLoginData::loadPlayerDepot(Player* player, const std::string& name, bool requireComplete)
{
	player->houseDeliveryDepotComplete = false;
	if (player->isPreload())
		return true;

	auto db = Database::getInstance();
	const std::string playerId = std::to_string(player->getGUID());
	DBResultGuard queueCount(db->storeQuery("SELECT COUNT(*) AS total, COUNT(CASE WHEN pid = " + std::to_string(HOUSE_DELIVERY_QUEUE_PID) +
		" THEN 1 END) AS count FROM player_depotitems WHERE player_id = " + playerId));
	if (!queueCount.get())
	{
		std::clog << "[Error - IOLoginData::loadPlayerDepot] Cannot check house deliveries for " << name << std::endl;
		return false;
	}

	const int64_t queuedBackpacks = queueCount.get()->getDataLong("count");
	const int64_t totalItems = queueCount.get()->getDataLong("total");
	ItemMap itemMap;
	std::string query =
		"SELECT pid, sid, itemtype, count, attributes, serial FROM player_depotitems WHERE player_id = " + playerId + " ORDER BY sid DESC";
	DBResultGuard resultDepot(db->storeQuery(query));
	if (!resultDepot.get() && (queuedBackpacks > 0 || (requireComplete && totalItems > 0)))
	{
		std::clog << "[Error - IOLoginData::loadPlayerDepot] Cannot load depot items for " << name << std::endl;
		return false;
	}

	if (resultDepot.get())
	{
		const bool loaded = loadItems(itemMap, resultDepot.get());
		bool validQueue = loaded;
		bool validDepot = loaded && totalItems >= 0 && static_cast<uint64_t>(totalItems) == itemMap.size();
		int64_t roots = 0;
		int64_t depotRoots = 0;
		for (const auto& entry : itemMap)
		{
			const int32_t sid = entry.first;
			const int32_t pid = entry.second.second;
			if (pid == HOUSE_DELIVERY_QUEUE_PID)
			{
				++roots;
				if (sid < 101 || !entry.second.first->getContainer())
					validQueue = false;
			}
			else if (pid == 1)
			{
				++depotRoots;
				if (sid < 101 || !entry.second.first->getContainer() || !entry.second.first->getContainer()->getDepot())
					validDepot = false;
			}
			else if (pid >= 101)
			{
				auto parent = itemMap.find(pid);
				if (pid >= sid || parent == itemMap.end() || !parent->second.first->getContainer())
				{
					validQueue = false;
					validDepot = false;
				}
			}
			else
			{
				validDepot = false;
			}
		}

		if (roots != queuedBackpacks || ((roots > 0 || queuedBackpacks > 0) && !validQueue) ||
			(requireComplete && (!validDepot || depotRoots > 1)))
		{
			std::clog << "[Error - IOLoginData::loadPlayerDepot] Invalid depot or house delivery data for " << name << std::endl;
			for (const auto& entry : itemMap)
				entry.second.first->unRef();

			return false;
		}

		auto belongsToLoadedDepot = [&itemMap](int32_t pid)
		{
			while (pid != 1 && pid != HOUSE_DELIVERY_QUEUE_PID)
			{
				auto parent = itemMap.find(pid);
				if (parent == itemMap.end() || parent->second.second >= pid)
					return false;

				pid = parent->second.second;
			}

			return true;
		};

		for (auto rit = itemMap.rbegin(); rit != itemMap.rend(); ++rit)
		{
			Item* item = rit->second.first;
			int32_t pid = rit->second.second;
			if (pid == 1)
			{
				if (Container* c = item->getContainer())
				{
					if (Depot* depot = c->getDepot())
					{
						player->addDepot(depot, pid);
					}
					else
					{
						std::clog << "[Error - IOLoginData::loadPlayer] Cannot load depot " << pid << " for player " << name << std::endl;
					}
				}
				else
				{
					std::clog << "[Error - IOLoginData::loadPlayer] Cannot load depot " << pid << " for player " << name << std::endl;
				}
			}
			else if (pid == HOUSE_DELIVERY_QUEUE_PID)
			{
				player->houseDeliveryQueue.push_front(item);
			}
			else if (belongsToLoadedDepot(pid))
			{
				auto it = itemMap.find(pid);
				if (it != itemMap.end())
				{
					if (Container* container = it->second.first->getContainer())
					{
						container->__internalAddThing(item);
					}
				}
			}
		}

		itemMap.clear();
	}

	player->unifyDepots();
	player->refillHouseInbox();
	player->houseDeliveryDepotComplete = requireComplete;
	return true;
}

void IOLoginData::loadPlayerStorage(Player* player)
{
	if (player->isPreload())
		return;

	auto db = Database::getInstance();
	std::string query = "SELECT `key`, `value` FROM player_storage WHERE player_id = " + std::to_string(player->getGUID());
	DBResultGuard resultStorage(db->storeQuery(query));
	if (resultStorage.get())
	{
		do
		{
			player->setStorage(resultStorage.get()->getDataString("key"), resultStorage.get()->getDataString("value"));
		} while (resultStorage.get()->next());
	}
}

void IOLoginData::loadPlayerAutoloot(Player* player)
{
	if (player->isPreload())
		return;

	if (g_config.getBool(ConfigManager::AUTOLOOT_ENABLE_SYSTEM))
	{
		auto db = Database::getInstance();
		std::string query = "SELECT autoloot_list FROM player_autoloot WHERE player_id = " + std::to_string(player->getGUID());
		DBResultGuard resultLoot(db->storeQuery(query));
		if (resultLoot.get())
		{
			LOOTLIST_TYPE lootListSize;
			const char* autoLootList = resultLoot.get()->getDataStream("autoloot_list", lootListSize);
			PropStream propStream2;
			propStream2.init(autoLootList, lootListSize);

			uint16_t value;
			uint16_t item = propStream2.getType<uint16_t>(value);
			while (item)
			{
				player->addAutoLoot(value);
				item = propStream2.getType<uint16_t>(value);
			}
		}

		player->updateStatusAutoLoot(true);
		std::string msg = g_config.getString(ConfigManager::AUTOLOOT_MONEYIDS);
		StringVec strVector = explodeString(msg, ";");
		for (const std::string& str : strVector)
		{
			uint16_t id = static_cast<uint16_t>(atoi(str.c_str()));
			player->addAutoLoot(id);
		}
	}
}

void IOLoginData::loadPlayerVIP(Player* player, const Account& account)
{
	if (player->isPreload())
		return;

	auto db = Database::getInstance();
	std::string query;

	if (!g_config.getBool(ConfigManager::VIPLIST_PER_PLAYER))
	{
		query = "SELECT player_id AS vip FROM account_viplist WHERE account_id = " + std::to_string(account.number) +
			" AND world_id = " + std::to_string(g_config.getNumber(ConfigManager::WORLD_ID));
	}
	else
	{
		query = "SELECT vip_id AS vip FROM player_viplist WHERE player_id = " + std::to_string(player->getGUID());
	}

	DBResultGuard resultVip(db->storeQuery(query));
	if (!resultVip.get())
	{
		return;
	}

	do
	{
		uint32_t vid = resultVip.get()->getDataInt("vip");
		if (storeNameByGuid(vid))
		{
			player->addVIP(vid, "", false, true);
		}
	} while (resultVip.get()->next());
}

void IOLoginData::loadRecentUnjustifiedKillsWindow(Player* player)
{
	if (player->isPreload())
		return;

	auto db = Database::getInstance();
	std::string query = "SELECT pk.player_id, pd.date FROM player_killers pk "
		"LEFT JOIN killers k ON pk.kill_id = k.id "
		"LEFT JOIN player_deaths pd ON k.death_id = pd.id "
		"WHERE pd.player_id = " +
		std::to_string(player->getGUID()) +
		" AND k.unjustified = 1 AND pd.date >= " + std::to_string(time(nullptr) - (7 * 86400)) + " AND k.war = 0";

	std::map<uint32_t, time_t> deaths;
	DBResultGuard resultDeaths(db->storeQuery(query));
	if (resultDeaths.get())
	{
		do
		{
			uint32_t killerId = resultDeaths.get()->getDataInt("player_id");
			time_t deathDate = static_cast<time_t>(resultDeaths.get()->getDataInt("date"));
			if (!deaths[killerId] || deaths[killerId] < deathDate)
			{
				deaths[killerId] = deathDate;
			}
		} while (resultDeaths.get()->next());
	}

	if (deaths.empty())
	{
		return;
	}

	query = "SELECT pd.player_id, pd.date FROM player_killers pk "
		"LEFT JOIN killers k ON pk.kill_id = k.id "
		"LEFT JOIN player_deaths pd ON k.death_id = pd.id "
		"WHERE pk.player_id = " +
		std::to_string(player->getGUID()) + " AND k.unjustified = 0 AND pd.date >= " + std::to_string(time(nullptr) - (7 * 86400)) +
		" AND k.war = 0";

	db->storeQuery(query);
}

bool IOLoginData::loadItems(ItemMap& itemMap, DBResult* result)
{
	bool loaded = true;
	do
	{
		uint64_t attrSize = 0;
		const char* attr = result->getDataStream("attributes", attrSize);

		PropStream propStream;
		propStream.init(attr, attrSize);

		int32_t itemType = result->getDataInt("itemtype");
		int32_t count = result->getDataInt("count");

		Item* item = Item::CreateItem(itemType, count);
		if (!item)
		{
			std::clog << "[Error - IOLoginData::loadItems] Failed to create itemtype " << itemType << " count " << count << std::endl;
			loaded = false;
			continue;
		}

		item->clearGeneratedAttributesForLoad();
		if (!item->unserializeAttr(propStream))
		{
			std::clog << "[Warning - IOLoginData::loadItems] Unserialize error for itemtype " << itemType
				<< " (sid=" << result->getDataInt("sid") << ")" << std::endl;
			delete item;
			loaded = false;
			continue;
		}

		std::string serial = result->getDataString("serial");
		if (serial.empty())
		{
			std::clog << "[Warning - IOLoginData::loadItems] Item sid=" << result->getDataInt("sid") << " has no serial in DB."
				<< std::endl;
		}
		else
		{
			ItemAttribute::Value attributeSerial = item->getAttribute("serial");
			if (auto storedSerial = otx::get<std::string>(&attributeSerial))
			{
				if (!storedSerial->empty() && *storedSerial != serial)
					std::clog << "[Warning - IOLoginData::loadItems] Item sid=" << result->getDataInt("sid")
						<< " has different serials in its attributes and database column; using the column." << std::endl;
			}
			item->setAttribute("serial", serial);
		}

		int32_t sid = result->getDataInt("sid");
		int32_t pid = result->getDataInt("pid");

		itemMap[sid] = std::make_pair(item, pid);
	} while (result->next());

	return loaded;
}

bool IOLoginData::setName(Player* player, const std::string& newName)
{
	auto db = Database::getInstance();
	DBTransaction trans(db);
	if (!trans.begin())
		return false;

	std::string query = "UPDATE players SET name = " + db->escapeString(newName) + " WHERE id = " + std::to_string(player->getGUID());

	if (!db->query(query))
		return false;

	if (!trans.commit())
		return false;

	player->name = newName;
	return true;
}

bool IOLoginData::deletePlayer(Player* player)
{
	auto db = Database::getInstance();
	DBTransaction trans(db);
	if (!trans.begin())
		return false;

	std::string query = "DELETE FROM players WHERE id = " + std::to_string(player->getGUID());

	if (!db->query(query))
		return false;

	return trans.commit();
}

bool IOLoginData::savePlayer(Player* player, bool preSave, bool shallow)
{
	if (preSave)
	{
		handlePreSaveDeath(player);
	}

	auto db = Database::getInstance();
	DBTransaction trans(db);
	if (!trans.begin())
		return false;

	if (!savePlayerInTransaction(player, shallow))
		return false;

	return trans.commit();
}

bool IOLoginData::saveOnlinePlayerInTransaction(Player* player)
{
	const Position originalPosition = player->loginPosition;
	player->loginPosition = player->getPosition();
	const bool saved = savePlayerInTransaction(player, false);
	player->loginPosition = originalPosition;
	return saved;
}

bool IOLoginData::savePlayerInTransaction(Player* player, bool shallow)
{
	if (!savePlayerBasics(player))
		return false;

	if (!savePlayerConditions(player))
		return false;

	if (!savePlayerSkills(player))
		return false;

	if (shallow)
		return true;

	if (!savePlayerSpells(player))
		return false;

	if (!savePlayerInventory(player))
		return false;

	if (!savePlayerDepot(player))
		return false;

	if (!savePlayerStorage(player))
		return false;

	if (!savePlayerGuildInvites(player))
		return false;

	if (!savePlayerVIP(player))
		return false;

	if (!savePlayerAutoloot(player))
		return false;

	return true;
}

void IOLoginData::handlePreSaveDeath(Player* player)
{
	if (player->health <= 0)
	{
		if (g_config.getBool(ConfigManager::USE_BLACK_SKULL))
		{
			if (player->getSkull() == SKULL_BLACK)
			{
				player->health = g_config.getNumber(ConfigManager::BLACK_SKULL_DEATH_HEALTH);
				player->mana = g_config.getNumber(ConfigManager::BLACK_SKULL_DEATH_MANA);
			}
			else
			{
				player->health = player->healthMax;
				player->mana = player->manaMax;
			}
		}
		else
		{
			player->health = player->healthMax;
			player->mana = player->manaMax;
		}
	}
}

bool IOLoginData::savePlayerBasics(Player* player)
{
	auto db = Database::getInstance();

	std::string query = "UPDATE players SET "
		"lastlogin = " +
		std::to_string(player->lastLogin) +
		", "
		"lastip = " +
		std::to_string(player->lastIP);

	if (!player->isSaving() || !g_config.getBool(ConfigManager::SAVE_PLAYER_DATA))
	{
		query += " WHERE id = " + std::to_string(player->getGUID()) + db->getUpdateLimiter();
		return db->query(query);
	}

	query += ", level = " + std::to_string(std::max<uint32_t>(1, player->getLevel())) + ", group_id = " + std::to_string(player->groupId) +
		", health = " + std::to_string(player->health) + ", healthmax = " + std::to_string(player->healthMax) +
		", experience = " + std::to_string(player->getExperience()) +
		", lookbody = " + std::to_string(player->defaultOutfit.lookBody) +
		", lookfeet = " + std::to_string(player->defaultOutfit.lookFeet) +
		", lookhead = " + std::to_string(player->defaultOutfit.lookHead) +
		", looklegs = " + std::to_string(player->defaultOutfit.lookLegs) +
		", looktype = " + std::to_string(player->defaultOutfit.lookType) +
		", lookaddons = " + std::to_string(player->defaultOutfit.lookAddons) + ", maglevel = " + std::to_string(player->magLevel) +
		", mana = " + std::to_string(player->mana) + ", manamax = " + std::to_string(player->manaMax) +
		", manaspent = " + std::to_string(player->manaSpent) + ", soul = " + std::to_string(player->soul) +
		", town_id = " + std::to_string(player->town) + ", posx = " + std::to_string(player->getLoginPosition().x) +
		", posy = " + std::to_string(player->getLoginPosition().y) + ", posz = " + std::to_string(player->getLoginPosition().z) +
		", cap = " + std::to_string(player->getCapacity()) + ", sex = " + std::to_string(player->sex) +
		", balance = " + std::to_string(player->balance) + ", stamina = " + std::to_string(player->getStamina());

	if (g_config.getBool(ConfigManager::RESET_SYSTEM_ENABLE))
	{
		query += ", reset = " + std::to_string(player->reset);
	}

	Skulls_t skull = g_config.getBool(ConfigManager::USE_BLACK_SKULL) ? player->getSkull() : SKULL_RED;
	query += ", skull = " + std::to_string(skull) + ", skulltime = " + std::to_string(player->getSkullEnd()) +
		", promotion = " + std::to_string(player->promotionLevel);

	if (g_config.getBool(ConfigManager::STORE_DIRECTION))
	{
		query += ", direction = " + std::to_string(player->getDirection());
	}

	if (!player->isVirtual())
	{
		std::string name = player->getName();
		std::string nameDescription = player->getNameDescription();
		if (!player->isAccountManager() && nameDescription.length() > name.length())
		{
			query += ", description = " + db->escapeString(nameDescription.substr(name.length()));
		}
	}

	query += " WHERE id = " + std::to_string(player->getGUID()) + db->getUpdateLimiter();
	return db->query(query);
}

bool IOLoginData::savePlayerConditions(Player* player)
{
	auto db = Database::getInstance();

	PropWriteStream propWriteStream;
	for (const auto& cond : player->conditions)
	{
		if (cond->getType() != CONDITION_LOGINPROTECTION &&
			(cond->isPersistent() || cond->getType() == CONDITION_GAMEMASTER || cond->getType() == CONDITION_MUTED))
		{
			if (!cond->serialize(propWriteStream))
				return false;

			propWriteStream.addByte(CONDITIONATTR_END);
		}
	}

	uint32_t conditionsSize = 0;
	const char* conditions = propWriteStream.getStream(conditionsSize);

	std::string query = "UPDATE players SET "
		"conditions = " +
		db->escapeBlob(conditions, conditionsSize) +
		", "
		"loss_experience = " +
		std::to_string(player->getLossPercent(LOSS_EXPERIENCE)) +
		", "
		"loss_mana = " +
		std::to_string(player->getLossPercent(LOSS_MANA)) +
		", "
		"loss_skills = " +
		std::to_string(player->getLossPercent(LOSS_SKILLS)) +
		", "
		"loss_containers = " +
		std::to_string(player->getLossPercent(LOSS_CONTAINERS)) +
		", "
		"loss_items = " +
		std::to_string(player->getLossPercent(LOSS_ITEMS)) +
		", "
		"lastlogout = " +
		std::to_string(player->getLastLogout()) + ", ";

	if (g_config.getBool(ConfigManager::BLESSINGS) && (player->isPremium() || !g_config.getBool(ConfigManager::BLESSING_ONLY_PREMIUM)))
	{
		query += "blessings = " + std::to_string(player->blessings) + ", pvp_blessing = " + (player->hasPVPBlessing() ? "1" : "0") + ", ";
	}

	query += "offlinetraining_time = " + std::to_string(player->getOfflineTrainingTime() / 1000) +
		", offlinetraining_skill = " + std::to_string(player->getOfflineTrainingSkill()) +
		", marriage = " + std::to_string(player->marriage) + ", ";

	if (g_config.getBool(ConfigManager::INGAME_GUILD_MANAGEMENT))
	{
		query += "guildnick = " + db->escapeString(player->guildNick) + ", rank_id = " + std::to_string(player->getRankId()) + ", ";
	}

	Vocation* tmpVoc = player->vocation;
	for (uint32_t i = 0; i <= player->promotionLevel; ++i)
	{
		tmpVoc = Vocations::getInstance()->getVocation(tmpVoc->getFromVocation());
	}

	query += "vocation = " + std::to_string(tmpVoc->getId()) + " WHERE id = " + std::to_string(player->getGUID()) + db->getUpdateLimiter();

	return db->query(query);
}

bool IOLoginData::savePlayerSkills(Player* player)
{
	for (int32_t i = SKILL_FIRST; i <= SKILL_LAST; ++i)
	{
		if (player->skills[i][SKILL_LEVEL] >= static_cast<uint64_t>(std::numeric_limits<int32_t>::max()) ||
			player->skills[i][SKILL_TRIES] > std::numeric_limits<uint32_t>::max())
		{
			std::clog << "[Error - IOLoginData::savePlayerSkills] Skill " << i
				<< " is outside the supported range for player " << player->getGUID() << "." << std::endl;
			return false;
		}
	}

	auto db = Database::getInstance();

	for (int32_t i = SKILL_FIRST; i <= SKILL_LAST; ++i)
	{
		std::string skillQuery = "UPDATE player_skills SET "
			"value = " +
			std::to_string(player->skills[i][SKILL_LEVEL]) +
			", "
			"count = " +
			std::to_string(player->skills[i][SKILL_TRIES]) +
			" WHERE player_id = " + std::to_string(player->getGUID()) + " AND skillid = " + std::to_string(i) +
			db->getUpdateLimiter();

		if (!db->query(skillQuery))
			return false;
	}

	return true;
}

bool IOLoginData::savePlayerSpells(Player* player)
{
	auto db = Database::getInstance();

	if (!db->query("DELETE FROM player_spells WHERE player_id = " + std::to_string(player->getGUID())))
		return false;

	if (player->learnedInstantSpellList.empty())
		return true;

	DBInsert stmt(db);
	stmt.setQuery("INSERT INTO player_spells (player_id, name) VALUES ");

	for (const auto& spell : player->learnedInstantSpellList)
	{
		std::string row = std::to_string(player->getGUID()) + "," + db->escapeString(spell);
		if (!stmt.addRow(row))
			return false;
	}

	if (!stmt.execute())
		return false;

	return true;
}

bool IOLoginData::savePlayerInventory(Player* player)
{
	auto db = Database::getInstance();

	if (!db->query("DELETE FROM player_items WHERE player_id = " + std::to_string(player->getGUID())))
		return false;

	ItemBlockList itemList;
	for (int32_t slotId = 1; slotId < 11; ++slotId)
	{
		if (Item* item = player->inventory[slotId])
		{
			itemList.push_back(itemBlock(slotId, item));
		}
	}

	if (itemList.empty())
		return true;

	DBInsert stmt(db);
	stmt.setQuery("INSERT INTO player_items (player_id, pid, sid, itemtype, count, attributes, serial) VALUES ");

	if (!saveItems(player, itemList, stmt))
		return false;

	return true;
}

bool IOLoginData::savePlayerDepot(Player* player)
{
	return writePlayerDepot(player, ItemList());
}

bool IOLoginData::saveHouseDeliveryDepotInTransaction(Player* player, const ItemList& deliveries)
{
	if (!player || !player->isVirtual() || g_game.getPlayerByGuid(player->getGUID()))
	{
		std::clog << "[Error - IOLoginData::saveHouseDeliveryDepotInTransaction] Owner must be offline." << std::endl;
		return false;
	}

	if (!player->houseDeliveryDepotComplete)
	{
		std::clog << "[Error - IOLoginData::saveHouseDeliveryDepotInTransaction] Depot was not loaded completely for player "
			<< player->getName() << std::endl;
		return false;
	}

	std::unordered_set<Item*> seen;
	for (Item* item : deliveries)
	{
		if (!item || !item->getContainer() || item->getParent() || !seen.insert(item).second ||
			std::find(player->houseDeliveryQueue.begin(), player->houseDeliveryQueue.end(), item) != player->houseDeliveryQueue.end())
		{
			std::clog << "[Error - IOLoginData::saveHouseDeliveryDepotInTransaction] Invalid delivery for player " << player->getName()
				<< std::endl;
			return false;
		}
	}

	return writePlayerDepot(player, deliveries);
}

bool IOLoginData::writePlayerDepot(Player* player, const ItemList& deliveries)
{
	auto db = Database::getInstance();

	if (!db->query("DELETE FROM player_depotitems WHERE player_id = " + std::to_string(player->getGUID())))
		return false;

	ItemBlockList itemList;
	for (auto& depot : player->depots)
	{
		itemList.push_back(itemBlock(depot.first, depot.second.first));
	}

	for (Item* backpack : player->houseDeliveryQueue)
		itemList.push_back(itemBlock(HOUSE_DELIVERY_QUEUE_PID, backpack));

	for (Item* backpack : deliveries)
		itemList.push_back(itemBlock(HOUSE_DELIVERY_QUEUE_PID, backpack));

	if (itemList.empty())
		return true;

	DBInsert stmt(db);
	stmt.setQuery("INSERT INTO player_depotitems (player_id, pid, sid, itemtype, count, attributes, serial) VALUES ");

	if (!saveItems(player, itemList, stmt))
		return false;

	return true;
}

bool IOLoginData::savePlayerStorage(Player* player)
{
	auto db = Database::getInstance();

	if (!db->query("DELETE FROM player_storage WHERE player_id = " + std::to_string(player->getGUID())))
		return false;

	player->generateReservedStorage();

	DBInsert stmt(db);
	stmt.setQuery("INSERT INTO player_storage (player_id, `key`, `value`) VALUES ");

	for (auto cit = player->getStorageBegin(); cit != player->getStorageEnd(); ++cit)
	{
		std::string row = std::to_string(player->getGUID()) + "," + db->escapeString(cit->first) + "," + db->escapeString(cit->second);

		if (!stmt.addRow(row))
			return false;
	}

	if (!stmt.execute())
		return false;

	return true;
}

bool IOLoginData::savePlayerGuildInvites(Player* player)
{
	auto db = Database::getInstance();

	if (!g_config.getBool(ConfigManager::INGAME_GUILD_MANAGEMENT))
		return true;

	if (!db->query("DELETE FROM guild_invites WHERE player_id = " + std::to_string(player->getGUID())))
		return false;

	DBInsert stmt(db);
	stmt.setQuery("INSERT INTO guild_invites (player_id, guild_id) VALUES ");

	for (auto it = player->invitationsList.begin(); it != player->invitationsList.end();)
	{
		if (!IOGuild::getInstance()->guildExists(*it))
		{
			it = player->invitationsList.erase(it);
			continue;
		}

		std::string row = std::to_string(player->getGUID()) + "," + std::to_string(*it);
		if (!stmt.addRow(row))
			return false;

		++it;
	}

	if (!stmt.execute())
		return false;

	return true;
}

bool IOLoginData::savePlayerVIP(Player* player)
{
	auto db = Database::getInstance();
	DBInsert stmt(db);

	if (!g_config.getBool(ConfigManager::VIPLIST_PER_PLAYER))
	{
		if (!db->query("DELETE FROM account_viplist WHERE account_id = " + std::to_string(player->getAccount()) +
			" AND world_id = " + std::to_string(g_config.getNumber(ConfigManager::WORLD_ID))))
			return false;

		stmt.setQuery("INSERT INTO account_viplist (account_id, world_id, player_id) VALUES ");
	}
	else
	{
		if (!db->query("DELETE FROM player_viplist WHERE player_id = " + std::to_string(player->getGUID())))
			return false;

		stmt.setQuery("INSERT INTO player_viplist (player_id, vip_id) VALUES ");
	}

	for (auto vid : player->VIPList)
	{
		if (!playerExists(vid, false, false))
			continue;

		std::string row;
		if (!g_config.getBool(ConfigManager::VIPLIST_PER_PLAYER))
		{
			row = std::to_string(player->getAccount()) + "," + std::to_string(g_config.getNumber(ConfigManager::WORLD_ID)) + "," +
				std::to_string(vid);
		}
		else
		{
			row = std::to_string(player->getGUID()) + "," + std::to_string(vid);
		}

		if (!stmt.addRow(row))
			return false;
	}

	if (!stmt.execute())
		return false;

	return true;
}

bool IOLoginData::savePlayerAutoloot(Player* player)
{
	auto db = Database::getInstance();

	if (!g_config.getBool(ConfigManager::AUTOLOOT_ENABLE_SYSTEM))
		return true;

	if (!db->query("DELETE FROM player_autoloot WHERE player_id = " + std::to_string(player->getGUID())))
		return false;

	std::list<uint16_t> autoLootList = player->getAutoLoot();
	PropWriteStream PWS_AutoLoot;
	for (uint16_t loot : autoLootList)
	{
		PWS_AutoLoot.addShort(loot);
	}

	uint32_t PWS_Size = 0;
	const char* autoLoot = PWS_AutoLoot.getStream(PWS_Size);

	DBInsert stmt(db);
	stmt.setQuery("INSERT INTO player_autoloot (player_id, autoloot_list) VALUES ");

	std::string row = std::to_string(player->getGUID()) + "," + db->escapeBlob(autoLoot, PWS_Size);
	if (!stmt.addRow(row))
		return false;

	if (!stmt.execute())
		return false;

	return true;
}

bool IOLoginData::savePlayerItems(Player* player)
{
	if (!player)
	{
		return false;
	}

	auto db = Database::getInstance();
	DBInsert stmt(db);
	DBTransaction trans(db);
	if (!trans.begin())
		return false;

	if (!db->query("DELETE FROM player_items WHERE player_id = " + std::to_string(player->getGUID())))
		return false;

	ItemBlockList itemList;
	for (int32_t slotId = 1; slotId < 11; ++slotId)
	{
		if (Item* item = player->inventory[slotId])
		{
			itemList.push_back(itemBlock(slotId, item));
		}
	}

	stmt.setQuery("INSERT INTO player_items (player_id, pid, sid, itemtype, count, attributes, serial) VALUES ");
	if (!saveItems(player, itemList, stmt))
		return false;

	itemList.clear();

	for (auto& depot : player->depots)
	{
		itemList.push_back(itemBlock(depot.first, depot.second.first));
	}

	for (Item* backpack : player->houseDeliveryQueue)
		itemList.push_back(itemBlock(HOUSE_DELIVERY_QUEUE_PID, backpack));

	if (!db->query("DELETE FROM player_depotitems WHERE player_id = " + std::to_string(player->getGUID())))
		return false;

	if (!itemList.empty())
	{
		stmt.setQuery("INSERT INTO player_depotitems (player_id, pid, sid, itemtype, count, attributes, serial) VALUES ");
		if (!saveItems(player, itemList, stmt))
			return false;

		itemList.clear();
	}

	if (!db->query("DELETE FROM player_storage WHERE player_id = " + std::to_string(player->getGUID())))
		return false;

	player->generateReservedStorage();
	stmt.setQuery("INSERT INTO player_storage (player_id, `key`, `value`) VALUES ");
	for (auto cit = player->getStorageBegin(); cit != player->getStorageEnd(); ++cit)
	{
		std::string row = std::to_string(player->getGUID()) + "," + db->escapeString(cit->first) + "," + db->escapeString(cit->second);

		if (!stmt.addRow(row))
			return false;
	}

	if (!stmt.execute())
		return false;

	return trans.commit();
}

bool IOLoginData::saveItems(const Player* player, const ItemBlockList& itemList, DBInsert& stmt)
{
	auto db = Database::getInstance();
	using Stack = std::pair<Container*, uint32_t>;
	std::list<Stack> stackList;

	int32_t runningId = 101;
	for (auto it = itemList.begin(); it != itemList.end(); ++it, ++runningId)
	{
		Item* item = it->second;
		const std::string serial = getSerial(item);
		if (serial.empty())
			return false;
		PropWriteStream propStream;
		item->serializeAttr(propStream);

		uint32_t attributesSize = 0;
		const char* attributes = propStream.getStream(attributesSize);

		std::string row = std::to_string(player->getGUID()) + "," + std::to_string(it->first) + "," + std::to_string(runningId) + "," +
			std::to_string(item->getID()) + "," + std::to_string(item->getPersistenceCount()) + "," +
			db->escapeBlob(attributes, attributesSize) + "," + db->escapeString(serial);

		if (!stmt.addRow(row))
			return false;

		if (Container* container = item->getContainer())
			stackList.push_back(Stack(container, runningId));
	}

	while (!stackList.empty())
	{
		Stack stack = stackList.front();
		stackList.pop_front();

		Container* container = stack.first;
		for (auto it = container->getItems(); it != container->getEnd(); ++it, ++runningId)
		{
			Item* item = *it;
			if (Container* subContainer = item->getContainer())
				stackList.push_back(Stack(subContainer, runningId));

			const std::string serial = getSerial(item);
			if (serial.empty())
				return false;
			PropWriteStream propStream;
			item->serializeAttr(propStream);

			uint32_t attributesSize = 0;
			const char* attributes = propStream.getStream(attributesSize);

			std::string row = std::to_string(player->getGUID()) + "," + std::to_string(stack.second) + "," + std::to_string(runningId) +
				"," + std::to_string(item->getID()) + "," + std::to_string(item->getPersistenceCount()) + "," +
				db->escapeBlob(attributes, attributesSize) + "," + db->escapeString(serial);

			if (!stmt.addRow(row))
				return false;
		}
	}

	return stmt.execute();
}

bool IOLoginData::playerStatement(Player* _player, uint16_t channelId, const std::string& text, uint32_t& statementId)
{
	auto db = Database::getInstance();
	std::string query = "INSERT INTO player_statements (player_id, channel_id, text, date) VALUES (" + std::to_string(_player->getGUID()) +
		", " + std::to_string(channelId) + ", " + db->escapeString(text) + ", " + std::to_string(time(nullptr)) + ")";

	if (!db->query(query))
		return false;

	statementId = db->getLastInsertId();
	return true;
}

bool IOLoginData::playerDeath(Player* _player, const DeathList& dl)
{
	auto db = Database::getInstance();
	DBTransaction trans(db);
	if (!trans.begin())
		return false;

	std::string query = "INSERT INTO player_deaths (player_id, date, level) VALUES (" + std::to_string(_player->getGUID()) + ", " +
		std::to_string(time(nullptr)) + ", " + std::to_string(_player->getLevel()) + ")";
	if (!db->query(query))
		return false;

	uint32_t i = 0;
	uint32_t size = dl.size();
	uint32_t tmp = g_config.getNumber(ConfigManager::DEATH_ASSISTS) + 1;
	if (size > tmp)
		size = tmp;

	DeathList wl;
	bool war = false;
	uint64_t deathId = db->getLastInsertId();

	for (auto it = dl.begin(); i < size && it != dl.end(); ++it, ++i)
	{
		std::string killersQuery = "INSERT INTO killers (death_id, final_hit, unjustified, war) VALUES (" + std::to_string(deathId) + ", " +
			std::to_string(it->isLast()) + ", " + std::to_string(it->isUnjustified()) + ", " +
			std::to_string(it->getWar().war) + ")";
		if (!db->query(killersQuery))
			return false;

		std::string name;
		uint64_t killId = db->getLastInsertId();

		if (it->isCreatureKill())
		{
			Creature* creature = it->getKillerCreature();
			Player* player = creature->getPlayer();
			if (creature->getMaster())
			{
				player = creature->getPlayerMaster();
				name = creature->getNameDescription();
			}

			if (player)
			{
				if (_player->isEnemy(player, false))
					wl.push_back(*it);

				std::string pkQuery = "INSERT INTO player_killers (kill_id, player_id) VALUES (" + std::to_string(killId) + ", " +
					std::to_string(player->getGUID()) + ")";
				if (!db->query(pkQuery))
					return false;
			}
			else
			{
				name = creature->getNameDescription();
			}
		}
		else
		{
			name = it->getKillerName();
		}

		if (!name.empty())
		{
			std::string envQuery =
				"INSERT INTO environment_killers (kill_id, name) VALUES (" + std::to_string(killId) + ", " + db->escapeString(name) + ")";
			if (!db->query(envQuery))
				return false;
		}
	}

	if (!wl.empty())
		IOGuild::getInstance()->frag(_player, deathId, wl, war);

	return trans.commit();
}

bool IOLoginData::playerMail(Creature* actor, const std::string& name, Item* item)
{
	if (!item || !item->getParent())
	{
		return false;
	}

	Player* player = g_game.getPlayerByNameEx(name);
	if (!player)
	{
		std::clog << "[Mail] Unable to load recipient: " << name << std::endl;
		return false;
	}

	Depot* depot = player->getInbox(true);
	if (depot && depot->size() >= depot->getMaxDepotLimit())
	{
		if (Player* sender = actor ? actor->getPlayer() : nullptr)
		{
			sender->sendTextMessage(MSG_STATUS_SMALL, "The recipient's inbox is full and cannot receive more items.");
		}

		if (player->isVirtual())
			delete player;

		return false;
	}

	if (!depot)
	{
		std::clog << "[Mail] Unable to create inbox for recipient: " << player->getName() << std::endl;
		if (player->isVirtual())
			delete player;

		return false;
	}

	const ReturnValue moveResult =
		g_game.internalMoveItem(actor, item->getParent(), depot, INDEX_WHEREEVER, item, item->getItemCount(), nullptr, FLAG_MAIL);
	if (moveResult != RET_NOERROR)
	{
		std::clog << "[Mail] Unable to move item to inbox for " << player->getName()
			<< ", return value: " << static_cast<int32_t>(moveResult) << std::endl;
		if (player->isVirtual())
			delete player;

		return false;
	}

	Item* stampedItem = g_game.transformItem(item, item->getID() == ITEM_PARCEL ? ITEM_PARCEL_STAMPED : ITEM_LETTER_STAMPED);
	if (!stampedItem)
	{
		std::clog << "[Mail] Unable to stamp item for " << player->getName() << std::endl;
		if (player->isVirtual())
			delete player;

		return false;
	}

	item = stampedItem;
	markMailReadOnly(item);
	bool result = true;
	bool opened = player->getContainerID(depot) != -1;

	Player* tmp = actor ? actor->getPlayer() : nullptr;

	CreatureEventList mailEvents = player->getCreatureEvents(CREATURE_EVENT_MAIL_RECEIVE);
	for (auto it = mailEvents.begin(); it != mailEvents.end(); ++it)
	{
		if (!(*it)->executeMail(player, tmp, item, opened) && result)
			result = false;
	}

	if (tmp)
	{
		mailEvents = tmp->getCreatureEvents(CREATURE_EVENT_MAIL_SEND);
		for (auto it = mailEvents.begin(); it != mailEvents.end(); ++it)
		{
			if (!(*it)->executeMail(tmp, player, item, opened) && result)
				result = false;
		}
	}

	if (player->isVirtual())
	{
		savePlayer(player);
		delete player;
	}

	return result;
}

bool IOLoginData::hasFlag(const std::string& name, PlayerFlags value)
{
	auto db = Database::getInstance();
	std::string query =
		"SELECT group_id FROM players WHERE name " + db->getStringComparer() + db->escapeString(name) + " AND deleted = 0 LIMIT 1";

	DBResultGuard result(db->storeQuery(query));
	if (!result.get())
		return false;

	Group* group = Groups::getInstance()->getGroup(result.get()->getDataInt("group_id"));
	return group && group->hasFlag(value);
}

bool IOLoginData::hasCustomFlag(const std::string& name, PlayerCustomFlags value)
{
	auto db = Database::getInstance();
	std::string query =
		"SELECT group_id FROM players WHERE name " + db->getStringComparer() + db->escapeString(name) + " AND deleted = 0 LIMIT 1";

	DBResultGuard result(db->storeQuery(query));
	if (!result.get())
		return false;

	Group* group = Groups::getInstance()->getGroup(result.get()->getDataInt("group_id"));
	return group && group->hasCustomFlag(value);
}

bool IOLoginData::hasCustomFlag(PlayerCustomFlags value, uint32_t guid)
{
	auto db = Database::getInstance();
	std::string query = "SELECT group_id FROM players WHERE id = " + std::to_string(guid) + " AND deleted = 0 LIMIT 1";

	DBResultGuard result(db->storeQuery(query));
	if (!result.get())
		return false;

	Group* group = Groups::getInstance()->getGroup(result.get()->getDataInt("group_id"));
	return group && group->hasCustomFlag(value);
}

bool IOLoginData::isPremium(uint32_t guid)
{
	if (g_config.getBool(ConfigManager::FREE_PREMIUM))
		return true;

	auto db = Database::getInstance();
	std::string query = "SELECT account_id, group_id FROM players WHERE id = " + std::to_string(guid) + " AND deleted = 0 LIMIT 1";

	DBResultGuard result(db->storeQuery(query));
	if (!result.get())
		return false;

	Group* group = Groups::getInstance()->getGroup(result.get()->getDataInt("group_id"));
	const uint32_t account = result.get()->getDataInt("account_id");

	if (group && group->hasFlag(PlayerFlag_IsAlwaysPremium))
		return true;

	query = "SELECT premdays FROM accounts WHERE id = " + std::to_string(account) + " LIMIT 1";
	DBResultGuard result2(db->storeQuery(query));
	if (!result2.get())
		return false;

	const uint32_t premium = result2.get()->getDataInt("premdays");
	return premium > 0;
}

bool IOLoginData::playerExists(uint32_t guid, bool multiworld, bool checkCache)
{
	if (checkCache)
	{
		auto it = nameCacheMap.find(guid);
		if (it != nameCacheMap.end())
			return true;
	}

	auto db = Database::getInstance();
	std::string query = "SELECT name FROM players WHERE id = " + std::to_string(guid) + " AND deleted = 0";

	if (!multiworld)
		query += " AND world_id = " + std::to_string(g_config.getNumber(ConfigManager::WORLD_ID));

	query += " LIMIT 1";

	DBResultGuard result(db->storeQuery(query));
	if (!result.get())
		return false;

	const std::string name = result.get()->getDataString("name");
	nameCacheMap[guid] = name;
	return true;
}

bool IOLoginData::playerExists(std::string& name, bool multiworld, bool checkCache)
{
	if (checkCache)
	{
		auto it = guidCacheMap.find(name);
		if (it != guidCacheMap.end())
		{
			name = it->first;
			return true;
		}
	}

	auto db = Database::getInstance();
	std::string query = "SELECT id, name FROM players WHERE LOWER(name) = LOWER(" + db->escapeString(name) + ") AND deleted = 0";

	if (!multiworld)
		query += " AND world_id = " + std::to_string(g_config.getNumber(ConfigManager::WORLD_ID));

	query += " LIMIT 1";

	DBResultGuard result(db->storeQuery(query));
	if (!result.get())
		return false;

	name = result.get()->getDataString("name");
	guidCacheMap[name] = result.get()->getDataInt("id");
	return true;
}

bool IOLoginData::getNameByGuid(uint32_t guid, std::string& name, bool multiworld)
{
	auto it = nameCacheMap.find(guid);
	if (it != nameCacheMap.end())
	{
		name = it->second;
		return true;
	}

	auto db = Database::getInstance();
	std::string query = "SELECT name FROM players WHERE id = " + std::to_string(guid) + " AND deleted = 0";

	if (!multiworld)
		query += " AND world_id = " + std::to_string(g_config.getNumber(ConfigManager::WORLD_ID));

	query += " LIMIT 1";

	DBResultGuard result(db->storeQuery(query));
	if (!result.get())
		return false;

	name = result.get()->getDataString("name");
	nameCacheMap[guid] = name;
	return true;
}

bool IOLoginData::storeNameByGuid(uint32_t guid)
{
	auto it = nameCacheMap.find(guid);
	if (it != nameCacheMap.end())
		return true;

	auto db = Database::getInstance();
	std::string query = "SELECT name FROM players WHERE id = " + std::to_string(guid) + " AND deleted = 0 LIMIT 1";

	DBResultGuard result(db->storeQuery(query));
	if (!result.get())
		return false;

	nameCacheMap[guid] = result.get()->getDataString("name");
	return true;
}

bool IOLoginData::getGuidByName(uint32_t& guid, std::string& name, bool multiworld)
{
	auto it = guidCacheMap.find(name);
	if (it != guidCacheMap.end())
	{
		name = it->first;
		guid = it->second;
		return true;
	}

	auto db = Database::getInstance();
	std::string query = "SELECT name, id FROM players WHERE name " + db->getStringComparer() + db->escapeString(name) + " AND deleted = 0";

	if (!multiworld)
		query += " AND world_id = " + std::to_string(g_config.getNumber(ConfigManager::WORLD_ID));

	query += " LIMIT 1";

	DBResultGuard result(db->storeQuery(query));
	if (!result.get())
		return false;

	name = result.get()->getDataString("name");
	guid = result.get()->getDataInt("id");
	guidCacheMap[name] = guid;
	return true;
}

bool IOLoginData::getGuidByNameEx(uint32_t& guid, bool& specialVip, std::string& name)
{
	auto db = Database::getInstance();
	std::string query = "SELECT id, name, group_id FROM players WHERE name " + db->getStringComparer() + db->escapeString(name) +
		" AND deleted = 0 AND world_id = " + std::to_string(g_config.getNumber(ConfigManager::WORLD_ID)) + " LIMIT 1";

	DBResultGuard result(db->storeQuery(query));
	if (!result.get())
		return false;

	guid = result.get()->getDataInt("id");
	name = result.get()->getDataString("name");

	if (Group* group = Groups::getInstance()->getGroup(result.get()->getDataInt("group_id")))
		specialVip = group->hasFlag(PlayerFlag_SpecialVIP);

	return true;
}

bool IOLoginData::changeName(uint32_t guid, const std::string& newName, const std::string& oldName)
{
	auto db = Database::getInstance();
	std::string query = "INSERT INTO player_namelocks (player_id, name, new_name, date) VALUES (" + std::to_string(guid) + ", " +
		db->escapeString(oldName) + ", " + db->escapeString(newName) + ", " + std::to_string(time(nullptr)) + ")";
	if (!db->query(query))
		return false;

	query = "UPDATE players SET name = " + db->escapeString(newName) + " WHERE id = " + std::to_string(guid) + db->getUpdateLimiter();
	if (!db->query(query))
		return false;

	auto it = guidCacheMap.find(oldName);
	if (it != guidCacheMap.end())
	{
		guidCacheMap.erase(it);
		guidCacheMap[newName] = guid;
	}

	nameCacheMap[guid] = newName;
	return true;
}

bool IOLoginData::createCharacter(uint32_t accountId, const std::string& characterName, int32_t vocationId, uint16_t sex, uint32_t worldId)
{
	auto db = Database::getInstance();
	std::string query = "SELECT id FROM players WHERE name " + db->getStringComparer() + db->escapeString(characterName) + " LIMIT 1";

	DBResultGuard result(db->storeQuery(query));
	if (result.get())
		return false;

	Vocation* vocation = Vocations::getInstance()->getVocation(vocationId);
	Vocation* rookVoc = Vocations::getInstance()->getVocation(0);

	uint16_t healthMax = 150, manaMax = 0, capMax = 400, lookType = (sex % 2 ? 128 : 136);
	uint32_t level = g_config.getNumber(ConfigManager::START_LEVEL);
	uint32_t tmpLevel = std::min<uint32_t>(7, level - 1);
	uint64_t exp = (level > 1 ? Player::getExpForLevel(level) : 0);

	if (tmpLevel > 0)
	{
		healthMax += rookVoc->getGain(GAIN_HEALTH) * tmpLevel;
		manaMax += rookVoc->getGain(GAIN_MANA) * tmpLevel;
		capMax += rookVoc->getGainCap() * tmpLevel;

		if (level > 8)
		{
			tmpLevel = level - 8;
			healthMax += vocation->getGain(GAIN_HEALTH) * tmpLevel;
			manaMax += vocation->getGain(GAIN_MANA) * tmpLevel;
			capMax += vocation->getGainCap() * tmpLevel;
		}
	}

	query = "INSERT INTO players (id, name, world_id, group_id, account_id, level, vocation, health, healthmax, experience, "
		"lookbody, lookfeet, lookhead, looklegs, looktype, lookaddons, maglevel, mana, manamax, manaspent, soul, town_id, "
		"posx, posy, posz, conditions, cap, sex, lastlogin, lastip, skull, skulltime, save, rank_id, guildnick, lastlogout, "
		"blessings, online) VALUES (NULL, " +
		db->escapeString(characterName) + ", " + std::to_string(worldId) + ", 1, " + std::to_string(accountId) + ", " +
		std::to_string(level) + ", " + std::to_string(vocationId) + ", " + std::to_string(healthMax) + ", " +
		std::to_string(healthMax) + ", " + std::to_string(exp) + ", 68, 76, 78, 39, " + std::to_string(lookType) + ", 0, " +
		std::to_string(g_config.getNumber(ConfigManager::START_MAGICLEVEL)) + ", " + std::to_string(manaMax) + ", " +
		std::to_string(manaMax) + ", 0, 100, " + std::to_string(g_config.getNumber(ConfigManager::SPAWNTOWN_ID)) + ", " +
		std::to_string(g_config.getNumber(ConfigManager::SPAWNPOS_X)) + ", " +
		std::to_string(g_config.getNumber(ConfigManager::SPAWNPOS_Y)) + ", " +
		std::to_string(g_config.getNumber(ConfigManager::SPAWNPOS_Z)) + ", 0, " + std::to_string(capMax) + ", " + std::to_string(sex) +
		", 0, 0, 0, 0, 1, 0, '', 0, 0, 0)";

	return db->query(query);
}

DeleteCharacter_t IOLoginData::deleteCharacter(uint32_t accountId, const std::string& characterName)
{
	if (g_game.getPlayerByName(characterName))
		return DELETE_ONLINE;

	auto db = Database::getInstance();
	DBTransaction trans(db);
	if (!trans.begin())
		return DELETE_INTERNAL;

	std::string query = "SELECT id FROM players WHERE name " + db->getStringComparer() + db->escapeString(characterName) +
		" AND account_id = " + std::to_string(accountId) + " AND deleted = 0 LIMIT 1";

	DBResultGuard result(db->storeQuery(query));
	if (!result.get())
		return DELETE_INTERNAL;

	uint32_t id = result.get()->getDataInt("id");

	if (Houses::getInstance()->getHouseByPlayerId(id))
		return DELETE_HOUSE;

	if (IOGuild::getInstance()->getGuildLevel(id) == 3)
		return DELETE_LEADER;

	query = "UPDATE players SET deleted = " + std::to_string(time(nullptr)) + " WHERE id = " + std::to_string(id) + db->getUpdateLimiter();
	if (!db->query(query))
		return DELETE_INTERNAL;

	if (!db->query("DELETE FROM guild_invites WHERE player_id = " + std::to_string(id)))
		return DELETE_INTERNAL;

	if (!db->query("DELETE FROM player_viplist WHERE vip_id = " + std::to_string(id)))
		return DELETE_INTERNAL;

	for (auto& it : Player::autoList)
	{
		auto vipIt = it.second->VIPList.find(id);
		if (vipIt != it.second->VIPList.end())
			it.second->VIPList.erase(vipIt);
	}

	guidCacheMap.erase(characterName);
	nameCacheMap.erase(id);

	return trans.commit() ? DELETE_SUCCESS : DELETE_INTERNAL;
}

uint32_t IOLoginData::getLevel(uint32_t guid) const
{
	auto db = Database::getInstance();
	std::string query = "SELECT level FROM players WHERE id = " + std::to_string(guid) + " AND deleted = 0 LIMIT 1";

	DBResultGuard result(db->storeQuery(query));
	if (!result.get())
		return 0;

	return result.get()->getDataInt("level");
}

uint32_t IOLoginData::getLastIP(uint32_t guid) const
{
	auto db = Database::getInstance();
	std::string query = "SELECT lastip FROM players WHERE id = " + std::to_string(guid) + " AND deleted = 0 LIMIT 1";

	DBResultGuard result(db->storeQuery(query));
	if (!result.get())
		return 0;

	return result.get()->getDataInt("lastip");
}

uint32_t IOLoginData::getLastIPByName(const std::string& name) const
{
	auto db = Database::getInstance();
	std::string query =
		"SELECT lastip FROM players WHERE name " + db->getStringComparer() + db->escapeString(name) + " AND deleted = 0 LIMIT 1";

	DBResultGuard result(db->storeQuery(query));
	if (!result.get())
		return 0;

	return result.get()->getDataInt("lastip");
}

uint32_t IOLoginData::getAccountIdByName(const std::string& name) const
{
	auto db = Database::getInstance();
	std::string query =
		"SELECT account_id FROM players WHERE name " + db->getStringComparer() + db->escapeString(name) + " AND deleted = 0 LIMIT 1";

	DBResultGuard result(db->storeQuery(query));
	if (!result.get())
		return 0;

	return result.get()->getDataInt("account_id");
}

bool IOLoginData::getUnjustifiedDates(uint32_t guid, std::vector<time_t>& dateList, time_t _time)
{
	auto db = Database::getInstance();
	uint32_t maxLength =
		std::max(g_config.getNumber(ConfigManager::FRAG_THIRD_LIMIT),
			std::max(g_config.getNumber(ConfigManager::FRAG_SECOND_LIMIT), g_config.getNumber(ConfigManager::FRAG_LIMIT)));

	std::string query = "SELECT pd.date FROM player_killers pk "
		"LEFT JOIN killers k ON pk.kill_id = k.id "
		"LEFT JOIN player_deaths pd ON k.death_id = pd.id "
		"WHERE pk.player_id = " +
		std::to_string(guid) + " AND k.unjustified = 1 AND pd.date >= " + std::to_string(_time - maxLength) +
		" AND k.war = 0";

	DBResultGuard result(db->storeQuery(query));
	if (!result.get())
		return false;

	do
	{
		dateList.push_back(static_cast<time_t>(result.get()->getDataInt("date")));
	} while (result.get()->next());

	return true;
}

bool IOLoginData::getDefaultTownByName(const std::string& name, uint32_t& townId)
{
	auto db = Database::getInstance();
	std::string query =
		"SELECT town_id FROM players WHERE name " + db->getStringComparer() + db->escapeString(name) + " AND deleted = 0 LIMIT 1";

	DBResultGuard result(db->storeQuery(query));
	if (!result.get())
		return false;

	townId = result.get()->getDataInt("town_id");
	return true;
}

bool IOLoginData::updatePremiumDays()
{
	auto db = Database::getInstance();
	DBTransaction trans(db);
	if (!trans.begin())
		return false;

	std::string query = "SELECT id FROM accounts WHERE lastday <= " + std::to_string(time(nullptr) - 86400);

	DBResultGuard result(db->storeQuery(query));
	if (!result.get())
		return false;

	do
	{
		Account account = loadAccount(result.get()->getDataInt("id"), true);
		removePremium(account);
	} while (result.get()->next());

	return trans.commit();
}

bool IOLoginData::updateOnlineStatus(uint32_t guid, bool login)
{
	auto db = Database::getInstance();
	uint16_t value = login;

	if (g_config.getNumber(ConfigManager::ALLOW_CLONES))
	{
		std::string query = "SELECT online FROM players WHERE id = " + std::to_string(guid) + " AND deleted = 0 LIMIT 1";

		DBResultGuard result(db->storeQuery(query));
		if (!result.get())
			return false;

		value = result.get()->getDataInt("online");
		if (login)
			value++;
		else if (value > 0)
			value--;
	}

	std::string query =
		"UPDATE players SET online = " + std::to_string(value) + " WHERE id = " + std::to_string(guid) + db->getUpdateLimiter();

	return db->query(query);
}

void IOLoginData::increaseBankBalance(uint32_t guid, uint64_t bankBalance)
{
	auto db = Database::getInstance();
	std::string query = "UPDATE players SET balance = balance + " + std::to_string(bankBalance) + " WHERE id = " + std::to_string(guid);

	db->query(query);
}
