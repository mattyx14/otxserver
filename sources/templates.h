/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Templates: Provides AutoList and AutoId utilities for global object tracking,
 * unique ID generation, and safe registration of runtime-managed objects.
 */

#ifndef OTX_TEMPLATES_H
#define OTX_TEMPLATES_H

#include "otsystem.h"
#include <unordered_map>
#include <set>
#include <mutex>

template <class T> class AutoList : public std::unordered_map<uint32_t, T*>
{
	public:
		AutoList() = default;
		virtual ~AutoList() = default;
};

class AutoId
{
	public:
		AutoId()
		{
			std::lock_guard<std::recursive_mutex> guard(lock);

			++count;
			if (count >= 0xFFFFFF)
				count = 1000;

			while (list.find(count) != list.end())
			{
				++count;
				if (count >= 0xFFFFFF)
					count = 1000;
			}

			list.insert(count);
			autoId = count;
		}

		virtual ~AutoId()
		{
			std::lock_guard<std::recursive_mutex> guard(lock);

			auto it = list.find(autoId);
			if (it != list.end())
				list.erase(it);
		}

		uint32_t autoId;

	protected:
		static uint32_t count;

		using List = std::set<uint32_t>;
		static List list;

		static std::recursive_mutex lock;
};
#endif // OTX_TEMPLATES_H
