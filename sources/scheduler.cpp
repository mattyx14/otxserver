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

#include "otpch.h"

#include "scheduler.h"
#include "otsystem.h" // Needed for OTSYS_TIME()

// Global heartbeat for watchdog
std::atomic<uint64_t> g_lastSchedulerTick{0};

void Scheduler::threadMain()
{
	std::unique_lock<std::mutex> eventLockUnique(eventLock, std::defer_lock);

	while (getState() != THREAD_STATE_TERMINATED)
	{
		// Watchdog heartbeat update
		g_lastSchedulerTick.store(OTSYS_TIME());

		std::cv_status ret = std::cv_status::no_timeout;

		eventLockUnique.lock();
		if (getState() == THREAD_STATE_TERMINATED)
		{
			eventLockUnique.unlock();
			break;
		}

		if (eventList.empty())
		{
			eventSignal.wait(eventLockUnique);
		}
		else
		{
			ret = eventSignal.wait_until(eventLockUnique, eventList.top()->getCycle());
		}

		if (ret == std::cv_status::timeout && !eventList.empty())
		{
			SchedulerTask* task = eventList.top();
			eventList.pop();

			auto it = eventIds.find(task->getEventId());
			if (it == eventIds.end())
			{
				eventLockUnique.unlock();
				delete task;
				continue;
			}

			eventIds.erase(it);
			eventLockUnique.unlock();

			task->setDontExpire();
			g_dispatcher.addTask(task, true);
		}
		else
		{
			eventLockUnique.unlock();
		}
	}
}

uint32_t Scheduler::addEvent(SchedulerTask* task)
{
	eventLock.lock();

	if (getState() != THREAD_STATE_RUNNING)
	{
		eventLock.unlock();
		delete task;
		return 0;
	}

	if (task->getEventId() == 0)
	{
		if (++lastEventId == 0)
		{
			lastEventId = 1;
		}

		task->setEventId(lastEventId);
	}

	uint32_t eventId = task->getEventId();
	eventIds.insert(eventId);

	eventList.push(task);

	bool do_signal = (task == eventList.top());

	eventLock.unlock();

	if (do_signal)
	{
		eventSignal.notify_one();
	}

	return eventId;
}

bool Scheduler::stopEvent(uint32_t eventId)
{
	if (eventId == 0)
	{
		return false;
	}

	std::lock_guard<std::mutex> lockClass(eventLock);

	auto it = eventIds.find(eventId);
	if (it == eventIds.end())
	{
		return false;
	}

	eventIds.erase(it);
	return true;
}

void Scheduler::shutdown()
{
	setState(THREAD_STATE_TERMINATED);
	eventLock.lock();

	while (!eventList.empty())
	{
		delete eventList.top();
		eventList.pop();
	}

	eventIds.clear();
	eventLock.unlock();
	eventSignal.notify_one();
}

SchedulerTask* createNewSchedulerTask(
	uint32_t delay, std::function<void(void)> f, const std::string& description, const std::string& extraDescription)
{
	return new SchedulerTask(delay, std::move(f), description, extraDescription);
}
