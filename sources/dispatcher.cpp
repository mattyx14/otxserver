/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Dispatcher: task scheduling and execution thread.
 */

#include "otpch.h"
#include "dispatcher.h"
#include "game.h"
#include "outputmessage.h"

extern Game g_game;

Task* createNewTask(std::function<void(void)> f, const std::string& description, const std::string& extraDescription)
{
	return new Task(std::move(f), description, extraDescription);
}

Task* createNewTask(uint32_t expiration, std::function<void(void)> f, const std::string& description, const std::string& extraDescription)
{
	return new Task(expiration, std::move(f), description, extraDescription);
}

void Dispatcher::threadMain()
{
	while (getState() != THREAD_STATE_TERMINATED)
	{
		Task* task = nullptr;

		{
			std::unique_lock<std::mutex> lock(taskLock);
			auto hasTaskOrTerminated = [this]
			{
				return !taskList.empty() || getState() == THREAD_STATE_TERMINATED;
			};
			taskSignal.wait(lock, std::move(hasTaskOrTerminated));

			if (getState() == THREAD_STATE_TERMINATED)
				break;

			task = taskList.front();
			taskList.pop_front();
		}

		const auto start = std::chrono::steady_clock::now();

		if (task && !task->hasExpired())
		{
			++dispatcherCycle;
			try
			{
				(*task)();
				g_game.clearSpectatorCache();
			}
			catch (const std::exception& e)
			{
				std::cerr << "[Dispatcher] Task exception: " << e.what() << std::endl;
			}
			catch (...)
			{
				std::cerr << "[Dispatcher] Task exception: unknown error" << std::endl;
			}
		}

		if (task)
		{
			task->executionTime = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - start).count();
			g_stats.addDispatcherTask(dispatcherId, task);
		}
	}
}

void Dispatcher::addTask(Task* task, bool push_front)
{
	bool do_signal = false;

	{
		std::lock_guard<std::mutex> lock(taskLock);

		if (getState() == THREAD_STATE_RUNNING)
		{
			do_signal = taskList.empty();
			if (push_front)
			{
				taskList.push_front(task);
			}
			else
			{
				taskList.push_back(task);
			}
		}
		else
		{
			// Invalid state: freeing to prevent a leak.
			delete task;
		}
	}

	if (do_signal)
		taskSignal.notify_one();
}

void Dispatcher::shutdown()
{
	std::deque<Task*> pendingTasks;
	{
		std::lock_guard<std::mutex> lock(taskLock);
		setState(THREAD_STATE_TERMINATED);
		pendingTasks.swap(taskList);
	}
	for (Task* task : pendingTasks)
		delete task;
	taskSignal.notify_one();
}
