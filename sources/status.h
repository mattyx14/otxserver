/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Handles status queries for OTServList, monitoring tools,
 * and external server information requests.
 */

#ifndef OTX_STATUS_H
#define OTX_STATUS_H

#include <map>
#include <mutex>
#include <string>

#include "networkmessage.h"
#include "protocol.h"

class ProtocolStatus final : public Protocol
{
	public:
		enum
		{
			server_sends_first = false
		};
		enum
		{
			protocol_identifier = 0xFF
		};
		enum
		{
			use_checksum = false
		};

		static const char* protocol_name() { return "status protocol"; }

		explicit ProtocolStatus(Connection_ptr protocolConnection) : Protocol(std::move(protocolConnection)) {}

		void onRecvFirstMessage(NetworkMessage& msg) final;

		void sendStatusString();
		void sendInfo(uint16_t requestedInfo, const std::string& characterName);

		static const uint64_t start;

	protected:
		static std::map<uint32_t, int64_t> ipConnectMap;
		static std::mutex ipMutex;
};

#endif // OTX_STATUS_H
