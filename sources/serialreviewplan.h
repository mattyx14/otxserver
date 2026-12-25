/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Plans pending duplicate rows for a player without selecting the final copy.
 */

#ifndef OTX_SERIALREVIEWPLAN_H
#define OTX_SERIALREVIEWPLAN_H

#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace serialreview
{
template <typename Item>
std::vector<std::pair<size_t, size_t>> planPlayerRows(const std::vector<std::vector<Item>>& groups,
	size_t firstGroup, size_t firstItem, int64_t playerId)
{
	std::vector<std::pair<size_t, size_t>> planned;
	if (playerId <= 0 || firstGroup >= groups.size())
		return planned;
	for (size_t g = firstGroup; g < groups.size(); ++g)
	{
		const std::vector<Item>& group = groups[g];
		if (group.size() < 2)
			continue;
		size_t remaining = group.size();
		for (size_t i = g == firstGroup ? firstItem : 0; i < group.size() && remaining > 1; ++i)
		{
			if (group[i].playerId != playerId || group[i].playerName.empty())
				continue;
			planned.emplace_back(g, i);
			--remaining;
		}
	}
	return planned;
}
}

#endif // OTX_SERIALREVIEWPLAN_H