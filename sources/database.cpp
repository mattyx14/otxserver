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

#include "otpch.h"
#include <string>
#include <utility>
#include <iostream>

#include "database.h"
#include "databasemysql.h"

Database* _Database::m_instance = nullptr;

Database* _Database::getInstance()
{
	if (!m_instance)
	{
		try
		{
			m_instance = new Database;
		}
		catch (...)
		{
			std::clog << "[Warning] Failed to create Database instance." << std::endl;
			m_instance = nullptr;
		}
	}

	if (m_instance)
	{
		m_instance->use();
	}

	return m_instance;
}

DBResult* _Database::verifyResult(DBResult* result)
{
	if (!result)
	{
		return nullptr;
	}

	if (result->next())
	{
		return result;
	}

	result->free();
	return nullptr;
}

DBInsert::DBInsert(Database* db) : m_db{db}, m_multiLine{db ? db->isMultiLine() : false}, m_rows{0} {}

void DBInsert::setQuery(std::string query)
{
	m_query = std::move(query);
	m_buf.clear();
	m_rows = 0;
}

bool DBInsert::addRow(const std::string& row)
{
	if (!m_multiLine)
	{
		return m_db ? m_db->query(m_query + "(" + row + ")") : false;
	}

	const size_t size = m_buf.length();

	if (size == 0)
	{
		m_buf = "(" + row + ")";
	}
	else if (size > 8192)
	{
		if (!execute())
		{
			return false;
		}

		m_buf = "(" + row + ")";
	}
	else
	{
		m_buf += ",(" + row + ")";
	}

	++m_rows;
	return true;
}

bool DBInsert::addRow(std::ostringstream& row)
{
	const bool ret = addRow(row.str());
	row.str("");
	row.clear();
	return ret;
}

bool DBInsert::execute()
{
	if (!m_multiLine || m_buf.empty() || m_rows == 0)
	{
		return true;
	}

	const bool ret = m_db ? m_db->query(m_query + m_buf) : false;
	m_rows = 0;
	m_buf.clear();
	return ret;
}
