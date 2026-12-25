/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * ProtocolLogin: Handles login handshake, RSA/XTEA negotiation,
 * account authentication, character list retrieval, and MOTD delivery.
 */

#include "otpch.h"

#include <iomanip>
#include <fstream>
#include <random>
#include <sstream>

#include "utils.h"
#include "protocollogin.h"
#include "tools.h"
#include "const.h"

#include "iologindata.h"
#include "ioban.h"

#include "outputmessage.h"
#include "connection.h"

#include "gameservers.h"
#include "scriptmanager.h"
#include "runtimepaths.h"

#include "configmanager.h"
#include "game.h"

extern ConfigManager g_config;
extern Game g_game;
extern std::ostream& tclog();

extern std::list<std::pair<uint32_t, uint32_t>> serverIps;

#ifdef __ENABLE_SERVER_DIAGNOSTIC__
uint32_t ProtocolLogin::protocolLoginCount = 0;
#endif

void ProtocolLogin::disconnectClient(uint8_t error, const char* message)
{
	auto conn = getConnection();
	if (!conn)
	{
		return;
	}

	OutputMessage_ptr output = OutputMessagePool::getOutputMessage();
	if (!output)
	{
		conn->close();
		return;
	}

	output->addByte(error);
	output->addString(message);
	send(output);

	conn->close();
}

void ProtocolLogin::onRecvFirstMessage(NetworkMessage& msg)
{
	// Server shutting down
	if (g_game.getGameState() == GAMESTATE_SHUTDOWN)
	{
		if (auto conn = getConnection())
		{
			conn->close();
		}

		return;
	}

	auto conn = getConnection();
	if (!conn)
	{
		return;
	}

	uint32_t clientIp = conn->getIP();

	// Read client platform + version
	msg.skipBytes(2);
	uint16_t version = msg.get<uint16_t>();

#ifdef CLIENT_VERSION_DATA
	uint32_t datSignature = msg.get<uint32_t>();
	uint32_t sprSignature = msg.get<uint32_t>();
	uint32_t picSignature = msg.get<uint32_t>();
#else
	msg.skipBytes(12);
#endif

	// RSA handshake
	if (!RSA_decrypt(msg))
	{
		conn->close();
		return;
	}

	// XTEA handshake
	uint32_t xteaKey[4] = {msg.get<uint32_t>(), msg.get<uint32_t>(), msg.get<uint32_t>(), msg.get<uint32_t>()};

	enableXTEAEncryption();
	setXTEAKey(xteaKey);

	// Credentials
	std::string name = msg.getString();
	std::string password = msg.getString();

	if (name.empty())
	{
		name = "10";
	}

	// Version validation
	if (!g_config.getBool(ConfigManager::MANUAL_ADVANCED_CONFIG))
	{
		uint32_t vmin = g_config.getNumber(ConfigManager::VERSION_MIN);
		uint32_t vmax = g_config.getNumber(ConfigManager::VERSION_MAX);

		if (version < vmin || version > vmax)
		{
			disconnectClient(0x14, g_config.getString(ConfigManager::VERSION_MSG).c_str());
			return;
		}
	}
	else
	{
		if (version < CLIENT_VERSION_MIN || version > CLIENT_VERSION_MAX)
		{
			disconnectClient(0x14, "Only clients with protocol " CLIENT_VERSION_STRING " allowed!");
			return;
		}
	}

#ifdef CLIENT_VERSION_DATA
	if (sprSignature != CLIENT_VERSION_SPR || datSignature != CLIENT_VERSION_DAT || picSignature != CLIENT_VERSION_PIC)
	{
		disconnectClient(0x0A, CLIENT_VERSION_DATA);
		return;
	}
#endif

	// Server state validation. The central login service does not load the game
	// engine, so its readiness is represented by the login runtime mode.
	if (!g_loginServerMode && g_game.getGameState() < GAMESTATE_NORMAL)
	{
		disconnectClient(0x0A, "Server is just starting up, please wait.");
		return;
	}

	if (g_game.getGameState() == GAMESTATE_MAINTAIN)
	{
		disconnectClient(0x0A, "Server is under maintenance, please re-connect in a while.");
		return;
	}

	// IP ban
	if (IOBan::getInstance()->isIpBanished(clientIp))
	{
		disconnectClient(0x0A, "Your IP is banished!");
		return;
	}

	// Account validation
	if (name == "10")
	{
		const bool castAccountExists = IOLoginData::getInstance()->accountNameExists("10");
		const bool accountManagerAccountExists =
			!g_config.getBool(ConfigManager::ACCOUNT_MANAGER) || IOLoginData::getInstance()->accountIdExists(1);

		if (!castAccountExists || !accountManagerAccountExists)
		{
			if (!castAccountExists && !accountManagerAccountExists)
				disconnectClient(0x0A, "Cast is unavailable because accounts 10 and 1 are missing. Add account 10 for the cast list and "
					"account 1 for the Account Manager.");
			else if (!castAccountExists)
				disconnectClient(0x0A, "Cast is unavailable because account 10 is missing. Add account 10 to use the livestream list.");
			else
				disconnectClient(0x0A, "Account Manager is unavailable because account 1 is missing. Add account 1 to use the Account "
					"Manager. Its stored password is not required.");
			return;
		}
	}

	Account account;
	if (!IOLoginData::getInstance()->loadAccount(account, name) ||
		(account.name != "10" && (account.number != 1 || !g_config.getBool(ConfigManager::ACCOUNT_MANAGER)) &&
			!encryptTest(account.salt + password, account.password)))
	{
		disconnectClient(0x0A, "Invalid account name or password.");
		return;
	}

	// Account ban
	Ban ban;
	ban.value = account.number;
	ban.type = BAN_ACCOUNT;

	if (IOBan::getInstance()->getData(ban) && !IOLoginData::getInstance()->hasFlag(account.number, PlayerFlag_CannotBeBanned))
	{
		bool deletion = ban.expires < 0;
		std::string adminName = "Automatic ";

		if (!ban.adminId)
		{
			adminName += (deletion ? "deletion" : "banishment");
		}
		else
		{
			IOLoginData::getInstance()->getNameByGuid(ban.adminId, adminName, true);
		}

		std::ostringstream ss;
		ss << "Your account has been " << (deletion ? "deleted" : "banished") << " at:\n"
			<< formatDateEx(ban.added, "%d %b %Y") << " by: " << adminName << ".\nThe comment given was:\n"
			<< ban.comment << ".\nYour " << (deletion ? "account won't be undeleted" : "banishment will be lifted at:\n")
			<< (deletion ? "" : formatDateEx(ban.expires)) << ".";

		disconnectClient(0x0A, ss.str().c_str());
		return;
	}

	Characters charList;
	if (!g_loginServerMode)
	{
		IOLoginData::getInstance()->removePremium(account);

		if (account.name != "10" && !g_config.getBool(ConfigManager::ACCOUNT_MANAGER) && account.charList.empty())
		{
			std::string accountMessage = "This account does not contain any character yet.\nCreate a new character on the " +
				g_config.getString(ConfigManager::SERVER_NAME) + " website at " + g_config.getString(ConfigManager::URL) + ".";
			disconnectClient(0x0A, accountMessage.c_str());
			return;
		}
	}
	else
	{
		// Login server version filtering
		for (auto it = account.charList.begin(); it != account.charList.end(); ++it)
		{
			if (version >= it->second.server->getVersionMin() && version <= it->second.server->getVersionMax())
			{
				charList[it->first] = it->second;
			}
		}

		IOLoginData::getInstance()->removePremium(account);

		if (account.name != "10" && !g_config.getBool(ConfigManager::ACCOUNT_MANAGER) && charList.empty())
		{
			std::string message = "This account does not contain any character on this client yet.\nCreate a new character on the " +
				g_config.getString(ConfigManager::SERVER_NAME) + " website at " + g_config.getString(ConfigManager::URL) + ".";
			disconnectClient(0x0A, message.c_str());
			return;
		}
	}

	const bool castSystemEnabled = ScriptManager::getInstance()->isModEnabled("module-cast-system");
	bool castHasLiveStream = false;
	if (castSystemEnabled && account.name == "10")
	{
		castHasLiveStream = false;
		if (g_loginServerMode)
		{
			for (auto it = GameServers::getInstance()->getFirstServer();
				it != GameServers::getInstance()->getLastServer() && !castHasLiveStream; ++it)
			{
				std::ifstream castsFile(RuntimePaths::cast("world_" + std::to_string(it->first) + ".casts"));
				std::string line;
				if (castsFile && std::getline(castsFile, line) && !line.empty())
					castHasLiveStream = true;
			}
		}
		else
		{
			for (auto it = Player::autoList.begin(); it != Player::autoList.end(); ++it)
			{
				if (!it->second->isRemoved() && it->second->isBroadcasting())
				{
					castHasLiveStream = true;
					break;
				}
			}
		}
	}

	// Output buffer
	OutputMessage_ptr output = OutputMessagePool::getOutputMessage();
	if (!output)
	{
		disconnect();
		return;
	}

	output->addByte(0x14);

	// Select correct server IP
	uint32_t serverIp = serverIps.front().first;
	for (auto it = serverIps.begin(); it != serverIps.end(); ++it)
	{
		if ((it->first & it->second) == (clientIp & it->second))
		{
			serverIp = it->first;
			break;
		}
	}

	// MOTD
	std::string motd;
	if (account.name == "10" && account.name != "0" && castSystemEnabled)
	{
		std::uniform_int_distribution<int> dist(0, INT32_MAX);
		int random_number = dist(global_rng());

		std::ostringstream oss;
		oss << random_number
			<< (castHasLiveStream ? "\nWelcome to cast system!\n\nDo you know you can use CTRL + ARROWS\n"
				"to switch casts?"
				: "\nThere are no livestreams online right now.\n"
				"The Account Manager will be shown automatically.");
		if (g_config.getBool(ConfigManager::ACCOUNT_MANAGER))
			oss << (castHasLiveStream
				? "\n\nTo enter the Account Manager while a cast is active, log in with account 1. No password is required."
				: "\n\nIf you need to open the Account Manager directly, log in with account 1. No password is required.");

		motd = oss.str();
	}
	else if (account.name == "10" && account.name != "0")
	{
		std::ostringstream oss;
		oss << g_game.getMotdId() << "\nThe Cast system has no active users.\n"
			<< "The Account Manager is available automatically.";
		motd = oss.str();
	}
	else
	{
		std::ostringstream oss;
		oss << g_game.getMotdId() << "\n" << g_config.getString(ConfigManager::MOTD);
		motd = oss.str();
	}

	output->addString(motd);

	// Character list
	output->addByte(0x64);
	auto isWorldActive = [](uint32_t worldId)
	{
		std::ifstream heartbeat(RuntimePaths::heartbeat("world_" + std::to_string(worldId) + ".heartbeat"));
		unsigned long processId = 0;
		int32_t recordedWorldId = -1;
		uint64_t creationTime = 0;
		heartbeat >> processId >> recordedWorldId >> creationTime;
		return processId != 0 && recordedWorldId == static_cast<int32_t>(worldId) && creationTime != 0;
	};
	auto getAccountManagerWorldCount = [&]() -> size_t
	{
		if (!g_config.getBool(ConfigManager::ACCOUNT_MANAGER))
			return 0;

		if (!g_loginServerMode)
			return 1;

		size_t count = 0;
		for (auto it = GameServers::getInstance()->getFirstServer(); it != GameServers::getInstance()->getLastServer(); ++it)
		{
			if (it->second && !it->second->getPorts().empty() && isWorldActive(it->first))
				++count;
		}
		return count;
	};
	auto addAccountManagerWorlds = [&](uint32_t fallbackIp, const IntegerVec& fallbackPorts)
	{
		if (g_loginServerMode)
		{
			for (auto it = GameServers::getInstance()->getFirstServer(); it != GameServers::getInstance()->getLastServer(); ++it)
			{
				GameServer* server = it->second.get();
				if (!server || server->getPorts().empty() || !isWorldActive(it->first))
					continue;

				output->addString("Account Manager - " + server->getName());
				output->addString("Account Manager on " + server->getName());
				output->add<uint32_t>(server->getAddress());
				output->add<uint16_t>(static_cast<uint16_t>(server->getPorts().front()));
			}
			return;
		}

		output->addString("Account Manager");
		output->addString("Account Manager available");
		output->add<uint32_t>(fallbackIp);
		output->add<uint16_t>(fallbackPorts.empty() ? 7171 : static_cast<uint16_t>(fallbackPorts.front()));
	};
	auto getConfiguredGamePorts = []()
	{
		const std::string configuredPorts = g_config.getString(ConfigManager::GAME_PORT);
		return configuredPorts.empty() ? IntegerVec{} : vectorAtoi(explodeString(configuredPorts, ","));
	};

	if (account.name == "10" && account.name != "0")
	{
		struct CastInfo
		{
			std::string name;
			uint32_t level;
			uint32_t vocation;
			uint32_t viewers;
			bool protectedStream;
			GameServer* server;
		};
		std::vector<CastInfo> casts;

		if (g_loginServerMode)
		{
			for (auto it = GameServers::getInstance()->getFirstServer(); it != GameServers::getInstance()->getLastServer(); ++it)
			{
				GameServer* server = it->second.get();
				if (!server || server->getPorts().empty() || !isWorldActive(it->first))
					continue;

				std::ifstream castsFile(RuntimePaths::cast("world_" + std::to_string(it->first) + ".casts"));
				CastInfo cast;
				std::string line;
				while (std::getline(castsFile, line))
				{
					std::istringstream fields(line);
					std::string level;
					std::string vocation;
					std::string viewers;
					std::string protectedStream;
					if (!std::getline(fields, cast.name, '\t') || !std::getline(fields, level, '\t') ||
						!std::getline(fields, vocation, '\t') || !std::getline(fields, viewers, '\t') ||
						!std::getline(fields, protectedStream))
						continue;

					cast.level = static_cast<uint32_t>(std::stoul(level));
					cast.vocation = static_cast<uint32_t>(std::stoul(vocation));
					cast.viewers = static_cast<uint32_t>(std::stoul(viewers));
					cast.protectedStream = std::stoul(protectedStream) != 0;
					cast.server = server;
					casts.push_back(cast);
				}
			}
		}
		else
		{
			for (auto it = Player::autoList.begin(); it != Player::autoList.end(); ++it)
			{
				if (!it->second->isRemoved() && it->second->client->isBroadcasting())
					casts.push_back({it->second->getName(), it->second->getLevel(), it->second->getVocationId(),
						static_cast<uint32_t>(it->second->client->list().size()), !it->second->client->getPassword().empty(),
						nullptr});
			}
		}

		auto compareNames = [](const CastInfo& lhs, const CastInfo& rhs)
		{
			return lhs.name < rhs.name;
		};
		std::sort(casts.begin(), casts.end(), std::move(compareNames));
		const bool showCastInformation = casts.empty();
		const size_t accountManagerWorldCount = showCastInformation ? getAccountManagerWorldCount() : 0;
		output->addByte(
			static_cast<uint8_t>(casts.size() + (showCastInformation ? (accountManagerWorldCount ? accountManagerWorldCount : 1) : 0)));

		if (showCastInformation)
		{
			IntegerVec games = getConfiguredGamePorts();
			if (accountManagerWorldCount)
				addAccountManagerWorlds(serverIp, games);
			else
			{
				output->addString("Account Manager");
				output->addString("There are no livestreams online right now.");
				output->add<uint32_t>(serverIp);
				output->add<uint16_t>(games.empty() ? 7171 : static_cast<uint16_t>(games.front()));
			}
		}

		for (const CastInfo& cast : casts)
		{
			std::string tVoc;
			int vocId = static_cast<int>(cast.vocation);

			if (vocId == 1 || vocId == 5)
				tVoc = "MS";
			else if (vocId == 2 || vocId == 6)
				tVoc = "ED";
			else if (vocId == 3 || vocId == 7)
				tVoc = "RP";
			else if (vocId == 4 || vocId == 8)
				tVoc = "EK";
			else
				tVoc = "*";

			std::string viewersStr = std::to_string(cast.viewers);

			std::ostringstream s;
			s << "L." << cast.level << " " << tVoc << " | " << viewersStr << "/50";

			if (cast.protectedStream)
			{
				s << " *";
			}

			output->addString(cast.name);
			output->addString(s.str());
			output->add<uint32_t>(cast.server ? cast.server->getAddress() : serverIp);

			IntegerVec games = cast.server ? cast.server->getPorts() : getConfiguredGamePorts();
			uint16_t port = games.empty() ? 7171 : static_cast<uint16_t>(games.front());

			output->add<uint16_t>(port);
		}
	}
	else
	{
		// Account 10 is reserved for the Cast list; Account 1 receives the
		// separate Account Manager entries announced in the Cast message.
		if (g_config.getBool(ConfigManager::ACCOUNT_MANAGER))
		{
			const size_t accountManagerWorldCount = getAccountManagerWorldCount();
			output->addByte(static_cast<uint8_t>(account.charList.size() + accountManagerWorldCount));
			IntegerVec games = getConfiguredGamePorts();
			addAccountManagerWorlds(serverIp, games);
		}
		else
		{
			output->addByte(static_cast<uint8_t>(account.charList.size()));
		}

		if (!g_loginServerMode)
		{
			for (auto it = account.charList.begin(); it != account.charList.end(); ++it)
			{
				output->addString(it->second.name);

				if (g_config.getBool(ConfigManager::ON_OR_OFF_CHARLIST))
				{
					output->addString(g_game.getPlayerByName(it->second.name) ? "Online" : "Offline");
				}
				else
				{
					output->addString(g_config.getString(ConfigManager::SERVER_NAME));
				}

				output->add<uint32_t>(serverIp);

				IntegerVec games = getConfiguredGamePorts();
				uint16_t port = games.empty() ? 7171 : static_cast<uint16_t>(games.front());

				output->add<uint16_t>(port);
			}
		}
		else
		{
			for (auto it = charList.begin(); it != charList.end(); ++it)
			{
				output->addString(it->second.name);

				if (!g_config.getBool(ConfigManager::ON_OR_OFF_CHARLIST) || it->second.status < 0)
					output->addString(it->second.server->getName());
				else if (it->second.status)
					output->addString("Online");
				else
					output->addString("Offline");

				output->add<uint32_t>(it->second.server->getAddress());

				IntegerVec games = it->second.server->getPorts();
				uint16_t port = games.empty() ? 7171 : static_cast<uint16_t>(games.front());

				output->add<uint16_t>(port);
			}
		}
	}

	// Premium days
	if (g_config.getBool(ConfigManager::FREE_PREMIUM))
		output->add<uint16_t>(GRATIS_PREMIUM);
	else
		output->add<uint16_t>(account.premiumDays);

	send(output);
	disconnect();
}
