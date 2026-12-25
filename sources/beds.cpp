/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Beds system: player rest mechanics, house integration, and regeneration logic.
 */

#include "otpch.h"

#include "beds.h"
#include "house.h"
#include "player.h"
#include "iologindata.h"
#include "game.h"
#include "configmanager.h"

#include <algorithm>
#include <ctime>
#include <functional>

extern Game g_game;
extern ConfigManager g_config;

void BedItem::onRemoved()
{
	Item::onRemoved();

	if (!isRemoved())
		return;

	if (house)
		house->removeBed(this);

	if (sleeper && Beds::getInstance()->getBedBySleeper(sleeper) == this)
		Beds::getInstance()->setBedSleeper(nullptr, sleeper);

	house = nullptr;
}

Attr_ReadValue BedItem::readAttr(AttrTypes_t attr, PropStream& propStream)
{
	switch (attr)
	{
		case ATTR_SLEEPERGUID:
		{
			uint32_t _sleeper;
			if (!propStream.getLong(_sleeper))
				return ATTR_READ_ERROR;

			if (_sleeper)
			{
				std::string name;
				if (IOLoginData::getInstance()->getNameByGuid(_sleeper, name))
				{
					setSpecialDescription(name + " is sleeping there.");
					Beds::getInstance()->setBedSleeper(this, _sleeper);
				}
			}

			sleeper = _sleeper;
			return ATTR_READ_CONTINUE;
		}

		case ATTR_SLEEPSTART:
		{
			uint32_t sleepStart;
			if (!propStream.getLong(sleepStart))
				return ATTR_READ_ERROR;

			setAttribute("sleepstart", (int32_t)sleepStart);
			return ATTR_READ_CONTINUE;
		}

		default:
			break;
	}

	return Item::readAttr(attr, propStream);
}

bool BedItem::serializeAttr(PropWriteStream& propWriteStream) const
{
	const bool ret = Item::serializeAttr(propWriteStream);
	if (!sleeper)
		return ret;

	propWriteStream.addByte(ATTR_SLEEPERGUID);
	propWriteStream.addLong(sleeper);
	return ret;
}

BedItem* BedItem::getNextBedItem()
{
	if (Tile* tile = g_game.getTile(getNextPosition(Item::items[getID()].bedPartnerDir, getPosition())))
		return tile->getBedItem();

	return nullptr;
}

bool BedItem::canUse(Player* player)
{
	if (!house || !player || player->isRemoved() || (!player->isPremium() && g_config.getBool(ConfigManager::BED_REQUIRE_PREMIUM)))
		return false;

	if (!sleeper || house->getHouseAccessLevel(player) == HOUSE_OWNER)
		return isBed();

	Player* _player = g_game.getPlayerByGuidEx(sleeper);
	if (!_player)
		return isBed();

	const bool ret = house->getHouseAccessLevel(_player) <= house->getHouseAccessLevel(player);
	if (_player->isVirtual())
		delete _player;

	return ret;
}

void BedItem::sleep(Player* player)
{
	if (!house || !player || player->isRemoved())
		return;

	if (!sleeper)
	{
		Beds::getInstance()->setBedSleeper(this, player->getGUID());
		internalSetSleeper(player);

		BedItem* nextBedItem = getNextBedItem();
		if (nextBedItem)
			nextBedItem->internalSetSleeper(player);

		updateAppearance(player);
		if (nextBedItem)
			nextBedItem->updateAppearance(player);

		if (player->getTile())
			player->getTile()->moveCreature(nullptr, player, getTile());

		g_game.addMagicEffect(player->getPosition(), MAGIC_EFFECT_SLEEP);
		auto kickPlayer = [playerId = player->getID()]()
		{
			g_game.kickPlayer(playerId, false);
		};
		g_scheduler.addEvent(createSchedulerTask(SCHEDULER_MINTICKS, std::move(kickPlayer)));
	}
	else if (Item::items[getID()].transformUseTo)
	{
		wakeUp();
		g_game.addMagicEffect(player->getPosition(), MAGIC_EFFECT_POFF);
	}
	else
	{
		player->sendCancelMessage(RET_NOTPOSSIBLE);
	}
}

void BedItem::wakeUp()
{
	if (!house)
		return;

	if (sleeper)
	{
		if (Player* player = g_game.getPlayerByGuidEx(sleeper))
		{
			regeneratePlayer(player);

			if (player->isVirtual())
			{
				IOLoginData::getInstance()->savePlayer(player);
				delete player;
			}
			else
			{
				g_game.addCreatureHealth(player);
			}
		}
	}

	Beds::getInstance()->setBedSleeper(nullptr, sleeper);
	internalRemoveSleeper();

	BedItem* nextBedItem = getNextBedItem();
	if (nextBedItem)
		nextBedItem->internalRemoveSleeper();

	updateAppearance(nullptr);
	if (nextBedItem)
		nextBedItem->updateAppearance(nullptr);
}

void BedItem::regeneratePlayer(Player* player) const
{
	bool ok;
	const int32_t sleepStart = getIntegerAttribute("sleepstart", ok);
	if (!ok)
		return;

	const int32_t sleptTime = (int32_t)time(nullptr) - sleepStart;
	if (Condition* condition = player->getCondition(CONDITION_REGENERATION, CONDITIONID_DEFAULT))
	{
		int32_t amount = sleptTime / 30;
		if (condition->getTicks() != -1)
		{
			amount = std::min((condition->getTicks() / 1000), sleptTime) / 30;
			const int32_t tmp = condition->getTicks() - (amount * 30000);
			if (tmp <= 0)
				player->removeCondition(condition);
			else
				condition->setTicks(tmp);
		}

		player->changeHealth(amount);
		player->changeMana(amount);
	}

	player->changeSoul((int32_t)std::max(0.f, (float)sleptTime / (60 * 15)));
}

void BedItem::updateAppearance(const Player* player)
{
	const ItemType& it = Item::items[getID()];
	if (it.type != ITEM_TYPE_BED)
		return;

	if (player && it.transformBed[player->getSex(false)])
	{
		const uint16_t newId = it.transformBed[player->getSex(false)];
		const ItemType& newType = Item::items[newId];
		if (newType.type == ITEM_TYPE_BED)
			g_game.transformItem(this, newId);
	}
	else if (it.transformUseTo)
	{
		const ItemType& newType = Item::items[it.transformUseTo];
		if (newType.type == ITEM_TYPE_BED)
			g_game.transformItem(this, it.transformUseTo);
	}
}

void BedItem::internalSetSleeper(const Player* player)
{
	sleeper = player->getGUID();
	setAttribute("sleepstart", (int32_t)time(nullptr));
	setSpecialDescription(player->getName() + " is sleeping there.");
}

void BedItem::internalRemoveSleeper()
{
	sleeper = 0;
	eraseAttribute("sleepstart");
	setSpecialDescription("Nobody is sleeping there.");
}

BedItem* Beds::getBedBySleeper(uint32_t guid)
{
	auto it = BedSleepersMap.find(guid);
	if (it != BedSleepersMap.end())
		return it->second;

	return nullptr;
}
