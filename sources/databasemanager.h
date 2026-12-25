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

#ifndef OTX_DATABASE_MANAGER_H
#define OTX_DATABASE_MANAGER_H

#include "database.h"
#include <string>
#include <cstdint>

class DatabaseManager
{
	public:
		DatabaseManager() = default;
		~DatabaseManager() = default;

		static DatabaseManager* getInstance()
		{
			static DatabaseManager instance;
			return &instance;
		}

		static bool tableExists(const std::string& table);
		static bool triggerExists(const std::string& trigger);

		int32_t getDatabaseVersion();
		bool isDatabaseSetup();

		bool optimizeTables();
		uint32_t updateDatabase();

		static bool getDatabaseConfig(const std::string& config, int32_t& value);
		static void registerDatabaseConfig(const std::string& config, int32_t value);

		static bool getDatabaseConfig(const std::string& config, std::string& value);
		static void registerDatabaseConfig(const std::string& config, const std::string& value);

		void checkEncryption();
		void checkTriggers();
		void checkSupplementalTables();
		bool ensureGuildRankDefault();
		bool ensureGuildRankOrder();
		bool ensureHouseTransactionTables();
		bool ensureWorldScopedTileItems();
};

#endif // OTX_DATABASE_MANAGER_H
