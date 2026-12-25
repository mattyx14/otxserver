/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * WaitingList: Handles login queue, premium priority, timeout cleanup,
 * and slot calculation when the server is full.
 */

#include "otpch.h"
#include "waitlist.h"

#include "player.h"
#include "configmanager.h"
#include "game.h"

extern ConfigManager g_config;
extern Game g_game;

WaitList::iterator WaitingList::find(const Player* player, uint32_t& slot)
{
	slot = 1;

	for (auto it = waitList.begin(); it != waitList.end(); ++it)
	{
		const Wait* w = it->get();

		if (!w)
		{
			++slot;
			continue;
		}

		if (w->ip == player->getIP() && iequals(w->name, player->getName()))
		{
			return it;
		}

		++slot;
	}

	return waitList.end();
}

int32_t WaitingList::getTime(int32_t slot)
{
	if (slot < 5)
		return 5;

	if (slot < 10)
		return 10;

	if (slot < 20)
		return 20;

	if (slot < 50)
		return 60;

	return 120;
}

bool WaitingList::login(const Player* player)
{
	const uint32_t online = g_game.getPlayersOnline();
	const uint32_t max = g_config.getNumber(ConfigManager::MAX_PLAYERS);

	if (player->hasFlag(PlayerFlag_CanAlwaysLogin) || player->isAccountManager() || (waitList.empty() && online < max) ||
		(g_config.getBool(ConfigManager::PREMIUM_SKIP_WAIT) && player->isPremium()))
	{
		return true;
	}

	cleanup();

	uint32_t slot = 0;
	auto it = find(player, slot);

	if (it != waitList.end())
	{
		if ((online + slot) > max)
		{
			(*it)->timeout = OTSYS_TIME() + getTimeout(slot) * 1000;

			return false;
		}

		waitList.erase(it);
		return true;
	}

	auto wait = std::make_unique<Wait>();

	wait->name = player->getName();
	wait->ip = player->getIP();
	wait->premium = player->isPremium();

	WaitList::iterator inserted;

	if (player->isPremium())
	{
		slot = 1;
		auto insertPos = waitList.end();

		for (auto wit = waitList.begin(); wit != waitList.end(); ++wit)
		{
			if (!(*wit)->premium)
			{
				insertPos = wit;
				break;
			}

			++slot;
		}

		inserted = waitList.insert(insertPos, std::move(wait));
	}
	else
	{
		waitList.push_back(std::move(wait));
		inserted = std::prev(waitList.end());
		slot = static_cast<uint32_t>(waitList.size());
	}

	(*inserted)->timeout = OTSYS_TIME() + getTimeout(slot) * 1000;

	return false;
}

int32_t WaitingList::getSlot(const Player* player)
{
	uint32_t slot = 0;

	auto it = find(player, slot);

	return (it != waitList.end() ? static_cast<int32_t>(slot) : -1);
}

void WaitingList::cleanup()
{
	const int64_t now = OTSYS_TIME();

	for (auto it = waitList.begin(); it != waitList.end();)
	{
		if ((*it)->timeout <= now)
			it = waitList.erase(it);
		else
			++it;
	}
}
