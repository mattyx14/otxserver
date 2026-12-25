/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Core serialization/deserialization for the game protocol.
 * Handles safe reading/writing of primitives, strings, positions,
 * and item data.
 */

#include "otpch.h"

#include "networkmessage.h"

#include "container.h"
#include "creature.h"

#include "player.h"
#include "configmanager.h"

extern ConfigManager g_config;

// Helpers pow10
static constexpr uint32_t pow10_table[10] = {1, 10, 100, 1000, 10000, 100000, 1000000, 10000000, 100000000, 1000000000};

// Helpers advance
inline void NetworkMessage::advance(std::size_t n) noexcept
{
	position += static_cast<MsgSize_t>(n);
	length += static_cast<MsgSize_t>(n);
}

// Helpers spriteId
inline void NetworkMessage::writeSpriteId(uint16_t spriteId, Player* player)
{
	if (g_config.getBool(ConfigManager::MW_REPLACE_ENABLE))
	{
		spriteId = getReplaceMW(spriteId, player);
	}

	add<uint16_t>(spriteId);
}

std::string NetworkMessage::getString(uint16_t stringLen /* = 0 */)
{
	if (stringLen == 0)
	{
		stringLen = get<uint16_t>();
	}

	// extra safety: reject absurd sizes
	if (stringLen > NetworkMessage::MAX_BODY_LENGTH)
	{
		return {};
	}

	if (!canRead(stringLen))
	{
		return {};
	}

	const char* v = reinterpret_cast<const char*>(&buffer[position]);
	position += stringLen;
	return {v, stringLen};
}

Position NetworkMessage::getPosition()
{
	return Position{get<uint16_t>(), get<uint16_t>(), getByte()};
}

void NetworkMessage::addString(const std::string& value)
{
	const std::size_t stringLen = value.size();
	if (stringLen > MAX_STRING_LENGTH || stringLen > std::numeric_limits<uint16_t>::max())
	{
		return;
	}

	if (!canAdd(stringLen + 2))
	{
		return;
	}

	add<uint16_t>(static_cast<uint16_t>(stringLen));
	std::memcpy(buffer + position, value.data(), stringLen);
	advance(stringLen);
}

void NetworkMessage::addDouble(double value, uint8_t precision /* = 2 */)
{
	if (precision > 9)
	{
		precision = 9;
	}

	addByte(precision);

	const uint32_t factor = pow10_table[precision];
	const int64_t scaled = static_cast<int64_t>(value * factor);
	const int64_t base = std::numeric_limits<int32_t>::max();

	int64_t result = base + scaled;
	if (result < 0)
	{
		result = 0;
	}
	else if (result > std::numeric_limits<uint32_t>::max())
	{
		result = std::numeric_limits<uint32_t>::max();
	}

	add<uint32_t>(static_cast<uint32_t>(result));
}

void NetworkMessage::addBytes(const char* bytes, std::size_t size)
{
	if (size > 8192)
	{
		return;
	}

	if (size > NetworkMessage::MAX_BODY_LENGTH - position)
	{
		return;
	}

	if (position + size >= NETWORKMESSAGE_MAXSIZE)
	{
		return;
	}

	if (!canAdd(size))
	{
		return;
	}

	std::memcpy(buffer + position, bytes, size);
	advance(size);
}

void NetworkMessage::addPaddingBytes(std::size_t n)
{
	if (!canAdd(n))
	{
		return;
	}

	std::memset(buffer + position, 0x33, n);
	advance(n);
}

void NetworkMessage::addPosition(const Position& pos)
{
	add<uint16_t>(pos.x);
	add<uint16_t>(pos.y);
	addByte(pos.z);
}

uint16_t NetworkMessage::getReplaceMW(uint16_t spriteId /* = 0 */, Player* player)
{
	if (!player)
	{
		return spriteId;
	}

	const uint16_t mwId = static_cast<uint16_t>(g_config.getNumber(ConfigManager::MWSPRITE_TO_REPLACE));
	if (mwId > 0 && spriteId == mwId)
	{
		std::string value = "-1";
		player->getStorage(STORAGE_MAGIC_WALL_DISPLAY, value);

		if (std::atoi(value.c_str()) == 1)
		{
			spriteId = static_cast<uint16_t>(g_config.getNumber(ConfigManager::NEWSPRITE_TO_MW));
		}
	}

	return spriteId;
}

void NetworkMessage::addItem(uint16_t id, uint8_t count, Player* player)
{
	const ItemType& it = Item::items[id];

	writeSpriteId(it.clientId, player);

	if (it.stackable)
	{
		addByte(count);
	}
	else if (it.isSplash() || it.isFluidContainer())
	{
		const uint8_t fluid = fluidMap[count & 7];
		addByte(fluid);
	}
}

void NetworkMessage::addItem(const Item* item, Player* player)
{
	const ItemType& it = Item::items[item->getID()];

	writeSpriteId(it.clientId, player);

	if (it.stackable)
	{
		const uint16_t itemCount = static_cast<uint16_t>(item->getItemCount());
		addByte(static_cast<uint8_t>(std::min<uint16_t>(0xFF, itemCount)));
	}
	else if (it.isSplash() || it.isFluidContainer())
	{
		const uint8_t fluid = fluidMap[item->getFluidType() & 7];
		addByte(fluid);
	}
}

void NetworkMessage::addItemId(uint16_t itemId, Player* player)
{
	writeSpriteId(Item::items[itemId].clientId, player);
}
