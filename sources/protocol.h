/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Protocol system: Handles low-level connection, encryption (XTEA/RSA),
 * message framing, checksum, and dispatch of incoming/outgoing packets.
 */

#ifndef OTX_PROTOCOL_H
#define OTX_PROTOCOL_H

#include <cstdint>
#include <cstring>
#include <memory>

#include "connection.h"
#include "networkmessage.h"
#include "outputmessage.h"

class Protocol : public std::enable_shared_from_this<Protocol>
{
	public:
		explicit Protocol(Connection_ptr protocolConnection)
			: outputBuffer(nullptr), connection(std::move(protocolConnection)), key{0, 0, 0, 0}, encryptionEnabled(false),
			checksumEnabled(true), rawMessages(false)
		{
		}

		virtual ~Protocol() = default;

		Protocol(const Protocol&) = delete;
		Protocol& operator=(const Protocol&) = delete;

		virtual void parsePacket(NetworkMessage&) {}

		virtual void onSendMessage(const OutputMessage_ptr& msg) const;
		void onRecvMessage(NetworkMessage& msg);
		virtual void onRecvFirstMessage(NetworkMessage& msg) = 0;
		virtual void onConnect() {}

		bool isConnectionExpired() const { return connection.expired(); }

		Connection_ptr getConnection() const { return connection.lock(); }

		uint32_t getIP() const;

		OutputMessage_ptr getOutputBuffer();
		OutputMessage_ptr getOutputBuffer(int32_t size);

		OutputMessage_ptr& getCurrentBuffer() { return outputBuffer; }

		void send(OutputMessage_ptr msg) const
		{
			if (auto conn = getConnection())
			{
				conn->send(std::move(msg));
			}
		}

	protected:
		void disconnect() const
		{
			if (auto conn = getConnection())
			{
				conn->close();
			}
		}

		void enableXTEAEncryption() { encryptionEnabled = true; }

		void setXTEAKey(const uint32_t* keyPtr) { std::memcpy(key, keyPtr, sizeof(uint32_t) * 4); }

		void disableChecksum() { checksumEnabled = false; }

		void XTEA_encrypt(OutputMessage& msg) const;
		bool XTEA_decrypt(NetworkMessage& msg) const;
		static bool RSA_decrypt(NetworkMessage& msg);

		void setRawMessages(bool value) { rawMessages = value; }

		virtual void release() {}

		friend class Connection;

		OutputMessage_ptr outputBuffer;

	private:
		const ConnectionWeak_ptr connection;
		uint32_t key[4];
		bool encryptionEnabled;
		bool checksumEnabled;
		bool rawMessages;
};

#endif // OTX_PROTOCOL_H
