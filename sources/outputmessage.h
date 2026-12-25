/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Handles outgoing network messages, buffering, autosend scheduling,
 * and optional custom memory allocation for high‑performance dispatch.
 */

#ifndef OTX_OUTPUTMESSAGE_H
#define OTX_OUTPUTMESSAGE_H

#include "networkmessage.h"
#include "connection.h"
#include "tools.h"

class Protocol;

class OutputMessage final : public NetworkMessage
{
	public:
		// start buffer
		OutputMessage() : outputBufferStart(INITIAL_BUFFER_POSITION) {}

		// non-copyable
		OutputMessage(const OutputMessage&) = delete;
		OutputMessage& operator=(const OutputMessage&) = delete;

		// get buffer start
		uint8_t* getOutputBuffer() noexcept { return buffer + outputBufferStart; }

		// write msg length
		void writeMessageLength() { add_header(length); }

		// crypto header
		void addCryptoHeader(bool addChecksum)
		{
			if (addChecksum)
			{
				add_header(adlerChecksum(buffer + outputBufferStart, length));
			}

			writeMessageLength();
		}

		// append network msg
		inline void append(const NetworkMessage& msg) noexcept
		{
			const auto msgLen = msg.getLength();

			if (!canAdd(msgLen))
			{
				return;
			}

			std::memcpy(buffer + position, msg.getBuffer() + 8, msgLen);
			length += msgLen;
			position += msgLen;
		}

		// append output msg
		inline void append(const OutputMessage_ptr& msg) noexcept
		{
			const auto msgLen = msg->getLength();

			if (!canAdd(msgLen))
			{
				return;
			}

			std::memcpy(buffer + position, msg->getBuffer() + 8, msgLen);
			length += msgLen;
			position += msgLen;
		}

	protected:
		// add header
		template <typename T> inline void add_header(T add)
		{
			if (outputBufferStart < sizeof(T))
			{
				return;
			}

			outputBufferStart -= sizeof(T);
			std::memcpy(buffer + outputBufferStart, &add, sizeof(T));
			length += sizeof(T);
		}

		MsgSize_t outputBufferStart;
};

class OutputMessagePool final
{
	public:
		// non-copyable
		OutputMessagePool(const OutputMessagePool&) = delete;
		OutputMessagePool& operator=(const OutputMessagePool&) = delete;

		static OutputMessagePool& getInstance()
		{
			static OutputMessagePool instance;
			return instance;
		}

		void sendAll();
		void scheduleSendAll();

		static OutputMessage_ptr getOutputMessage();

		void addProtocolToAutosend(Protocol_ptr protocol);
		void removeProtocolFromAutosend(const Protocol_ptr& protocol);

	private:
		OutputMessagePool() = default;

		// buffer list
		std::vector<Protocol_ptr> bufferedProtocols;
};

#endif // OTX_OUTPUTMESSAGE_H
