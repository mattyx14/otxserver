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

#ifndef OTX_DATABASEMYSQL_H
#define OTX_DATABASEMYSQL_H

#ifndef OTX_DATABASE_H
#error "database.h should be included first."
#endif

#ifdef _MSC_VER
#include <mysql.h>
#else
#include <mysql/mysql.h>
#endif

#if defined(WINDOWS)
#include <winsock2.h>
#endif

#include <map>
#include <string>
#include <cstdint>

class DatabaseMySQL : public _Database
{
	public:
		DatabaseMySQL() : m_handle{nullptr}, m_timeoutTask{0} {}
		DATABASE_VIRTUAL ~DatabaseMySQL();

		DATABASE_VIRTUAL bool connect();
		DATABASE_VIRTUAL bool isMultiLine() { return true; }

		DATABASE_VIRTUAL bool beginTransaction() { return query("BEGIN"); }
		DATABASE_VIRTUAL bool rollback();
		DATABASE_VIRTUAL bool commit();
		bool isTransactionActive() const { return m_connected && m_handle && (m_handle->server_status & SERVER_STATUS_IN_TRANS) != 0; }
		void invalidateConnection();

		DATABASE_VIRTUAL bool query(const std::string& query);
		DATABASE_VIRTUAL DBResult* storeQuery(const std::string& query);

		DATABASE_VIRTUAL std::string escapeString(const std::string& s) { return escapeBlob(s.c_str(), static_cast<uint32_t>(s.length())); }
		DATABASE_VIRTUAL std::string escapeBlob(const char* s, uint32_t length);

		DATABASE_VIRTUAL uint64_t getLastInsertId() { return static_cast<uint64_t>(mysql_insert_id(m_handle)); }
		DATABASE_VIRTUAL DatabaseEngine_t getDatabaseEngine() { return DATABASE_ENGINE_MYSQL; }

	protected:
		DATABASE_VIRTUAL void keepAlive();

		MYSQL* m_handle;
		uint32_t m_timeoutTask;
};

class MySQLResult : public _DBResult
{
	friend class DatabaseMySQL;

	public:
		DATABASE_VIRTUAL int32_t getDataInt(const std::string& s);
		DATABASE_VIRTUAL int64_t getDataLong(const std::string& s);
		DATABASE_VIRTUAL std::string getDataString(const std::string& s);
		DATABASE_VIRTUAL const char* getDataStream(const std::string& s, uint64_t& size);

		DATABASE_VIRTUAL void free();
		DATABASE_VIRTUAL bool next();

	protected:
		explicit MySQLResult(MYSQL_RES* result);
		DATABASE_VIRTUAL ~MySQLResult();

		using listNames_t = std::map<std::string, uint32_t>;
		listNames_t m_listNames;

		MYSQL_RES* m_handle;
		MYSQL_ROW m_row;
};

#endif // OTX_DATABASEMYSQL_H
