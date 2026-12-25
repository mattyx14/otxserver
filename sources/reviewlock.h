/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Database maintenance locks for world startup and serial review.
 */

#ifndef OTX_REVIEWLOCK_H
#define OTX_REVIEWLOCK_H

#include "database.h"
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

namespace ReviewLock
{
constexpr uint32_t LOGIN_SERVER = 256;

inline std::string nameExpression(uint32_t instance)
{
	return "CONCAT('otx-review:', LEFT(SHA2(DATABASE(), 256), 40), ':', " + std::to_string(instance) + ")";
}

inline bool acquire(Database* db, uint32_t instance, std::string& error)
{
	DBResult* result = db->storeQuery("SELECT GET_LOCK(" + nameExpression(instance) + ", 0) AS acquired");
	if (!result)
	{
		error = "Unable to check the database maintenance lock.";
		return false;
	}
	const bool acquired = result->getDataInt("acquired") == 1;
	result->free();
	if (!acquired)
		error = "A server or maintenance review is already using this database instance.";
	return acquired;
}

inline void release(Database* db, uint32_t instance)
{
	DBResult* result = db->storeQuery("SELECT RELEASE_LOCK(" + nameExpression(instance) + ") AS released");
	if (!result)
	{
		std::clog << "[Error - ReviewLock] Unable to release database maintenance lock " << instance << "." << std::endl;
		return;
	}
	if (result->getDataInt("released") != 1)
		std::clog << "[Error - ReviewLock] Database maintenance lock " << instance << " was not held." << std::endl;
	result->free();
}

inline bool acquireAll(Database* db, std::string& error)
{
	std::vector<uint32_t> held;
	for (uint32_t instance = 0; instance <= LOGIN_SERVER; ++instance)
	{
		if (!acquire(db, instance, error))
		{
			for (uint32_t locked : held)
				release(db, locked);
			return false;
		}
		held.push_back(instance);
	}
	return true;
}

inline bool holdsAll(Database* db, std::string& error)
{
	std::string query = "SELECT ";
	for (uint32_t instance = 0; instance <= LOGIN_SERVER; ++instance)
	{
		if (instance)
			query += " AND ";
		query += "COALESCE(IS_USED_LOCK(" + nameExpression(instance) + ") = CONNECTION_ID(), 0)";
	}
	DBResult* result = db->storeQuery(query + " AS owned");
	if (!result)
	{
		error = "Unable to verify exclusive database maintenance locks.";
		return false;
	}
	const bool owned = result->getDataInt("owned") == 1;
	result->free();
	if (!owned)
		error = "A database maintenance lock was lost; review has stopped.";
	return owned;
}

inline void releaseAll(Database* db)
{
	for (uint32_t instance = 0; instance <= LOGIN_SERVER; ++instance)
		release(db, instance);
}
}

#endif