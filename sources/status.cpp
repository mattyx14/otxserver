/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Handles status queries for OTServList, monitoring tools,
 * and external server information requests.
 */

#include "otpch.h"

#include "status.h"
#include "const.h"
#include "tools.h"
#include "connection.h"
#include "networkmessage.h"
#include "outputmessage.h"
#include "configmanager.h"
#include "game.h"

extern ConfigManager g_config;
extern Game g_game;

std::map<uint32_t, int64_t> ProtocolStatus::ipConnectMap;
std::mutex ProtocolStatus::ipMutex;

const uint64_t ProtocolStatus::start = OTSYS_TIME();

enum RequestedInfo_t : uint16_t
{
	REQUEST_BASIC_SERVER_INFO = 1 << 0,
	REQUEST_OWNER_SERVER_INFO = 1 << 1,
	REQUEST_MISC_SERVER_INFO = 1 << 2,
	REQUEST_PLAYERS_INFO = 1 << 3,
	REQUEST_MAP_INFO = 1 << 4,
	REQUEST_EXT_PLAYERS_INFO = 1 << 5,
	REQUEST_PLAYER_STATUS_INFO = 1 << 6,
	REQUEST_SERVER_SOFTWARE_INFO = 1 << 7,
};

void ProtocolStatus::onRecvFirstMessage(NetworkMessage& msg)
{
	const uint32_t ip = getIP();

	{
		std::lock_guard<std::mutex> lock(ipMutex);

		auto it = ipConnectMap.find(ip);
		if (ip != 0x0100007F && it != ipConnectMap.end())
		{
			if (OTSYS_TIME() < (it->second + g_config.getNumber(ConfigManager::STATUSQUERY_TIMEOUT)))
			{
				disconnect();
				return;
			}
		}

		ipConnectMap[ip] = OTSYS_TIME();
	}

	const uint8_t type = msg.get<uint8_t>();

	switch (type)
	{
		case 0xFF:
		{
			if (!msg.canReadPublic(4))
			{
				disconnect();
				return;
			}

			if (msg.getString(4) == "info")
			{
				auto sendStatus = [self = std::static_pointer_cast<ProtocolStatus>(shared_from_this())]()
				{
					self->sendStatusString();
				};
				g_dispatcher.addTask(createTask(std::move(sendStatus)));
				return;
			}

			break;
		}

		case 0x01:
		{
			if (!msg.canReadPublic(2))
			{
				disconnect();
				return;
			}

			const uint16_t requestedInfo = msg.get<uint16_t>();
			std::string characterName;

			if (requestedInfo & REQUEST_PLAYER_STATUS_INFO)
			{
				characterName = msg.getString();
			}

			auto sendStatus = [self = std::dynamic_pointer_cast<ProtocolStatus>(shared_from_this()), requestedInfo, characterName]()
			{
				self->sendInfo(requestedInfo, characterName);
			};
			g_dispatcher.addTask(createTask(std::move(sendStatus)));
			return;
		}

		default:
			break;
	}

	disconnect();
}

void ProtocolStatus::sendStatusString()
{
	auto output = OutputMessagePool::getOutputMessage();
	setRawMessages(true);

	using namespace pugi;

	xml_document doc;
	xml_node root = doc.append_child("tsqp");

	char buffer[128];

	root.append_attribute("version") = "1.0";

	xml_node p = root.append_child("serverinfo");

	snprintf(buffer, sizeof(buffer), "%u", static_cast<uint32_t>((OTSYS_TIME() - ProtocolStatus::start) / 1000));
	p.append_attribute("uptime") = buffer;

	p.append_attribute("ip") = g_config.getString(ConfigManager::IP).c_str();
	p.append_attribute("servername") = g_config.getString(ConfigManager::SERVER_NAME).c_str();

	snprintf(buffer, sizeof(buffer), "%d", static_cast<int32_t>(g_config.getNumber(ConfigManager::LOGIN_PORT)));
	p.append_attribute("port") = buffer;

	p.append_attribute("location") = g_config.getString(ConfigManager::LOCATION).c_str();
	p.append_attribute("url") = g_config.getString(ConfigManager::URL).c_str();
	p.append_attribute("server") = SOFTWARE_NAME;
	p.append_attribute("version") = SOFTWARE_VERSION;
	p.append_attribute("client") = CLIENT_VERSION_STRING;

	// owner
	p = root.append_child("owner");
	p.append_attribute("name") = g_config.getString(ConfigManager::OWNER_NAME).c_str();
	p.append_attribute("email") = g_config.getString(ConfigManager::OWNER_EMAIL).c_str();

	// players
	p = root.append_child("players");

	uint32_t online = 0;
	uint32_t uniqueOnline = 0;

	std::unordered_map<uint32_t, uint32_t> mcLimit;
	std::unordered_set<uint32_t> uniqueIps;

	for (const auto& it : Player::autoList)
	{
		Player* player = it.second;
		if (!player || player->isRemoved() || player->getIdleTime() >= 900000)
		{
			continue;
		}

		const uint32_t ip = player->getIP();
		if (ip == 0)
		{
			continue;
		}

		auto mcIt = mcLimit.find(ip);
		if (mcIt == mcLimit.end())
		{
			mcLimit[ip] = 1;
			online++;
		}
		else if (mcIt->second < 4)
		{
			mcIt->second++;
			online++;
		}

		if (uniqueIps.insert(ip).second)
		{
			uniqueOnline++;
		}
	}

	snprintf(buffer, sizeof(buffer), "%u", online);
	p.append_attribute("online") = buffer;

	snprintf(buffer, sizeof(buffer), "%u", uniqueOnline);
	p.append_attribute("unique") = buffer;

	snprintf(buffer, sizeof(buffer), "%u", static_cast<uint32_t>(g_config.getNumber(ConfigManager::MAX_PLAYERS)));
	p.append_attribute("max") = buffer;

	snprintf(buffer, sizeof(buffer), "%u", g_game.getPlayersRecord());
	p.append_attribute("peak") = buffer;

	// monsters
	p = root.append_child("monsters");
	snprintf(buffer, sizeof(buffer), "%u", g_game.getMonstersOnline());
	p.append_attribute("total") = buffer;

	// npcs
	p = root.append_child("npcs");
	snprintf(buffer, sizeof(buffer), "%u", g_game.getNpcsOnline());
	p.append_attribute("total") = buffer;

	// map
	p = root.append_child("map");
	p.append_attribute("name") = g_config.getString(ConfigManager::MAP_NAME).c_str();
	p.append_attribute("author") = g_config.getString(ConfigManager::MAP_AUTHOR).c_str();

	uint32_t mapWidth, mapHeight;
	g_game.getMapDimensions(mapWidth, mapHeight);

	snprintf(buffer, sizeof(buffer), "%u", mapWidth);
	p.append_attribute("width") = buffer;

	snprintf(buffer, sizeof(buffer), "%u", mapHeight);
	p.append_attribute("height") = buffer;

	// motd
	root.append_child("motd").text() = g_config.getString(ConfigManager::MOTD).c_str();

	std::stringstream ss;
	doc.save(ss);

	std::string outputStr = ss.str();
	if (outputStr.size() < NetworkMessage::MAX_BODY_LENGTH)
	{
		output->addString(outputStr);
	}

	send(output);
	disconnect();
}

void ProtocolStatus::sendInfo(uint16_t requestedInfo, const std::string& characterName)
{
	auto output = OutputMessagePool::getOutputMessage();

	if (requestedInfo & REQUEST_BASIC_SERVER_INFO)
	{
		output->addByte(0x10);
		output->addString(g_config.getString(ConfigManager::SERVER_NAME));
		output->addString(g_config.getString(ConfigManager::IP));

		char buffer[16];
		snprintf(buffer, sizeof(buffer), "%d", static_cast<int32_t>(g_config.getNumber(ConfigManager::LOGIN_PORT)));
		output->addString(buffer);
	}

	if (requestedInfo & REQUEST_OWNER_SERVER_INFO)
	{
		output->addByte(0x11);
		output->addString(g_config.getString(ConfigManager::OWNER_NAME));
		output->addString(g_config.getString(ConfigManager::OWNER_EMAIL));
	}

	if (requestedInfo & REQUEST_MISC_SERVER_INFO)
	{
		output->addByte(0x12);
		output->addString(g_config.getString(ConfigManager::MOTD));
		output->addString(g_config.getString(ConfigManager::LOCATION));
		output->addString(g_config.getString(ConfigManager::URL));

		output->add<uint64_t>((OTSYS_TIME() - ProtocolStatus::start) / 1000);
	}

	if (requestedInfo & REQUEST_PLAYERS_INFO)
	{
		output->addByte(0x20);
		output->add<uint32_t>(g_game.getPlayersOnline());
		output->add<uint32_t>(static_cast<uint32_t>(g_config.getNumber(ConfigManager::MAX_PLAYERS)));
		output->add<uint32_t>(g_game.getPlayersRecord());
	}

	if (requestedInfo & REQUEST_MAP_INFO)
	{
		output->addByte(0x30);
		output->addString(g_config.getString(ConfigManager::MAP_NAME));
		output->addString(g_config.getString(ConfigManager::MAP_AUTHOR));

		uint32_t mapWidth, mapHeight;
		g_game.getMapDimensions(mapWidth, mapHeight);

		output->add<uint16_t>(mapWidth);
		output->add<uint16_t>(mapHeight);
	}

	if (requestedInfo & REQUEST_EXT_PLAYERS_INFO)
	{
		output->addByte(0x21);

		std::vector<std::pair<std::string, uint32_t>> players;
		players.reserve(Player::autoList.size());

		for (const auto& it : Player::autoList)
		{
			Player* p = it.second;
			if (p && !p->isRemoved() && !p->isGhost())
			{
				players.emplace_back(p->getName(), p->getLevel());
			}
		}

		output->add<uint32_t>(players.size());

		for (const auto& entry : players)
		{
			output->addString(entry.first);
			output->add<uint32_t>(entry.second);
		}
	}

	if (requestedInfo & REQUEST_PLAYER_STATUS_INFO)
	{
		output->addByte(0x22);

		Player* p = nullptr;
		if (g_game.getPlayerByNameWildcard(characterName, p) == RET_NOERROR && p && !p->isGhost())
		{
			output->addByte(0x01);
		}
		else
		{
			output->addByte(0x00);
		}
	}

	if (requestedInfo & REQUEST_SERVER_SOFTWARE_INFO)
	{
		output->addByte(0x23);
		output->addString(SOFTWARE_NAME);
		output->addString(SOFTWARE_VERSION);
		output->addString(CLIENT_VERSION_STRING);
	}

	send(output);
	disconnect();
}
