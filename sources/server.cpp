/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Handles service ports, protocol dispatch, acceptor management,
 * and safe asynchronous network initialization.
 */

#include "otpch.h"

#include "server.h"
#include "scheduler.h"
#include "configmanager.h"
#include "outputmessage.h"

extern ConfigManager g_config;

ServiceManager::ServiceManager() : io_service(), death_timer(io_service), running(false) {}

ServiceManager::~ServiceManager()
{
	for (auto& it : acceptors)
		it.second->close();
	acceptors.clear();
	ConnectionManager::getInstance().closeAll();
}

void ServiceManager::die()
{
	io_service.stop();
}

void ServiceManager::run()
{
	assert(!running);
	running = true;
	auto work = asio::make_work_guard(io_service);
	io_service.run();
}

void ServiceManager::post(const std::function<void()>& task)
{
	asio::post(io_service, task);
}

void ServiceManager::stop()
{
	if (!running)
	{
		return;
	}

	running = false;

	for (auto& it : acceptors)
	{
		try
		{
			auto stopPort = [port = it.second]()
			{
				port->onStopServer();
			};
			asio::post(io_service, std::move(stopPort));
		}
		catch (asio::system_error& e)
		{
			std::cout << "[ServiceManager::stop] Network Error: " << e.what() << std::endl;
		}
	}

	acceptors.clear();

	death_timer.expires_after(std::chrono::seconds(3));
	auto finishShutdown = [this](const asio::error_code& error)
	{
		if (!error)
		{
			this->die();
		}
	};
	death_timer.async_wait(std::move(finishShutdown));
}

ServicePort::ServicePort(asio::io_context& serviceContext) : io_service(serviceContext), serverPort(0), pendingStart(false) {}

ServicePort::~ServicePort()
{
	close();
}

bool ServicePort::is_single_socket() const
{
	return !services.empty() && services.front()->is_single_socket();
}

std::string ServicePort::get_protocol_names() const
{
	if (services.empty())
	{
		return {};
	}

	std::string out = services.front()->get_protocol_name();
	for (std::size_t i = 1; i < services.size(); ++i)
	{
		out.append(", ");
		out.append(services[i]->get_protocol_name());
	}

	return out;
}

void ServicePort::accept()
{
	if (!acceptor || !acceptor->is_open())
	{
		return;
	}

	auto connection = ConnectionManager::getInstance().createConnection(io_service, shared_from_this());
	auto handleAccept = [self = shared_from_this(), connection](const asio::error_code& error)
	{
		self->onAccept(connection, error);
	};
	try
	{
		acceptor->async_accept(connection->getSocket(), std::move(handleAccept));
	}
	catch (const std::exception&)
	{
		connection->close(Connection::FORCE_CLOSE);
		throw;
	}
}

void ServicePort::onAccept(Connection_ptr connection, const asio::error_code& error)
{
	if (!error)
	{
		if (services.empty())
		{
			connection->close(Connection::FORCE_CLOSE);
			accept();
			return;
		}

		const uint32_t remote_ip = connection->getIP();
		if (remote_ip != 0 && ConnectionManager::getInstance().acceptConnection(remote_ip))
		{
			Service_ptr service = services.front();

			if (service->is_single_socket())
			{
				connection->accept(service->make_protocol(connection));
			}
			else
			{
				connection->accept();
			}
		}
		else
		{
			connection->close(Connection::FORCE_CLOSE);
		}

		accept();
	}
	else
	{
		connection->close(Connection::FORCE_CLOSE);
		if (error != asio::error::operation_aborted && !pendingStart)
		{
			close();
			pendingStart = true;

			auto reopen = [weakSelf = std::weak_ptr<ServicePort>(shared_from_this()), port = serverPort]()
			{
				if (auto self = weakSelf.lock())
				{
					self->openAcceptor(weakSelf, port);
				}
			};
			g_scheduler.addEvent(createSchedulerTask(15000, std::move(reopen)));
		}
	}
}

Protocol_ptr ServicePort::make_protocol(bool checksummed, NetworkMessage& msg, const Connection_ptr& connection) const
{
	const uint8_t protocolID = msg.getByte();

	for (const auto& service : services)
	{
		if (protocolID != service->get_protocol_identifier())
		{
			continue;
		}

		if ((checksummed && service->is_checksummed()) || !service->is_checksummed())
		{
			return service->make_protocol(connection);
		}
	}

	return nullptr;
}

void ServicePort::onStopServer()
{
	close();
}

void ServicePort::openAcceptor(std::weak_ptr<ServicePort> weak_service, uint16_t port)
{
	if (auto svc = weak_service.lock())
	{
		svc->open(port);
	}
}

void ServicePort::open(uint16_t port)
{
	close();

	serverPort = port;
	pendingStart = false;

	try
	{
		if (g_config.getBool(ConfigManager::BIND_ONLY_GLOBAL_ADDRESS))
		{
			acceptor = std::make_unique<asio::ip::tcp::acceptor>(
				io_service, asio::ip::tcp::endpoint(asio::ip::make_address(g_config.getString(ConfigManager::IP)), serverPort));
		}
		else
		{
			acceptor = std::make_unique<asio::ip::tcp::acceptor>(
				io_service, asio::ip::tcp::endpoint(asio::ip::address(asio::ip::address_v4(INADDR_ANY)), serverPort));
		}

		acceptor->set_option(asio::ip::tcp::no_delay(true));
		accept();
	}
	catch (asio::system_error& e)
	{
		std::cout << "[ServicePort::open] Error: " << e.what() << std::endl;

		pendingStart = true;

		auto reopen = [weakSelf = std::weak_ptr<ServicePort>(shared_from_this()), port]()
		{
			if (auto self = weakSelf.lock())
			{
				self->openAcceptor(weakSelf, port);
			}
		};
		g_scheduler.addEvent(createSchedulerTask(15000, std::move(reopen)));
	}
}

void ServicePort::close()
{
	if (acceptor && acceptor->is_open())
	{
		asio::error_code error;
		acceptor->close(error);
	}
}

bool ServicePort::add_service(const Service_ptr& new_svc)
{
	auto isSingleSocket = [](const Service_ptr& svc)
	{
		return svc->is_single_socket();
	};
	if (std::any_of(services.begin(), services.end(), std::move(isSingleSocket)))
	{
		return false;
	}

	services.push_back(new_svc);
	return true;
}
