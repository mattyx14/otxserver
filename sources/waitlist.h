/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * WaitingList: Handles login queue, premium priority, timeout cleanup,
 * and slot calculation when the server is full.
 */

#ifndef OTX_WAITLIST_H
#define OTX_WAITLIST_H

#include <list>
#include <memory>
#include <string>
#include <cstdint>

struct Wait
{
	uint32_t ip;
	std::string name;
	bool premium;
	int64_t timeout;
};

using WaitPtr = std::unique_ptr<Wait>;
using WaitList = std::list<WaitPtr>;

class Player;

class WaitingList
{
	public:
		~WaitingList() = default;

		static WaitingList* getInstance()
		{
			static WaitingList instance;
			return &instance;
		}

		bool login(const Player* player);
		int32_t getSlot(const Player* player);

		static int32_t getTime(int32_t slot);

	protected:
		WaitingList() = default;

		void cleanup();
		WaitList::iterator find(const Player* player, uint32_t& slot);

		int32_t getTimeout(int32_t slot) const { return getTime(slot) + 15; }

	private:
		WaitingList(const WaitingList&) = delete;
		WaitingList& operator=(const WaitingList&) = delete;

		WaitList waitList;
};

#endif // OTX_WAITLIST_H
