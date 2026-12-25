/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * ProtocolGame: Handles gameplay communication such as movement, combat,
 * inventory, containers, map description, creature updates, and logout/login.
 */

#include "otpch.h"
#include <iostream>
#include <iomanip>
#include <random>
#include <cstdlib>
#include <cerrno>
#include <sstream>
#include <cmath>
#include <limits>
#include <utility>
#include "utils.h"

#include "protocolgame.h"
#include "textlogger.h"

#include "waitlist.h"
#include "player.h"

#include "connection.h"
#include "networkmessage.h"
#include "outputmessage.h"

#include "iologindata.h"
#include "ioban.h"

#include "items.h"
#include "tile.h"
#include "house.h"

#include "actions.h"
#include "creatureevent.h"
#include "quests.h"

#include "chat.h"
#include "configmanager.h"
#include "game.h"
#include "town.h"

extern Game g_game;
extern ConfigManager g_config;
extern Actions actions;
extern CreatureEvents* g_creatureEvents;
extern Chat g_chat;

static uint32_t clientCapacity(double capacity, uint32_t maximum)
{
	if (!std::isfinite(capacity) || capacity < 0)
	{
		std::clog << "[Error - ProtocolGame::clientCapacity] Invalid free capacity." << std::endl;
		return capacity > 0 ? maximum : 0;
	}
	const double scaled = capacity * 100.0;
	if (scaled >= maximum)
		return maximum;
	return static_cast<uint32_t>(scaled);
}

static uint16_t clientCreatureSpeed(int64_t speed)
{
	return static_cast<uint16_t>(std::max<int64_t>(0, std::min<int64_t>(speed, std::numeric_limits<uint16_t>::max())));
}

#ifdef __ENABLE_SERVER_DIAGNOSTIC__
uint32_t ProtocolGame::protocolGameCount = 0;
#endif

void ProtocolGame::setPlayer(Player* p)
{
	player = p;
}

void ProtocolGame::release()
{
	released = true;
	if (player && player->client)
	{
		if (!m_spectator)
		{
			if (player->client->isBroadcasting() || spy)
				player->client->clear(true);

			if (player->client->getOwner() == shared_from_this())
			{
				player->client->resetOwner();

				if (!player->isRemoved() && player->getParent() && !player->isConnecting)
					player->onConnectionLost();
			}
		}
		else
		{
			player->client->removeSpectator(this, spy);
		}

		player->unRef();
		player = nullptr;
	}

	OutputMessagePool::getInstance().removeProtocolFromAutosend(shared_from_this());
	Protocol::release();
}

void ProtocolGame::spectate(const std::string& name, const std::string& password)
{
	if (g_game.isGlobalSaveInProgress())
	{
		disconnectClient(0x14, "Gameworld is saving, please try again later.");
		return;
	}

	PlayerVector players = g_game.getPlayersByName(name);
	Player* target = nullptr;

	if (!players.empty())
		target = players[random_range(0, static_cast<int>(players.size() - 1))];

	if (!target || target->isRemoved() || !target->client->isBroadcasting() || !target->client->getOwner())
	{
		disconnectClient(0x14, "Stream unavailable.");
		return;
	}

	if (target->client->banned(getIP()))
	{
		disconnectClient(0x14, "You are banned from this stream.");
		return;
	}

	if (!target->client->check(password))
	{
		disconnectClient(0x14, "This stream is protected! Invalid password.");
		return;
	}

	m_spectator = true;
	acceptPackets = true;

	OutputMessagePool::getInstance().addProtocolToAutosend(shared_from_this());
	sendSpectatorAppear(target);
}

void ProtocolGame::sendSpectatorAppear(Player* p)
{
	player = p;
	player->addRef();
	player->client->addSpectator(this, twatchername, spy);

	player->sendCreatureAppear(player, this);
	player->sendContainers(this);

	if (PrivateChatChannel* channel = g_chat.getPrivateChannel(player))
		chat(channel->getId());

	sendMagicEffect(player->getPosition(), MAGIC_EFFECT_TELEPORT);

	std::ostringstream s;
	const int64_t seconds = player->client->getBroadcastTime() / 1000;

	const uint32_t hour = static_cast<uint32_t>(seconds / 3600 % 24);
	const uint32_t minute = static_cast<uint32_t>(seconds / 60 % 60);
	const uint32_t second = static_cast<uint32_t>(seconds % 60);

	s << "[" << player->client->list().size() << "] Players watching " << player->getName() << ".\nBroadcast time: ";

	if (hour > 0 && minute == 0 && second == 0)
		s << hour << (hour > 1 ? " hours." : " hour.");
	else if (minute > 0 && second == 0)
		s << minute << (minute > 1 ? " minutes." : " minute.");
	else if (hour > 0 && minute > 0 && second > 0)
		s << hour << (hour > 1 ? " hours" : " hour") << " and " << minute << (minute > 1 ? " minutes" : " minute") << " and " << second
			<< (second > 1 ? " seconds." : " second.");
	else if (minute > 0 && second > 0)
		s << minute << (minute > 1 ? " minutes" : " minute") << " and " << second << (second > 1 ? " seconds." : " second.");
	else if (second > 0)
		s << second << (second > 1 ? " seconds." : " second.");

	sendTextMessage(MSG_INFO_DESCR, s.str());

	if (g_config.getBool(ConfigManager::ACCOUNT_MANAGER))
	{
		sendTextMessage(MSG_INFO_DESCR, "The Account Manager is active. To access it, log in with account 1; no password is required.");
	}
}

void ProtocolGame::castNavigation(uint16_t direction)
{
	if (!player || naviexhaust > OTSYS_TIME() || spy)
		return;

	StringVec castNames;
	castNames.reserve(Player::autoList.size());

	for (auto it = Player::autoList.begin(); it != Player::autoList.end(); ++it)
	{
		Player* current = it->second;
		if (!current || current->isRemoved() || !current->client->isBroadcasting())
			continue;

		if (!current->client->getPassword().empty() || current->client->banned(getIP()))
			continue;

		castNames.push_back(current->getName());
	}

	if (castNames.empty())
	{
		sendCreatureSay(player, MSG_PRIVATE, "No casts are available.", nullptr, 0);
		naviexhaust = OTSYS_TIME() + 1000;
		return;
	}

	std::sort(castNames.begin(), castNames.end());

	const auto selfIt = std::find(castNames.begin(), castNames.end(), player->getName());
	const uint32_t index = (selfIt != castNames.end() ? static_cast<uint32_t>(std::distance(castNames.begin(), selfIt)) : 0);

	std::string str;
	bool limit = false;

	if (castNames.size() == 1)
	{
		str = "Only this cast are available.";
		limit = true;
	}
	else
	{
		switch (direction)
		{
			case 0:
				if (index == 0)
				{
					str = "You are already in the first cast, use CTRL + \\/";
					limit = true;
				}
				else
				{
					str = castNames.front();
				}
				break;

			case 1:
				if (index >= castNames.size() - 1)
				{
					str = "No casts more found, use CTRL + <<";
					limit = true;
				}
				else
				{
					str = castNames[index + 1];
				}
				break;

			case 2:
				if (index >= castNames.size() - 1)
				{
					str = "You are already in the last cast, use CTRL + /\\";
					limit = true;
				}
				else
				{
					str = castNames.back();
				}
				break;

			case 3:
				if (index == 0)
				{
					str = "No casts more found, use CTRL + >>";
					limit = true;
				}
				else
				{
					str = castNames[index - 1];
				}
				break;

			default:
				str = "Invalid navigation direction.";
				limit = true;
				break;
		}
	}

	naviexhaust = OTSYS_TIME() + 1000;

	if (limit)
	{
		sendCreatureSay(player, MSG_PRIVATE, str, nullptr, 0);
		return;
	}

	Player* target = g_game.getPlayerByName(str);
	if (!target || target == player)
		return;

	player->unRef();
	player->client->removeSpectator(this, spy);
	knownCreatureSet.clear();

	sendSpectatorAppear(target);
}

std::string ProtocolGame::generateRandomName(int length)
{
	static thread_local std::mt19937 rng{std::random_device{}()};
	static const std::string charset = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ";
	std::uniform_int_distribution<std::size_t> dist(0, charset.size() - 1);

	std::string randomName;
	randomName.reserve(static_cast<std::size_t>(length));

	for (int i = 0; i < length; ++i)
		randomName += charset[dist(rng)];

	return randomName;
}

void ProtocolGame::login(
	const std::string& name, uint32_t id, const std::string&, OperatingSystem_t operatingSystem, uint16_t version, bool gamemaster)
{
	// dispatcher thread
	if (g_game.isGlobalSaveInProgress())
	{
		disconnectClient(0x14, "Gameworld is saving, please try again later.");
		return;
	}

	const PlayerVector players = g_game.getPlayersByName(name);
	Player* foundPlayer = nullptr;

	if (!players.empty())
	{
		const int idx = random_range(0, static_cast<int>(players.size() - 1));
		foundPlayer = players[idx];
	}

	const bool accountManager = g_config.getBool(ConfigManager::ACCOUNT_MANAGER);

	// NEW PLAYER LOGIN (no clone or account manager special case)
	if (!foundPlayer || g_config.getNumber(ConfigManager::ALLOW_CLONES) || (accountManager && name == "Account Manager"))
	{
		player = new Player(name, getThis());
		player->addRef();
		player->setID();

		// Load player (first stage)
		if (!IOLoginData::getInstance()->loadPlayer(player, name, true))
		{
			disconnectClient(0x14, "Your character could not be loaded.");
			return;
		}

		// Monster-name protection
		if (g_game.existMonsterByName(name) && !player->hasCustomFlag(PlayerCustomFlag_GamemasterPrivileges))
		{
			const bool deleteMonsterName = g_config.getBool(ConfigManager::DELETE_PLAYER_MONSTER_NAME);

			if (deleteMonsterName && IOLoginData::getInstance()->deletePlayer(player))
			{
				disconnectClient(0x14, "This character was deleted because it contains invalid characters in its name.");
			}
			else
			{
				const std::string newName = generateRandomName(random_range(7, 12));
				if (IOLoginData::getInstance()->setName(player, newName))
				{
					disconnectClient(0x14,
						"You were disconnected because your name contains invalid characters. It will be changed randomly.");
				}
			}
			return;
		}

		// Max connections per IP
		if (g_config.getBool(ConfigManager::MAXIP_USECONECT))
		{
			const uint32_t ip = player->getIP();
			const PlayerVector playerCount = g_game.getPlayersByIP(ip);
			const uint32_t maxConnections = static_cast<uint32_t>(g_config.getNumber(ConfigManager::MAX_IP_CONNECTIONS));

			if (playerCount.size() + 1 > maxConnections)
			{
				std::stringstream ss;
				ss << "Disconnected, the connection limit by IP " << (maxConnections == 1 ? "is " : "are ") << maxConnections << ".";
				disconnectClient(0x14, ss.str().c_str());
				return;
			}
		}

		// Ban check
		Ban ban;
		ban.value = player->getGUID();
		ban.param = PLAYERBAN_BANISHMENT;
		ban.type = BAN_PLAYER;

		if (IOBan::getInstance()->getData(ban) && !player->hasFlag(PlayerFlag_CannotBeBanned))
		{
			const bool deletion = ban.expires < 0;
			std::string adminName = "Automatic ";

			if (!ban.adminId)
				adminName += (deletion ? "deletion" : "banishment");
			else
				IOLoginData::getInstance()->getNameByGuid(ban.adminId, adminName, true);

			std::stringstream ss;
			ss << "Your account has been " << (deletion ? "deleted" : "banished") << " at:\n"
				<< formatDateEx(ban.added, "%d %b %Y") << " by: " << adminName << "\nReason:\n"
				<< getReason(ban.reason) << ".\nComment:\n"
				<< ban.comment << ".\nYour " << (deletion ? "account won't be undeleted" : "banishment will be lifted at:\n")
				<< (deletion ? "" : formatDateEx(ban.expires));

			disconnectClient(0x14, ss.str().c_str());
			return;
		}

		// Namelock
		if (IOBan::getInstance()->isPlayerBanished(player->getGUID(), PLAYERBAN_LOCK) && id != 1)
		{
			if (g_config.getBool(ConfigManager::NAMELOCK_MANAGER))
			{
				player->name = "Account Manager";
				player->accountManager = MANAGER_NAMELOCK;
				player->managerNumber = id;
				player->managerString2 = name;
			}
			else
			{
				disconnectClient(0x14, "Your character has been namelocked.");
				return;
			}
		}
		else if (player->getName() == "Account Manager")
		{
			if (!g_config.getBool(ConfigManager::ACCOUNT_MANAGER))
			{
				disconnectClient(0x14, "Account Manager is disabled.");
				return;
			}

			player->accountManager = (id != 1 ? MANAGER_ACCOUNT : MANAGER_NEW);
			player->managerNumber = id;
		}

		// Spectator mode restriction
		if (gamemaster && !player->hasCustomFlag(PlayerCustomFlag_GamemasterPrivileges))
		{
			disconnectClient(0x14, "You are not allowed to play on spectator mode.");
			return;
		}

		// Game state restrictions
		if (!player->hasFlag(PlayerFlag_CanAlwaysLogin))
		{
			const GameState_t state = g_game.getGameState();
			if (state == GAMESTATE_CLOSING)
			{
				disconnectClient(0x14, "Gameworld is just going down, please come back later.");
				return;
			}
			if (state == GAMESTATE_CLOSED)
			{
				disconnectClient(0x14, "Gameworld is currently closed, please come back later.");
				return;
			}
		}

		player->setClientVersion(version);
		player->setOperatingSystem(operatingSystem);

		// One player per account
		if (g_config.getBool(ConfigManager::ONE_PLAYER_ON_ACCOUNT) && !player->isAccountManager() &&
			!IOLoginData::getInstance()->hasCustomFlag(id, PlayerCustomFlag_CanLoginMultipleCharacters))
		{
			const PlayerVector accPlayers = g_game.getPlayersByAccount(id);
			bool found = false;

			for (auto* p : accPlayers)
			{
				if (p->getName() == name)
				{
					found = true;
					break;
				}
			}

			if (!accPlayers.empty() && !found)
			{
				disconnectClient(0x14, "You may only login with one character of your account at the same time.");
				return;
			}
		}

		// Waiting list
		if (!WaitingList::getInstance()->login(player))
		{
			if (auto output = OutputMessagePool::getOutputMessage())
			{
				std::ostringstream ss;
				ss << "Too many players online.\nYou are ";

				const int32_t slot = WaitingList::getInstance()->getSlot(player);
				if (slot)
					ss << "at " << (slot > 0 ? std::to_string(slot) : "unknown") << " place on the waiting list.";
				else
					ss << "awaiting connection...";

				output->addByte(0x16);
				output->addString(ss.str());
				output->addByte(WaitingList::getTime(slot));
				send(output);
			}

			disconnect();
			return;
		}

		// Load player (second stage)
		if (!IOLoginData::getInstance()->loadPlayer(player, name))
		{
			disconnectClient(0x14, "Your character could not be loaded.");
			return;
		}

		if (!player->isAccountManager() && !player->beginXLogSession())
		{
			disconnectClient(0x14, "Your session could not be recorded. Please try again later.");
			return;
		}

		player->applyLoginProtection();

		// Place creature
		if (!g_game.placeCreature(player, player->getLoginPosition()))
		{
			const bool accountManagerPlayer = player->isAccountManager();
			Position pos =
				g_game.getClosestFreeTile(player, player->getMasterPosition(), true, !accountManagerPlayer, accountManagerPlayer);
			if (!pos.x && accountManagerPlayer)
			{
				if (Town* temple = Towns::getInstance()->getTown(1))
				{
					pos = g_game.getClosestFreeTile(player, temple->getPosition(), true, false, true);
				}
			}

			if (!pos.x)
				pos = player->getMasterPosition();

			if (!g_game.placeCreature(player, pos, false, true))
			{
				disconnectClient(0x14, "Temple position is wrong. Contact the administration.");
				return;
			}
		}

		if (player->isUsingOtclient())
			player->registerCreatureEvent("ExtendedOpcode");

		player->lastIP = player->getIP();
		player->lastLoad = OTSYS_TIME();
		player->lastLogin = std::max(std::time(nullptr), player->lastLogin + 1);

		acceptPackets = true;
	}
	else
	{
		// RECONNECT EXISTING PLAYER
		if (eventConnect != 0 || !g_config.getBool(ConfigManager::REPLACE_KICK_ON_LOGIN))
		{
			disconnectClient(0x14, "You are already logged in.");
			return;
		}

		if (foundPlayer->client)
		{
			foundPlayer->isConnecting = true;
			foundPlayer->client->disconnect();
			foundPlayer->setClientVersion(version);

			auto reconnectPlayer = [self = getThis(), playerId = foundPlayer->getID(), operatingSystem, version]()
			{
				self->connect(playerId, operatingSystem, version, true);
			};
			eventConnect = g_scheduler.addEvent(createSchedulerTask(1000, std::move(reconnectPlayer)));
		}
		else
		{
			connect(foundPlayer->getID(), operatingSystem, version, true);
		}
	}

	OutputMessagePool::getInstance().addProtocolToAutosend(shared_from_this());
}

bool ProtocolGame::logout(bool displayEffect, bool forceLogout)
{
	if (m_spectator)
	{
		if (!twatchername.empty())
			parseTelescopeBack(false);
		else
			disconnect();

		return false;
	}

	if (!player)
		return false;

	if (player->isRemoved())
	{
		player->client->clear(true);
		disconnect();
		return true;
	}

	// Account Manager exception
	if (player->getName() == "Account Manager")
	{
		player->client->clear(true);
		disconnect();
		return player->isRemoved() || g_game.removeCreature(player);
	}

	// GM+ exception
	Group* group = player->getGroup();
	if (group && group->getId() >= 3)
	{
		player->client->clear(true);
		disconnect();
		return player->isRemoved() || g_game.removeCreature(player);
	}

	// Exhaust spam
	if (!forceLogout && player->hasCondition(CONDITION_EXHAUST, EXHAUST_DEFAULT))
	{
		player->sendTextMessage(MSG_STATUS_SMALL, "You have to wait a while.");
		return false;
	}

	// Fast login/out protection
	if (!forceLogout && player->checkLoginDelay())
	{
		player->sendTextMessage(MSG_STATUS_SMALL, "You have to wait a while to logout.");
		return false;
	}

	// Cache tile pointer (micro‑optimización)
	Tile* tile = player->getTile();

	// Combat logout protection
	if (!forceLogout && player->hasCondition(CONDITION_INFIGHT) && !tile->hasFlag(TILESTATE_PROTECTIONZONE))
	{
		if (Condition* condition = Condition::createCondition(CONDITIONID_DEFAULT, CONDITION_EXHAUST, 500, 0, false, EXHAUST_DEFAULT))
		{
			player->addCondition(condition);
		}

		player->sendCancelMessage(RET_YOUMAYNOTLOGOUTDURINGAFIGHT);
		return false;
	}

	if (!player->isRemoved())
	{
		if (!forceLogout)
		{
			const bool canLogoutAnytime =
				IOLoginData::getInstance()->hasCustomFlag(player->getAccount(), PlayerCustomFlag_CanLogoutAnytime);

			if (!canLogoutAnytime)
			{
				// No‑logout tile
				if (tile->hasFlag(TILESTATE_NOLOGOUT))
				{
					if (Condition* condition = Condition::createCondition(CONDITIONID_DEFAULT, CONDITION_EXHAUST,
						500, 0, false, EXHAUST_DEFAULT))
						player->addCondition(condition);

					player->sendCancelMessage(RET_YOUCANNOTLOGOUTHERE);
					return false;
				}

				// Infight + not protection zone
				if (!tile->hasFlag(TILESTATE_PROTECTIONZONE) && player->hasCondition(CONDITION_INFIGHT))
				{
					if (Condition* condition = Condition::createCondition(CONDITIONID_DEFAULT, CONDITION_EXHAUST,
						500, 0, false, EXHAUST_DEFAULT))
						player->addCondition(condition);

					player->sendCancelMessage(RET_YOUMAYNOTLOGOUTDURINGAFIGHT);
					return false;
				}

				g_creatureEvents->playerLogout(player, false);
			}
			else
			{
				g_creatureEvents->playerLogout(player, true);
			}
		}
		else
		{
			g_creatureEvents->playerLogout(player, true);
		}

		if (displayEffect && !player->isGhost())
			g_game.addMagicEffect(player->getPosition(), MAGIC_EFFECT_POFF);
	}

	player->client->clear(true);
	disconnect();

	return player->isRemoved() || g_game.removeCreature(player);
}

void ProtocolGame::chat(uint16_t channelId)
{
	PrivateChatChannel* tmp = g_chat.getPrivateChannel(player);
	if (!tmp)
		return;

	if (auto msg = getOutputBuffer())
	{
		TRACK_MESSAGE(msg);

		if (channelId != 0)
		{
			msg->addByte(0xB2);
			msg->add<uint16_t>(tmp->getId());
			msg->addString(tmp->getName());
		}
		else
		{
			msg->addByte(0xAB);
			msg->addByte(1);
			msg->add<uint16_t>(tmp->getId());
			msg->addString("Live Channel");
		}
	}
}

bool ProtocolGame::connect(uint32_t playerId, OperatingSystem_t operatingSystem, uint16_t version, bool replace)
{
	eventConnect = 0;

	Player* p = g_game.getPlayerByID(playerId);
	if (g_game.isGlobalSaveInProgress())
	{
		if (p)
			p->isConnecting = false;

		disconnectClient(0x14, "Gameworld is saving, please try again later.");
		return false;
	}
	if (!p || p->isRemoved() || p->hasClient())
	{
		disconnectClient(0x14, "You are already logged in.");
		return false;
	}

	if (released || isConnectionExpired())
	{
		p->isConnecting = false;
		if (!p->hasClient())
			p->onConnectionLost();

		return false;
	}

	player = p;

	if (replace)
	{
		player->client->clear(true);
		player->client->setBroadcast(false);
	}

	player->addRef();
	player->client->setOwner(getThis());
	player->isConnecting = false;
	player->applyLoginProtection();
	player->onConnectionRestored();

	player->sendCreatureAppear(player, this);
	player->setOperatingSystem(operatingSystem);
	player->setClientVersion(version);

	player->lastIP = player->getIP();

	if (!replace)
		player->lastLoad = OTSYS_TIME();

	g_chat.reOpenChannels(player);
	acceptPackets = true;
	return true;
}

void ProtocolGame::disconnectClient(uint8_t error, const char* message)
{
	if (auto output = OutputMessagePool::getOutputMessage())
	{
		output->addByte(error);
		output->addString(message);
		send(output);
	}

	disconnect();
}

void ProtocolGame::onConnect()
{
	if (auto output = OutputMessagePool::getOutputMessage())
	{
		output->skipBytes(sizeof(uint32_t));

		output->add<uint16_t>(0x0006);
		output->addByte(0x1F);
		output->add<uint16_t>(random_range(0, 0xFFFF));
		output->add<uint16_t>(0x00);
		output->addByte(random_range(0, 0xFF));

		output->skipBytes(-12);
		output->add<uint32_t>(adlerChecksum(output->getOutputBuffer() + sizeof(uint32_t), 8));

		send(output);
	}
}

void ProtocolGame::onRecvFirstMessage(NetworkMessage& msg)
{
	if (g_game.getGameState() == GAMESTATE_SHUTDOWN)
	{
		getConnection()->close();
		return;
	}

	const OperatingSystem_t operatingSystem = static_cast<OperatingSystem_t>(msg.get<uint16_t>());
	const uint16_t version = msg.get<uint16_t>();

	if (!RSA_decrypt(msg))
	{
		disconnect();
		return;
	}

	uint32_t xteaKey[4] = {msg.get<uint32_t>(), msg.get<uint32_t>(), msg.get<uint32_t>(), msg.get<uint32_t>()};

	enableXTEAEncryption();
	setXTEAKey(xteaKey);

	if (operatingSystem >= CLIENTOS_OTCLIENT_LINUX)
	{
		if (auto output = OutputMessagePool::getOutputMessage())
		{
			TRACK_MESSAGE(output);
			output->addByte(0x32);
			output->addByte(0x00);
			output->addString(std::string());
			send(output);
		}
	}

	const bool gamemaster = (msg.get<char>() != 0);
	std::string name = msg.getString();
	std::string character = msg.getString();
	const std::string password = msg.getString();

	const bool accountManagerCharacter = g_config.getBool(ConfigManager::ACCOUNT_MANAGER) &&
		(character == "Account Manager" || character.compare(0, 18, "Account Manager - ") == 0);

	if (!accountManagerCharacter && !IOLoginData::getInstance()->playerExists(character))
	{
		disconnectClient(0x14, "This character does not exist.");
		return;
	}

	msg.skipBytes(6);

	if (!g_config.getBool(ConfigManager::MANUAL_ADVANCED_CONFIG))
	{
		if (version < CLIENT_VERSION_MIN || version > CLIENT_VERSION_MAX)
		{
			disconnectClient(0x14, CLIENT_VERSION_STRING);
			return;
		}

		const int minVer = g_config.getNumber(ConfigManager::VERSION_MIN);
		const int maxVer = g_config.getNumber(ConfigManager::VERSION_MAX);

		if (version < minVer || version > maxVer)
		{
			disconnectClient(0x14, g_config.getString(ConfigManager::VERSION_MSG).c_str());
			return;
		}
	}

	if (name.empty())
		name = "10";

	const GameState_t gameState = g_game.getGameState();
	if (gameState < GAMESTATE_NORMAL)
	{
		disconnectClient(0x14, "Gameworld is just starting up, please wait.");
		return;
	}

	if (gameState == GAMESTATE_MAINTAIN)
	{
		disconnectClient(0x14, "Gameworld is under maintenance, please re-connect in a while.");
		return;
	}

	if (IOBan::getInstance()->isIpBanished(getIP()))
	{
		disconnectClient(0x14, "Your IP is banished!");
		return;
	}

	uint32_t id = 1;
	if (!IOLoginData::getInstance()->getAccountId(name, id))
	{
		disconnectClient(0x14, "Invalid account name.");
		return;
	}

	std::string hash, salt;
	if (name != "10" && (id != 1 || !g_config.getBool(ConfigManager::ACCOUNT_MANAGER)) &&
		(!IOLoginData::getInstance()->getPassword(id, hash, salt, accountManagerCharacter ? "Account Manager" : character) ||
			!encryptTest(salt + password, hash)))
	{
		disconnectClient(0x14, "Invalid password.");
		return;
	}

	Ban ban;
	ban.value = id;
	ban.type = BAN_ACCOUNT;

	if (IOBan::getInstance()->getData(ban) && !IOLoginData::getInstance()->hasFlag(id, PlayerFlag_CannotBeBanned))
	{
		const bool deletion = (ban.expires < 0);
		std::string adminName = "Automatic ";

		if (!ban.adminId)
			adminName += (deletion ? "deletion" : "banishment");
		else
			IOLoginData::getInstance()->getNameByGuid(ban.adminId, adminName, true);

		std::ostringstream stream;
		stream << "Your account has been " << (deletion ? "deleted" : "banished") << " at:\n"
			<< formatDateEx(ban.added, "%d %b %Y").c_str() << " by: " << adminName.c_str() << ".\nThe comment given was:\n"
			<< ban.comment.c_str() << ".\nYour " << (deletion ? "account won't be undeleted" : "banishment will be lifted at:\n")
			<< (deletion ? "" : formatDateEx(ban.expires).c_str()) << ".";

		disconnectClient(0x14, stream.str().c_str());
		return;
	}

	if (name != "10" || accountManagerCharacter)
	{
		if (accountManagerCharacter)
			character = "Account Manager";

		if (name == "10" && accountManagerCharacter)
		{
			name = "Account Manager";
			id = 1;
		}

		auto loginCharacter = [character, id, password, operatingSystem, version, gamemaster](ProtocolGame& protocol)
		{
			protocol.login(character, id, password, operatingSystem, version, gamemaster);
		};
		addProtocolTask(std::move(loginCharacter));
	}
	else
	{
		auto spectateCharacter = [character, password](ProtocolGame& protocol)
		{
			protocol.spectate(character, password);
		};
		addProtocolTask(std::move(spectateCharacter));
	}
}

void ProtocolGame::parsePacket(NetworkMessage& msg)
{
	if (!player || !acceptPackets || g_game.getGameState() == GAMESTATE_SHUTDOWN || msg.getLength() <= 0)
		return;

	const uint32_t now = static_cast<uint32_t>(std::time(nullptr));
	if (m_packetTime != now)
	{
		m_packetTime = now;
		m_packetCount = 0;
	}

	if (++m_packetCount > static_cast<uint32_t>(g_config.getNumber(ConfigManager::MAX_PACKETS_PER_SECOND)))
		return;

	const uint8_t recvbyte = msg.get<char>();
	if (player->isRemoved() && recvbyte != 0x14)
		return;

	// SPECTATOR MODE
	if (m_spectator)
	{
		switch (recvbyte)
		{
			case 0x14:
				parseLogout(msg);
				break;
			case 0x96:
				parseSay(msg);
				break;
			case 0x1E:
				parseReceivePing(msg);
				break;
			case 0x97:
				parseGetChannels(msg);
				break;
			case 0x98:
				parseOpenChannel(msg);
				break;
			case 0xC9:
				parseUpdateTile(msg);
				break;
			case 0xCA:
				parseUpdateContainer(msg);
				break;
			case 0xE8:
				parseDebugAssert(msg);
				break;
			case 0xA1:
				parseCancelTarget(msg);
				break;

			case 0x6F:
			case 0x70:
			case 0x71:
			case 0x72:
			{
				auto navigateCast = [recvbyte](ProtocolGame& protocol)
				{
					protocol.castNavigation(recvbyte - 0x6F);
				};
				addProtocolTask(std::move(navigateCast));
				break;
			}

			case 0x8C:
				parseLookAt(msg);
				break;

			default:
				parseCancelWalk(msg);
				break;
		}
		return;
	}

	// ACCOUNT MANAGER
	if (player->isAccountManager())
	{
		switch (recvbyte)
		{
			case 0x14:
				parseLogout(msg);
				break;
			case 0x96:
				parseSay(msg);
				break;
			case 0x1E:
				parseReceivePing(msg);
				break;
			case 0xC9:
				parseUpdateTile(msg);
				break;
			case 0xE8:
				parseDebugAssert(msg);
				break;
			case 0xA1:
				parseCancelTarget(msg);
				break;

			default:
				parseCancelWalk(msg);
				break;
		}
		return;
	}

	// NORMAL PLAYER
	switch (recvbyte)
	{
		case 0x14:
			parseLogout(msg);
			break;
		case 0x1E:
			parseReceivePing(msg);
			break;
		case 0x32:
			parseExtendedOpcode(msg);
			break;
		case 0x64:
			parseAutoWalk(msg);
			break;

		case 0x65:
		case 0x66:
		case 0x67:
		case 0x68:
			parseMove(msg, static_cast<Direction>(recvbyte - 0x65));
			break;

		case 0x69:
			addGameTask(&Game::playerStopAutoWalk, player->getID());
			break;

		case 0x6A:
			parseMove(msg, NORTHEAST);
			break;
		case 0x6B:
			parseMove(msg, SOUTHEAST);
			break;
		case 0x6C:
			parseMove(msg, SOUTHWEST);
			break;
		case 0x6D:
			parseMove(msg, NORTHWEST);
			break;

		case 0x6F:
		case 0x70:
		case 0x71:
		case 0x72:
			parseTurn(msg, static_cast<Direction>(recvbyte - 0x6F));
			break;

		case 0x78:
			parseThrow(msg);
			break;
		case 0x79:
			parseLookInShop(msg);
			break;
		case 0x7A:
			parsePlayerPurchase(msg);
			break;
		case 0x7B:
			parsePlayerSale(msg);
			break;
		case 0x7C:
			parseCloseShop(msg);
			break;
		case 0x7D:
			parseRequestTrade(msg);
			break;
		case 0x7E:
			parseLookInTrade(msg);
			break;
		case 0x7F:
			parseAcceptTrade(msg);
			break;
		case 0x80:
			parseCloseTrade();
			break;
		case 0x82:
			parseUseItem(msg);
			break;
		case 0x83:
			parseUseItemEx(msg);
			break;
		case 0x84:
			parseBattleWindow(msg);
			break;
		case 0x85:
			parseRotateItem(msg);
			break;
		case 0x87:
			parseCloseContainer(msg);
			break;
		case 0x88:
			parseUpArrowContainer(msg);
			break;
		case 0x89:
			parseTextWindow(msg);
			break;
		case 0x8A:
			parseHouseWindow(msg);
			break;
		case 0x8C:
			parseLookAt(msg);
			break;
		case 0x8D:
			parseLookInBattleList(msg);
			break;
		case 0x96:
			parseSay(msg);
			break;
		case 0x97:
			parseGetChannels(msg);
			break;
		case 0x98:
			parseOpenChannel(msg);
			break;
		case 0x99:
			parseCloseChannel(msg);
			break;
		case 0x9A:
			parseOpenPrivate(msg);
			break;
		case 0x9E:
			parseCloseNpc(msg);
			break;
		case 0x9B:
			parseProcessRuleViolation(msg);
			break;
		case 0x9C:
			parseCloseRuleViolation(msg);
			break;
		case 0x9D:
			parseCancelRuleViolation(msg);
			break;
		case 0xA0:
			parseFightModes(msg);
			break;
		case 0xA1:
			parseAttack(msg);
			break;
		case 0xA2:
			parseFollow(msg);
			break;
		case 0xA3:
			parseInviteToParty(msg);
			break;
		case 0xA4:
			parseJoinParty(msg);
			break;
		case 0xA5:
			parseRevokePartyInvite(msg);
			break;
		case 0xA6:
			parsePassPartyLeadership(msg);
			break;
		case 0xA7:
			parseLeaveParty(msg);
			break;
		case 0xA8:
			parseSharePartyExperience(msg);
			break;
		case 0xAA:
			parseCreatePrivateChannel(msg);
			break;
		case 0xAB:
			parseChannelInvite(msg);
			break;
		case 0xAC:
			parseChannelExclude(msg);
			break;
		case 0xBE:
			parseCancelMove(msg);
			break;
		case 0xC9:
			parseUpdateTile(msg);
			break;
		case 0xCA:
			parseUpdateContainer(msg);
			break;

		case 0xD2:
			if ((!player->hasCustomFlag(PlayerCustomFlag_GamemasterPrivileges) ||
				!g_config.getBool(ConfigManager::DISABLE_OUTFITS_PRIVILEGED)) &&
				(g_config.getBool(ConfigManager::ALLOW_CHANGEOUTFIT) || g_config.getBool(ConfigManager::ALLOW_CHANGECOLORS) ||
					g_config.getBool(ConfigManager::ALLOW_CHANGEADDONS)))
			{
				parseRequestOutfit(msg);
			}
			break;

		case 0xD3:
			if ((!player->hasCustomFlag(PlayerCustomFlag_GamemasterPrivileges) ||
				!g_config.getBool(ConfigManager::DISABLE_OUTFITS_PRIVILEGED)) &&
				(g_config.getBool(ConfigManager::ALLOW_CHANGECOLORS) || g_config.getBool(ConfigManager::ALLOW_CHANGEOUTFIT)))
			{
				parseSetOutfit(msg);
			}
			break;

		case 0xDC:
			parseAddVip(msg);
			break;
		case 0xDD:
			parseRemoveVip(msg);
			break;
		case 0xE6:
			parseBugReport(msg);
			break;
		case 0xE7:
			parseViolationWindow(msg);
			break;
		case 0xE8:
			parseDebugAssert(msg);
			break;
		case 0xF0:
			parseQuests(msg);
			break;
		case 0xF1:
			parseQuestInfo(msg);
			break;
		case 0xF2:
			parseViolationReport(msg);
			break;

		default:
		{
			std::ostringstream s;
			s << "Sent unknown byte: 0x" << std::hex << static_cast<int16_t>(recvbyte);
			Logger::getInstance()->eFile("bots/" + player->getName() + ".log", s.str(), true);
			break;
		}
	}
}

void ProtocolGame::GetTileDescription(const Tile* tile, OutputMessage_ptr msg)
{
	int32_t count = 0;
	const bool isPlayerTile = tile->getPosition() == player->getPosition();

	if (tile->ground)
	{
		msg->addItem(tile->ground, player);
		++count;
	}

	const TileItemVector* items = tile->getItemList();
	const CreatureVector* creatures = tile->getCreatures();

	if (items)
	{
		const int32_t itemStackLimit = isPlayerTile ? 9 : 10;
		for (auto it = items->getBeginTopItem(); it != items->getEndTopItem() && count < itemStackLimit; ++it, ++count)
			msg->addItem(*it, player);
	}

	if (creatures)
	{
		bool playerAdded = false;
		for (auto it = creatures->rbegin(); it != creatures->rend() && count < 10; ++it)
		{
			Creature* creature = *it;
			if (!creature || creature->isRemoved() || !player->canSeeCreature(creature))
				continue;

			if (isPlayerTile && !playerAdded && count == 9)
				creature = player;

			if (creature->getID() == player->getID())
				playerAdded = true;

			bool known;
			uint32_t removedKnown;
			checkCreatureAsKnown(creature->getID(), known, removedKnown);

			AddCreature(msg, creature, known, removedKnown);
			++count;
		}

		if (!playerAdded && isPlayerTile && count < 10)
		{
			bool known;
			uint32_t removedKnown;
			checkCreatureAsKnown(player->getID(), known, removedKnown);
			AddCreature(msg, player, known, removedKnown);
			++count;
		}
	}

	if (items)
	{
		for (auto it = items->getBeginDownItem(); it != items->getEndDownItem() && count < 10; ++it, ++count)
			msg->addItem(*it, player);
	}
}

void ProtocolGame::GetMapDescription(int32_t x, int32_t y, int32_t z, int32_t width, int32_t height, OutputMessage_ptr msg)
{
	int32_t skip = -1;
	int32_t startz, endz, zstep;

	if (z > 7)
	{
		startz = z - 2;
		endz = std::min<int32_t>(MAP_MAX_LAYERS - 1, z + 2);
		zstep = 1;
	}
	else
	{
		startz = 7;
		endz = 0;
		zstep = -1;
	}

	for (int32_t nz = startz; nz != endz + zstep; nz += zstep)
		GetFloorDescription(msg, x, y, nz, width, height, z - nz, skip);

	if (skip >= 0)
	{
		msg->addByte(skip);
		msg->addByte(0xFF);
	}
}

void ProtocolGame::GetFloorDescription(
	OutputMessage_ptr msg, int32_t x, int32_t y, int32_t z, int32_t width, int32_t height, int32_t offset, int32_t& skip)
{
	for (int32_t nx = 0; nx < width; ++nx)
	{
		for (int32_t ny = 0; ny < height; ++ny)
		{
			const Position pos(x + nx + offset, y + ny + offset, z);
			Tile* tile = g_game.getTile(pos);

			if (tile)
			{
				if (skip >= 0)
				{
					msg->addByte(skip);
					msg->addByte(0xFF);
				}

				skip = 0;
				GetTileDescription(tile, msg);
			}
			else
			{
				if (++skip == 0xFF)
				{
					msg->addByte(0xFF);
					msg->addByte(0xFF);
					skip = -1;
				}
			}
		}
	}
}

void ProtocolGame::checkCreatureAsKnown(uint32_t id, bool& known, uint32_t& removedKnown)
{
	removedKnown = 0;
	auto result = knownCreatureSet.insert(id);

	if (!result.second)
	{
		known = true;
		return;
	}

	known = false;

	if (knownCreatureSet.size() > 250)
	{
		for (auto it = knownCreatureSet.begin(); it != knownCreatureSet.end(); ++it)
		{
			Creature* c = g_game.getCreatureByID(*it);
			if (!c || !canSee(c))
			{
				removedKnown = *it;
				knownCreatureSet.erase(it);
				return;
			}
		}

		auto it = knownCreatureSet.begin();
		if (*it == id)
			++it;

		removedKnown = *it;
		knownCreatureSet.erase(it);
	}
	else
	{
		removedKnown = 0;
	}
}

bool ProtocolGame::canSee(const Creature* c) const
{
	return player && !c->isRemoved() && player->canSeeCreature(c) && canSee(c->getPosition());
}

bool ProtocolGame::canSee(const Position& pos) const
{
	return player && canSee(pos.x, pos.y, pos.z);
}

bool ProtocolGame::canSee(uint16_t x, uint16_t y, uint16_t z) const
{
	const Position& myPos = player->getPosition();

	if (myPos.z <= 7 && z > 7)
		return false;

	if (myPos.z >= 8 && std::abs(myPos.z - z) > 2)
		return false;

	const int32_t offsetz = myPos.z - z;

	return (x >= myPos.x - 8 + offsetz && x <= myPos.x + 9 + offsetz && y >= myPos.y - 6 + offsetz && y <= myPos.y + 7 + offsetz);
}

void ProtocolGame::parseTelescopeBack(bool lostConnection)
{
	auto returnFromTelescope = [lostConnection](ProtocolGame& protocol)
	{
		protocol.telescopeBack(lostConnection);
	};
	addProtocolTask(std::move(returnFromTelescope));
}

void ProtocolGame::parseLogout(NetworkMessage&)
{
	auto logoutPlayer = [](ProtocolGame& protocol)
	{
		protocol.logout(true, false);
	};
	addProtocolTask(std::move(logoutPlayer));
}

void ProtocolGame::parseCancelWalk(NetworkMessage&)
{
	auto cancelWalk = [](ProtocolGame& protocol)
	{
		protocol.sendCancelWalk();
	};
	addProtocolTask(std::move(cancelWalk));
}

void ProtocolGame::parseCancelTarget(NetworkMessage&)
{
	auto cancelTarget = [](ProtocolGame& protocol)
	{
		protocol.sendCancelTarget();
	};
	addProtocolTask(std::move(cancelTarget));
}

void ProtocolGame::parseCreatePrivateChannel(NetworkMessage&)
{
	const uint32_t pid = player->getID();
	addGameTask(&Game::playerCreatePrivateChannel, pid);
}

void ProtocolGame::parseChannelInvite(NetworkMessage& msg)
{
	const std::string name = msg.getString();
	const uint32_t pid = player->getID();
	addGameTask(&Game::playerChannelInvite, pid, name);
}

void ProtocolGame::parseChannelExclude(NetworkMessage& msg)
{
	const std::string name = msg.getString();
	const uint32_t pid = player->getID();
	addGameTask(&Game::playerChannelExclude, pid, name);
}

void ProtocolGame::parseGetChannels(NetworkMessage&)
{
	if (m_spectator)
	{
		auto openChat = [](ProtocolGame& protocol)
		{
			protocol.chat(0);
		};
		addProtocolTask(std::move(openChat));
	}
	else
	{
		const uint32_t pid = player->getID();
		addGameTask(&Game::playerRequestChannels, pid);
	}
}

void ProtocolGame::parseOpenChannel(NetworkMessage& msg)
{
	const uint16_t channelId = msg.get<uint16_t>();
	const uint32_t pid = player->getID();

	if (castlistopen)
	{
		auto openCast = [channelId](ProtocolGame& protocol)
		{
			protocol.telescopeGo(std::string(), channelId);
		};
		addProtocolTask(std::move(openCast));
		return;
	}

	if (m_spectator)
	{
		auto openChat = [channelId](ProtocolGame& protocol)
		{
			protocol.chat(channelId);
		};
		addProtocolTask(std::move(openChat));
	}
	else
	{
		addGameTask(&Game::playerOpenChannel, pid, channelId, true);
	}
}

void ProtocolGame::parseCloseChannel(NetworkMessage& msg)
{
	const uint16_t channelId = msg.get<uint16_t>();
	const uint32_t pid = player->getID();

	if (m_spectator || castlistopen)
		return;

	addGameTask(&Game::playerCloseChannel, pid, channelId);
}

void ProtocolGame::parseOpenPrivate(NetworkMessage& msg)
{
	const std::string receiver = msg.getString();

	if (castlistopen)
	{
		auto openCast = [receiver](ProtocolGame& protocol)
		{
			protocol.telescopeGo(receiver, 0);
		};
		addProtocolTask(std::move(openCast));
	}
	else
	{
		const uint32_t pid = player->getID();
		addGameTask(&Game::playerOpenPrivateChannel, pid, receiver);
	}
}

void ProtocolGame::parseCloseNpc(NetworkMessage&)
{
	const uint32_t pid = player->getID();
	addGameTask(&Game::playerCloseNpcChannel, pid);
}

void ProtocolGame::parseProcessRuleViolation(NetworkMessage& msg)
{
	const std::string reporter = msg.getString();
	const uint32_t pid = player->getID();
	addGameTask(&Game::playerProcessRuleViolation, pid, reporter);
}

void ProtocolGame::parseCloseRuleViolation(NetworkMessage& msg)
{
	const std::string reporter = msg.getString();
	const uint32_t pid = player->getID();
	addGameTask(&Game::playerCloseRuleViolation, pid, reporter);
}

void ProtocolGame::parseCancelRuleViolation(NetworkMessage&)
{
	const uint32_t pid = player->getID();
	addGameTask(&Game::playerCancelRuleViolation, pid);
}

void ProtocolGame::parseViolationWindow(NetworkMessage& msg)
{
	const std::string target = msg.getString();
	const uint8_t reason = msg.get<char>();
	const ViolationAction_t action = static_cast<ViolationAction_t>(msg.get<char>());
	const std::string comment = msg.getString();
	const std::string statement = msg.getString();
	const uint32_t statementId = static_cast<uint32_t>(msg.get<uint16_t>());
	const bool ipBanishment = (msg.get<char>() == 0x01);

	const uint32_t pid = player->getID();
	addGameTask(&Game::playerViolationWindow, pid, target, reason, action, comment, statement, statementId, ipBanishment);
}

void ProtocolGame::parseCancelMove(NetworkMessage&)
{
	const uint32_t pid = player->getID();
	addGameTask(&Game::playerCancelAttackAndFollow, pid);
}

void ProtocolGame::parseReceivePing(NetworkMessage&)
{
	const uint32_t pid = player->getID();
	addGameTask(&Game::playerReceivePing, pid);
}

void ProtocolGame::parseAutoWalk(NetworkMessage& msg)
{
	const uint8_t dirCount = static_cast<uint8_t>(msg.get<char>());

	if (dirCount > 128)
	{
		for (uint8_t i = 0; i < dirCount; ++i)
			msg.get<char>();

		std::ostringstream s;
		s << "Attempt to auto walk for " << static_cast<uint16_t>(dirCount) << " steps - client is limited to 128 steps.";
		Logger::getInstance()->eFile("bots/" + player->getName() + ".log", s.str(), true);
		return;
	}

	std::vector<Direction> fastPath;
	fastPath.reserve(dirCount);

	for (uint8_t i = 0; i < dirCount; ++i)
	{
		const uint8_t d = static_cast<uint8_t>(msg.get<char>());
		switch (d)
		{
			case 1:
				fastPath.emplace_back(EAST);
				break;
			case 2:
				fastPath.emplace_back(NORTHEAST);
				break;
			case 3:
				fastPath.emplace_back(NORTH);
				break;
			case 4:
				fastPath.emplace_back(NORTHWEST);
				break;
			case 5:
				fastPath.emplace_back(WEST);
				break;
			case 6:
				fastPath.emplace_back(SOUTHWEST);
				break;
			case 7:
				fastPath.emplace_back(SOUTH);
				break;
			case 8:
				fastPath.emplace_back(SOUTHEAST);
				break;
			default:
				break;
		}
	}

	if (fastPath.empty())
		return;

	std::list<Direction> finalPath(fastPath.begin(), fastPath.end());
	const uint32_t pid = player->getID();
	addGameTask(&Game::playerAutoWalk, pid, finalPath);
}

void ProtocolGame::parseMove(NetworkMessage&, Direction dir)
{
	const uint32_t pid = player->getID();
	addGameTask(&Game::playerMove, pid, dir);
}

void ProtocolGame::parseTurn(NetworkMessage&, Direction dir)
{
	Player* p = getPlayer();
	if (!p)
		return;

	addGameTaskTimed(DISPATCHER_TASK_EXPIRATION, &Game::playerTurn, p->getID(), dir);
}

void ProtocolGame::parseRequestOutfit(NetworkMessage&)
{
	const uint32_t pid = player->getID();
	addGameTask(&Game::playerRequestOutfit, pid);
}

void ProtocolGame::parseSetOutfit(NetworkMessage& msg)
{
	Outfit_t newOutfit = player->defaultOutfit;

	if (g_config.getBool(ConfigManager::ALLOW_CHANGEOUTFIT))
		newOutfit.lookType = msg.get<uint16_t>();
	else
		msg.skipBytes(2);

	if (g_config.getBool(ConfigManager::ALLOW_CHANGECOLORS))
	{
		newOutfit.lookHead = msg.get<char>();
		newOutfit.lookBody = msg.get<char>();
		newOutfit.lookLegs = msg.get<char>();
		newOutfit.lookFeet = msg.get<char>();
	}
	else
		msg.skipBytes(4);

	if (g_config.getBool(ConfigManager::ALLOW_CHANGEADDONS))
		newOutfit.lookAddons = msg.get<char>();
	else
		msg.skipBytes(1);

	const uint32_t pid = player->getID();
	addGameTask(&Game::playerChangeOutfit, pid, newOutfit);
}

void ProtocolGame::parseUseItem(NetworkMessage& msg)
{
	const Position pos = msg.getPosition();
	const uint16_t spriteId = msg.get<uint16_t>();
	const int16_t stackpos = static_cast<int16_t>(msg.get<char>());
	const uint8_t index = static_cast<uint8_t>(msg.get<char>());
	const bool isHotkey = (pos.x == 0xFFFF && !pos.y && !pos.z);

	const uint32_t pid = player->getID();
	addGameTaskTimed(DISPATCHER_TASK_EXPIRATION, &Game::playerUseItem, pid, pos, stackpos, index, spriteId, isHotkey);
}

void ProtocolGame::parseUseItemEx(NetworkMessage& msg)
{
	const Position fromPos = msg.getPosition();
	const uint16_t fromSpriteId = msg.get<uint16_t>();
	const int16_t fromStackpos = static_cast<int16_t>(msg.get<char>());
	const Position toPos = msg.getPosition();
	const uint16_t toSpriteId = msg.get<uint16_t>();
	const int16_t toStackpos = static_cast<int16_t>(msg.get<char>());
	const bool isHotkey = (fromPos.x == 0xFFFF && !fromPos.y && !fromPos.z);

	const uint32_t pid = player->getID();
	addGameTaskTimed(DISPATCHER_TASK_EXPIRATION, &Game::playerUseItemEx, pid, fromPos, fromStackpos, fromSpriteId, toPos, toStackpos,
		toSpriteId, isHotkey);
}

void ProtocolGame::parseBattleWindow(NetworkMessage& msg)
{
	const Position fromPos = msg.getPosition();
	const uint16_t spriteId = msg.get<uint16_t>();
	const int16_t fromStackpos = static_cast<int16_t>(msg.get<char>());
	const uint32_t creatureId = msg.get<uint32_t>();
	const bool isHotkey = (fromPos.x == 0xFFFF && !fromPos.y && !fromPos.z);

	const uint32_t pid = player->getID();
	addGameTaskTimed(DISPATCHER_TASK_EXPIRATION, &Game::playerUseBattleWindow, pid, fromPos, fromStackpos, creatureId, spriteId, isHotkey);
}

void ProtocolGame::parseCloseContainer(NetworkMessage& msg)
{
	const uint8_t cid = static_cast<uint8_t>(msg.get<char>());
	const uint32_t pid = player->getID();
	addGameTask(&Game::playerCloseContainer, pid, cid);
}

void ProtocolGame::parseUpArrowContainer(NetworkMessage& msg)
{
	const uint8_t cid = static_cast<uint8_t>(msg.get<char>());
	const uint32_t pid = player->getID();
	addGameTask(&Game::playerMoveUpContainer, pid, cid);
}

void ProtocolGame::parseUpdateTile(NetworkMessage& msg)
{
	const Position pos = msg.getPosition();
	const uint32_t pid = player->getID();
	addGameTask(&Game::playerUpdateTile, pid, pos);
}

void ProtocolGame::parseUpdateContainer(NetworkMessage& msg)
{
	const uint8_t cid = static_cast<uint8_t>(msg.get<char>());
	const uint32_t pid = player->getID();
	addGameTask(&Game::playerUpdateContainer, pid, cid);
}

void ProtocolGame::parseThrow(NetworkMessage& msg)
{
	const Position fromPos = msg.getPosition();
	const uint16_t spriteId = msg.get<uint16_t>();
	const int16_t fromStackpos = msg.get<char>();

	const Position toPos = msg.getPosition();
	const uint8_t count = msg.get<char>();

	if (toPos != fromPos)
	{
		const uint32_t pid = player->getID();
		addGameTaskTimed(DISPATCHER_TASK_EXPIRATION, &Game::playerMoveThing, pid, fromPos, spriteId, fromStackpos, toPos, count);
	}
}

void ProtocolGame::parseLookAt(NetworkMessage& msg)
{
	const Position pos = msg.getPosition();
	const uint16_t spriteId = msg.get<uint16_t>();
	const int16_t stackpos = msg.get<char>();

	if (m_spectator)
	{
		const Position lookPos = pos;
		const uint16_t lookSpriteId = spriteId;
		const int16_t lookStackpos = stackpos;
		ProtocolGame* spectatorClient = this;

		auto handleSpectatorLook = [spectatorClient, lookPos, lookSpriteId, lookStackpos]()
		{
			Spectators* spec = Spectators::findBySpectator(spectatorClient);
			if (!spec)
				return;

			spec->sendLook(spectatorClient, lookPos, lookSpriteId, lookStackpos);
		};
		g_dispatcher.addTask(createTask(std::move(handleSpectatorLook)));
		return;
	}

	const uint32_t pid = player->getID();
	addGameTaskTimed(DISPATCHER_TASK_EXPIRATION, &Game::playerLookAt, pid, pos, spriteId, stackpos);
}

void ProtocolGame::parseLookInBattleList(NetworkMessage& msg)
{
	const uint32_t pid = player->getID();
	const uint32_t creatureId = msg.get<uint32_t>();
	addGameTaskTimed(DISPATCHER_TASK_EXPIRATION, &Game::playerLookInBattleList, pid, creatureId);
}

void ProtocolGame::parseSay(NetworkMessage& msg)
{
	std::string receiver;
	uint16_t channelId = 0;

	const MessageClasses type = static_cast<MessageClasses>(msg.get<char>());

	switch (type)
	{
		case MSG_PRIVATE:
		case MSG_GAMEMASTER_PRIVATE:
		case MSG_RVR_ANSWER:
			receiver = msg.getString();
			break;

		case MSG_CHANNEL:
		case MSG_CHANNEL_HIGHLIGHT:
		case MSG_GAMEMASTER_CHANNEL:
		case MSG_GAMEMASTER_ANONYMOUS:
			channelId = msg.get<uint16_t>();
			break;

		default:
			break;
	}

	if (m_spectator)
	{
		const std::string specText = msg.getString();
		const uint16_t specChannelId = channelId;
		ProtocolGame* spectatorClient = this;

		auto handleSpectatorSay = [spectatorClient, specText, specChannelId]()
		{
			Spectators* spec = Spectators::findBySpectator(spectatorClient);
			if (!spec)
				return;

			spec->handle(spectatorClient, specText, specChannelId);
		};
		g_dispatcher.addTask(createTask(std::move(handleSpectatorSay)));
		return;
	}

	const std::string text = msg.getString();
	if (text.size() > 255)
	{
		std::ostringstream s;
		s << "Attempt to send message with size " << text.size() << " - client is limited to 255 characters.";
		Logger::getInstance()->eFile("bots/" + player->getName() + ".log", s.str(), true);
		return;
	}

	const uint32_t pid = player->getID();
	addGameTaskTimed(DISPATCHER_TASK_EXPIRATION, &Game::playerSay, pid, channelId, type, receiver, text, true);
}

void ProtocolGame::parseFightModes(NetworkMessage& msg)
{
	const uint8_t rawFightMode = msg.get<char>();
	const uint8_t rawChaseMode = msg.get<char>();
	const uint8_t rawSecureMode = msg.get<char>();

	const chaseMode_t chaseMode = (rawChaseMode == 1 ? CHASEMODE_FOLLOW : CHASEMODE_STANDSTILL);

	fightMode_t fightMode = FIGHTMODE_ATTACK;
	if (rawFightMode == 2)
		fightMode = FIGHTMODE_BALANCED;
	else if (rawFightMode == 3)
		fightMode = FIGHTMODE_DEFENSE;

	const secureMode_t secureMode = (rawSecureMode == 1 ? SECUREMODE_ON : SECUREMODE_OFF);

	const uint32_t pid = player->getID();
	addGameTaskTimed(DISPATCHER_TASK_EXPIRATION, &Game::playerSetFightModes, pid, fightMode, chaseMode, secureMode);
}

void ProtocolGame::parseAttack(NetworkMessage& msg)
{
	const uint32_t creatureId = msg.get<uint32_t>();

	Player* p = getPlayer();
	if (!p)
		return;

	addGameTask(&Game::playerSetAttackedCreature, p->getID(), creatureId);
}

void ProtocolGame::parseFollow(NetworkMessage& msg)
{
	const uint32_t pid = player->getID();
	const uint32_t creatureId = msg.get<uint32_t>();
	addGameTask(&Game::playerFollowCreature, pid, creatureId);
}

void ProtocolGame::parseTextWindow(NetworkMessage& msg)
{
	const uint32_t windowTextId = msg.get<uint32_t>();
	const std::string newText = msg.getString();
	addGameTask(&Game::playerWriteItem, player->getID(), windowTextId, newText);
}

void ProtocolGame::parseHouseWindow(NetworkMessage& msg)
{
	const char doorChar = msg.get<char>();
	const uint8_t doorId = static_cast<uint8_t>(doorChar);
	const uint32_t windowTextId = msg.get<uint32_t>();
	const std::string text = msg.getString();
	addGameTask(&Game::playerUpdateHouseWindow, player->getID(), doorId, windowTextId, text);
}

void ProtocolGame::parseLookInShop(NetworkMessage& msg)
{
	const uint8_t count = msg.get<char>();
	const uint16_t id = msg.get<uint16_t>();
	const uint32_t pid = player->getID();
	addGameTaskTimed(DISPATCHER_TASK_EXPIRATION, &Game::playerLookInShop, pid, id, count);
}

void ProtocolGame::parsePlayerPurchase(NetworkMessage& msg)
{
	const uint16_t id = msg.get<uint16_t>();
	const uint8_t count = msg.get<char>();
	const uint8_t amount = msg.get<char>();
	const bool ignoreCap = (msg.get<char>() != 0);
	const bool inBackpacks = (msg.get<char>() != 0);

	const uint32_t pid = player->getID();
	addGameTaskTimed(DISPATCHER_TASK_EXPIRATION, &Game::playerPurchaseItem, pid, id, count, amount, ignoreCap, inBackpacks);
}

void ProtocolGame::parsePlayerSale(NetworkMessage& msg)
{
	const uint16_t id = msg.get<uint16_t>();
	const uint8_t count = msg.get<char>();
	const uint8_t amount = msg.get<char>();

	const bool alwaysIgnore = g_config.getBool(ConfigManager::ALWAYS_IGNORE_EQUIPPED_SELLING);
	const bool ignoreEquipped = alwaysIgnore ? true : (msg.get<char>() != 0);

	const uint32_t pid = player->getID();
	addGameTaskTimed(DISPATCHER_TASK_EXPIRATION, &Game::playerSellItem, pid, id, count, amount, ignoreEquipped);
}

void ProtocolGame::parseCloseShop(NetworkMessage&)
{
	const uint32_t pid = player->getID();
	addGameTask(&Game::playerCloseShop, pid);
}

void ProtocolGame::parseRequestTrade(NetworkMessage& msg)
{
	const Position pos = msg.getPosition();
	const uint16_t spriteId = msg.get<uint16_t>();
	const int16_t stackpos = msg.get<char>();
	const uint32_t targetId = msg.get<uint32_t>();

	const uint32_t pid = player->getID();
	addGameTask(&Game::playerRequestTrade, pid, pos, stackpos, targetId, spriteId);
}

void ProtocolGame::parseAcceptTrade(NetworkMessage&)
{
	const uint32_t pid = player->getID();
	addGameTask(&Game::playerAcceptTrade, pid);
}

void ProtocolGame::parseLookInTrade(NetworkMessage& msg)
{
	const uint32_t pid = player->getID();
	addGameTaskTimed(DISPATCHER_TASK_EXPIRATION, &Game::playerLookInTrade, pid, (msg.get<char>() != 0), msg.get<char>());
}

void ProtocolGame::parseCloseTrade()
{
	const uint32_t pid = player->getID();
	addGameTask(&Game::playerCloseTrade, pid);
}

void ProtocolGame::parseAddVip(NetworkMessage& msg)
{
	const std::string name = msg.getString();
	if (name.size() > 30)
		return;

	const uint32_t pid = player->getID();
	addGameTask(&Game::playerRequestAddVip, pid, name);
}

void ProtocolGame::parseRemoveVip(NetworkMessage& msg)
{
	const uint32_t guid = msg.get<uint32_t>();
	const uint32_t pid = player->getID();
	addGameTask(&Game::playerRequestRemoveVip, pid, guid);
}

void ProtocolGame::parseRotateItem(NetworkMessage& msg)
{
	const Position pos = msg.getPosition();
	const uint16_t spriteId = msg.get<uint16_t>();
	const int16_t stackpos = static_cast<int16_t>(msg.get<char>());

	const uint32_t pid = player->getID();
	addGameTaskTimed(DISPATCHER_TASK_EXPIRATION, &Game::playerRotateItem, pid, pos, stackpos, spriteId);
}

void ProtocolGame::parseDebugAssert(NetworkMessage& msg)
{
	if (m_debugAssertSent)
		return;

	std::ostringstream s;
	s << "----- " << formatDate() << " - " << player->getName() << " (" << convertIPAddress(getIP()) << ") -----\n"
		<< msg.getString() << "\n"
		<< msg.getString() << "\n"
		<< msg.getString() << "\n"
		<< msg.getString() << "\n\n";

	m_debugAssertSent = true;
	Logger::getInstance()->iFile(LOGFILE_ASSERTIONS, s.str(), false);
}

void ProtocolGame::parseBugReport(NetworkMessage& msg)
{
	const std::string comment = msg.getString();
	const uint32_t pid = player->getID();
	addGameTask(&Game::playerReportBug, pid, comment);
}

void ProtocolGame::parseInviteToParty(NetworkMessage& msg)
{
	const uint32_t targetId = msg.get<uint32_t>();
	const uint32_t pid = player->getID();
	addGameTask(&Game::playerInviteToParty, pid, targetId);
}

void ProtocolGame::parseJoinParty(NetworkMessage& msg)
{
	const uint32_t targetId = msg.get<uint32_t>();
	const uint32_t pid = player->getID();
	addGameTask(&Game::playerJoinParty, pid, targetId);
}

void ProtocolGame::parseRevokePartyInvite(NetworkMessage& msg)
{
	const uint32_t targetId = msg.get<uint32_t>();
	const uint32_t pid = player->getID();
	addGameTask(&Game::playerRevokePartyInvitation, pid, targetId);
}

void ProtocolGame::parsePassPartyLeadership(NetworkMessage& msg)
{
	const uint32_t targetId = msg.get<uint32_t>();
	const uint32_t pid = player->getID();
	addGameTask(&Game::playerPassPartyLeadership, pid, targetId);
}

void ProtocolGame::parseLeaveParty(NetworkMessage&)
{
	const uint32_t pid = player->getID();
	addGameTask(&Game::playerLeaveParty, pid, false);
}

void ProtocolGame::parseSharePartyExperience(NetworkMessage& msg)
{
	const bool activate = (msg.get<char>() != static_cast<char>(0));
	const uint32_t pid = player->getID();
	addGameTask(&Game::playerSharePartyExperience, pid, activate);
}

void ProtocolGame::parseQuests(NetworkMessage&)
{
	const uint32_t pid = player->getID();
	addGameTask(&Game::playerQuests, pid);
}

void ProtocolGame::parseQuestInfo(NetworkMessage& msg)
{
	const uint16_t questId = msg.get<uint16_t>();
	const uint32_t pid = player->getID();
	addGameTask(&Game::playerQuestInfo, pid, questId);
}

void ProtocolGame::parseViolationReport(NetworkMessage& msg)
{
	const ReportType_t type = static_cast<ReportType_t>(msg.get<char>());
	const uint8_t reason = msg.get<char>();

	std::string name = msg.getString();
	std::string comment = msg.getString();
	std::string translation;

	if (type != REPORT_BOT)
		translation = msg.getString();

	uint32_t statementId = (type == REPORT_STATEMENT ? msg.get<uint32_t>() : 0);

	const uint32_t pid = player->getID();
	addGameTask(&Game::playerReportViolation, pid, type, reason, name, comment, translation, statementId);
}

void ProtocolGame::sendOpenPrivateChannel(const std::string& receiver)
{
	if (auto msg = getOutputBuffer())
	{
		TRACK_MESSAGE(msg);
		msg->addByte(0xAD);
		msg->addString(receiver);
	}
}

void ProtocolGame::sendCreatureOutfit(const Creature* creature, const Outfit_t& outfit)
{
	if (!canSee(creature))
		return;

	if (auto msg = getOutputBuffer())
	{
		TRACK_MESSAGE(msg);
		msg->addByte(0x8E);
		msg->add<uint32_t>(creature->getID());
		AddCreatureOutfit(msg, creature, outfit);
	}
}

void ProtocolGame::sendCreatureLight(const Creature* creature)
{
	if (!canSee(creature))
		return;

	if (auto msg = getOutputBuffer())
	{
		TRACK_MESSAGE(msg);
		AddCreatureLight(msg, creature);
	}
}

void ProtocolGame::sendWorldLight(const LightInfo& lightInfo)
{
	if (auto msg = getOutputBuffer())
	{
		TRACK_MESSAGE(msg);
		AddWorldLight(msg, lightInfo);
	}
}

void ProtocolGame::sendCreatureWalkthrough(const Creature* creature, bool walkthrough)
{
	if (!canSee(creature))
		return;

	if (auto msg = getOutputBuffer())
	{
		TRACK_MESSAGE(msg);
		msg->addByte(0x92);
		msg->add<uint32_t>(creature->getID());
		msg->addByte(walkthrough ? 0x00 : 0x01);
	}
}

void ProtocolGame::sendCreatureShield(const Creature* creature)
{
	if (!canSee(creature))
		return;

	if (auto msg = getOutputBuffer())
	{
		TRACK_MESSAGE(msg);
		msg->addByte(0x91);
		msg->add<uint32_t>(creature->getID());
		msg->addByte(player->getPartyShield(creature));
	}
}

void ProtocolGame::sendCreatureSkull(const Creature* creature)
{
	if (!canSee(creature))
		return;

	if (auto msg = getOutputBuffer())
	{
		TRACK_MESSAGE(msg);
		msg->addByte(0x90);
		msg->add<uint32_t>(creature->getID());
		msg->addByte(player->getSkullType(creature));
	}
}

void ProtocolGame::sendCreatureSquare(const Creature* creature, uint8_t color)
{
	if (!canSee(creature))
		return;

	if (auto msg = getOutputBuffer())
	{
		TRACK_MESSAGE(msg);
		msg->addByte(0x86);
		msg->add<uint32_t>(creature->getID());
		msg->addByte(color);
	}
}

void ProtocolGame::sendTutorial(uint8_t tutorialId)
{
	if (auto msg = getOutputBuffer())
	{
		TRACK_MESSAGE(msg);
		msg->addByte(0xDC);
		msg->addByte(tutorialId);
	}
}

void ProtocolGame::sendAddMarker(const Position& pos, MapMarks_t markType, const std::string& desc)
{
	if (auto msg = getOutputBuffer())
	{
		TRACK_MESSAGE(msg);
		msg->addByte(0xDD);
		msg->addPosition(pos);
		msg->addByte(markType);
		msg->addString(desc);
	}
}

void ProtocolGame::sendReLoginWindow()
{
	if (auto msg = getOutputBuffer())
	{
		TRACK_MESSAGE(msg);
		msg->addByte(0x28);
	}
}

void ProtocolGame::sendStats()
{
	if (auto msg = getOutputBuffer())
	{
		TRACK_MESSAGE(msg);
		AddPlayerStats(msg);
	}
}

void ProtocolGame::sendTextMessage(MessageClasses mClass, const std::string& message)
{
	AddTextMessage(mClass, message);
}

void ProtocolGame::sendClosePrivate(uint16_t channelId)
{
	if (auto msg = getOutputBuffer())
	{
		TRACK_MESSAGE(msg);

		msg->addByte(0xB3);
		msg->add<uint16_t>(channelId);
	}
}

void ProtocolGame::sendCreatePrivateChannel(uint16_t channelId, const std::string& channelName)
{
	if (auto msg = getOutputBuffer())
	{
		TRACK_MESSAGE(msg);
		msg->addByte(0xB2);
		msg->add<uint16_t>(channelId);
		msg->addString(channelName);
	}
}

void ProtocolGame::sendChannelsDialog(const ChannelsList& channels)
{
	if (auto msg = getOutputBuffer())
	{
		TRACK_MESSAGE(msg);
		msg->addByte(0xAB);

		msg->addByte(static_cast<uint8_t>(channels.size()));
		for (const auto& ch : channels)
		{
			msg->add<uint16_t>(ch.first);
			msg->addString(ch.second);
		}
	}
}

void ProtocolGame::sendChannel(uint16_t channelId, const std::string& channelName)
{
	if (auto msg = getOutputBuffer())
	{
		TRACK_MESSAGE(msg);
		msg->addByte(0xAC);
		msg->add<uint16_t>(channelId);
		msg->addString(channelName);
	}
}

void ProtocolGame::sendIcons(int32_t icons)
{
	if (auto msg = getOutputBuffer())
	{
		TRACK_MESSAGE(msg);
		msg->addByte(0xA2);
		msg->add<uint16_t>(static_cast<uint16_t>(icons));
	}
}

void ProtocolGame::sendContainer(uint32_t cid, const Container* container, bool hasParent)
{
	if (auto msg = getOutputBuffer())
	{
		TRACK_MESSAGE(msg);
		msg->addByte(0x6E);
		msg->addByte(static_cast<uint8_t>(cid));

		msg->addItem(container, player);
		msg->addString(container->getName());
		msg->addByte(container->capacity());
		msg->addByte(hasParent ? 0x01 : 0x00);

		const uint32_t itemCount = std::min<uint32_t>(container->size(), 255);
		msg->addByte(static_cast<uint8_t>(itemCount));

		auto it = container->getItems();
		for (uint32_t i = 0; it != container->getEnd() && i < 255; ++it, ++i)
			msg->addItem(*it, player);
	}
}

void ProtocolGame::sendShop(Npc*, const ShopInfoList& shop)
{
	if (auto msg = getOutputBuffer())
	{
		TRACK_MESSAGE(msg);

		const uint8_t count = static_cast<uint8_t>(std::min(shop.size(), static_cast<size_t>(255)));
		msg->addByte(0x7A);
		msg->addByte(count);

		uint16_t i = 0;
		for (auto it = shop.begin(); it != shop.end() && i < 255; ++it, ++i)
			AddShopItem(msg, *it);
	}
}

void ProtocolGame::sendCloseShop()
{
	if (auto msg = getOutputBuffer())
	{
		TRACK_MESSAGE(msg);
		msg->addByte(0x7C);
	}
}

void ProtocolGame::sendGoods(const ShopInfoList& shop)
{
	if (auto msg = getOutputBuffer())
	{
		TRACK_MESSAGE(msg);
		msg->addByte(0x7B);

		const uint64_t money = g_game.getMoney(player);
		msg->add<uint32_t>(money >= INT32_MAX ? (INT32_MAX - 1) : static_cast<uint32_t>(money));

		std::map<uint32_t, uint32_t> goodsMap;

		if (shop.size() >= 5)
		{
			for (const auto& sit : shop)
			{
				if (sit.sellPrice < 0)
					continue;

				int8_t subType = -1;
				if (sit.subType)
				{
					const ItemType& it = Item::items[sit.itemId];
					if (it.hasSubType() && !it.stackable)
						subType = sit.subType;
				}

				const uint32_t count = player->__getItemTypeCount(sit.itemId, subType);
				if (count > 0)
					goodsMap[sit.itemId] = count;
			}
		}
		else
		{
			std::map<uint32_t, uint32_t> tmpMap;
			player->__getAllItemTypeCount(tmpMap);

			for (const auto& sit : shop)
			{
				if (sit.sellPrice < 0)
					continue;

				int8_t subType = -1;
				const ItemType& it = Item::items[sit.itemId];

				if (sit.subType && it.hasSubType() && !it.stackable)
					subType = sit.subType;

				if (subType != -1)
				{
					uint32_t count = subType;

					if (!it.isFluidContainer() && !it.isSplash())
						count = player->__getItemTypeCount(sit.itemId, subType);

					goodsMap[sit.itemId] = count;
				}
				else
					goodsMap[sit.itemId] = tmpMap[sit.itemId];
			}
		}

		const uint8_t goodsCount = static_cast<uint8_t>(std::min(goodsMap.size(), static_cast<size_t>(255)));
		msg->addByte(goodsCount);

		uint32_t i = 0;
		for (auto it = goodsMap.begin(); it != goodsMap.end() && i < 255; ++it, ++i)
		{
			msg->addItemId(it->first, player);
			msg->addByte(static_cast<uint8_t>(std::min(it->second, static_cast<uint32_t>(255))));
		}
	}
}

void ProtocolGame::sendRuleViolationsChannel(uint16_t channelId)
{
	if (auto msg = getOutputBuffer())
	{
		TRACK_MESSAGE(msg);
		msg->addByte(0xAE);
		msg->add<uint16_t>(channelId);

		for (const auto& it : g_game.getRuleViolations())
		{
			RuleViolation& rvr = *it.second;
			if (rvr.isOpen && rvr.reporter)
				AddCreatureSpeak(msg, rvr.reporter, MSG_RVR_CHANNEL, rvr.text, channelId, nullptr, rvr.time);
		}
	}
}

void ProtocolGame::sendRemoveReport(const std::string& name)
{
	if (auto msg = getOutputBuffer())
	{
		TRACK_MESSAGE(msg);
		msg->addByte(0xAF);
		msg->addString(name);
	}
}

void ProtocolGame::sendRuleViolationCancel(const std::string& name)
{
	if (auto msg = getOutputBuffer())
	{
		TRACK_MESSAGE(msg);
		msg->addByte(0xB0);
		msg->addString(name);
	}
}

void ProtocolGame::sendLockRuleViolation()
{
	if (auto msg = getOutputBuffer())
	{
		TRACK_MESSAGE(msg);
		msg->addByte(0xB1);
	}
}

void ProtocolGame::sendTradeItemRequest(const Player* _player, const Item* item, bool ack)
{
	auto msg = getOutputBuffer();
	if (!msg)
		return;

	TRACK_MESSAGE(msg);
	msg->addByte(ack ? 0x7D : 0x7E);
	msg->addString(_player->getName());

	if (const Container* container = item->getContainer())
	{
		const uint32_t holdingCount = std::min<uint32_t>(255, container->getItemHoldingCount() + 1);
		msg->addByte(static_cast<uint8_t>(holdingCount));
		msg->addItem(item, player);

		uint16_t i = 0;
		for (auto it = container->begin(); it != container->end() && i < 255; ++it, ++i)
			msg->addItem(*it, player);
	}
	else
	{
		msg->addByte(1);
		msg->addItem(item, player);
	}
}

void ProtocolGame::sendCloseTrade()
{
	if (auto msg = getOutputBuffer())
	{
		TRACK_MESSAGE(msg);
		msg->addByte(0x7F);
	}
}

void ProtocolGame::sendCloseContainer(uint32_t cid)
{
	if (auto msg = getOutputBuffer())
	{
		TRACK_MESSAGE(msg);
		msg->addByte(0x6F);
		msg->addByte(static_cast<uint8_t>(cid));
	}
}

void ProtocolGame::sendCreatureTurn(const Creature* creature, int16_t stackpos)
{
	if (stackpos < 0 || stackpos >= 10 || !canSee(creature))
		return;

	if (auto msg = getOutputBuffer())
	{
		TRACK_MESSAGE(msg);
		msg->addByte(0x6B);
		msg->addPosition(creature->getPosition());
		msg->addByte(static_cast<uint8_t>(stackpos));
		msg->add<uint16_t>(0x63);
		msg->add<uint32_t>(creature->getID());
		msg->addByte(creature->getDirection());
	}
}

void ProtocolGame::sendCreatureSay(
	const Creature* creature, MessageClasses type, const std::string& text, Position* pos, uint32_t statementId)
{
	if (auto msg = getOutputBuffer())
	{
		TRACK_MESSAGE(msg);
		AddCreatureSpeak(msg, creature, type, text, 0, pos, statementId);
	}
}

void ProtocolGame::sendCreatureChannelSay(
	const Creature* creature, MessageClasses type, const std::string& text, uint16_t channelId, uint32_t statementId)
{
	if (auto msg = getOutputBuffer())
	{
		TRACK_MESSAGE(msg);
		AddCreatureSpeak(msg, creature, type, text, channelId, nullptr, statementId);
	}
}

void ProtocolGame::sendStatsMessage(MessageClasses type, const std::string& message, Position pos, MessageDetails* details)
{
	AddTextMessage(type, message, &pos, details);
}

void ProtocolGame::sendCancel(const std::string& message)
{
	AddTextMessage(MSG_STATUS_SMALL, message);
}

void ProtocolGame::sendCancelTarget()
{
	if (auto msg = getOutputBuffer())
	{
		TRACK_MESSAGE(msg);
		msg->addByte(0xA3);
		msg->add<uint32_t>(0);
	}
}

void ProtocolGame::sendChangeSpeed(const Creature* creature, uint32_t speed)
{
	if (!canSee(creature))
		return;

	if (auto msg = getOutputBuffer())
	{
		TRACK_MESSAGE(msg);
		msg->addByte(0x8F);
		msg->add<uint32_t>(creature->getID());
		msg->add<uint16_t>(clientCreatureSpeed(speed));
	}
}

void ProtocolGame::sendProgressbar(const Creature* creature, uint32_t duration, bool ltr)
{
	if (!canSee(creature))
		return;

	if (auto msg = getOutputBuffer())
	{
		TRACK_MESSAGE(msg);
		msg->addByte(0x3B);
		msg->add<uint32_t>(creature->getID());
		msg->add<uint16_t>(static_cast<uint16_t>(duration));
		msg->addByte(ltr);
	}
}

void ProtocolGame::sendCancelWalk()
{
	if (auto msg = getOutputBuffer())
	{
		TRACK_MESSAGE(msg);
		msg->addByte(0xB5);
		msg->addByte(player->getDirection());
	}
}

void ProtocolGame::sendSkills()
{
	if (auto msg = getOutputBuffer())
	{
		TRACK_MESSAGE(msg);
		AddPlayerSkills(msg);
	}
}

void ProtocolGame::sendPing()
{
	if (auto msg = getOutputBuffer())
	{
		TRACK_MESSAGE(msg);
		msg->addByte(0x1E);
	}
}

#ifdef __EXTENDED_DISTANCE_SHOOT__
void ProtocolGame::sendDistanceShoot(const Position& from, const Position& to, uint16_t type)
{
	if (type > SHOOT_EFFECT_LAST || (!canSee(from) && !canSee(to)))
		return;

	if (auto msg = getOutputBuffer())
	{
		TRACK_MESSAGE(msg);
		AddDistanceShoot(msg, from, to, type);
	}
}
#else
void ProtocolGame::sendDistanceShoot(const Position& from, const Position& to, uint8_t type)
{
	if (type > SHOOT_EFFECT_LAST || (!canSee(from) && !canSee(to)))
		return;

	if (auto msg = getOutputBuffer())
	{
		TRACK_MESSAGE(msg);
		AddDistanceShoot(msg, from, to, type);
	}
}
#endif

#ifdef __EXTENDED_MAGIC_EFFECTS__
void ProtocolGame::sendMagicEffect(const Position& pos, uint16_t type)
{
	if (type > MAGIC_EFFECT_LAST || !canSee(pos))
		return;

	if (auto msg = getOutputBuffer())
	{
		TRACK_MESSAGE(msg);
		AddMagicEffect(msg, pos, type);
	}
}
#else
void ProtocolGame::sendMagicEffect(const Position& pos, uint8_t type)
{
	if (type > MAGIC_EFFECT_LAST || !canSee(pos))
		return;

	if (auto msg = getOutputBuffer())
	{
		TRACK_MESSAGE(msg);
		AddMagicEffect(msg, pos, type);
	}
}
#endif

void ProtocolGame::sendAnimatedText(const Position& pos, uint8_t color, std::string text)
{
	if (!canSee(pos))
		return;

	if (auto msg = getOutputBuffer())
	{
		TRACK_MESSAGE(msg);
		AddAnimatedText(msg, pos, color, text);
	}
}

void ProtocolGame::sendCreatureHealth(const Creature* creature)
{
	if (!canSee(creature))
		return;

	if (auto msg = getOutputBuffer())
	{
		TRACK_MESSAGE(msg);
		AddCreatureHealth(msg, creature);
	}
}

void ProtocolGame::sendFYIBox(const std::string& message)
{
	if (message.empty() || message.length() > 1018)
		return;

	if (auto msg = getOutputBuffer())
	{
		TRACK_MESSAGE(msg);
		msg->addByte(0x15);
		msg->addString(message);
	}
}

void ProtocolGame::sendAddTileItem(const Tile*, const Position& pos, uint32_t stackpos, const Item* item)
{
	if (stackpos >= 10 || !canSee(pos))
		return;

	if (auto msg = getOutputBuffer())
	{
		TRACK_MESSAGE(msg);
		AddTileItem(msg, pos, stackpos, item);
	}
}

void ProtocolGame::sendUpdateTileItem(const Tile*, const Position& pos, uint32_t stackpos, const Item* item)
{
	if (stackpos >= 10 || !canSee(pos))
		return;

	if (auto msg = getOutputBuffer())
	{
		TRACK_MESSAGE(msg);
		UpdateTileItem(msg, pos, stackpos, item);
	}
}

void ProtocolGame::sendRemoveTileItem(const Tile*, const Position& pos, uint32_t stackpos)
{
	if (stackpos >= 10 || !canSee(pos))
		return;

	if (auto msg = getOutputBuffer())
	{
		TRACK_MESSAGE(msg);
		RemoveTileItem(msg, pos, stackpos);
	}
}

void ProtocolGame::sendUpdateTile(const Tile* tile, const Position& pos)
{
	if (!canSee(pos))
		return;

	if (auto msg = getOutputBuffer())
	{
		TRACK_MESSAGE(msg);
		msg->addByte(0x69);
		msg->addPosition(pos);
		if (tile)
		{
			GetTileDescription(tile, msg);
			msg->addByte(0x00);
			msg->addByte(0xFF);
		}
		else
		{
			msg->addByte(0x01);
			msg->addByte(0xFF);
		}
	}
}

void ProtocolGame::synchronizeDynamicChannels()
{
	ChatChannel* partyChannel = g_chat.getChannel(player, CHANNEL_PARTY);
	if (!partyChannel || !partyChannel->hasUser(player))
		sendClosePrivate(CHANNEL_PARTY);

	ChatChannel* guildChannel = g_chat.getChannel(player, CHANNEL_GUILD);
	if (!guildChannel || !guildChannel->hasUser(player))
		sendClosePrivate(CHANNEL_GUILD);
}

void ProtocolGame::sendAddCreature(const Creature* creature, const Position& pos, uint32_t stackpos)
{
	if (!canSee(creature))
		return;

	if (creature != player)
	{
		if (stackpos >= 10)
		{
			if (const Tile* tile = g_game.getTile(pos))
				sendUpdateTile(tile, pos);

			return;
		}

		if (auto msg = getOutputBuffer())
		{
			TRACK_MESSAGE(msg);
			AddTileCreature(msg, pos, stackpos, creature);
		}

		return;
	}

	if (auto msg = getOutputBuffer())
	{
		TRACK_MESSAGE(msg);

		msg->addByte(0x0A);
		msg->add<uint32_t>(player->getID());
		msg->add<uint16_t>(0x32);
		msg->addByte(player->hasFlag(PlayerFlag_CanReportBugs));

		if (Group* group = player->getGroup())
		{
			const int32_t reasons = group->getViolationReasons();
			if (reasons > 1)
			{
				msg->addByte(0x0B);
				for (int i = 0; i < 20; ++i)
				{
					msg->addByte((i < 4) ? group->getNameViolationFlags() : (i < reasons)
						? group->getStatementViolationFlags() : 0);
				}
			}
		}

		AddMapDescription(msg, pos);

		for (int32_t i = SLOT_FIRST; i < SLOT_LAST; ++i)
			AddInventoryItem(msg, static_cast<slots_t>(i), player->getInventoryItem(static_cast<slots_t>(i)));

		AddPlayerStats(msg);
		AddPlayerSkills(msg);

		LightInfo lightInfo;
		g_game.getWorldLightInfo(lightInfo);

		AddWorldLight(msg, lightInfo);
		AddCreatureLight(msg, creature);

		player->sendIcons();

		if (!m_spectator)
		{
			for (auto it = player->VIPList.begin(); it != player->VIPList.end(); ++it)
			{
				std::string vipName;
				if (IOLoginData::getInstance()->getNameByGuid(*it, vipName))
				{
					Player* tmp = g_game.getPlayerByName(vipName);
					sendVIP(*it, vipName, (tmp && player->canSeeCreature(tmp)));
				}
			}

			synchronizeDynamicChannels();
		}
	}
}

void ProtocolGame::sendRemoveCreature(const Creature*, const Position& pos, uint32_t stackpos)
{
	if (!canSee(pos))
		return;

	if (stackpos >= 10)
	{
		return;
	}

	if (auto msg = getOutputBuffer())
	{
		TRACK_MESSAGE(msg);
		RemoveTileItem(msg, pos, stackpos);
	}
}

void ProtocolGame::sendMoveCreature(const Creature* creature, const Tile*, const Position& newPos, uint32_t newStackpos, const Tile*,
	const Position& oldPos, uint32_t oldStackpos, bool teleport)
{
	const bool seeOld = canSee(oldPos);
	const bool seeNew = canSee(newPos);

	if (!seeOld && !seeNew)
		return;

	if (creature == player)
	{
		const Tile* newTile = g_game.getTile(newPos);
		const bool overflow = (newTile && newTile->getCreatures() && newTile->getCreatures()->size() >= 10);

		if (teleport || oldStackpos >= 10 || overflow)
		{
			if (auto msg = getOutputBuffer())
			{
				TRACK_MESSAGE(msg);
				if (oldStackpos < 10)
					RemoveTileItem(msg, oldPos, oldStackpos);

				AddMapDescription(msg, newPos);
			}
			return;
		}

		if (oldPos.z != 7 || newPos.z < 8)
		{
			if (auto msg = getOutputBuffer())
			{
				TRACK_MESSAGE(msg);
				msg->addByte(0x6D);
				msg->addPosition(oldPos);
				msg->addByte(oldStackpos);
				msg->addPosition(newPos);
			}
		}
		else if (oldStackpos < 10)
		{
			if (auto msg = getOutputBuffer())
			{
				TRACK_MESSAGE(msg);
				RemoveTileItem(msg, oldPos, oldStackpos);
			}
		}

		if (newPos.z > oldPos.z)
			MoveDownCreature(creature, newPos, oldPos, oldStackpos);
		else if (newPos.z < oldPos.z)
			MoveUpCreature(creature, newPos, oldPos, oldStackpos);

		if (oldPos.y != newPos.y)
		{
			if (auto msg = getOutputBuffer())
			{
				TRACK_MESSAGE(msg);
				const bool up = oldPos.y > newPos.y;
				msg->addByte(up ? 0x65 : 0x67);
				GetMapDescription(oldPos.x - 8, (up ? newPos.y - 6 : newPos.y + 7), newPos.z, 18, 1, msg);
			}
		}

		if (oldPos.x != newPos.x)
		{
			if (auto msg = getOutputBuffer())
			{
				TRACK_MESSAGE(msg);
				const bool right = oldPos.x < newPos.x;
				msg->addByte(right ? 0x66 : 0x68);
				GetMapDescription((right ? newPos.x + 9 : newPos.x - 8), newPos.y - 6, newPos.z, 1, 14, msg);
			}
		}
	}
	else if (seeOld && seeNew)
	{
		if (!player->canSeeCreature(creature))
			return;

		const Tile* newTile = g_game.getTile(newPos);
		const bool overflow = (newTile && newTile->getCreatures() && newTile->getCreatures()->size() >= 10);

		if (!teleport && (oldPos.z != 7 || newPos.z < 8) && oldStackpos < 10 && newStackpos < 10 && !overflow)
		{
			if (auto msg = getOutputBuffer())
			{
				TRACK_MESSAGE(msg);
				msg->addByte(0x6D);
				msg->addPosition(oldPos);
				msg->addByte(oldStackpos);
				msg->addPosition(newPos);
			}
		}
		else
		{
			if (oldStackpos < 10)
			{
				if (auto msg = getOutputBuffer())
				{
					TRACK_MESSAGE(msg);
					RemoveTileItem(msg, oldPos, oldStackpos);
				}
			}

			if (overflow || newStackpos >= 10)
			{
				if (newTile)
					sendUpdateTile(newTile, newPos);
			}
			else
			{
				if (auto msg = getOutputBuffer())
				{
					TRACK_MESSAGE(msg);
					AddTileCreature(msg, newPos, newStackpos, creature);
				}
			}
		}
	}
	else if (seeOld)
	{
		if (oldStackpos < 10 && player->canSeeCreature(creature))
		{
			if (auto msg = getOutputBuffer())
			{
				TRACK_MESSAGE(msg);
				RemoveTileItem(msg, oldPos, oldStackpos);
			}
		}
	}
	else if (seeNew && player->canSeeCreature(creature))
	{
		if (newStackpos < 10)
		{
			if (auto msg = getOutputBuffer())
			{
				TRACK_MESSAGE(msg);
				AddTileCreature(msg, newPos, newStackpos, creature);
			}
		}
		else
		{
			if (const Tile* newTile = g_game.getTile(newPos))
				sendUpdateTile(newTile, newPos);
		}
	}

	if (seeOld)
	{
		if (const Tile* oldTile = g_game.getTile(oldPos))
		{
			const CreatureVector* cv = oldTile->getCreatures();
			if (cv && cv->size() >= 9)
				sendUpdateTile(oldTile, oldPos);
		}
	}
}

void ProtocolGame::sendAddInventoryItem(slots_t slot, const Item* item)
{
	if (auto msg = getOutputBuffer())
	{
		TRACK_MESSAGE(msg);
		AddInventoryItem(msg, slot, item);
	}
}

void ProtocolGame::sendUpdateInventoryItem(slots_t slot, const Item* item)
{
	if (auto msg = getOutputBuffer())
	{
		TRACK_MESSAGE(msg);
		UpdateInventoryItem(msg, slot, item);
	}
}

void ProtocolGame::sendRemoveInventoryItem(slots_t slot)
{
	if (auto msg = getOutputBuffer())
	{
		TRACK_MESSAGE(msg);
		RemoveInventoryItem(msg, slot);
	}
}

void ProtocolGame::sendAddContainerItem(uint8_t cid, const Item* item)
{
	if (auto msg = getOutputBuffer())
	{
		TRACK_MESSAGE(msg);
		AddContainerItem(msg, cid, item);
	}
}

void ProtocolGame::sendUpdateContainerItem(uint8_t cid, uint8_t slot, const Item* item)
{
	if (auto msg = getOutputBuffer())
	{
		TRACK_MESSAGE(msg);
		UpdateContainerItem(msg, cid, slot, item);
	}
}

void ProtocolGame::sendRemoveContainerItem(uint8_t cid, uint8_t slot)
{
	if (auto msg = getOutputBuffer())
	{
		TRACK_MESSAGE(msg);
		RemoveContainerItem(msg, cid, slot);
	}
}

void ProtocolGame::sendTextWindow(uint32_t windowTextId, Item* item, uint16_t maxLen, bool canWrite)
{
	if (auto msg = getOutputBuffer())
	{
		TRACK_MESSAGE(msg);

		msg->addByte(0x96);
		msg->add<uint32_t>(windowTextId);
		msg->addItem(item, player);

		const std::string& text = item->getText();
		const uint16_t len = canWrite ? maxLen : static_cast<uint16_t>(text.size());
		msg->add<uint16_t>(len);
		msg->addString(text);

		const std::string& writer = item->getWriter();
		msg->addString(writer);

		const time_t writtenDate = item->getDate();
		msg->addString(writtenDate > 0 ? formatDate(writtenDate) : "");
	}
}

void ProtocolGame::sendHouseWindow(uint32_t windowTextId, House*, uint32_t, const std::string& text)
{
	if (text.size() > NetworkMessage::MAX_STRING_LENGTH)
	{
		std::clog << "[Error - ProtocolGame::sendHouseWindow] Access list exceeds the protocol string limit." << std::endl;
		return;
	}
	if (auto msg = getOutputBuffer())
	{
		TRACK_MESSAGE(msg);
		msg->addByte(0x97);
		msg->addByte(0x00);
		msg->add<uint32_t>(windowTextId);
		msg->addString(text);
	}
}

void ProtocolGame::sendOutfitWindow()
{
	if (auto msg = getOutputBuffer())
	{
		TRACK_MESSAGE(msg);

		msg->addByte(0xC8);
		AddCreatureOutfit(msg, player, player->getDefaultOutfit(), true);

		std::vector<Outfit> outfitList;
		outfitList.reserve(player->outfits.size());

		for (const auto& it : player->outfits)
			if (player->canWearOutfit(it.first, it.second.addons))
				outfitList.push_back(it.second);

		const size_t size = outfitList.size();
		if (size)
		{
			while (outfitList.size() > 25)
				outfitList.erase(outfitList.begin() + random_range(0, outfitList.size() - 1));

			msg->addByte(static_cast<uint8_t>(outfitList.size()));

			const bool wearAll = player->hasCustomFlag(PlayerCustomFlag_CanWearAllAddons);
			const bool premium = player->isPremium();
			const bool addonsPremium = g_config.getBool(ConfigManager::ADDONS_PREMIUM);

			for (const auto& o : outfitList)
			{
				msg->add<uint16_t>(o.lookType);
				msg->addString(o.name);
				msg->addByte(wearAll ? 0x03 : (!addonsPremium || premium ? o.addons : 0x00));
			}
		}
		else
		{
			const Outfit_t& def = player->getDefaultOutfit();
			msg->addByte(1);
			msg->add<uint16_t>(def.lookType);
			msg->addString("Your outfit");
			msg->addByte(def.lookAddons);
		}

		player->hasRequestedOutfit(true);
	}
}

void ProtocolGame::sendQuests()
{
	if (auto msg = getOutputBuffer())
	{
		TRACK_MESSAGE(msg);

		msg->addByte(0xF0);
		msg->add<uint16_t>(Quests::getInstance()->getQuestCount(player));

		for (auto it = Quests::getInstance()->getFirstQuest(); it != Quests::getInstance()->getLastQuest(); ++it)
		{
			Quest* q = *it;
			if (!q->isStarted(player))
				continue;

			msg->add<uint16_t>(q->getId());
			msg->addString(q->getName());
			msg->addByte(q->isCompleted(player));
		}
	}
}

void ProtocolGame::sendQuestInfo(Quest* quest)
{
	if (auto msg = getOutputBuffer())
	{
		TRACK_MESSAGE(msg);

		msg->addByte(0xF1);
		msg->add<uint16_t>(quest->getId());
		msg->addByte(quest->getMissionCount(player));

		for (auto it = quest->getFirstMission(); it != quest->getLastMission(); ++it)
		{
			Mission* m = *it;
			if (!m->isStarted(player))
				continue;

			msg->addString(m->getName(player));
			msg->addString(m->getDescription(player));
		}
	}
}

void ProtocolGame::sendVIPLogIn(uint32_t guid)
{
	if (auto msg = getOutputBuffer())
	{
		TRACK_MESSAGE(msg);
		msg->addByte(0xD3);
		msg->add<uint32_t>(guid);
	}
}

void ProtocolGame::sendVIPLogOut(uint32_t guid)
{
	if (auto msg = getOutputBuffer())
	{
		TRACK_MESSAGE(msg);
		msg->addByte(0xD4);
		msg->add<uint32_t>(guid);
	}
}

void ProtocolGame::sendVIP(uint32_t guid, const std::string& name, bool online)
{
	if (auto msg = getOutputBuffer())
	{
		TRACK_MESSAGE(msg);
		msg->addByte(0xD2);
		msg->add<uint32_t>(guid);
		msg->addString(name);
		msg->addByte(static_cast<uint8_t>(online));
	}
}

void ProtocolGame::reloadCreature(const Creature* creature)
{
	if (!canSee(creature))
		return;

	const Tile* tile = creature->getTile();
	if (!tile)
		return;

	const uint32_t stackpos = tile->getClientIndexOfThing(player, creature);
	if (stackpos >= 10)
		return;

	if (auto msg = getOutputBuffer())
	{
		TRACK_MESSAGE(msg);

		const uint32_t cid = creature->getID();
		const Position& pos = creature->getPosition();

		if (knownCreatureSet.count(cid))
		{
			RemoveTileItem(msg, pos, stackpos);
			msg->addByte(0x6A);
			msg->addPosition(pos);
			msg->addByte(static_cast<uint8_t>(stackpos));
			AddCreature(msg, creature, false, cid);
		}
		else
		{
			AddTileCreature(msg, pos, stackpos, creature);
		}
	}
}

void ProtocolGame::AddMapDescription(OutputMessage_ptr msg, const Position& pos)
{
	msg->addByte(0x64);
	msg->addPosition(player->getPosition());
	GetMapDescription(pos.x - 8, pos.y - 6, pos.z, 18, 14, msg);
}

void ProtocolGame::AddTextMessage(MessageClasses mClass, const std::string& message, Position* pos, MessageDetails* details)
{
	if (mClass >= MSG_STATUS_CONSOLE_RED)
	{
		if (mClass <= MSG_STATUS_CONSOLE_BLUE)
		{
			if (auto msg = getOutputBuffer())
			{
				msg->addByte(0xB4);
				msg->addByte(mClass);
				msg->addString(message);
			}
		}

		if (details && pos)
		{
			if (auto msg = getOutputBuffer())
			{
				std::stringstream sss;

				if (g_config.getBool(ConfigManager::USEDAMAGE_IN_K))
				{
					const uint32_t v = details->value;
					if (v > 1000000)
						sss << std::fixed << std::setprecision(2) << (v / 1000000.0) << "Mi";
					else if (v > 1000)
						sss << std::fixed << std::setprecision(1) << (v / 1000.0) << "K";
					else
						sss << v;
				}
				else
					sss << details->value;

				AddAnimatedText(msg, *pos, details->color, sss.str());

				if (details->sub)
					AddAnimatedText(msg, *pos, details->sub->color, std::to_string(details->sub->value));
			}
		}
	}
}

void ProtocolGame::AddAnimatedText(OutputMessage_ptr msg, const Position& pos, uint8_t color, const std::string& text)
{
	msg->addByte(0x84);
	msg->addPosition(pos);
	msg->addByte(color);
	msg->addString(text);
}

#ifdef __EXTENDED_MAGIC_EFFECTS__
void ProtocolGame::AddMagicEffect(OutputMessage_ptr msg, const Position& pos, uint16_t type)
{
	msg->addByte(0x83);
	msg->addPosition(pos);
	msg->add<uint16_t>(type + 1);
}
#else
void ProtocolGame::AddMagicEffect(OutputMessage_ptr msg, const Position& pos, uint8_t type)
{
	msg->addByte(0x83);
	msg->addPosition(pos);
	msg->addByte(type + 1);
}
#endif

#ifdef __EXTENDED_DISTANCE_SHOOT__
void ProtocolGame::AddDistanceShoot(OutputMessage_ptr msg, const Position& from, const Position& to, uint16_t type)
{
	msg->addByte(0x85);
	msg->addPosition(from);
	msg->addPosition(to);
	msg->add<uint16_t>(type + 1);
}
#else
void ProtocolGame::AddDistanceShoot(OutputMessage_ptr msg, const Position& from, const Position& to, uint8_t type)
{
	msg->addByte(0x85);
	msg->addPosition(from);
	msg->addPosition(to);
	msg->addByte(type + 1);
}
#endif

void ProtocolGame::AddCreature(OutputMessage_ptr msg, const Creature* creature, bool known, uint32_t remove)
{
	if (!known)
	{
		msg->add<uint16_t>(0x61);
		msg->add<uint32_t>(remove);
		msg->add<uint32_t>(creature->getID());
		msg->addString(creature->getHideName() ? "" : creature->getName());
	}
	else
	{
		msg->add<uint16_t>(0x62);
		msg->add<uint32_t>(creature->getID());
	}

	uint8_t hp = 0;
	if (!creature->getHideHealth())
	{
		const uint32_t maxhp = std::max(creature->getMaxHealth(), 1);
		hp = static_cast<uint8_t>(std::ceil(creature->getHealth() * 100.0 / maxhp));
	}

	msg->addByte(hp);

	msg->addByte(static_cast<uint8_t>(creature->getDirection()));
	AddCreatureOutfit(msg, creature, creature->getCurrentOutfit());

	LightInfo lightInfo;
	creature->getCreatureLight(lightInfo);

	msg->addByte(lightInfo.level);
	msg->addByte(lightInfo.color);

	msg->add<uint16_t>(clientCreatureSpeed(creature->getStepSpeed()));

	msg->addByte(player->getSkullType(creature));
	msg->addByte(player->getPartyShield(creature));

	if (!known)
		msg->addByte(player->getGuildEmblem(creature));

	msg->addByte(player->canWalkthroughEx(creature) ? 0x00 : 0x01);
}

void ProtocolGame::AddPlayerStatsNew(OutputMessage_ptr msg)
{
	msg->addByte(0xA0);

	const int32_t maxHp = player->getPlayerInfo(PLAYERINFO_MAXHEALTH);
	if (maxHp > 0)
	{
		const int64_t percent = static_cast<int64_t>(player->getHealth()) * 100 / maxHp;
		msg->add<uint16_t>(static_cast<uint16_t>(std::max<int64_t>(0, std::min<int64_t>(100, percent))));
		msg->add<uint16_t>(100);
	}
	else
	{
		msg->add<uint16_t>(0);
		msg->add<uint16_t>(0);
	}

	msg->add<uint32_t>(clientCapacity(player->getFreeCapacity(), std::numeric_limits<uint32_t>::max()));

	const uint64_t exp = player->getExperience();
	msg->add<uint32_t>(exp > 0x7FFFFFFF ? 0x7FFFFFFF : static_cast<uint32_t>(exp));

	msg->add<uint16_t>(player->getPlayerInfo(PLAYERINFO_LEVEL));
	msg->addByte(player->getPlayerInfo(PLAYERINFO_LEVELPERCENT));

	const int32_t maxMana = player->getPlayerInfo(PLAYERINFO_MAXMANA);
	if (maxMana > 0)
	{
		const int64_t percent = static_cast<int64_t>(player->getPlayerInfo(PLAYERINFO_MANA)) * 100 / maxMana;
		msg->add<uint16_t>(static_cast<uint16_t>(std::max<int64_t>(0, std::min<int64_t>(100, percent))));
		msg->add<uint16_t>(100);
	}
	else
	{
		msg->add<uint16_t>(0);
		msg->add<uint16_t>(0);
	}

	msg->addByte(player->getPlayerInfo(PLAYERINFO_MAGICLEVEL));
	msg->addByte(player->getPlayerInfo(PLAYERINFO_MAGICLEVELPERCENT));
	msg->addByte(player->getPlayerInfo(PLAYERINFO_SOUL));
	msg->add<uint16_t>(player->getStaminaMinutes());
}

void ProtocolGame::AddPlayerStats(OutputMessage_ptr msg)
{
	std::string sto = "-1";
	player->getStorage(STORAGE_HEALTH_DISPLAY, sto);

	if (g_config.getBool(ConfigManager::LIFE_IN_PERCENTUAL) || std::stoi(sto) == 1)
	{
		AddPlayerStatsNew(msg);
		return;
	}

	msg->addByte(0xA0);
	msg->add<uint16_t>(player->getHealth());
	msg->add<uint16_t>(player->getPlayerInfo(PLAYERINFO_MAXHEALTH));

	msg->add<uint32_t>(clientCapacity(player->getFreeCapacity(), INT32_MAX));

	const uint64_t exp = player->getExperience();
	msg->add<uint32_t>(exp > 0x7FFFFFFF ? 0x7FFFFFFF : static_cast<uint32_t>(exp));

	msg->add<uint16_t>(player->getPlayerInfo(PLAYERINFO_LEVEL));
	msg->addByte(player->getPlayerInfo(PLAYERINFO_LEVELPERCENT));
	msg->add<uint16_t>(player->getPlayerInfo(PLAYERINFO_MANA));
	msg->add<uint16_t>(player->getPlayerInfo(PLAYERINFO_MAXMANA));
	msg->addByte(player->getPlayerInfo(PLAYERINFO_MAGICLEVEL));
	msg->addByte(player->getPlayerInfo(PLAYERINFO_MAGICLEVELPERCENT));
	msg->addByte(player->getPlayerInfo(PLAYERINFO_SOUL));
	msg->add<uint16_t>(player->getStaminaMinutes());
}

void ProtocolGame::AddPlayerSkills(OutputMessage_ptr msg)
{
	msg->addByte(0xA1);
	for (uint8_t i = 0; i <= SKILL_LAST; ++i)
	{
		const skills_t skill = static_cast<skills_t>(i);
		msg->addByte(player->getSkill(skill, SKILL_LEVEL));
		msg->addByte(player->getSkill(skill, SKILL_PERCENT));
	}
}

void ProtocolGame::AddCreatureSpeak(OutputMessage_ptr msg, const Creature* creature, MessageClasses type, const std::string& text,
	const uint16_t& channelId, Position* pos, const uint32_t& statementId)
{
	if (type > MSG_SPEAK_MONSTER_LAST)
		type = MSG_SPEAK_SAY;

	msg->addByte(0xAA);

	if (creature)
	{
		msg->add<uint32_t>(statementId);

		const MessageClasses speakType = creature->getSpeakType();
		if (speakType != MSG_NONE)
			type = speakType;

		switch (type)
		{
			case MSG_GAMEMASTER_ANONYMOUS:
				msg->addString("");
				break;
			case MSG_RVR_ANSWER:
				msg->addString("Gamemaster");
				break;
			default:
				msg->addString(creature->getHideName() ? "" : creature->getName());
				break;
		}

		const Player* speaker = creature->getPlayer();
		if (speaker && !speaker->isAccountManager() && !speaker->hasCustomFlag(PlayerCustomFlag_HideLevel))
			msg->add<uint16_t>(speaker->getPlayerInfo(PLAYERINFO_LEVEL));
		else
			msg->add<uint16_t>(0);
	}
	else
	{
		msg->add<uint32_t>(0);
		msg->addString("");
		msg->add<uint16_t>(0);
	}

	msg->addByte(type);

	switch (type)
	{
		case MSG_SPEAK_SAY:
		case MSG_SPEAK_WHISPER:
		case MSG_SPEAK_YELL:
		case MSG_SPEAK_MONSTER_SAY:
		case MSG_SPEAK_MONSTER_YELL:
		case MSG_NPC_FROM:
			msg->addPosition(pos ? *pos : creature ? creature->getPosition() : Position(0, 0, 7));
			break;

		case MSG_CHANNEL:
		case MSG_CHANNEL_HIGHLIGHT:
		case MSG_GAMEMASTER_CHANNEL:
		case MSG_GAMEMASTER_ANONYMOUS:
			msg->add<uint16_t>(channelId);
			break;

		case MSG_RVR_CHANNEL:
			msg->add<uint32_t>((OTSYS_TIME() / 1000) - statementId);
			break;

		default:
			break;
	}

	msg->addString(text);
}

void ProtocolGame::AddCreatureHealth(OutputMessage_ptr msg, const Creature* creature)
{
	msg->addByte(0x8C);
	msg->add<uint32_t>(creature->getID());

	if (!creature->getHideHealth())
	{
		const uint32_t maxHp = std::max(creature->getMaxHealth(), 1);
		const uint8_t hp = static_cast<uint8_t>(std::ceil(creature->getHealth() * 100.0 / maxHp));
		msg->addByte(hp);
	}
	else
		msg->addByte(0);
}

void ProtocolGame::AddCreatureOutfit(OutputMessage_ptr msg, const Creature* creature, const Outfit_t& outfit, bool outfitWindow)
{
	const Player* cp = creature->getPlayer();

	const bool sendNormal =
		outfitWindow || (!creature->isInvisible() && (!creature->isGhost() || !g_config.getBool(ConfigManager::GHOST_INVISIBLE_EFFECT))) ||
		(!creature->isInvisible() && cp && cp->isGhost() && cp->getGroupId() < 3);

	if (sendNormal)
	{
		msg->add<uint16_t>(outfit.lookType);

		if (outfit.lookType)
		{
			msg->addByte(outfit.lookHead);
			msg->addByte(outfit.lookBody);
			msg->addByte(outfit.lookLegs);
			msg->addByte(outfit.lookFeet);
			msg->addByte(outfit.lookAddons);
		}
		else if (outfit.lookTypeEx)
			msg->addItemId(outfit.lookTypeEx, player);
		else
			msg->add<uint16_t>(outfit.lookTypeEx);
	}
	else
	{
		msg->add<uint32_t>(0);
	}
}

void ProtocolGame::AddWorldLight(OutputMessage_ptr msg, const LightInfo& lightInfo)
{
	msg->addByte(0x82);
	msg->addByte(lightInfo.level);
	msg->addByte(lightInfo.color);
}

void ProtocolGame::AddCreatureLight(OutputMessage_ptr msg, const Creature* creature)
{
	msg->addByte(0x8D);
	msg->add<uint32_t>(creature->getID());

	LightInfo lightInfo;
	creature->getCreatureLight(lightInfo);

	msg->addByte(lightInfo.level);
	msg->addByte(lightInfo.color);
}

void ProtocolGame::AddTileItem(OutputMessage_ptr msg, const Position& pos, uint32_t stackpos, const Item* item)
{
	if (stackpos >= 10)
		return;

	msg->addByte(0x6A);
	msg->addPosition(pos);
	msg->addByte(stackpos);
	msg->addItem(item, player);
}

void ProtocolGame::AddTileCreature(OutputMessage_ptr msg, const Position& pos, uint32_t stackpos, const Creature* creature)
{
	if (stackpos >= 10)
		return;

	msg->addByte(0x6A);
	msg->addPosition(pos);
	msg->addByte(stackpos);

	bool known;
	uint32_t removedKnown;
	checkCreatureAsKnown(creature->getID(), known, removedKnown);

	AddCreature(msg, creature, known, removedKnown);
}

void ProtocolGame::UpdateTileItem(OutputMessage_ptr msg, const Position& pos, uint32_t stackpos, const Item* item)
{
	if (stackpos >= 10)
		return;

	msg->addByte(0x6B);
	msg->addPosition(pos);
	msg->addByte(stackpos);
	msg->addItem(item, player);
}

void ProtocolGame::RemoveTileItem(OutputMessage_ptr msg, const Position& pos, uint32_t stackpos)
{
	if (stackpos >= 10)
		return;

	msg->addByte(0x6C);
	msg->addPosition(pos);
	msg->addByte(static_cast<uint8_t>(stackpos));
}

void ProtocolGame::MoveUpCreature(const Creature* creature, const Position& newPos, const Position& oldPos, uint32_t)
{
	if (creature != player)
		return;

	auto msg = getOutputBuffer();
	if (!msg)
		return;

	TRACK_MESSAGE(msg);
	msg->addByte(0xBE);

	if (newPos.z == 7)
	{
		int32_t skip = -1;
		GetFloorDescription(msg, oldPos.x - 8, oldPos.y - 6, 5, 18, 14, 3, skip);
		GetFloorDescription(msg, oldPos.x - 8, oldPos.y - 6, 4, 18, 14, 4, skip);
		GetFloorDescription(msg, oldPos.x - 8, oldPos.y - 6, 3, 18, 14, 5, skip);
		GetFloorDescription(msg, oldPos.x - 8, oldPos.y - 6, 2, 18, 14, 6, skip);
		GetFloorDescription(msg, oldPos.x - 8, oldPos.y - 6, 1, 18, 14, 7, skip);
		GetFloorDescription(msg, oldPos.x - 8, oldPos.y - 6, 0, 18, 14, 8, skip);

		if (skip >= 0)
		{
			msg->addByte(skip);
			msg->addByte(0xFF);
		}
	}
	else if (newPos.z > 7)
	{
		int32_t skip = -1;
		GetFloorDescription(msg, oldPos.x - 8, oldPos.y - 6, oldPos.z - 3, 18, 14, 3, skip);

		if (skip >= 0)
		{
			msg->addByte(skip);
			msg->addByte(0xFF);
		}
	}

	msg->addByte(0x68);
	GetMapDescription(oldPos.x - 8, oldPos.y + 1 - 6, newPos.z, 1, 14, msg);

	msg->addByte(0x65);
	GetMapDescription(oldPos.x - 8, oldPos.y - 6, newPos.z, 18, 1, msg);
}

void ProtocolGame::MoveDownCreature(const Creature* creature, const Position& newPos, const Position& oldPos, uint32_t)
{
	if (creature != player)
		return;

	auto msg = getOutputBuffer();
	if (!msg)
		return;

	msg->addByte(0xBF);

	if (newPos.z == 8)
	{
		int32_t skip = -1;
		GetFloorDescription(msg, oldPos.x - 8, oldPos.y - 6, newPos.z, 18, 14, -1, skip);
		GetFloorDescription(msg, oldPos.x - 8, oldPos.y - 6, newPos.z + 1, 18, 14, -2, skip);
		GetFloorDescription(msg, oldPos.x - 8, oldPos.y - 6, newPos.z + 2, 18, 14, -3, skip);

		if (skip >= 0)
		{
			msg->addByte(skip);
			msg->addByte(0xFF);
		}
	}
	else if (newPos.z > oldPos.z && newPos.z > 8 && newPos.z < 14)
	{
		int32_t skip = -1;
		GetFloorDescription(msg, oldPos.x - 8, oldPos.y - 6, newPos.z + 2, 18, 14, -3, skip);

		if (skip >= 0)
		{
			msg->addByte(skip);
			msg->addByte(0xFF);
		}
	}

	msg->addByte(0x66);
	GetMapDescription(oldPos.x + 9, oldPos.y - 1 - 6, newPos.z, 1, 14, msg);

	msg->addByte(0x67);
	GetMapDescription(oldPos.x - 8, oldPos.y + 7, newPos.z, 18, 1, msg);
}

void ProtocolGame::AddInventoryItem(OutputMessage_ptr msg, slots_t slot, const Item* item)
{
	if (item)
	{
		msg->addByte(0x78);
		msg->addByte(static_cast<uint8_t>(slot));
		msg->addItem(item, player);
	}
	else
	{
		RemoveInventoryItem(msg, slot);
	}
}

void ProtocolGame::RemoveInventoryItem(OutputMessage_ptr msg, slots_t slot)
{
	msg->addByte(0x79);
	msg->addByte(static_cast<uint8_t>(slot));
}

void ProtocolGame::UpdateInventoryItem(OutputMessage_ptr msg, slots_t slot, const Item* item)
{
	AddInventoryItem(msg, slot, item);
}

void ProtocolGame::AddContainerItem(OutputMessage_ptr msg, uint8_t cid, const Item* item)
{
	msg->addByte(0x70);
	msg->addByte(cid);
	msg->addItem(item, player);
}

void ProtocolGame::UpdateContainerItem(OutputMessage_ptr msg, uint8_t cid, uint8_t slot, const Item* item)
{
	msg->addByte(0x71);
	msg->addByte(cid);
	msg->addByte(slot);
	msg->addItem(item, player);
}

void ProtocolGame::RemoveContainerItem(OutputMessage_ptr msg, uint8_t cid, uint8_t slot)
{
	msg->addByte(0x72);
	msg->addByte(cid);
	msg->addByte(slot);
}

void ProtocolGame::sendChannelMessage(std::string author, std::string text, MessageClasses type, uint16_t channel)
{
	if (auto msg = getOutputBuffer())
	{
		TRACK_MESSAGE(msg);
		msg->addByte(0xAA);
		msg->add<uint32_t>(0);
		msg->addString(author);
		msg->add<uint16_t>(0);
		msg->addByte(type);
		msg->add<uint16_t>(channel);
		msg->addString(text);
	}
}

void ProtocolGame::AddShopItem(OutputMessage_ptr msg, const ShopInfo& item)
{
	const ItemType& it = Item::items[item.itemId];

	msg->add<uint16_t>(it.clientId);

	if (it.isSplash() || it.isFluidContainer())
		msg->addByte(serverFluidToClient(item.subType));
	else if (it.stackable || it.charges)
		msg->addByte(item.subType);
	else
		msg->addByte(0);

	msg->addString(item.itemName);
	msg->add<uint32_t>(static_cast<uint32_t>(it.weight));
	msg->add<uint32_t>(item.buyPrice);
	msg->add<uint32_t>(item.sellPrice);
}

void ProtocolGame::parseExtendedOpcode(NetworkMessage& msg)
{
	const uint8_t opcode = msg.get<char>();
	const std::string buffer = msg.getString();

	addGameTask(&Game::parsePlayerExtendedOpcode, player->getID(), opcode, buffer);
}

void ProtocolGame::sendExtendedOpcode(uint8_t opcode, const std::string& buffer)
{
	if (player && !player->isUsingOtclient())
		return;

	if (auto msg = getOutputBuffer())
	{
		msg->addByte(0x32);
		msg->addByte(opcode);
		msg->addString(buffer);
	}
}

void ProtocolGame::telescopeGo(std::string playername, uint16_t guid)
{
	castlistopen = false;

	if (!playername.empty() && !isValidName(playername, false))
	{
		sendTextMessage(MSG_STATUS_CONSOLE_RED, "You entered an invalid name.");
		return;
	}

	Player* foundPlayer = (!playername.empty() ? g_game.getPlayerByName(playername) : g_game.getPlayerByGUID(guid));

	if (!canWatch(foundPlayer))
	{
		sendTextMessage(MSG_STATUS_CONSOLE_RED, "Unable to connect to stream.");
		return;
	}

	if (!player || player->isRemoved())
		return;

	if (!spy && (player->getTile()->hasFlag(TILESTATE_NOLOGOUT) || player->getZone() != ZONE_PROTECTION))
		return;

	player->client->clear(true);
	twatchername = player->getName();

	player->unRef();
	sendMagicEffect(player->getPosition(), MAGIC_EFFECT_POFF);
	knownCreatureSet.clear();
	g_game.removeCreature(player);

	m_spectator = true;
	sendSpectatorAppear(foundPlayer);
}

void ProtocolGame::telescopeBack(bool lostConnection)
{
	Player* foundPlayer = g_game.getPlayerByName(twatchername);
	if (foundPlayer)
	{
		sendTextMessage(MSG_INFO_DESCR, "Your character is already logged in.");
		return;
	}

	Player* ownerPlayer = player;
	if (!ownerPlayer)
	{
		std::cout << "[Telescope System Error] ownerPlayer doesn't exist." << std::endl;
		return;
	}

	player = new Player(twatchername, getThis());
	twatchername.clear();

	player->addRef();
	player->setID();

	ownerPlayer->unRef();

	if (!lostConnection)
	{
		ProtocolGame_ptr ownerClient = ownerPlayer->getClient();
		ownerPlayer->client->removeSpectator(this, spy);
	}

	if (!IOLoginData::getInstance()->loadPlayer(player, player->getName(), true) ||
		!IOLoginData::getInstance()->loadPlayer(player, player->getName()))
	{
		disconnect();
		return;
	}

	if (!player->isAccountManager() && !player->beginXLogSession())
	{
		disconnect();
		return;
	}

	knownCreatureSet.clear();

	if (!g_game.placeCreature(player, player->getLoginPosition()) && !g_game.placeCreature(player, player->getLoginPosition(), false, true))
	{
		disconnect();
		return;
	}

	sendMagicEffect(player->getLoginPosition(), MAGIC_EFFECT_TELEPORT);

	sendTextMessage(MSG_INFO_DESCR, !lostConnection ? "You are back again." : ownerPlayer->getName() + "'s stream ended.");

	m_spectator = false;
}

void ProtocolGame::sendCastList()
{
	if (!player)
		return;

	if (player->getAccess() > 3)
		spy = true;

	PlayerVector players;

	if (!spy)
	{
		for (auto it = Player::autoList.begin(); it != Player::autoList.end(); ++it)
		{
			if (!canWatch(it->second) || it->second == player)
				continue;

			players.emplace_back(it->second);
		}
	}
	else
	{
		for (auto it = Player::autoList.begin(); it != Player::autoList.end(); ++it)
		{
			if (it->second && !it->second->isRemoved() && it->second->hasClient() && player != it->second)
				players.emplace_back(it->second);
		}
	}

	if (players.empty())
	{
		sendTextMessage(MSG_INFO_DESCR, "No broadcasts are available to watch.");
		return;
	}

	if (auto msg = getOutputBuffer())
	{
		TRACK_MESSAGE(msg);
		msg->addByte(0xAB);
		msg->addByte(static_cast<uint8_t>(players.size()));

		for (auto it : players)
		{
			msg->add<uint16_t>(static_cast<uint16_t>(it->getGUID()));
			msg->addString(it->getName() + " (Spectators: " + std::to_string(it->client->list().size()) + ")");
		}

		castlistopen = true;
	}
}

bool ProtocolGame::canWatch(Player* foundPlayer) const
{
	if (!foundPlayer || foundPlayer->isRemoved() || !foundPlayer->hasClient() || (!spy && !foundPlayer->client->isBroadcasting()))
	{
		return false;
	}

	if (foundPlayer->client->banned(getIP()))
		return false;

	if (!foundPlayer->client->check(std::string()))
		return false;

	return true;
}
