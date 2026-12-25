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

#ifndef OTX_NETWORKMESSAGE_H
#define OTX_NETWORKMESSAGE_H

#include "const.h"
#include <cstdint>
#include <cstring>
#include <string>

class Item;
class Creature;
class Player;
class Position;
class RSA;

class NetworkMessage
{
	public:
		using MsgSize_t = uint16_t;

		static constexpr MsgSize_t INITIAL_BUFFER_POSITION = 8;
		static constexpr std::size_t HEADER_LENGTH = 2;
		static constexpr std::size_t CHECKSUM_LENGTH = 4;
		static constexpr std::size_t XTEA_MULTIPLE = 8;
		static constexpr std::size_t MAX_STRING_LENGTH = 8192;

		static constexpr std::size_t MAX_BODY_LENGTH = NETWORKMESSAGE_MAXSIZE - HEADER_LENGTH - CHECKSUM_LENGTH - XTEA_MULTIPLE;

		static constexpr std::size_t MAX_PROTOCOL_BODY_LENGTH = MAX_BODY_LENGTH - 10;

		NetworkMessage() { reset(); }

		void reset()
		{
			overrun = false;
			length = 0;
			position = INITIAL_BUFFER_POSITION;
		}

		uint8_t getByte()
		{
			if (!canRead(1))
			{
				return 0;
			}

			return buffer[position++];
		}

		uint8_t getPreviousByte() { return buffer[--position]; }

		template <typename T> T get()
		{
			if (!canRead(sizeof(T)))
			{
				return 0;
			}

			T v;
			std::memcpy(&v, buffer + position, sizeof(T));
			position += sizeof(T);
			return v;
		}

		std::string getString(uint16_t stringLen = 0);
		Position getPosition();

		void skipBytes(int16_t count)
		{
			if (count < 0 && static_cast<uint16_t>(-count) > position)
			{
				overrun = true;
				return;
			}

			position += count;
		}

		void addByte(uint8_t value)
		{
			if (!canAdd(1))
			{
				return;
			}

			buffer[position++] = value;
			length++;
		}

		template <typename T> void add(T value)
		{
			if (!canAdd(sizeof(T)))
			{
				return;
			}

			std::memcpy(buffer + position, &value, sizeof(T));
			position += sizeof(T);
			length += sizeof(T);
		}

		void addBytes(const char* bytes, std::size_t size);
		void addPaddingBytes(std::size_t n);
		void addString(const std::string& value);
		void addDouble(double value, uint8_t precision = 2);

		void addPosition(const Position& pos);
		void addItem(uint16_t id, uint8_t count, Player* player);
		void addItem(const Item* item, Player* player);
		void addItemId(uint16_t itemId, Player* player);

		uint16_t getReplaceMW(uint16_t spriteId = 0, Player* player = nullptr);

		MsgSize_t getLength() const { return length; }

		void setLength(MsgSize_t newLength) { length = newLength; }

		MsgSize_t getBufferPosition() const { return position; }

		uint16_t getLengthHeader() const { return static_cast<uint16_t>(buffer[0] | (buffer[1] << 8)); }

		bool isOverrun() const { return overrun; }

		uint8_t* getBuffer() { return buffer; }

		const uint8_t* getBuffer() const { return buffer; }

		uint8_t* getBodyBuffer()
		{
			position = 2;
			return buffer + HEADER_LENGTH;
		}

		inline bool canReadPublic(std::size_t size) { return canRead(size); }

	protected:
		inline bool canAdd(std::size_t size) const
		{
			if (size >= NETWORKMESSAGE_MAXSIZE)
			{
				return false;
			}

			return (position + size) < MAX_BODY_LENGTH;
		}

		inline bool canRead(std::size_t size)
		{
			if ((position + size) > (static_cast<std::size_t>(length) + 8) ||
				size >= (static_cast<std::size_t>(NETWORKMESSAGE_MAXSIZE) - position))
			{
				overrun = true;
				return false;
			}

			return true;
		}

		inline void advance(std::size_t n) noexcept;
		inline void writeSpriteId(uint16_t spriteId, Player* player);

		MsgSize_t length = 0;
		MsgSize_t position = INITIAL_BUFFER_POSITION;
		bool overrun = false;

		uint8_t buffer[NETWORKMESSAGE_MAXSIZE];
};

#endif // OTX_NETWORKMESSAGE_H
