/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Database system: manages query execution, result handling,
 * and buffered inserts. Refactored for C++14 and simplified
 * to support MySQL as the sole backend.
 */

#ifndef OTX_DATABASE_H
#define OTX_DATABASE_H

#include "otsystem.h"
#include "enums.h"
#include <sstream>
#include <iostream>
#include <string>
#include <cstdint>

#define DATABASE_VIRTUAL

#define DATABASE_CLASS DatabaseMySQL
#define RESULT_CLASS MySQLResult
class DatabaseMySQL;
class MySQLResult;

using Database = DATABASE_CLASS;
using DBResult = RESULT_CLASS;

class _Database
{
	public:
		friend class DBTransaction;

		static Database* getInstance();

		DATABASE_VIRTUAL bool isMultiLine() { return false; }
		DATABASE_VIRTUAL bool connect() { return false; }
		DATABASE_VIRTUAL bool isConnected() const { return m_connected; }
		DATABASE_VIRTUAL void use() { m_use = OTSYS_TIME(); }

		DATABASE_VIRTUAL bool beginTransaction() { return false; }
		DATABASE_VIRTUAL bool rollback() { return false; }
		DATABASE_VIRTUAL bool commit() { return false; }

		DATABASE_VIRTUAL bool query(std::string) { return false; }
		DATABASE_VIRTUAL DBResult* storeQuery(std::string) { return nullptr; }

		DATABASE_VIRTUAL std::string escapeString(std::string) { return "''"; }
		DATABASE_VIRTUAL std::string escapeBlob(const char*, uint32_t) { return "''"; }

		DATABASE_VIRTUAL uint64_t getLastInsertId() { return 0; }
		DATABASE_VIRTUAL std::string getStringComparer() { return "= "; }
		DATABASE_VIRTUAL std::string getUpdateLimiter() { return " LIMIT 1;"; }

		DATABASE_VIRTUAL void lock() { m_lock.lock(); }
		DATABASE_VIRTUAL void unlock() { m_lock.unlock(); }

		DATABASE_VIRTUAL DatabaseEngine_t getDatabaseEngine() { return DATABASE_ENGINE_MYSQL; }

	protected:
		DBResult* verifyResult(DBResult* result);

		_Database() = default;
		DATABASE_VIRTUAL ~_Database() { m_connected = false; }

		bool m_connected{false};
		int64_t m_use{0};

		std::recursive_mutex m_lock;

	private:
		static Database* m_instance;
};

class _DBResult
{
	public:
		DATABASE_VIRTUAL int32_t getDataInt(const std::string&) { return 0; }
		DATABASE_VIRTUAL int64_t getDataLong(const std::string&) { return 0; }
		DATABASE_VIRTUAL std::string getDataString(const std::string&) { return ""; }
		DATABASE_VIRTUAL const char* getDataStream(const std::string&, uint64_t& size)
		{
			size = 0;
			return nullptr;
		}

		DATABASE_VIRTUAL void free() {}
		DATABASE_VIRTUAL bool next() { return false; }

	protected:
		_DBResult() = default;
		DATABASE_VIRTUAL ~_DBResult() = default;
};

class DBInsert
{
	public:
		explicit DBInsert(Database* db);
		~DBInsert() = default;

		void setQuery(std::string query);
		bool addRow(const std::string& row);
		bool addRow(std::ostringstream& row);
		bool execute();

	protected:
		Database* m_db{nullptr};
		bool m_multiLine{false};

		uint32_t m_rows{0};
		std::string m_query;
		std::string m_buf;
};

#include "databasemysql.h"

class DBTransaction
{
	public:
		explicit DBTransaction(Database* database) : m_db{database}, m_state{STATE_FRESH} {}

		~DBTransaction()
		{
			if (m_state == STATE_READY)
				rollback();
		}

		bool begin()
		{
			if (m_state != STATE_FRESH)
			{
				std::clog << "[Error - DBTransaction::begin] Transaction object has already been used." << std::endl;
				return false;
			}
			m_db->lock();
			if (m_db->isTransactionActive())
			{
				std::clog << "[Error - DBTransaction::begin] Cannot start a nested transaction." << std::endl;
				m_db->unlock();
				return false;
			}
			m_state = STATE_READY;
			return m_db->beginTransaction();
		}

		bool commit(bool* rollbackAfterFailure = nullptr)
		{
			if (rollbackAfterFailure)
			{
				*rollbackAfterFailure = false;
			}

			if (m_state != STATE_READY)
			{
				return false;
			}

			m_state = STATE_DONE;
			const bool result = m_db->commit();

			if (!result)
			{
				const bool rolledBack = m_db->rollback();
				if (rollbackAfterFailure)
					*rollbackAfterFailure = rolledBack;
				if (!rolledBack)
				{
					m_db->invalidateConnection();
				}
			}

			m_db->unlock();
			return result;
		}

		bool rollback()
		{
			if (m_state != STATE_READY)
				return false;

			m_state = STATE_DONE;
			const bool result = m_db->rollback();

			if (!result)
				m_db->invalidateConnection();

			m_db->unlock();
			return result;
		}

	private:
		Database* m_db{nullptr};
		enum TransactionStates_t : uint8_t
		{
			STATE_FRESH,
			STATE_READY,
			STATE_DONE
		} m_state;
};

#endif // OTX_DATABASE_H
