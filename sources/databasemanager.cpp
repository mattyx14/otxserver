/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * DatabaseManager: manages schema versioning, upgrades,
 * supplemental tables, triggers, and encryption settings.
 * With nullptr, auto, static_cast, and consistent logging.
 */

#include "otpch.h"
#include "enums.h"
#include <iostream>
#include <sstream>
#include <vector>
#include <ctime>

#include "databasemanager.h"
#include "tools.h"
#include "utils.h"
#include "configmanager.h"

extern ConfigManager g_config;

static bool ensureDb(Database*& db)
{
	db = Database::getInstance();
	return db != nullptr;
}

bool DatabaseManager::optimizeTables()
{
	Database* db = nullptr;
	if (!ensureDb(db))
		return false;

	std::ostringstream query;
	query << "SELECT `TABLE_NAME` FROM `information_schema`.`tables` WHERE `TABLE_SCHEMA` = "
		<< db->escapeString(g_config.getString(ConfigManager::SQL_DB)) << " AND `DATA_FREE` > 0;";

	DBResult* result = db->storeQuery(query.str());
	if (!result)
		return false;

	bool optimized = true;

	do
	{
		std::string tbl = result->getDataString("TABLE_NAME");
		std::clog << "> Optimizing table: " << tbl << "... ";
		std::ostringstream q;
		q << "OPTIMIZE TABLE `" << tbl << "`;";
		const bool success = db->query(q.str());
		optimized = optimized && success;
		std::clog << (success ? "[success]" : "[failure]") << std::endl;
	} while (result->next());

	result->free();
	return optimized;
}

bool DatabaseManager::triggerExists(const std::string& trigger)
{
	Database* db = nullptr;
	if (!ensureDb(db))
		return false;

	std::ostringstream query;
	query << "SELECT TRIGGER_NAME FROM information_schema.triggers "
		<< "WHERE TRIGGER_SCHEMA = " << db->escapeString(g_config.getString(ConfigManager::SQL_DB))
		<< " AND TRIGGER_NAME = " << db->escapeString(trigger) << ";";

	DBResult* result = db->storeQuery(query.str());
	if (!result)
		return false;

	result->free();
	return true;
}

bool DatabaseManager::tableExists(const std::string& table)
{
	Database* db = nullptr;
	if (!ensureDb(db))
		return false;

	std::ostringstream query;
	query << "SHOW TABLES LIKE " << db->escapeString(table) << ";";
	DBResult* result = db->storeQuery(query.str());
	if (!result)
		return false;

	result->free();
	return true;
}

bool DatabaseManager::isDatabaseSetup()
{
	Database* db = nullptr;
	if (!ensureDb(db))
		return false;

	DBResult* result = db->storeQuery("SHOW TABLES;");
	if (!result)
		return false;

	result->free();
	return true;
}

int32_t DatabaseManager::getDatabaseVersion()
{
	if (!tableExists("server_config"))
		return 0;

	int32_t value = 0;
	if (getDatabaseConfig("db_version", value))
		return value;

	std::clog << "> server_config present but db_version missing. Initializing to 0..." << std::endl;
	registerDatabaseConfig("db_version", 0);
	return 0;
}

void DatabaseManager::checkSupplementalTables()
{
	Database* db = nullptr;
	if (!ensureDb(db))
		return;

	if (!tableExists("account_viplist"))
	{
		if (!db->query("CREATE TABLE IF NOT EXISTS `account_viplist` ("
			"`account_id` INT NOT NULL,"
			"`world_id` TINYINT(2) UNSIGNED NOT NULL DEFAULT 0,"
			"`player_id` INT NOT NULL,"
			"PRIMARY KEY (`account_id`,`world_id`,`player_id`),"
			"KEY `idx_account_vip_player` (`player_id`),"
			"FOREIGN KEY (`account_id`) REFERENCES `accounts` (`id`) ON DELETE CASCADE,"
			"FOREIGN KEY (`player_id`) REFERENCES `players` (`id`) ON DELETE CASCADE"
			") ENGINE=InnoDB DEFAULT CHARSET=utf8;"))
		{
			std::clog << "[Error - DatabaseManager::checkSupplementalTables] Failed to create account VIP table." << std::endl;
		}
	}

	if (!tableExists("player_viplist"))
	{
		if (!db->query("CREATE TABLE IF NOT EXISTS `player_viplist` ("
			"`player_id` INT NOT NULL,"
			"`vip_id` INT NOT NULL,"
			"UNIQUE (`player_id`,`vip_id`),"
			"KEY (`player_id`), KEY (`vip_id`),"
			"FOREIGN KEY (`player_id`) REFERENCES `players` (`id`) ON DELETE CASCADE,"
			"FOREIGN KEY (`vip_id`) REFERENCES `players` (`id`) ON DELETE CASCADE"
			") ENGINE=InnoDB DEFAULT CHARSET=utf8;"))
		{
			std::clog << "[Error - DatabaseManager::checkSupplementalTables] Failed to create player VIP table." << std::endl;
		}
	}

	if (!tableExists("player_autoloot"))
	{
		if (!db->query("CREATE TABLE IF NOT EXISTS `player_autoloot` ("
			"`player_id` INT NOT NULL,"
			"`autoloot_list` LONGBLOB NOT NULL,"
			"PRIMARY KEY (`player_id`),"
			"FOREIGN KEY (`player_id`) REFERENCES `players` (`id`) ON DELETE CASCADE"
			") ENGINE=InnoDB DEFAULT CHARSET=utf8;"))
		{
			std::clog << "[Error - DatabaseManager::checkSupplementalTables] Failed to create autoloot table." << std::endl;
		}
	}

	if (!tableExists("player_xlog_sessions"))
	{
		db->query("CREATE TABLE IF NOT EXISTS `player_xlog_sessions` ("
			"`id` BIGINT UNSIGNED NOT NULL AUTO_INCREMENT,"
			"`player_id` INT UNSIGNED NOT NULL,"
			"`world_id` INT UNSIGNED NOT NULL,"
			"PRIMARY KEY (`id`),"
			"KEY `idx_player_world` (`player_id`, `world_id`)"
			") ENGINE=InnoDB DEFAULT CHARSET=utf8;");
	}

	if (!tableExists("house_purchase_reservations"))
	{
		if (!db->query("CREATE TABLE IF NOT EXISTS `house_purchase_reservations` ("
			"`world_id` TINYINT UNSIGNED NOT NULL,"
			"`house_id` INT UNSIGNED NOT NULL,"
			"`buyer_id` INT NOT NULL,"
			"`account_id` INT NOT NULL,"
			"`guild_id` INT UNSIGNED NOT NULL DEFAULT 0,"
			"`amount` BIGINT UNSIGNED NOT NULL,"
			"PRIMARY KEY (`world_id`,`house_id`),"
			"UNIQUE KEY `uniq_house_purchase_buyer` (`world_id`,`buyer_id`),"
			"KEY `idx_house_purchase_account` (`world_id`,`account_id`),"
			"FOREIGN KEY (`house_id`,`world_id`) REFERENCES `houses` (`id`,`world_id`) ON DELETE RESTRICT,"
			"FOREIGN KEY (`buyer_id`) REFERENCES `players` (`id`) ON DELETE RESTRICT"
			") ENGINE=InnoDB;"))
		{
			std::clog << "[Error - DatabaseManager::checkSupplementalTables] Failed to create house purchase reservations table."
				<< std::endl;
		}
	}

	if (!tableExists("house_sale_offers"))
	{
		if (!db->query("CREATE TABLE IF NOT EXISTS `house_sale_offers` ("
			"`world_id` TINYINT UNSIGNED NOT NULL,"
			"`house_id` INT UNSIGNED NOT NULL,"
			"`seller_id` INT NOT NULL,"
			"`buyer_id` INT NULL,"
			"`price` BIGINT UNSIGNED NOT NULL,"
			"`state` TINYINT UNSIGNED NOT NULL,"
			"PRIMARY KEY (`world_id`,`house_id`),"
			"KEY `idx_house_sale_buyer_state` (`world_id`,`buyer_id`,`state`),"
			"FOREIGN KEY (`house_id`,`world_id`) REFERENCES `houses` (`id`,`world_id`) ON DELETE RESTRICT,"
			"FOREIGN KEY (`seller_id`) REFERENCES `players` (`id`) ON DELETE RESTRICT,"
			"FOREIGN KEY (`buyer_id`) REFERENCES `players` (`id`) ON DELETE RESTRICT"
			") ENGINE=InnoDB;"))
		{
			std::clog << "[Error - DatabaseManager::checkSupplementalTables] Failed to create house sale offers table." << std::endl;
		}
	}
}

bool DatabaseManager::ensureGuildRankOrder()
{
	Database* db = nullptr;
	if (!ensureDb(db))
		return false;

	const std::string inspection =
		"SELECT COUNT(*) AS `columns`, COALESCE(SUM(DATA_TYPE = 'int' AND COLUMN_TYPE LIKE '%unsigned%' "
		"AND EXTRA NOT LIKE '%GENERATED%' AND IS_NULLABLE = 'NO' AND COLUMN_DEFAULT = '0'), 0) AS `valid` FROM information_schema.COLUMNS "
		"WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = 'guild_ranks' AND COLUMN_NAME = 'display_order'";

	DBResult* result = db->storeQuery(inspection);
	if (!result)
	{
		std::clog << "[Error - DatabaseManager::ensureGuildRankOrder] Cannot inspect guild rank order column." << std::endl;
		return false;
	}

	const int64_t columns = result->getDataLong("columns");
	const int64_t valid = result->getDataLong("valid");
	result->free();

	if (columns == 1 && valid == 1)
		return true;

	if (columns != 0)
	{
		std::clog << "[Error - DatabaseManager::ensureGuildRankOrder] Existing display_order column has an incompatible definition."
			<< std::endl;
		return false;
	}

	if (!db->query("ALTER TABLE `guild_ranks` ADD COLUMN `display_order` INT UNSIGNED NOT NULL DEFAULT 0"))
	{
		std::clog << "[Error - DatabaseManager::ensureGuildRankOrder] Cannot add guild rank order column." << std::endl;
		return false;
	}

	result = db->storeQuery(inspection);
	if (!result)
	{
		std::clog << "[Error - DatabaseManager::ensureGuildRankOrder] Cannot verify guild rank order column." << std::endl;
		return false;
	}

	const bool verified = result->getDataLong("columns") == 1 && result->getDataLong("valid") == 1;
	result->free();

	if (!verified)
		std::clog << "[Error - DatabaseManager::ensureGuildRankOrder] Guild rank order column could not be verified." << std::endl;

	return verified;
}

bool DatabaseManager::ensureGuildRankDefault()
{
	Database* db = nullptr;
	if (!ensureDb(db))
		return false;

	const std::string inspection =
		"SELECT COUNT(*) AS `columns`, COALESCE(SUM(DATA_TYPE = 'tinyint' AND COLUMN_TYPE NOT LIKE '%unsigned%' "
		"AND EXTRA NOT LIKE '%GENERATED%' AND IS_NULLABLE = 'NO' AND COLUMN_DEFAULT = '0'), 0) AS `valid` FROM information_schema.COLUMNS "
		"WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = 'guild_ranks' AND COLUMN_NAME = 'is_default'";

	DBResult* result = db->storeQuery(inspection);
	if (!result)
	{
		std::clog << "[Error - DatabaseManager::ensureGuildRankDefault] Cannot inspect guild rank column." << std::endl;
		return false;
	}

	const int64_t columns = result->getDataLong("columns");
	const int64_t valid = result->getDataLong("valid");
	result->free();

	if (columns == 1 && valid == 1)
		return true;

	if (columns != 0)
	{
		std::clog << "[Error - DatabaseManager::ensureGuildRankDefault] Existing is_default column has an incompatible definition."
			<< std::endl;
		return false;
	}

	if (!db->query("ALTER TABLE `guild_ranks` ADD COLUMN `is_default` TINYINT NOT NULL DEFAULT 0"))
	{
		std::clog << "[Error - DatabaseManager::ensureGuildRankDefault] Cannot add guild rank default column." << std::endl;
		return false;
	}

	result = db->storeQuery(inspection);
	if (!result)
		return false;

	const bool verified = result->getDataLong("columns") == 1 && result->getDataLong("valid") == 1;
	result->free();

	if (!verified)
		std::clog << "[Error - DatabaseManager::ensureGuildRankDefault] Guild rank column could not be verified." << std::endl;

	return verified;
}

bool DatabaseManager::ensureHouseTransactionTables()
{
	Database* db = nullptr;
	if (!ensureDb(db))
		return false;

	const char* tables[] = {
		"players", "houses", "house_lists", "house_purchase_reservations",
		"house_sale_offers", "tiles", "tile_items", "player_depotitems",
		"player_items", "player_skills", "player_spells", "player_storage",
		"guild_invites", "account_viplist", "player_viplist", "player_autoloot"
	};

	for (const char* table : tables)
	{
		std::ostringstream query;
		query << "SELECT COUNT(*) AS `valid` FROM information_schema.TABLES WHERE TABLE_SCHEMA = DATABASE() "
			<< "AND TABLE_NAME = " << db->escapeString(table) << " AND TABLE_TYPE = 'BASE TABLE' AND ENGINE = 'InnoDB'";

		DBResult* result = db->storeQuery(query.str());
		if (!result)
		{
			std::clog << "[Error - DatabaseManager::ensureHouseTransactionTables] Cannot inspect table " << table << std::endl;
			return false;
		}

		const bool valid = result->getDataLong("valid") == 1;
		result->free();

		if (!valid)
		{
			std::clog << "[Error - DatabaseManager::ensureHouseTransactionTables] Missing or non-InnoDB table: " << table
				<< ". Inspect the schema before starting." << std::endl;
			return false;
		}
	}

	return true;
}

bool DatabaseManager::ensureWorldScopedTileItems()
{
	Database* db = nullptr;
	if (!ensureDb(db))
		return false;

	DBResult* result = db->storeQuery("SELECT COUNT(*) AS transactional_tables FROM information_schema.TABLES "
		"WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME IN ('tiles', 'tile_items') AND ENGINE = 'InnoDB'");
	if (!result)
	{
		std::clog << "[Error - DatabaseManager::ensureWorldScopedTileItems] Cannot inspect tile table engines." << std::endl;
		return false;
	}

	const int64_t transactionalTables = result->getDataLong("transactional_tables");
	result->free();

	if (transactionalTables != 2)
	{
		std::clog << "[Error - DatabaseManager::ensureWorldScopedTileItems] tiles and tile_items must both use InnoDB." << std::endl;
		return false;
	}

	result = db->storeQuery("SELECT COUNT(*) AS orphan_count FROM `tile_items` AS i "
		"LEFT JOIN `tiles` AS t ON t.`id` = i.`tile_id` AND t.`world_id` = i.`world_id` "
		"WHERE t.`id` IS NULL");
	if (!result)
	{
		std::clog << "[Error - DatabaseManager::ensureWorldScopedTileItems] Cannot check tile item ownership." << std::endl;
		return false;
	}

	const int64_t orphanCount = result->getDataLong("orphan_count");
	result->free();

	if (orphanCount != 0)
	{
		std::clog << "[Error - DatabaseManager::ensureWorldScopedTileItems] " << orphanCount
			<< " tile items have no matching tile in their world; repair the database before starting." << std::endl;
		return false;
	}

	result = db->storeQuery("SELECT COUNT(*) AS conflicts FROM information_schema.KEY_COLUMN_USAGE "
		"WHERE CONSTRAINT_SCHEMA = DATABASE() AND TABLE_NAME = 'tile_items' "
		"AND COLUMN_NAME IN ('tile_id', 'world_id') AND REFERENCED_TABLE_NAME IS NOT NULL "
		"AND (REFERENCED_TABLE_NAME <> 'tiles' OR REFERENCED_TABLE_SCHEMA <> DATABASE())");
	if (!result)
	{
		std::clog << "[Error - DatabaseManager::ensureWorldScopedTileItems] Cannot inspect conflicting foreign keys." << std::endl;
		return false;
	}

	const int64_t conflicts = result->getDataLong("conflicts");
	result->free();

	if (conflicts != 0)
	{
		std::clog << "[Error - DatabaseManager::ensureWorldScopedTileItems] Conflicting foreign keys use tile item columns." << std::endl;
		return false;
	}

	const std::string metadataQuery =
		"SELECT COUNT(DISTINCT k.CONSTRAINT_NAME) AS constraint_count, "
		"COALESCE(MAX(k.CONSTRAINT_NAME), '') AS constraint_name, "
		"COALESCE(GROUP_CONCAT(k.COLUMN_NAME ORDER BY k.ORDINAL_POSITION SEPARATOR ','), '') AS column_names, "
		"COALESCE(GROUP_CONCAT(k.REFERENCED_COLUMN_NAME ORDER BY k.ORDINAL_POSITION SEPARATOR ','), '') AS referenced_names, "
		"COALESCE(MAX(r.DELETE_RULE), '') AS delete_rule "
		"FROM information_schema.KEY_COLUMN_USAGE AS k "
		"JOIN information_schema.REFERENTIAL_CONSTRAINTS AS r "
		"ON r.CONSTRAINT_SCHEMA = k.CONSTRAINT_SCHEMA AND r.CONSTRAINT_NAME = k.CONSTRAINT_NAME "
		"AND r.TABLE_NAME = k.TABLE_NAME "
		"WHERE k.CONSTRAINT_SCHEMA = DATABASE() AND k.TABLE_NAME = 'tile_items' "
		"AND k.REFERENCED_TABLE_NAME = 'tiles'";

	result = db->storeQuery(metadataQuery);
	if (!result)
	{
		std::clog << "[Error - DatabaseManager::ensureWorldScopedTileItems] Cannot inspect tile item foreign keys." << std::endl;
		return false;
	}

	const int64_t count = result->getDataLong("constraint_count");
	const std::string name = result->getDataString("constraint_name");
	const std::string columns = result->getDataString("column_names");
	const std::string referenced = result->getDataString("referenced_names");
	const std::string deleteRule = result->getDataString("delete_rule");
	result->free();

	if (count == 1 && columns == "tile_id,world_id" && referenced == "id,world_id" && deleteRule == "CASCADE")
		return true;

	const bool missing = count == 0 && name.empty() && columns.empty() && referenced.empty() && deleteRule.empty();
	const bool legacy = count == 1 && !name.empty() && columns == "tile_id" && referenced == "id" && deleteRule == "CASCADE";

	if (!missing && !legacy)
	{
		std::clog << "[Error - DatabaseManager::ensureWorldScopedTileItems] Unexpected tile item foreign key; "
			<< "count=" << count << ", name='" << name << "', columns='" << columns << "', referenced='" << referenced
			<< "', delete_rule='" << deleteRule << "'. Inspect the schema before starting." << std::endl;
		return false;
	}

	std::string escapedName;
	for (char c : name)
	{
		escapedName += c;
		if (c == '`')
			escapedName += '`';
	}

	std::string query = "ALTER TABLE `tile_items` ";
	if (legacy)
		query += "DROP FOREIGN KEY `" + escapedName + "`, ";

	query += "ADD CONSTRAINT `otx_tile_items_world_fk` FOREIGN KEY (`tile_id`, `world_id`) "
		"REFERENCES `tiles` (`id`, `world_id`) ON DELETE CASCADE";

	if (!db->query(query))
	{
		std::clog << "[Error - DatabaseManager::ensureWorldScopedTileItems] Failed to create or upgrade tile item foreign key."
			<< std::endl;
		return false;
	}

	result = db->storeQuery(metadataQuery);
	if (!result)
	{
		std::clog << "[Error - DatabaseManager::ensureWorldScopedTileItems] Cannot verify tile item foreign key after update." << std::endl;
		return false;
	}

	const bool verified = result->getDataLong("constraint_count") == 1 && result->getDataString("column_names") == "tile_id,world_id" &&
		result->getDataString("referenced_names") == "id,world_id" && result->getDataString("delete_rule") == "CASCADE";
	result->free();

	if (!verified)
	{
		std::clog << "[Error - DatabaseManager::ensureWorldScopedTileItems] Tile item foreign key update could not be verified."
			<< std::endl;
		return false;
	}

	std::clog << (missing ? "> Created" : "> Upgraded") << " tile item foreign key to include the world ID." << std::endl;
	return true;
}

uint32_t DatabaseManager::updateDatabase()
{
	return 0;
}

bool DatabaseManager::getDatabaseConfig(const std::string& config, int32_t& value)
{
	value = 0;
	Database* db = Database::getInstance();
	std::ostringstream query;
	query << "SELECT `value` FROM `server_config` WHERE `config` = " << db->escapeString(config) << ";";
	DBResult* result = db->storeQuery(query.str());
	if (!result)
		return false;

	try
	{
		value = std::stoi(result->getDataString("value"));
	}
	catch (...)
	{
		value = std::atoi(result->getDataString("value").c_str());
	}

	result->free();
	return true;
}

bool DatabaseManager::getDatabaseConfig(const std::string& config, std::string& value)
{
	value.clear();
	Database* db = Database::getInstance();
	std::ostringstream query;
	query << "SELECT `value` FROM `server_config` WHERE `config` = " << db->escapeString(config) << ";";
	DBResult* result = db->storeQuery(query.str());
	if (!result)
		return false;

	value = result->getDataString("value");
	result->free();
	return true;
}

void DatabaseManager::registerDatabaseConfig(const std::string& config, int32_t value)
{
	Database* db = nullptr;
	if (!ensureDb(db))
		return;

	std::ostringstream query;
	int32_t tmp = 0;
	if (!getDatabaseConfig(config, tmp))
		query << "INSERT INTO `server_config` VALUES (" << db->escapeString(config) << ", " << db->escapeString(std::to_string(value))
			<< ");";
	else
		query << "UPDATE `server_config` SET `value` = " << db->escapeString(std::to_string(value))
			<< " WHERE `config` = " << db->escapeString(config) << db->getUpdateLimiter();

	db->query(query.str());
}

void DatabaseManager::registerDatabaseConfig(const std::string& config, const std::string& value)
{
	Database* db = nullptr;
	if (!ensureDb(db))
		return;

	std::ostringstream query;
	std::string tmp;
	if (!getDatabaseConfig(config, tmp))
		query << "INSERT INTO `server_config` VALUES (" << db->escapeString(config) << ", " << db->escapeString(value) << ");";
	else
		query << "UPDATE `server_config` SET `value` = " << db->escapeString(value) << " WHERE `config` = " << db->escapeString(config)
			<< db->getUpdateLimiter();

	db->query(query.str());
}

void DatabaseManager::checkEncryption()
{
	Database* db = nullptr;
	if (!ensureDb(db))
		return;

	Encryption_t newValue = static_cast<Encryption_t>(g_config.getNumber(ConfigManager::ENCRYPTION));
	int32_t value = static_cast<int32_t>(ENCRYPTION_PLAIN);

	if (getDatabaseConfig("encryption", value))
	{
		if (newValue != static_cast<Encryption_t>(value))
		{
			switch (newValue)
			{
				case ENCRYPTION_SHA1:
				{
					if (static_cast<Encryption_t>(value) != ENCRYPTION_PLAIN)
					{
						std::clog << "> WARNING: You cannot change the encryption to SHA1, change it back in config.lua." << std::endl;
						return;
					}

					if (db->getDatabaseEngine() == DATABASE_ENGINE_MYSQL)
					{
						db->query("UPDATE `accounts` SET `password` = SHA1(`password`), `key` = SHA1(`key`);");
					}
					else
					{
						std::ostringstream q;
						q << "SELECT `id`, `password`, `key` FROM `accounts`;";
						DBResult* result = db->storeQuery(q.str());
						if (result)
						{
							do
							{
								std::string pass = transformToSHA1(result->getDataString("password"), false);
								std::string key = transformToSHA1(result->getDataString("key"), false);
								std::ostringstream up;
								up << "UPDATE `accounts` SET `password` = " << db->escapeString(pass)
									<< ", `key` = " << db->escapeString(key) << " WHERE `id` = " << result->getDataInt("id")
									<< db->getUpdateLimiter();
								db->query(up.str());
							} while (result->next());

							result->free();
						}
					}

					registerDatabaseConfig("encryption", static_cast<int32_t>(newValue));
					std::clog << "> Encryption set to SHA1." << std::endl;
					break;
				}

				default:
					std::clog << "> WARNING: You cannot switch from hashed passwords to plain text, change back the passwordType in config.lua."
						<< std::endl;
					break;
			}
		}
	}
	else
	{
		registerDatabaseConfig("encryption", static_cast<int32_t>(newValue));

		if (g_config.getBool(ConfigManager::ACCOUNT_MANAGER))
		{
			if (newValue == ENCRYPTION_SHA1)
			{
				std::ostringstream q;
				q << "UPDATE `accounts` SET `password` = " << db->escapeString(transformToSHA1("1", false))
					<< " WHERE `id` = 1 AND `password` = '1';";
				db->query(q.str());
			}
		}
	}
}

void DatabaseManager::checkTriggers()
{
	Database* db = nullptr;
	if (!ensureDb(db))
		return;

	std::string triggerName[] = {
		"ondelete_accounts", "oncreate_guilds", "ondelete_guilds", "oncreate_players", "ondelete_players",
	};

	std::string triggerStatement[] = {
		"CREATE TRIGGER `ondelete_accounts` BEFORE DELETE ON `accounts` "
		"FOR EACH ROW BEGIN DELETE FROM `bans` WHERE `type` NOT IN(1, 2) AND `value` = OLD.`id`; END;",

		"CREATE TRIGGER `oncreate_guilds` AFTER INSERT ON `guilds` "
		"FOR EACH ROW BEGIN "
		"INSERT INTO `guild_ranks` (`name`, `level`, `guild_id`) VALUES ('Leader', 3, NEW.`id`); "
		"INSERT INTO `guild_ranks` (`name`, `level`, `guild_id`) VALUES ('Vice-Leader', 2, NEW.`id`); "
		"INSERT INTO `guild_ranks` (`name`, `level`, `guild_id`) VALUES ('Member', 1, NEW.`id`); "
		"END;",

		"CREATE TRIGGER `ondelete_guilds` BEFORE DELETE ON `guilds` "
		"FOR EACH ROW BEGIN "
		"UPDATE `players` SET `guildnick` = '', `rank_id` = 0 "
		"WHERE `rank_id` IN (SELECT `id` FROM `guild_ranks` WHERE `guild_id` = OLD.`id`); "
		"END;",

		"CREATE TRIGGER `oncreate_players` AFTER INSERT ON `players` "
		"FOR EACH ROW BEGIN "
		"INSERT INTO `player_skills` (`player_id`, `skillid`, `value`) VALUES (NEW.`id`, 0, 10); "
		"INSERT INTO `player_skills` (`player_id`, `skillid`, `value`) VALUES (NEW.`id`, 1, 10); "
		"INSERT INTO `player_skills` (`player_id`, `skillid`, `value`) VALUES (NEW.`id`, 2, 10); "
		"INSERT INTO `player_skills` (`player_id`, `skillid`, `value`) VALUES (NEW.`id`, 3, 10); "
		"INSERT INTO `player_skills` (`player_id`, `skillid`, `value`) VALUES (NEW.`id`, 4, 10); "
		"INSERT INTO `player_skills` (`player_id`, `skillid`, `value`) VALUES (NEW.`id`, 5, 10); "
		"INSERT INTO `player_skills` (`player_id`, `skillid`, `value`) VALUES (NEW.`id`, 6, 10); "
		"END;",

		"CREATE TRIGGER `ondelete_players` BEFORE DELETE ON `players` "
		"FOR EACH ROW BEGIN "
		"DELETE FROM `bans` WHERE `type` = 2 AND `value` = OLD.`id`; "
		"UPDATE `houses` SET `owner` = 0 WHERE `owner` = OLD.`id`; "
		"END;"
	};

	for (uint32_t i = 0; i < sizeof(triggerName) / sizeof(std::string); ++i)
	{
		if (!triggerExists(triggerName[i]))
		{
			std::clog << "> Trigger: " << triggerName[i] << " does not exist, creating it..." << std::endl;
			db->query(triggerStatement[i]);
		}
	}
}
