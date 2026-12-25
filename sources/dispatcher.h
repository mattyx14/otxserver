/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Dispatcher: task scheduling and execution thread.
 */

#ifndef OTX_DISPATCHER_H
#define OTX_DISPATCHER_H

#include <condition_variable>
#include <mutex>
#include <deque>
#include <functional>
#include <string>
#include <chrono>
#include <thread>
#include <cstdint>

#include "thread_holder_base.h"
#include "enums.h"
#include "stats.h"

const int DISPATCHER_TASK_EXPIRATION = 2000;
const auto SYSTEM_TIME_ZERO = std::chrono::steady_clock::time_point(std::chrono::milliseconds(0));

class Task
{
	public:
		explicit Task(std::function<void(void)>&& taskFunction, const std::string& taskDescription, const std::string& taskExtraDescription)
			: description(taskDescription), extraDescription(taskExtraDescription), func(std::move(taskFunction))
		{
		}

		Task(uint32_t ms, std::function<void(void)>&& taskFunction, const std::string& taskDescription,
			const std::string& taskExtraDescription)
			: description(taskDescription), extraDescription(taskExtraDescription),
				expiration(std::chrono::steady_clock::now() + std::chrono::milliseconds(ms)), func(std::move(taskFunction))
		{
		}

		virtual ~Task() = default;

		void operator()() { func(); }
		void setDontExpire() { expiration = SYSTEM_TIME_ZERO; }

		bool hasExpired() const { return expiration != SYSTEM_TIME_ZERO && expiration < std::chrono::steady_clock::now(); }

		const std::string description;
		const std::string extraDescription;
		uint64_t executionTime = 0;

	protected:
		std::chrono::steady_clock::time_point expiration = SYSTEM_TIME_ZERO;

	private:
		std::function<void(void)> func;
};

Task* createNewTask(std::function<void(void)> f, const std::string& description, const std::string& extraDescription);
Task* createNewTask(uint32_t expiration, std::function<void(void)> f, const std::string& description, const std::string& extraDescription);

#ifdef createTask
#undef createTask
#endif

inline Task* createTask(std::function<void(void)> f, const std::string& description = "", const std::string& extraDescription = "")
{
	return createNewTask(std::move(f), description, extraDescription);
}

class Dispatcher : public ThreadHolder<Dispatcher>
{
	public:
		Dispatcher() : ThreadHolder()
		{
			static int id = 0;
			dispatcherId = id++;
		}

		void addTask(Task* task, bool push_front = false);
		void shutdown();
		uint64_t getDispatcherCycle() const { return dispatcherCycle; }
		void threadMain();

	private:
		std::mutex taskLock;
		std::condition_variable taskSignal;
		std::deque<Task*> taskList;
		uint64_t dispatcherCycle = 0;
		int dispatcherId = 0;
};

extern Dispatcher g_dispatcher;

#endif // OTX_DISPATCHER_H
