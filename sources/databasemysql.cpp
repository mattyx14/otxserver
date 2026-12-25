/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * DatabaseMySQL: concrete implementation of the database
 * interface using the MySQL C API. Handles connections,
 * transactions, queries, results, and keep‑alive tasks.
 * With nullptr, chrono timing, and consistent error logging.
 */

#include "otpch.h"
#include <iostream>
#include <algorithm>
#include <limits>

#include "database.h"
#include "databasemysql.h"

#include "scheduler.h"
#include "configmanager.h"
#include "tools.h"
#include "utils.h"

#ifdef _MSC_VER
#include <errmsg.h>
#else
#include <mysql/errmsg.h>
#endif

extern ConfigManager g_config;

DatabaseMySQL::~DatabaseMySQL()
{
	if (m_timeoutTask != 0)
	{
		g_scheduler.stopEvent(m_timeoutTask);
	}

	if (m_handle)
	{
		mysql_close(m_handle);
		m_handle = nullptr;
	}
}

bool DatabaseMySQL::connect()
{
	std::lock_guard<std::recursive_mutex> lockClass(m_lock);
	m_connected = false;

	if (m_timeoutTask != 0)
	{
		g_scheduler.stopEvent(m_timeoutTask);
		m_timeoutTask = 0;
	}

	if (m_handle)
	{
		mysql_close(m_handle);
		m_handle = nullptr;
	}

	if (!(m_handle = mysql_init(nullptr)))
	{
		std::clog << "\nFailed to initialize MySQL connection handler." << std::endl;
		return false;
	}

	int32_t timeout = g_config.getNumber(ConfigManager::MYSQL_READ_TIMEOUT);
	if (timeout > 0)
	{
		if (mysql_options(m_handle, MYSQL_OPT_READ_TIMEOUT, reinterpret_cast<const char*>(&timeout)) != 0)
		{
			std::clog << "\nFailed to set MySQL read timeout: " << mysql_error(m_handle) << std::endl;
			mysql_close(m_handle);
			m_handle = nullptr;
			return false;
		}
	}

	timeout = g_config.getNumber(ConfigManager::MYSQL_WRITE_TIMEOUT);
	if (timeout > 0)
	{
		if (mysql_options(m_handle, MYSQL_OPT_WRITE_TIMEOUT, reinterpret_cast<const char*>(&timeout)) != 0)
		{
			std::clog << "\nFailed to set MySQL write timeout: " << mysql_error(m_handle) << std::endl;
			mysql_close(m_handle);
			m_handle = nullptr;
			return false;
		}
	}

	if (!mysql_real_connect(m_handle, g_config.getString(ConfigManager::SQL_HOST).c_str(),
			g_config.getString(ConfigManager::SQL_USER).c_str(), g_config.getString(ConfigManager::SQL_PASS).c_str(),
			g_config.getString(ConfigManager::SQL_DB).c_str(), static_cast<unsigned int>(g_config.getNumber(ConfigManager::SQL_PORT)),
			nullptr, 0))
	{
		std::clog << "\n\033[31m[MySQL]: Failed connecting to database - MYSQL ERROR:\033[0m\n";
		std::clog << "\033[36m>> " << mysql_error(m_handle) << " (" << mysql_errno(m_handle) << ")\033[0m\n";
		std::clog << "\033[38;5;208m[config.lua] Check 'sqlPass' or 'sqlUser'.\033[0m\n";
		mysql_close(m_handle);
		m_handle = nullptr;
		return false;
	}

	m_connected = true;
	m_use = OTSYS_TIME();

	const int64_t keepAliveSeconds = g_config.getNumber(ConfigManager::SQL_KEEPALIVE);
	if (keepAliveSeconds > 0)
	{
		const uint32_t keepAliveMilliseconds =
			static_cast<uint32_t>(std::min<int64_t>(keepAliveSeconds, std::numeric_limits<uint32_t>::max() / 1000) * 1000);
		auto keepConnectionAlive = [this]()
		{
			keepAlive();
		};
		m_timeoutTask = g_scheduler.addEvent(createSchedulerTask(keepAliveMilliseconds, std::move(keepConnectionAlive)));
	}

	return true;
}

void DatabaseMySQL::keepAlive()
{
	std::lock_guard<std::recursive_mutex> lock(m_lock);
	const int64_t keepAliveSeconds = g_config.getNumber(ConfigManager::SQL_KEEPALIVE);
	if (keepAliveSeconds <= 0)
	{
		m_timeoutTask = 0;
		return;
	}

	const uint32_t timeout = static_cast<uint32_t>(std::min<int64_t>(keepAliveSeconds, std::numeric_limits<uint32_t>::max() / 1000) * 1000);
	if (OTSYS_TIME() < m_use + timeout)
	{
		auto keepConnectionAlive = [this]()
		{
			keepAlive();
		};
		m_timeoutTask = g_scheduler.addEvent(createSchedulerTask(timeout, std::move(keepConnectionAlive)));
		return;
	}

	if (m_handle && mysql_ping(m_handle) == 0)
	{
		m_use = OTSYS_TIME();
		auto keepConnectionAlive = [this]()
		{
			keepAlive();
		};
		m_timeoutTask = g_scheduler.addEvent(createSchedulerTask(timeout, std::move(keepConnectionAlive)));
	}
	else
	{
		m_connected = false;
		m_timeoutTask = 0;
	}
}

void DatabaseMySQL::invalidateConnection()
{
	std::lock_guard<std::recursive_mutex> lock(m_lock);
	std::clog << "[Error - DatabaseMySQL] Invalidating connection after transaction rollback failure." << std::endl;
	m_connected = false;

	if (m_handle)
	{
		mysql_close(m_handle);
		m_handle = nullptr;
	}
}

bool DatabaseMySQL::rollback()
{
	if (!m_connected)
	{
		return false;
	}

	if (mysql_rollback(m_handle))
	{
		std::clog << "mysql_rollback() - MYSQL ERROR: " << mysql_error(m_handle) << " (" << mysql_errno(m_handle) << ")" << std::endl;
		return false;
	}

	return true;
}

bool DatabaseMySQL::commit()
{
	if (!m_connected)
	{
		return false;
	}

	if (mysql_commit(m_handle))
	{
		std::clog << "mysql_commit() - MYSQL ERROR: " << mysql_error(m_handle) << " (" << mysql_errno(m_handle) << ")" << std::endl;
		return false;
	}

	return true;
}

bool DatabaseMySQL::query(const std::string& query)
{
	if (!m_connected || !m_handle)
	{
		return false;
	}

	std::lock_guard<std::recursive_mutex> lock(m_lock);
	const auto time_point = std::chrono::high_resolution_clock::now();

	if (mysql_real_query(m_handle, query.c_str(), static_cast<unsigned long>(query.length())))
	{
		const int32_t error = mysql_errno(m_handle);
		if (error == CR_SERVER_LOST || error == CR_SERVER_GONE_ERROR || error == CR_CONN_HOST_ERROR || error == 1053 ||
			error == CR_CONNECTION_ERROR)
		{
			m_connected = false;
		}

		std::clog << "mysql_real_query(): " << query << " - MYSQL ERROR: " << mysql_error(m_handle) << " (" << error << ")" << std::endl;
		return false;
	}

	if (MYSQL_RES* tmp = mysql_store_result(m_handle))
	{
		mysql_free_result(tmp);
	}

	const uint64_t ns =
		std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::high_resolution_clock::now() - time_point).count();
	g_stats.addSqlStats(new Stat(ns, query.substr(0, 100), query.substr(0, 256)));
	m_use = OTSYS_TIME();
	return true;
}

DBResult* DatabaseMySQL::storeQuery(const std::string& query)
{
	if (!m_connected || !m_handle)
	{
		return nullptr;
	}

	int32_t error = 0;
	std::lock_guard<std::recursive_mutex> lock(m_lock);
	const auto time_point = std::chrono::high_resolution_clock::now();

	if (mysql_real_query(m_handle, query.c_str(), static_cast<unsigned long>(query.length())))
	{
		error = mysql_errno(m_handle);
		if (error == CR_SERVER_LOST || error == CR_SERVER_GONE_ERROR || error == CR_CONN_HOST_ERROR || error == 1053 ||
			error == CR_CONNECTION_ERROR)
		{
			m_connected = false;
		}

		std::clog << "mysql_real_query(): " << query << " - MYSQL ERROR: " << mysql_error(m_handle) << " (" << error << ")" << std::endl;
		return nullptr;
	}

	if (MYSQL_RES* _result = mysql_store_result(m_handle))
	{
		const uint64_t ns =
			std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::high_resolution_clock::now() - time_point).count();
		g_stats.addSqlStats(new Stat(ns, query.substr(0, 100), query.substr(0, 256)));
		DBResult* result = new MySQLResult(_result);
		m_use = OTSYS_TIME();
		return verifyResult(result);
	}

	error = mysql_errno(m_handle);
	if (error == CR_UNKNOWN_ERROR || error == CR_SERVER_LOST || error == CR_CONN_HOST_ERROR || error == 1053 ||
		error == CR_CONNECTION_ERROR)
	{
		m_connected = false;
	}

	std::clog << "mysql_store_result(): " << query << " - MYSQL ERROR: " << mysql_error(m_handle) << " (" << error << ")" << std::endl;
	return nullptr;
}

std::string DatabaseMySQL::escapeBlob(const char* s, uint32_t length)
{
	if (!m_connected || !m_handle)
	{
		return "''";
	}

	if (!s || length == 0)
	{
		return "''";
	}

	const uint32_t outLen = (length << 1) + 1;
	std::unique_ptr<char[]> output(new char[outLen]());
	const unsigned long written = mysql_real_escape_string(m_handle, output.get(), s, static_cast<unsigned long>(length));

	std::string res = "'";
	res.append(output.get(), written);
	res.push_back('\'');
	return res;
}

int32_t MySQLResult::getDataInt(const std::string& s)
{
	auto it = m_listNames.find(s);
	if (it != m_listNames.end())
	{
		return m_row[it->second] ? safeParseInt(std::string(m_row[it->second]), 0) : 0;
	}

	std::clog << "Error during getDataInt(" << s << ")." << std::endl;
	return 0;
}

int64_t MySQLResult::getDataLong(const std::string& s)
{
	auto it = m_listNames.find(s);
	if (it != m_listNames.end())
	{
		return m_row[it->second] ? atoll(m_row[it->second]) : 0;
	}

	std::clog << "Error during getDataLong(" << s << ")." << std::endl;
	return 0;
}

std::string MySQLResult::getDataString(const std::string& s)
{
	auto it = m_listNames.find(s);
	if (it != m_listNames.end())
	{
		return m_row[it->second] ? std::string(m_row[it->second]) : std::string();
	}

	std::clog << "Error during getDataString(" << s << ")." << std::endl;
	return std::string();
}

const char* MySQLResult::getDataStream(const std::string& s, uint64_t& size)
{
	size = 0;
	auto it = m_listNames.find(s);
	if (it == m_listNames.end())
	{
		std::clog << "Error during getDataStream(" << s << ")." << std::endl;
		return nullptr;
	}

	if (!m_row[it->second])
	{
		return nullptr;
	}

	unsigned long* lengths = mysql_fetch_lengths(m_handle);
	if (!lengths)
	{
		return nullptr;
	}

	size = lengths[it->second];
	return m_row[it->second];
}

void MySQLResult::free()
{
	if (!m_handle)
	{
		std::clog << "[Critical - MySQLResult::free] Trying to free already freed result!!!" << std::endl;
		return;
	}

	mysql_free_result(m_handle);
	m_handle = nullptr;
	delete this;
}

bool MySQLResult::next()
{
	if (!m_handle)
	{
		return false;
	}

	m_row = mysql_fetch_row(m_handle);
	return (m_row != nullptr);
}

MySQLResult::~MySQLResult()
{
	if (m_handle)
	{
		mysql_free_result(m_handle);
	}

	m_handle = nullptr;
}

MySQLResult::MySQLResult(MYSQL_RES* result) : m_handle{result}, m_row{nullptr}
{
	int32_t i = 0;
	MYSQL_FIELD* field = nullptr;
	while ((field = mysql_fetch_field(m_handle)))
	{
		m_listNames[field->name] = i++;
	}
}
