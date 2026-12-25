/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Handles service ports, protocol dispatch, acceptor management,
 * and safe asynchronous network initialization.
 */

#ifndef OTX_SERVER_H
#define OTX_SERVER_H

#include <unordered_map>
#include <memory>
#include <vector>
#include <string>
#include <chrono>
#include <functional>

#include "connection.h"

class Protocol;

class ServiceBase
{
	public:
		virtual ~ServiceBase() = default;

		virtual bool is_single_socket() const = 0;
		virtual bool is_checksummed() const = 0;
		virtual uint8_t get_protocol_identifier() const = 0;
		virtual const char* get_protocol_name() const = 0;

		virtual Protocol_ptr make_protocol(const Connection_ptr& c) const = 0;
};

template <typename ProtocolType> class Service final : public ServiceBase
{
	public:
		bool is_single_socket() const final { return ProtocolType::server_sends_first; }

		bool is_checksummed() const final { return ProtocolType::use_checksum; }

		uint8_t get_protocol_identifier() const final { return ProtocolType::protocol_identifier; }

		const char* get_protocol_name() const final { return ProtocolType::protocol_name(); }

		Protocol_ptr make_protocol(const Connection_ptr& c) const final { return std::make_shared<ProtocolType>(c); }
};

class ServicePort : public std::enable_shared_from_this<ServicePort>
{
	public:
		explicit ServicePort(asio::io_context& io_service);
		~ServicePort();

		ServicePort(const ServicePort&) = delete;
		ServicePort& operator=(const ServicePort&) = delete;

		static void openAcceptor(std::weak_ptr<ServicePort> weak_service, uint16_t port);

		void open(uint16_t port);
		void close();

		bool is_single_socket() const;
		std::string get_protocol_names() const;

		bool add_service(const Service_ptr& new_svc);
		Protocol_ptr make_protocol(bool checksummed, NetworkMessage& msg, const Connection_ptr& connection) const;

		void onStopServer();
		void onAccept(Connection_ptr connection, const asio::error_code& error);

	protected:
		void accept();

		asio::io_context& io_service;
		std::unique_ptr<asio::ip::tcp::acceptor> acceptor;
		std::vector<Service_ptr> services;

		uint16_t serverPort;
		bool pendingStart;
};

class ServiceManager
{
	public:
		ServiceManager();
		~ServiceManager();

		ServiceManager(const ServiceManager&) = delete;
		ServiceManager& operator=(const ServiceManager&) = delete;

		void run();
		void stop();
		void post(const std::function<void()>& task);

		bool okay();

		template <typename ProtocolType> bool add(uint16_t port);

		bool is_running() const { return !acceptors.empty(); }

	protected:
		void die();

		std::unordered_map<uint16_t, ServicePort_ptr> acceptors;

		asio::io_context io_service;
		asio::steady_timer death_timer;
		bool running;
};

template <typename ProtocolType> bool ServiceManager::add(uint16_t port)
{
	if (port == 0)
	{
		std::cout << "ERROR: No port provided for service " << ProtocolType::protocol_name() << ". Service disabled." << std::endl;
		return false;
	}

	ServicePort_ptr service_port;

	auto it = acceptors.find(port);
	if (it == acceptors.end())
	{
		service_port = std::make_shared<ServicePort>(io_service);
		service_port->open(port);
		acceptors[port] = service_port;
	}
	else
	{
		service_port = it->second;

		if (service_port->is_single_socket() || ProtocolType::server_sends_first)
		{
			std::cout << "ERROR: " << ProtocolType::protocol_name() << " and " << service_port->get_protocol_names()
				<< " cannot use the same port " << port << '.' << std::endl;
			return false;
		}
	}

	return service_port->add_service(std::make_shared<Service<ProtocolType>>());
}

#endif // OTX_SERVER_H
