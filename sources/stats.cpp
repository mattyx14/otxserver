/**
 * OTX Server 2 - OpenTibia Engine
 * Original Concept: BBarwik
 * Additional Concepts Inspired by Kondra
 * Source: https://otland.net/threads/tfs-1-4-ots-statistics-c-lua-sql-by-kondra.283717/
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Collects and dumps performance statistics for dispatcher threads,
 * Lua scripts, SQL queries and special tasks. Logging can be toggled.
 */

#include "otpch.h"
#include "stats.h"
#include "tools.h"
#include "dispatcher.h"
#include "configmanager.h"
#include "runtimepaths.h"

extern ConfigManager g_config;

uint32_t Stats::SLOW_EXECUTION_TIME = 10000000;      // 10 ms
uint32_t Stats::VERY_SLOW_EXECUTION_TIME = 50000000; // 50 ms
int64_t Stats::DUMP_INTERVAL = 30000;                // 30 s

AutoStatRecursive* AutoStatRecursive::activeStat = nullptr;

void Stats::threadMain()
{
	std::unique_lock<std::mutex> taskLockUnique(statsLock, std::defer_lock);
	bool last_iteration = false;

	lua.lastDump = sql.lastDump = special.lastDump = OTSYS_TIME();
	playersOnline = 0;

	for (auto& dispatcher : dispatchers)
	{
		dispatcher.waitTime = 0;
		dispatcher.lastDump = OTSYS_TIME();
	}

	while (true)
	{
		taskLockUnique.lock();

		std::vector<std::forward_list<Task*>> tasks;
		tasks.reserve(3);

		for (auto& dispatcher : dispatchers)
		{
			tasks.push_back(std::move(dispatcher.queue));
			dispatcher.queue.clear();
		}

		std::forward_list<Stat*> lua_stats(std::move(lua.queue));
		lua.queue.clear();

		std::forward_list<Stat*> sql_stats(std::move(sql.queue));
		sql.queue.clear();

		std::forward_list<Stat*> special_stats(std::move(special.queue));
		special.queue.clear();

		taskLockUnique.unlock();

		parseDispatchersQueue(tasks);
		parseLuaQueue(lua_stats);
		parseSqlQueue(sql_stats);
		parseSpecialQueue(special_stats);

		int threadId = 0;
		for (auto& dispatcher : dispatchers)
		{
			if (dispatcher.lastDump + DUMP_INTERVAL < OTSYS_TIME() || last_iteration)
			{
				std::stringstream ss;
				float execution_time = 0.0f;

				for (auto& it : dispatcher.stats)
				{
					execution_time += static_cast<float>(it.second.executionTime);
				}

				ss << "Thread: " << ++threadId << " Cpu usage: " << (execution_time / 10000.f) / static_cast<float>(DUMP_INTERVAL) << "%"
					<< " Idle: " << (dispatcher.waitTime / 10000.f) / static_cast<float>(DUMP_INTERVAL) << "%"
					<< " Other: " << 100.f - (((execution_time + dispatcher.waitTime) / 10000.f) / static_cast<float>(DUMP_INTERVAL)) << "%";
				ss << " Players online: " << playersOnline << "\n";

				if (dispatcher.waitTime > 0)
				{
					writeStats("dispatcher.log", dispatcher.stats, ss.str());
				}

				dispatcher.stats.clear();
				dispatcher.waitTime = 0;
				dispatcher.lastDump = OTSYS_TIME();
			}
		}

		if (lua.lastDump + DUMP_INTERVAL < OTSYS_TIME() || last_iteration)
		{
			writeStats("lua.log", lua.stats);
			lua.stats.clear();
			lua.lastDump = OTSYS_TIME();
		}

		if (sql.lastDump + DUMP_INTERVAL < OTSYS_TIME() || last_iteration)
		{
			writeStats("sql.log", sql.stats);
			sql.stats.clear();
			sql.lastDump = OTSYS_TIME();
		}

		if (special.lastDump + DUMP_INTERVAL < OTSYS_TIME() || last_iteration)
		{
			writeStats("special.log", special.stats);
			special.stats.clear();
			special.lastDump = OTSYS_TIME();
		}

		if (last_iteration)
		{
			break;
		}

		if (getState() == THREAD_STATE_TERMINATED)
		{
			last_iteration = true;
			continue;
		}

		std::this_thread::sleep_for(std::chrono::milliseconds(100));
	}
}

void Stats::addDispatcherTask(int index, Task* task)
{
	std::lock_guard<std::mutex> lockClass(statsLock);
	dispatchers[index].queue.push_front(task);
}

void Stats::addLuaStats(Stat* stats)
{
	std::lock_guard<std::mutex> lockClass(statsLock);
	lua.queue.push_front(stats);
}

void Stats::addSqlStats(Stat* stats)
{
	std::lock_guard<std::mutex> lockClass(statsLock);
	sql.queue.push_front(stats);
}

void Stats::addSpecialStats(Stat* stats)
{
	std::lock_guard<std::mutex> lockClass(statsLock);
	special.queue.push_front(stats);
}

void Stats::parseDispatchersQueue(std::vector<std::forward_list<Task*>> queues)
{
	int i = 0;
	for (auto& dispatcher : dispatchers)
	{
		for (Task* task : queues[i++])
		{
			auto it = dispatcher.stats.emplace(task->description, statsData(0, 0, task->extraDescription)).first;
			it->second.calls += 1;
			it->second.executionTime += task->executionTime;

			if (task->executionTime > VERY_SLOW_EXECUTION_TIME)
			{
				writeSlowInfo("dispatcher_very_slow.log", task->executionTime, task->description, task->extraDescription);
			}
			else if (task->executionTime > SLOW_EXECUTION_TIME)
			{
				writeSlowInfo("dispatcher_slow.log", task->executionTime, task->description, task->extraDescription);
			}

			delete task;
		}
	}
}

void Stats::parseLuaQueue(std::forward_list<Stat*>& queue)
{
	for (Stat* stats : queue)
	{
		auto it = lua.stats.emplace(stats->description, statsData(0, 0, stats->extraDescription)).first;
		it->second.calls += 1;
		it->second.executionTime += stats->executionTime;

		if (stats->executionTime > VERY_SLOW_EXECUTION_TIME)
		{
			writeSlowInfo("lua_very_slow.log", stats->executionTime, stats->description, stats->extraDescription);
		}
		else if (stats->executionTime > SLOW_EXECUTION_TIME)
		{
			writeSlowInfo("lua_slow.log", stats->executionTime, stats->description, stats->extraDescription);
		}

		delete stats;
	}
}

void Stats::parseSqlQueue(std::forward_list<Stat*>& queue)
{
	for (Stat* stats : queue)
	{
		auto it = sql.stats.emplace(stats->description, statsData(0, 0, stats->extraDescription)).first;
		it->second.calls += 1;
		it->second.executionTime += stats->executionTime;

		if (stats->executionTime > VERY_SLOW_EXECUTION_TIME)
		{
			writeSlowInfo("sql_very_slow.log", stats->executionTime, stats->description, stats->extraDescription);
		}
		else if (stats->executionTime > SLOW_EXECUTION_TIME)
		{
			writeSlowInfo("sql_slow.log", stats->executionTime, stats->description, stats->extraDescription);
		}

		delete stats;
	}
}

void Stats::parseSpecialQueue(std::forward_list<Stat*>& queue)
{
	for (Stat* stats : queue)
	{
		auto it = special.stats.emplace(stats->description, statsData(0, 0, stats->extraDescription)).first;
		it->second.calls += 1;
		it->second.executionTime += stats->executionTime;

		if (stats->executionTime > VERY_SLOW_EXECUTION_TIME)
		{
			writeSlowInfo("special_very_slow.log", stats->executionTime, stats->description, stats->extraDescription);
		}
		else if (stats->executionTime > SLOW_EXECUTION_TIME)
		{
			writeSlowInfo("special_slow.log", stats->executionTime, stats->description, stats->extraDescription);
		}

		delete stats;
	}
}

void Stats::writeSlowInfo(
	const std::string& file, uint64_t executionTime, const std::string& description, const std::string& extraDescription)
{
	if (!g_config.getBool(ConfigManager::USE_SERVER_LOGS))
	{
		return;
	}

	std::ofstream out(getFilePath(FILE_TYPE_LOG, file), std::ofstream::out | std::ofstream::app);
	if (!out.is_open())
	{
		std::clog << "Can't open " << getFilePath(FILE_TYPE_LOG, file) << " (check if directory exists)" << std::endl;
		return;
	}

	out << "[" << formatDate(time(nullptr)) << "] Execution time: " << (executionTime / 1000000) << " ms - " << description << " - "
		<< extraDescription << "\n";

	out << "Diagnostic: ";

	// severity
	if (executionTime > VERY_SLOW_EXECUTION_TIME)
	{
		out << "[CRITICAL] ";
	}
	else if (executionTime > SLOW_EXECUTION_TIME)
	{
		out << "[WARNING] ";
	}
	else
	{
		out << "[INFO] ";
	}

	// extract file + event
	std::string fileName = extraDescription;
	std::string eventName;

	size_t pos = extraDescription.find(":");
	if (pos != std::string::npos)
	{
		fileName = extraDescription.substr(0, pos);
		eventName = extraDescription.substr(pos + 1);
	}

	out << "File: " << fileName << " ";
	if (!eventName.empty())
	{
		out << "Event: " << eventName << " ";
	}

	// Lua detection
	bool isLua = (fileName.find(".lua") != std::string::npos);

	if (isLua)
	{
		// heavy loops
		if (description.find("for") != std::string::npos || description.find("pairs") != std::string::npos ||
			description.find("ipairs") != std::string::npos || description.find("while") != std::string::npos ||
			description.find("repeat") != std::string::npos)
		{
			out << "| Issue: Heavy loop ";
		}

		// infinite loop patterns
		if (description.find("while true") != std::string::npos || description.find("repeat") != std::string::npos)
		{
			out << "| Issue: Possible infinite loop ";
		}

		// SQL inside Lua
		if (extraDescription.find("SELECT") != std::string::npos || extraDescription.find("UPDATE") != std::string::npos ||
			extraDescription.find("DELETE") != std::string::npos || extraDescription.find("INSERT") != std::string::npos)
		{
			out << "| Issue: SQL inside Lua ";
		}

		// SQL inside loops
		if ((description.find("for") != std::string::npos || description.find("while") != std::string::npos) &&
			(extraDescription.find("SELECT") != std::string::npos || extraDescription.find("UPDATE") != std::string::npos))
		{
			out << "| Issue: SQL inside loop (VERY dangerous) ";
		}

		// event spam
		if (eventName == "onThink" || eventName == "onStepIn" || eventName == "onStepOut" || eventName == "onMove")
		{
			out << "| Issue: Event spam ";
		}

		// large table access
		if (extraDescription.find("globalStorage") != std::string::npos || extraDescription.find("playerStorage") != std::string::npos ||
			extraDescription.find("monsterStorage") != std::string::npos || extraDescription.find("configManager") != std::string::npos)
		{
			out << "| Issue: Large table access ";
		}
	}

	// SQL detection
	if (description.find("SQL") != std::string::npos)
	{
		out << "| Issue: Slow SQL query ";
	}

	// dispatcher overload
	if (description.find("dispatcher") != std::string::npos)
	{
		out << "| Issue: Dispatcher overloaded ";
	}

	out << "\n";

	out.flush();
	out.close();
}

void Stats::writeStats(const std::string& file, const statsMap& stats, const std::string& extraInfo)
{
	if (!g_config.getBool(ConfigManager::USE_SERVER_LOGS))
	{
		return;
	}

	std::ofstream out(getFilePath(FILE_TYPE_LOG, file), std::ofstream::out | std::ofstream::app);
	if (!out.is_open())
	{
		std::clog << "Can't open " << getFilePath(FILE_TYPE_LOG, file) << " (check if directory exists)" << std::endl;
		return;
	}

	if (stats.empty())
	{
		out.close();
		return;
	}

	out << "[" << formatDate(time(nullptr)) << "]\n";

	std::vector<std::pair<std::string, statsData>> pairs;
	pairs.reserve(stats.size());

	for (const auto& it : stats)
	{
		pairs.push_back(it);
	}

	auto compareExecutionTime = [](const std::pair<std::string, statsData>& a, const std::pair<std::string, statsData>& b)
	{
		return a.second.executionTime > b.second.executionTime;
	};
	std::sort(pairs.begin(), pairs.end(), std::move(compareExecutionTime));

	out << extraInfo;

	float total_time = 0.0f;
	out << std::setw(10) << "Time (ms)" << std::setw(10) << "Calls" << std::setw(15) << "Rel usage %" << std::setw(15) << "Real usage %"
		<< " Description\n";

	for (const auto& it : pairs)
	{
		total_time += static_cast<float>(it.second.executionTime);
	}

	for (const auto& it : pairs)
	{
		float percent = 100.f * static_cast<float>(it.second.executionTime) / total_time;
		uint64_t ms = it.second.executionTime / 1000000;
		float realPercent = (static_cast<float>(ms) / static_cast<float>(DUMP_INTERVAL)) * 100.f;

		// ignore irrelevant scripts
		if (percent < 1.0f && ms < 1)
		{
			continue;
		}

		// extract event name
		std::string extra = it.second.extraInfo;
		std::string eventName;
		size_t pos = extra.find(":");
		if (pos != std::string::npos)
		{
			eventName = extra.substr(pos + 1);
		}

		// ignore normal onThink spam
		if (eventName == "onThink" && percent < 5.0f)
		{
			continue;
		}

		// heavy loop detection
		bool heavyLoop = it.first.find("for") != std::string::npos || it.first.find("pairs") != std::string::npos ||
			it.first.find("ipairs") != std::string::npos || it.first.find("while") != std::string::npos ||
			it.first.find("repeat") != std::string::npos;

		if (heavyLoop && percent < 3.0f)
		{
			continue;
		}

		// SQL inside loop always reported
		bool sqlInsideLoop = heavyLoop &&
			(extra.find("SELECT") != std::string::npos || extra.find("UPDATE") != std::string::npos ||
				extra.find("DELETE") != std::string::npos || extra.find("INSERT") != std::string::npos);

		// print entry
		out << std::setw(10) << ms << std::setw(10) << it.second.calls << std::setw(15) << std::setprecision(5) << std::fixed << percent
			<< "%" << std::setw(15) << std::setprecision(5) << std::fixed << realPercent << "%"
			<< " " << it.first;

		if (sqlInsideLoop)
		{
			out << "  [SQL inside loop — VERY dangerous]";
		}

		if (heavyLoop)
		{
			out << "  [Heavy loop]";
		}

		out << "\n";
	}

	out << "\n";
	out.flush();
	out.close();
}
