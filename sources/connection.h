/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Connection system: network sessions, message parsing,
 * protocol handling, and client-server communication.
 */

#ifndef OTX_CONNECTION_H
#define OTX_CONNECTION_H

#include <unordered_set>
#include <deque>
#include <list>
#include <map>
#include <mutex>
#include <ctime>
#include <memory>
#include <chrono>

#include "networkmessage.h"

static constexpr int32_t CONNECTION_WRITE_TIMEOUT = 30;
static constexpr int32_t CONNECTION_READ_TIMEOUT = 30;

class Protocol;
using Protocol_ptr = std::shared_ptr<Protocol>;
class OutputMessage;
using OutputMessage_ptr = std::shared_ptr<OutputMessage>;
class Connection;
using Connection_ptr = std::shared_ptr<Connection>;
using ConnectionWeak_ptr = std::weak_ptr<Connection>;
class ServiceBase;
using Service_ptr = std::shared_ptr<ServiceBase>;
class ServicePort;
using ServicePort_ptr = std::shared_ptr<ServicePort>;
using ConstServicePort_ptr = std::shared_ptr<const ServicePort>;

struct ConnectBlock {
	ConnectBlock(uint64_t attemptTime, uint64_t blockDuration, uint32_t attemptCount)
		: lastAttempt(attemptTime), blockTime(blockDuration), count(attemptCount)
	{
	}

	uint64_t lastAttempt;
	uint64_t blockTime;
	uint32_t count;
};
using IpConnectMap = std::map<uint32_t, ConnectBlock>;

class ConnectionManager
{
	public:
		static ConnectionManager& getInstance()
		{
			static ConnectionManager instance;
			return instance;
		}

		bool acceptConnection(uint32_t clientip);

		Connection_ptr createConnection(asio::io_context& io_service, ConstServicePort_ptr servicePort);
		void releaseConnection(const Connection_ptr& connection);
		void closeAll();
		size_t getConnectionCount();

	protected:
		ConnectionManager() = default;

		std::unordered_set<Connection_ptr> connections;
		std::mutex connectionManagerLock;

		IpConnectMap ipConnectMap;
		std::recursive_mutex lock;
};

class Connection : public std::enable_shared_from_this<Connection>
{
	public:
		Connection(const Connection&) = delete;
		Connection& operator=(const Connection&) = delete;

		enum ConnectionState_t
		{
			CONNECTION_STATE_OPEN,
			CONNECTION_STATE_CLOSED,
		};

		enum
		{
			FORCE_CLOSE = true
		};

		Connection(asio::io_context& io_service, ConstServicePort_ptr servicePort)
			: readTimer(io_service), writeTimer(io_service), service_port(std::move(servicePort)), socket(io_service)
		{
			connectionState = CONNECTION_STATE_OPEN;
			receivedFirst = false;
			packetsSent = 0;
			timeConnected = time(nullptr);
		}

		~Connection();

		friend class ConnectionManager;

		void close(bool force = false);
		void accept(Protocol_ptr protocol);
		void accept();

		void send(const OutputMessage_ptr& msg);

		uint32_t getIP();

	private:
		void parseHeader(const asio::error_code& error);
		void parsePacket(const asio::error_code& error);

		void onWriteOperation(const asio::error_code& error);

		static void handleTimeout(ConnectionWeak_ptr connectionWeak, const asio::error_code& error);

		void closeSocket();
		void internalSend(const OutputMessage_ptr& msg);

		asio::ip::tcp::socket& getSocket() { return socket; }
		friend class ServicePort;

		NetworkMessage msg;

		asio::steady_timer readTimer;
		asio::steady_timer writeTimer;

		std::recursive_mutex connectionLock;

		std::deque<OutputMessage_ptr> messageQueue;

		ConstServicePort_ptr service_port;
		Protocol_ptr protocol;

		asio::ip::tcp::socket socket;

		time_t timeConnected;
		uint32_t packetsSent;

		ConnectionState_t connectionState;
		bool receivedFirst;
};

#endif // OTX_CONNECTION_H
