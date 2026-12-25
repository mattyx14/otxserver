/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Protocol system: Handles low-level connection, encryption (XTEA/RSA),
 * message framing, checksum, and dispatch of incoming/outgoing packets.
 */

#include "otpch.h"

#include "protocol.h"
#include "xtea.h"
#include "outputmessage.h"
#include "rsa.h"

extern RSA g_RSA;

void Protocol::onSendMessage(const OutputMessage_ptr& msg) const
{
	if (!rawMessages)
	{
		// Always prepend inner length first (goes at offset 6..7)
		msg->writeMessageLength();

		if (encryptionEnabled)
		{
			// Encrypt from outputBufferStart (includes inner length + body)
			XTEA_encrypt(*msg);

			// Then prepend checksum (2..5) and outer length (0..1)
			msg->addCryptoHeader(checksumEnabled);
		}
	}
}

void Protocol::onRecvMessage(NetworkMessage& msg)
{
	if (encryptionEnabled && !XTEA_decrypt(msg))
	{
		return;
	}

	parsePacket(msg);
}

OutputMessage_ptr Protocol::getOutputBuffer()
{
	if (!outputBuffer)
	{
		outputBuffer = OutputMessagePool::getOutputMessage();
	}

	return outputBuffer;
}

OutputMessage_ptr Protocol::getOutputBuffer(int32_t size)
{
	if (!outputBuffer)
	{
		outputBuffer = OutputMessagePool::getOutputMessage();
		return outputBuffer;
	}

	// Prevent sending empty messages
	if (outputBuffer->getLength() == 0)
	{
		outputBuffer = OutputMessagePool::getOutputMessage();
		return outputBuffer;
	}

	// If message would overflow, send current buffer
	if (size > 0 &&
		(static_cast<std::size_t>(outputBuffer->getLength()) + static_cast<std::size_t>(size)) > NetworkMessage::MAX_PROTOCOL_BODY_LENGTH)
	{
		send(outputBuffer);
		outputBuffer.reset();
		outputBuffer = OutputMessagePool::getOutputMessage();
	}

	return outputBuffer;
}

void Protocol::XTEA_encrypt(OutputMessage& msg) const
{
	const uint32_t k[] = {key[0], key[1], key[2], key[3]};

	const size_t paddingBytes = msg.getLength() % 8;
	if (paddingBytes != 0)
	{
		if (msg.getLength() + (8 - paddingBytes) > NetworkMessage::MAX_PROTOCOL_BODY_LENGTH)
		{
			return; // Prevent overflow
		}

		msg.addPaddingBytes(8 - paddingBytes);
	}

	xteaEncrypt(msg.getOutputBuffer(), msg.getLength(), k);
}

bool Protocol::XTEA_decrypt(NetworkMessage& msg) const
{
	if (((msg.getLength() - 6) & 7) != 0)
	{
		return false;
	}

	static constexpr uint32_t delta = 0x61C88647;

	uint8_t* buffer = msg.getBuffer() + msg.getBufferPosition();
	const size_t messageLength = (msg.getLength() - 6);
	size_t readPos = 0;
	const uint32_t k[] = {key[0], key[1], key[2], key[3]};

	while (readPos < messageLength)
	{
		uint32_t v0;
		std::memcpy(&v0, buffer + readPos, 4);
		uint32_t v1;
		std::memcpy(&v1, buffer + readPos + 4, 4);

		uint32_t sum = 0xC6EF3720;

		for (int32_t i = 32; --i >= 0;)
		{
			v1 -= ((v0 << 4 ^ v0 >> 5) + v0) ^ (sum + k[(sum >> 11) & 3]);
			sum += delta;
			v0 -= ((v1 << 4 ^ v1 >> 5) + v1) ^ (sum + k[sum & 3]);
		}

		std::memcpy(buffer + readPos, &v0, 4);
		readPos += 4;
		std::memcpy(buffer + readPos, &v1, 4);
		readPos += 4;
	}

	const uint16_t innerLength = msg.get<uint16_t>();

	// Strict validation
	if (innerLength == 0 || innerLength > NetworkMessage::MAX_PROTOCOL_BODY_LENGTH || innerLength > msg.getLength() - 8)
	{
		return false;
	}

	msg.setLength(innerLength);
	return true;
}

bool Protocol::RSA_decrypt(NetworkMessage& msg)
{
	if ((msg.getLength() - msg.getBufferPosition()) != 128)
	{
		return false;
	}

	if (!g_RSA.decrypt(reinterpret_cast<char*>(msg.getBuffer()) + msg.getBufferPosition(), 128))
	{
		return false;
	}

	return msg.getByte() == 0;
}

uint32_t Protocol::getIP() const
{
	if (auto conn = getConnection())
	{
		return conn->getIP();
	}

	return 0;
}
