/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Manages timed events and delayed execution inside the game engine.
 * Responsible for:
 *  - scheduling delayed tasks
 *  - executing timed callbacks
 *  - maintaining heartbeat signals for the freeze watchdog
 */

#ifndef OTX_SCHEDULER_H
#define OTX_SCHEDULER_H

#include "dispatcher.h"
#include <atomic>
#include <unordered_set>
#include <queue>
#include <functional>
#include <string>

#include "thread_holder_base.h"

#ifdef createSchedulerTask
#undef createSchedulerTask
#endif

static constexpr int32_t SCHEDULER_MINTICKS = 50;

extern const std::chrono::steady_clock::time_point SYSTEM_TIME_ZERO;

class SchedulerTask : public Task
{
	public:
		void setEventId(uint32_t id) { eventId = id; }
		uint32_t getEventId() const { return eventId; }

		std::chrono::steady_clock::time_point getCycle() const { return expiration; }

	private:
		SchedulerTask(uint32_t delay, std::function<void(void)>&& taskFunction, const std::string& taskDescription,
			const std::string& taskExtraDescription)
			: Task(delay, std::move(taskFunction), taskDescription, taskExtraDescription)
		{
			expiration = std::chrono::steady_clock::now() + std::chrono::milliseconds(delay);
		}

		uint32_t eventId = 0;

		friend SchedulerTask* createNewSchedulerTask(uint32_t delay, std::function<void(void)>, const std::string& description,
			const std::string& extraDescription);

		friend SchedulerTask* createSchedulerTask(uint32_t delay, std::function<void(void)> f, const std::string& description,
			const std::string& extraDescription);
};

SchedulerTask* createNewSchedulerTask(uint32_t delay, std::function<void(void)> f, const std::string& description,
	const std::string& extraDescription);

inline SchedulerTask* createSchedulerTask(uint32_t delay, std::function<void(void)> f, const std::string& description = "",
	const std::string& extraDescription = "")
{
	return createNewSchedulerTask(delay, std::move(f), description, extraDescription);
}

struct TaskComparator
{
	bool operator()(const SchedulerTask* lhs, const SchedulerTask* rhs) const { return lhs->getCycle() > rhs->getCycle(); }
};

class Scheduler : public ThreadHolder<Scheduler>
{
	public:
		uint32_t addEvent(SchedulerTask* task);
		bool stopEvent(uint32_t eventId);
		void shutdown();
		void threadMain();

	private:
		std::thread thread;
		std::mutex eventLock;
		std::condition_variable eventSignal;

		uint32_t lastEventId{0};
		std::priority_queue<SchedulerTask*, std::deque<SchedulerTask*>, TaskComparator> eventList;
		std::unordered_set<uint32_t> eventIds;
};

extern Scheduler g_scheduler;
extern std::atomic<uint64_t> g_lastSchedulerTick;

#endif // OTX_SCHEDULER_H
