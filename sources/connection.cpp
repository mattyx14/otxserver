/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Connection system: network sessions, message parsing, 
 * protocol handling, and client-server communication.
 */

#include "otpch.h"

#include "configmanager.h"
#include "connection.h"
#include "outputmessage.h"
#include "protocol.h"
#include "scheduler.h"
#include "server.h"

extern ConfigManager g_config;

bool ConnectionManager::acceptConnection(uint32_t clientip)
{
	std::lock_guard<std::recursive_mutex> lockClass(lock);

	uint64_t currentTime = OTSYS_TIME();

	auto it = ipConnectMap.find(clientip);
	if (it == ipConnectMap.end())
	{
		ipConnectMap.emplace(clientip, ConnectBlock(currentTime, 0, 1));
		return true;
	}

	ConnectBlock& connectBlock = it->second;
	if (connectBlock.blockTime > currentTime)
	{
		connectBlock.blockTime += 250;
		return false;
	}

	int64_t timeDiff = currentTime - connectBlock.lastAttempt;
	connectBlock.lastAttempt = currentTime;
	if (timeDiff <= 5000)
	{
		if (++connectBlock.count > 5)
		{
			connectBlock.count = 0;
			if (timeDiff <= 500)
			{
				connectBlock.blockTime = currentTime + 3000;
				return false;
			}
		}
	}
	else
	{
		connectBlock.count = 1;
	}

	return true;
}

Connection_ptr ConnectionManager::createConnection(asio::io_context& io_service, ConstServicePort_ptr servicePort)
{
	std::lock_guard<std::mutex> lockClass(connectionManagerLock);

	auto connection = std::make_shared<Connection>(io_service, servicePort);
	connections.insert(connection);
	return connection;
}

void ConnectionManager::releaseConnection(const Connection_ptr& connection)
{
	std::lock_guard<std::mutex> lockClass(connectionManagerLock);
	connections.erase(connection);
}

size_t ConnectionManager::getConnectionCount()
{
	std::lock_guard<std::mutex> lockClass(connectionManagerLock);
	return connections.size();
}

void ConnectionManager::closeAll()
{
	std::vector<Connection_ptr> connectionsToClose;
	{
		std::lock_guard<std::mutex> lockClass(connectionManagerLock);
		connectionsToClose.reserve(connections.size());
		for (const auto& connection : connections)
		{
			connectionsToClose.push_back(connection);
		}

		connections.clear();
	}

	for (const auto& connection : connectionsToClose)
	{
		connection->close(Connection::FORCE_CLOSE);
	}
}

void Connection::close(bool force)
{
	ConnectionManager::getInstance().releaseConnection(shared_from_this());

	std::lock_guard<std::recursive_mutex> lockClass(connectionLock);
	if (connectionState != CONNECTION_STATE_OPEN)
	{
		return;
	}

	connectionState = CONNECTION_STATE_CLOSED;

	if (protocol)
	{
		Protocol_ptr p = protocol;
		auto releaseProtocol = [p]()
		{
			p->release();
		};
		g_dispatcher.addTask(createTask(std::move(releaseProtocol)));
	}

	if (messageQueue.empty() || force)
	{
		closeSocket();
	}
}

void Connection::closeSocket()
{
	if (socket.is_open())
	{
		try
		{
			readTimer.cancel();
			writeTimer.cancel();
			asio::error_code error;
			socket.shutdown(asio::ip::tcp::socket::shutdown_both, error);
			socket.close(error);
		}
		catch (asio::system_error& e)
		{
			std::cout << "[Network error - Connection::closeSocket] " << e.what() << std::endl;
		}
	}
}

Connection::~Connection()
{
	closeSocket();
}

void Connection::accept(Protocol_ptr acceptedProtocol)
{
	this->protocol = acceptedProtocol;

	auto connectProtocol = [acceptedProtocol]()
	{
		acceptedProtocol->onConnect();
	};
	g_dispatcher.addTask(createTask(std::move(connectProtocol)));

	accept();
}

void Connection::accept()
{
	std::lock_guard<std::recursive_mutex> lockClass(connectionLock);
	try
	{
		readTimer.expires_after(std::chrono::seconds(CONNECTION_READ_TIMEOUT));

		auto self = shared_from_this();
		ConnectionWeak_ptr weak(self);

		auto handleTimeout = [weak](const asio::error_code& error)
		{
			Connection::handleTimeout(weak, error);
		};
		readTimer.async_wait(std::move(handleTimeout));

		auto handleHeader = [self](const asio::error_code& error, std::size_t)
		{
			self->parseHeader(error);
		};
		asio::async_read(socket, asio::buffer(msg.getBuffer(), NetworkMessage::HEADER_LENGTH), std::move(handleHeader));
	}
	catch (asio::system_error& e)
	{
		std::cout << "[Network error - Connection::accept] " << e.what() << std::endl;
		close(FORCE_CLOSE);
	}
}

void Connection::parseHeader(const asio::error_code& error)
{
	std::lock_guard<std::recursive_mutex> lockClass(connectionLock);
	readTimer.cancel();

	if (error)
	{
		close(FORCE_CLOSE);
		return;
	}
	else if (connectionState != CONNECTION_STATE_OPEN)
	{
		return;
	}

	uint32_t now = static_cast<uint32_t>(time(nullptr));
	uint32_t elapsed = now - static_cast<uint32_t>(timeConnected);
	if (elapsed == 0)
		elapsed = 1;

	if ((++packetsSent / elapsed) > static_cast<uint32_t>(g_config.getNumber(ConfigManager::MAX_PACKETS_PER_SECOND)))
	{
		std::cout << convertIPAddress(getIP()) << " disconnected for exceeding packet per second limit." << std::endl;
		close();
		return;
	}

	if (elapsed > 2)
	{
		timeConnected = now;
		packetsSent = 0;
	}

	uint16_t size = msg.getLengthHeader();
	if (size == 0 || size > NETWORKMESSAGE_MAXSIZE - 16)
	{
		close(FORCE_CLOSE);
		return;
	}

	try
	{
		readTimer.expires_after(std::chrono::seconds(CONNECTION_READ_TIMEOUT));

		auto self = shared_from_this();
		ConnectionWeak_ptr weak(self);

		auto handleTimeout = [weak](const asio::error_code& errorCode)
		{
			Connection::handleTimeout(weak, errorCode);
		};
		readTimer.async_wait(std::move(handleTimeout));

		msg.setLength(size + NetworkMessage::HEADER_LENGTH);

		auto handlePacket = [self](const asio::error_code& errorCode, std::size_t)
		{
			self->parsePacket(errorCode);
		};
		asio::async_read(socket, asio::buffer(msg.getBodyBuffer(), size), std::move(handlePacket));
	}
	catch (asio::system_error& e)
	{
		std::cout << "[Network error - Connection::parseHeader] " << e.what() << std::endl;
		close(FORCE_CLOSE);
	}
}

void Connection::parsePacket(const asio::error_code& error)
{
	std::lock_guard<std::recursive_mutex> lockClass(connectionLock);
	readTimer.cancel();

	if (error)
	{
		close(FORCE_CLOSE);
		return;
	}
	else if (connectionState != CONNECTION_STATE_OPEN)
	{
		return;
	}

	uint32_t checksum;
	int32_t len = msg.getLength() - msg.getBufferPosition() - NetworkMessage::CHECKSUM_LENGTH;
	if (len > 0)
	{
		checksum = adlerChecksum(msg.getBuffer() + msg.getBufferPosition() + NetworkMessage::CHECKSUM_LENGTH, len);
	}
	else
	{
		checksum = 0;
	}

	uint32_t recvChecksum = msg.get<uint32_t>();
	if (recvChecksum != checksum)
	{
		msg.skipBytes(-static_cast<int16_t>(NetworkMessage::CHECKSUM_LENGTH));
	}

	if (!receivedFirst)
	{
		receivedFirst = true;

		if (!protocol)
		{
			protocol = service_port->make_protocol(recvChecksum == checksum, msg, shared_from_this());
			if (!protocol)
			{
				close(FORCE_CLOSE);
				return;
			}
		}
		else
		{
			msg.skipBytes(1);
		}

		protocol->onRecvFirstMessage(msg);
	}
	else
	{
		protocol->onRecvMessage(msg);
	}

	try
	{
		readTimer.expires_after(std::chrono::seconds(CONNECTION_READ_TIMEOUT));

		auto self = shared_from_this();
		ConnectionWeak_ptr weak(self);

		auto handleTimeout = [weak](const asio::error_code& errorCode)
		{
			Connection::handleTimeout(weak, errorCode);
		};
		readTimer.async_wait(std::move(handleTimeout));

		auto handleHeader = [self](const asio::error_code& errorCode, std::size_t)
		{
			self->parseHeader(errorCode);
		};
		asio::async_read(socket, asio::buffer(msg.getBuffer(), NetworkMessage::HEADER_LENGTH), std::move(handleHeader));
	}
	catch (asio::system_error& e)
	{
		std::cout << "[Network error - Connection::parsePacket] " << e.what() << std::endl;
		close(FORCE_CLOSE);
	}
}

void Connection::send(const OutputMessage_ptr& outputMessage)
{
	std::lock_guard<std::recursive_mutex> lockClass(connectionLock);
	if (connectionState != CONNECTION_STATE_OPEN || !outputMessage)
	{
		return;
	}

	bool noPendingWrite = messageQueue.empty();
	messageQueue.emplace_back(outputMessage);
	if (noPendingWrite)
	{
		internalSend(outputMessage);
	}
}

void Connection::internalSend(const OutputMessage_ptr& outputMessage)
{
	if (!protocol)
	{
		close(FORCE_CLOSE);
		return;
	}

	protocol->onSendMessage(outputMessage);

	try
	{
		if (!socket.is_open())
		{
			close(FORCE_CLOSE);
			return;
		}

		writeTimer.expires_after(std::chrono::seconds(CONNECTION_WRITE_TIMEOUT));

		auto self = shared_from_this();
		ConnectionWeak_ptr weak(self);

		auto handleTimeout = [weak](const asio::error_code& errorCode)
		{
			Connection::handleTimeout(weak, errorCode);
		};
		writeTimer.async_wait(std::move(handleTimeout));

		auto handleWrite = [self](const asio::error_code& errorCode, std::size_t)
		{
			self->onWriteOperation(errorCode);
		};
		asio::async_write(socket, asio::buffer(outputMessage->getOutputBuffer(), outputMessage->getLength()), std::move(handleWrite));
	}
	catch (asio::system_error& e)
	{
		std::cout << "[Network error - Connection::internalSend] " << e.what() << std::endl;
		close(FORCE_CLOSE);
	}
}

uint32_t Connection::getIP()
{
	std::lock_guard<std::recursive_mutex> lockClass(connectionLock);

	asio::error_code error;
	const asio::ip::tcp::endpoint endpoint = socket.remote_endpoint(error);
	if (error)
	{
		return 0;
	}

	return htonl(endpoint.address().to_v4().to_uint());
}

void Connection::onWriteOperation(const asio::error_code& error)
{
	std::lock_guard<std::recursive_mutex> lockClass(connectionLock);
	writeTimer.cancel();
	messageQueue.pop_front();

	if (error)
	{
		messageQueue.clear();
		close(FORCE_CLOSE);
		return;
	}

	if (!messageQueue.empty())
	{
		internalSend(messageQueue.front());
	}
	else if (connectionState == CONNECTION_STATE_CLOSED)
	{
		closeSocket();
	}
}

void Connection::handleTimeout(ConnectionWeak_ptr connectionWeak, const asio::error_code& error)
{
	if (error == asio::error::operation_aborted)
	{
		return;
	}

	if (auto connection = connectionWeak.lock())
	{
		connection->close(FORCE_CLOSE);
	}
}
