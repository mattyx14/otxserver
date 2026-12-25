/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * ThreadHolder: Base class for threaded subsystems (dispatcher, scheduler, etc.).
 * Provides thread lifecycle management, atomic state handling, and safe joining.
 */

#ifndef OTX_THREAD_HOLDER_H
#define OTX_THREAD_HOLDER_H

#include <thread>
#include <atomic>
#include "enums.h"

template <typename Derived> class ThreadHolder
{
	public:
		ThreadHolder() : threadState(THREAD_STATE_TERMINATED) {}

		void start()
		{
			if (getState() == THREAD_STATE_RUNNING)
				return;

			setState(THREAD_STATE_RUNNING);

			auto run = [this]()
			{
				try
				{
					static_cast<Derived*>(this)->threadMain();
				}
				catch (...)
				{
					setState(THREAD_STATE_TERMINATED);
				}
			};
			thread = std::thread(std::move(run));
		}

		void stop() { setState(THREAD_STATE_CLOSING); }

		void join()
		{
			if (thread.joinable())
			{
				thread.join();
			}
		}

	protected:
		void setState(ThreadState newState) { threadState.store(newState, std::memory_order_relaxed); }

		ThreadState getState() const { return threadState.load(std::memory_order_relaxed); }

	private:
		std::atomic<ThreadState> threadState;
		std::thread thread;
};

#endif // OTX_THREAD_HOLDER_H
