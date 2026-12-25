/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * ProtocolLogin: Handles login handshake, RSA/XTEA negotiation,
 * account authentication, character list retrieval, and MOTD delivery.
 */

#ifndef OTX_PROTOCOL_LOGIN_H
#define OTX_PROTOCOL_LOGIN_H

#include "protocol.h"

class NetworkMessage;

class ProtocolLogin final : public Protocol
{
	public:
		// Protocol metadata
		enum
		{
			server_sends_first = false
		};
		enum
		{
			protocol_identifier = 0x01
		};
		enum
		{
			use_checksum = true
		};

		static const char* protocol_name() { return "login protocol"; }

#ifdef __ENABLE_SERVER_DIAGNOSTIC__
		static uint32_t protocolLoginCount;
#endif

		// Constructor
		explicit ProtocolLogin(Connection_ptr protocolConnection) : Protocol(std::move(protocolConnection)) {}

		// First packet handler
		void onRecvFirstMessage(NetworkMessage& msg) override;

		// Alias kept for compatibility
		static const char* protocolName() { return "login protocol"; }

	protected:
		// Unified disconnect helper
		void disconnectClient(uint8_t error, const char* message);
};

#endif // OTX_PROTOCOL_LOGIN_H
