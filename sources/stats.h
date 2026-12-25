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

#ifndef OTX_STATS_H
#define OTX_STATS_H

#include "thread_holder_base.h"

#include <forward_list>
#include <atomic>
#include <mutex>
#include <map>
#include <string>
#include <chrono>

class Task;

#define createTask(function) createNewTask(function, #function, __FUNCTION__)
#define createTimedTask(delay, function) createNewTask(delay, function, #function, __FUNCTION__)
#define createSchedulerTask(delay, function) createNewSchedulerTask(delay, function, #function, __FUNCTION__)
#define addGameTask(function, ...) addNewGameTask(function, #function, __FUNCTION__, __VA_ARGS__)
#define addGameTimedTask(delay, function, ...) addNewGameTaskTimed(delay, function, #function, __FUNCTION__, __VA_ARGS__)
#define addGameTaskTimed(delay, function, ...) addNewGameTaskTimed(delay, function, #function, __FUNCTION__, __VA_ARGS__)
#define addGameTaskWithPlayer(player, function, ...) addNewGameTask(function, #function, player, __VA_ARGS__)
#define addGameTimedTaskWithPlayer(player, delay, function, ...) addNewGameTaskTimed(delay, function, #function, player, __VA_ARGS__)

struct Stat
{
	Stat(uint64_t _executionTime, const std::string& _description, const std::string& _extraDescription)
		: executionTime(_executionTime), description(_description), extraDescription(_extraDescription)
	{
	}

	uint64_t executionTime = 0;
	std::string description;
	std::string extraDescription;
};

struct statsData
{
	statsData(uint32_t _calls, uint64_t _executionTime, const std::string& _extraInfo)
		: calls(_calls), executionTime(_executionTime), extraInfo(_extraInfo)
	{
	}

	uint32_t calls = 0;
	uint64_t executionTime = 0;
	std::string extraInfo;
};

using statsMap = std::map<std::string, statsData>;

class Stats : public ThreadHolder<Stats>
{
	public:
		void threadMain();
		void shutdown() { setState(THREAD_STATE_TERMINATED); }

		void addDispatcherTask(int index, Task* task);
		void addLuaStats(Stat* stats);
		void addSqlStats(Stat* stats);
		void addSpecialStats(Stat* stats);

		std::atomic<uint64_t>& dispatcherWaitTime(int index) { return dispatchers[index].waitTime; }

		static uint32_t SLOW_EXECUTION_TIME;
		static uint32_t VERY_SLOW_EXECUTION_TIME;
		static int64_t DUMP_INTERVAL;

		std::atomic<uint32_t> playersOnline;

	private:
		void parseDispatchersQueue(std::vector<std::forward_list<Task*>> queues);
		void parseLuaQueue(std::forward_list<Stat*>& queue);
		void parseSqlQueue(std::forward_list<Stat*>& queue);
		void parseSpecialQueue(std::forward_list<Stat*>& queue);

		void writeSlowInfo(const std::string& file, uint64_t executionTime, const std::string& description,
			const std::string& extraDescription);

		void writeStats(const std::string& file, const statsMap& stats, const std::string& extraInfo = "");

		std::mutex statsLock;

		struct DispatcherStats
		{
			std::forward_list<Task*> queue;
			statsMap stats;
			std::atomic<uint64_t> waitTime;
			int64_t lastDump;
		} dispatchers[3];

		struct LuaStats
		{
			std::forward_list<Stat*> queue;
			statsMap stats;
			int64_t lastDump;
		} lua, sql, special;
};

extern Stats g_stats;

class AutoStat
{
	public:
		AutoStat(const std::string& description, const std::string& extraDescription = "")
			: time_point(std::chrono::high_resolution_clock::now()), stat(new Stat(0, description, extraDescription))
		{
		}

		~AutoStat()
		{
			stat->executionTime =
				std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::high_resolution_clock::now() - time_point).count();
			stat->executionTime -= minusTime;
			g_stats.addSpecialStats(stat);
		}

	protected:
		uint64_t minusTime = 0;
		std::chrono::high_resolution_clock::time_point time_point;

	private:
		Stat* stat;
};

class AutoStatRecursive : public AutoStat
{
	public:
		AutoStatRecursive(const std::string& description, const std::string& extraDescription = "")
			: AutoStat(description, extraDescription)
		{
			parent = activeStat;
			activeStat = this;
		}

		~AutoStatRecursive()
		{
			assert(activeStat == this);
			activeStat = parent;

			if (activeStat)
			{
				activeStat->minusTime +=
					std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::high_resolution_clock::now() - time_point).count();
			}
		}

	private:
		static AutoStatRecursive* activeStat;
		AutoStatRecursive* parent;
};

#endif // OTX_STATS_H
