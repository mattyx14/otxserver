/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * GameServers: XML-driven server registry,
 * version checks, address/port parsing,
 * and runtime reload support.
 */

#include "otpch.h"

#include "gameservers.h"
#include "configmanager.h"
#include "tools.h"

extern ConfigManager g_config;

bool g_loginServerMode = false;

void GameServers::clear()
{
	serverList.clear();
}

bool GameServers::reload()
{
	clear();
	return loadFromXml(false);
}

bool GameServers::loadFromXml(bool result)
{
	pugi::xml_document doc;
	pugi::xml_parse_result parseResult = doc.load_file(getFilePath(FILE_TYPE_XML, "servers.xml").c_str());
	if (!parseResult)
	{
		std::clog << "[Warning - GameServers::loadFromXml] Cannot load servers file.\n" << parseResult.description() << std::endl;
		return false;
	}

	pugi::xml_node root = doc.child("servers");
	if (!root)
	{
		std::clog << "[Error - GameServers::loadFromXml] Malformed servers file" << std::endl;
		return false;
	}

	loginPort_ = root.attribute("loginPort").as_uint(7171);
	statusPort_ = root.attribute("statusPort").as_uint(7170);
	if (loginPort_ == 0 || statusPort_ == 0 || loginPort_ == statusPort_)
	{
		std::clog << "[Error - GameServers::loadFromXml] Login and status ports must be non-zero and different." << std::endl;
		return false;
	}

	std::string strValue;
	int32_t intValue{};
	for (pugi::xml_node p = root.first_child(); p; p = p.next_sibling())
	{
		if (p.type() != pugi::node_element || std::strcmp(p.name(), "server") != 0)
			continue;

		std::string name, address;
		std::string worldType;
		uint32_t id{}, versionMin{}, versionMax{};
		uint32_t loginPort = 0, statusPort = 0;

		IntegerVec ports;
		if (readXMLInteger(p, "id", intValue))
		{
			id = static_cast<uint32_t>(intValue);
		}
		else
		{
			std::clog << "[Error - GameServers::loadFromXml] Missing id, skipping" << std::endl;
			continue;
		}

		readXMLString(p, "worldType", worldType);
		if (worldType.empty())
			readXMLString(p, "pvpType", worldType);

		if (worldType.empty())
			worldType = "open";

		if (readXMLInteger(p, "loginPort", intValue))
			loginPort = static_cast<uint32_t>(intValue);

		if (readXMLInteger(p, "statusPort", intValue))
			statusPort = static_cast<uint32_t>(intValue);

		if (loginPort == 0)
			loginPort = 7171;

		if (statusPort == 0)
			statusPort = 7171;

		if (serverList.find(id) != serverList.end())
		{
			std::clog << "[Error - GameServers::loadFromXml] Duplicate server id " << id << ", skipping" << std::endl;
			continue;
		}

		if (readXMLString(p, "name", strValue))
		{
			name = strValue;
		}
		else
		{
			name = "Server #" + std::to_string(id);
			std::clog << "[Warning - GameServers::loadFromXml] Missing name for server " << id << ", using default" << std::endl;
		}

		if (readXMLInteger(p, "versionMin", intValue))
		{
			versionMin = static_cast<uint32_t>(intValue);
		}
		else
		{
			versionMin = CLIENT_VERSION_MIN;
			std::clog << "[Warning - GameServers::loadFromXml] Missing versionMin for server " << id << ", using default" << std::endl;
		}

		if (readXMLInteger(p, "versionMax", intValue))
		{
			versionMax = static_cast<uint32_t>(intValue);
		}
		else
		{
			versionMax = CLIENT_VERSION_MAX;
			std::clog << "[Warning - GameServers::loadFromXml] Missing versionMax for server " << id << ", using default" << std::endl;
		}

		if (readXMLString(p, "address", strValue) || readXMLString(p, "ip", strValue))
		{
			address = strValue;
		}
		else
		{
			address = "127.0.0.1";
			std::clog << "[Warning - GameServers::loadFromXml] Missing address for server " << id << ", using default 127.0.0.1"
				<< std::endl;
		}

		if (readXMLString(p, "port", strValue) || readXMLString(p, "ports", strValue))
		{
			ports = vectorAtoi(explodeString(strValue, ","));
			if (ports.empty())
			{
				ports.push_back(7181);
				std::clog << "[Warning - GameServers::loadFromXml] Empty ports list for server " << id << ", using default 7181"
					<< std::endl;
			}
		}
		else
		{
			ports.push_back(7181);
			std::clog << "[Warning - GameServers::loadFromXml] Missing port for server " << id << ", using default 7181" << std::endl;
		}

		uint32_t ip = inet_addr(address.c_str());
		if (ip == INADDR_NONE && address != "255.255.255.255")
		{
			std::clog << "[Warning - GameServers::loadFromXml] Invalid address '" << address << "' for server " << id << ", using 127.0.0.1"
				<< std::endl;
			ip = inet_addr("127.0.0.1");
		}

		auto server = std::make_unique<GameServer>(name, versionMin, versionMax, ip, ports, worldType, loginPort, statusPort);
		serverList[id] = std::move(server);
	}

	if (result)
	{
		std::clog << "> Servers loaded:" << std::endl;
		for (auto& kv : serverList)
		{
			const auto& server = kv.second;
			for (auto port : server->getPorts())
			{
				std::clog << server->getName() << " (" << server->getAddress() << ":" << port << ")" << std::endl;
			}
		}
	}

	return true;
}

bool GameServers::applyWorldConfig(uint32_t id) const
{
	GameServer* server = getServerById(id);
	if (!server)
		return false;

	char address[INET_ADDRSTRLEN] = {};
	const uint32_t serverAddress = server->getAddress();
	inet_ntop(AF_INET, &serverAddress, address, sizeof(address));

	if (!g_config.setNumber(ConfigManager::WORLD_ID, id) || !g_config.setString(ConfigManager::SERVER_NAME, server->getName()) ||
		!g_config.setString(ConfigManager::IP, address) || !g_config.setString(ConfigManager::WORLD_TYPE, server->getWorldType()) ||
		!g_config.setNumber(ConfigManager::LOGIN_PORT, server->getLoginPort()) ||
		!g_config.setNumber(ConfigManager::STATUS_PORT, server->getStatusPort()))
		return false;

	std::ostringstream ports;
	for (size_t i = 0; i < server->getPorts().size(); ++i)
	{
		if (i != 0)
			ports << ',';

		ports << server->getPorts()[i];
	}

	return g_config.setString(ConfigManager::GAME_PORT, ports.str());
}

bool GameServers::applyLoginConfig() const
{
	return g_config.setNumber(ConfigManager::WORLD_ID, 0) && g_config.setString(ConfigManager::SERVER_NAME, "OTX Login Server") &&
		g_config.setString(ConfigManager::IP, "127.0.0.1") && g_config.setString(ConfigManager::WORLD_TYPE, "open") &&
		g_config.setNumber(ConfigManager::LOGIN_PORT, loginPort_) && g_config.setNumber(ConfigManager::STATUS_PORT, statusPort_) &&
		g_config.setString(ConfigManager::GAME_PORT, "");
}

GameServer* GameServers::getServerById(uint32_t id) const
{
	auto it = serverList.find(id);
	if (it != serverList.end())
		return it->second.get();

	return nullptr;
}
