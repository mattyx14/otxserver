/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Chat system: channels (public/private), user management, guild commands.
 */

#include "otpch.h"
#include "chat.h"

#include "player.h"
#include "party.h"
#include "iologindata.h"
#include "configmanager.h"
#include "game.h"
#include "utils.h"
#include "runtimepaths.h"

extern ConfigManager g_config;
extern Game g_game;
extern Chat g_chat;

uint16_t ChatChannel::staticFlags = CHANNELFLAG_ENABLED | CHANNELFLAG_ACTIVE;

PrivateChatChannel::PrivateChatChannel(uint16_t id, std::string name, uint16_t flags) : ChatChannel(id, name, flags), m_owner(0) {}

bool PrivateChatChannel::isInvited(const Player* player)
{
	if (!player)
		return false;

	if (player->getGUID() == m_owner)
		return true;

	return std::find(m_invites.begin(), m_invites.end(), player->getGUID()) != m_invites.end();
}

bool PrivateChatChannel::addInvited(Player* player)
{
	if (!player)
		return false;

	if (std::find(m_invites.begin(), m_invites.end(), player->getGUID()) != m_invites.end())
		return false;

	m_invites.push_back(player->getGUID());
	return true;
}

bool PrivateChatChannel::removeInvited(Player* player)
{
	if (!player)
		return false;

	auto it = std::find(m_invites.begin(), m_invites.end(), player->getGUID());
	if (it == m_invites.end())
		return false;

	m_invites.erase(it);
	return true;
}

void PrivateChatChannel::invitePlayer(Player* player, Player* invitePlayer)
{
	if (!player || !invitePlayer || player == invitePlayer || !addInvited(invitePlayer))
		return;

	std::ostringstream msg;
	msg << player->getName() << " invites you to " << (player->getSex(false) ? "his" : "her") << " private chat channel.";
	invitePlayer->sendTextMessage(MSG_INFO_DESCR, msg.str());

	msg.str("");
	msg << invitePlayer->getName() << " has been invited.";
	player->sendTextMessage(MSG_INFO_DESCR, msg.str());
}

void PrivateChatChannel::excludePlayer(Player* player, Player* excludePlayer)
{
	if (!player || !excludePlayer || player == excludePlayer || !removeInvited(excludePlayer))
		return;

	std::string msg = excludePlayer->getName() + " has been excluded.";
	player->sendTextMessage(MSG_INFO_DESCR, msg);

	excludePlayer->sendClosePrivate(getId());

	removeUser(excludePlayer, true);
}

void ChatChannel::closeChannel()
{
	for (auto it = m_users.begin(); it != m_users.end(); ++it)
		it->second->sendClosePrivate(m_id);
}

ChatChannel::ChatChannel(uint16_t id, const std::string& name, uint16_t flags, uint32_t access, uint32_t level, Condition* condition,
	int32_t conditionId, const std::string& conditionMessage, VocationMap* vocationMap)
	: m_id(id), m_flags(flags), m_conditionId(conditionId), m_access(access), m_level(level), m_name(name),
		m_conditionMessage(conditionMessage), m_condition(condition), m_vocationMap(vocationMap)
{
	if (hasFlag(CHANNELFLAG_LOGGED))
	{
		const std::string directory = getFilePath(FILE_TYPE_LOG, "chat");
		if (!RuntimePaths::ensureDirectoryTree(directory))
		{
			std::clog << "[Warning - ChatChannel::ChatChannel] Cannot create log directory: " << directory << std::endl;
			m_flags &= ~CHANNELFLAG_LOGGED;
			return;
		}

		const std::string path =
			getFilePath(FILE_TYPE_LOG, "chat/" + g_config.getString(ConfigManager::PREFIX_CHANNEL_LOGS) + m_name + ".log");
		m_file.reset(new std::ofstream(path.c_str(), std::ios::app | std::ios::out));

		if (!m_file->is_open())
		{
			std::clog << "[Warning - ChatChannel::ChatChannel] Cannot open log for channel " << m_name << ": " << path << std::endl;
			m_flags &= ~CHANNELFLAG_LOGGED;
		}
	}
}

bool ChatChannel::addUser(Player* player, bool openChannel)
{
	if (!player)
		return false;

	const bool alreadyJoined = m_users.find(player->getID()) != m_users.end();

	if (!alreadyJoined)
	{
		ChatChannel* channel = g_chat.getChannel(player, m_id);
		if (channel != this)
			return false;

		m_users[player->getID()] = player;
	}

	if (openChannel)
	{
		if (m_id == CHANNEL_RVR)
			player->sendRuleViolationsChannel(m_id);
		else
			player->sendChannel(m_id, getName());
	}

	if (alreadyJoined)
		return true;

	g_chat.relayJoin(player->getID(), m_id);

	CreatureEventList joinEvents = player->getCreatureEvents(CREATURE_EVENT_CHANNEL_JOIN);
	for (auto it = joinEvents.begin(); it != joinEvents.end(); ++it)
		(*it)->executeChannel(player, m_id, m_users);

	return true;
}

bool ChatChannel::removeUser(Player* player, bool exclude)
{
	if (!player)
		return false;

	auto it = m_users.find(player->getID());
	if (it == m_users.end())
		return true;

	m_users.erase(it);

	if (exclude)
		return true;

	g_chat.relayLeave(player->getID(), m_id);

	CreatureEventList leaveEvents = player->getCreatureEvents(CREATURE_EVENT_CHANNEL_LEAVE);
	for (auto ev = leaveEvents.begin(); ev != leaveEvents.end(); ++ev)
		(*ev)->executeChannel(player, m_id, m_users);

	return true;
}

bool ChatChannel::talk(Player* player, MessageClasses type, const std::string& text, uint32_t statementId, bool fakeChat)
{
	if (!player)
		return false;

	auto uit = m_users.find(player->getID());
	if (uit == m_users.end())
		return false;

	MessageClasses ntype = type;
	const uint16_t channelId = getId();
	if (channelId == 2 || channelId == 6 || channelId == 9)
	{
		if (player->getGroupId() >= 5)
			ntype = MSG_GAMEMASTER_CHANNEL;
		else if (player->getGroupId() >= 2)
			ntype = MSG_CHANNEL_HIGHLIGHT;
	}

	if (m_condition && !player->hasFlag(PlayerFlag_CannotBeMuted))
		if (Condition* condition = m_condition->clone())
			player->addCondition(condition);

	for (uit = m_users.begin(); uit != m_users.end(); ++uit)
	{
		if (fakeChat && uit->second->getIP() != player->getIP())
			continue;

		uit->second->sendCreatureChannelSay(player, ntype, text, m_id, statementId, fakeChat);
	}

	if (hasFlag(CHANNELFLAG_LOGGED) && m_file && m_file->is_open())
		*m_file << "[" << formatDate() << "] " << player->getName() << ": " << text << std::endl;

	return true;
}

bool ChatChannel::talk(std::string nick, MessageClasses type, const std::string& text, bool, uint32_t)
{
	for (auto it = m_users.begin(); it != m_users.end(); ++it)
		it->second->sendChannelMessage(nick, text, type, m_id);

	if (hasFlag(CHANNELFLAG_LOGGED) && m_file && m_file->is_open())
		*m_file << "[" << formatDate() << "] " << nick << ": " << text << std::endl;

	return true;
}

void Chat::addRelay(ChatRelay* relay)
{
	if (!relay)
		return;

	if (std::find(m_relays.begin(), m_relays.end(), relay) != m_relays.end())
		return;

	m_relays.push_back(relay);
}

void Chat::removeRelay(ChatRelay* relay)
{
	if (!relay)
		return;

	m_relays.erase(std::remove(m_relays.begin(), m_relays.end(), relay), m_relays.end());
}

void Chat::relayJoin(uint32_t playerId, uint16_t channelId)
{
	for (auto it = m_relays.begin(); it != m_relays.end(); ++it)
		(*it)->onUserJoin(playerId, channelId);
}

void Chat::relayLeave(uint32_t playerId, uint16_t channelId)
{
	for (auto it = m_relays.begin(); it != m_relays.end(); ++it)
		(*it)->onUserLeave(playerId, channelId);
}

void Chat::relayTalk(uint32_t playerId, uint16_t channelId, MessageClasses type, const std::string& text)
{
	for (auto it = m_relays.begin(); it != m_relays.end(); ++it)
		(*it)->onTalk(playerId, channelId, type, text);
}

Chat::~Chat()
{
	for (auto it = m_guildChannels.begin(); it != m_guildChannels.end(); ++it)
		delete it->second;

	m_guildChannels.clear();
	clear();
}

void Chat::clear()
{
	for (auto it = m_normalChannels.begin(); it != m_normalChannels.end(); ++it)
		delete it->second;

	m_normalChannels.clear();

	for (auto it = m_partyChannels.begin(); it != m_partyChannels.end(); ++it)
		delete it->second;

	m_partyChannels.clear();

	for (auto it = m_lootChannels.begin(); it != m_lootChannels.end(); ++it)
		delete it->second;

	m_lootChannels.clear();

	for (auto it = m_privateChannels.begin(); it != m_privateChannels.end(); ++it)
		delete it->second;

	m_privateChannels.clear();

	delete dummyPrivate;
	dummyPrivate = nullptr;
}

bool Chat::reload()
{
	std::vector<std::pair<uint32_t, uint16_t>> openChannels;
	const auto collectUsers = [&openChannels](const auto& channels)
	{
		for (const auto& entry : channels)
		{
			for (const auto& user : entry.second->getUsers())
				openChannels.emplace_back(user.first, entry.second->getId());
		}
	};

	collectUsers(m_normalChannels);
	collectUsers(m_partyChannels);
	collectUsers(m_lootChannels);
	collectUsers(m_privateChannels);
	clear();

	for (const auto& entry : openChannels)
	{
		if (Player* player = g_game.getPlayerByID(entry.first))
		{
			if (entry.second == CHANNEL_LOOT)
				player->setGetLoot(false);

			player->sendClosePrivate(entry.second);
		}
	}

	return loadFromXml();
}

bool Chat::loadFromXml()
{
	pugi::xml_document doc;
	const pugi::xml_parse_result result = doc.load_file(getFilePath(FILE_TYPE_XML, "channels.xml").c_str());
	if (!result)
	{
		std::clog << "[Warning - Chat::loadFromXml] Cannot load channels file." << std::endl;
		std::clog << result.description() << " (offset " << result.offset << ")" << std::endl;
		return false;
	}

	pugi::xml_node root = doc.child("channels");
	if (!root)
	{
		std::clog << "[Error - Chat::loadFromXml] Malformed channels file" << std::endl;
		return false;
	}

	for (pugi::xml_node p = root.child("channel"); p; p = p.next_sibling("channel"))
		parseChannelNode(p);

	return true;
}

bool Chat::parseChannelNode(pugi::xml_node p)
{
	int32_t intValue;
	if (std::strcmp(p.name(), "channel"))
		return false;

	if (!readXMLInteger(p, "id", intValue) || intValue <= CHANNEL_GUILD)
	{
		std::clog << "[Warning - Chat::loadFromXml] Invalid or not specified channel id." << std::endl;
		return false;
	}

	if (intValue > std::numeric_limits<uint16_t>::max())
	{
		std::clog << "[Warning - Chat::loadFromXml] Channel id is out of range: " << intValue << "." << std::endl;
		return false;
	}

	const uint16_t id = static_cast<uint16_t>(intValue);
	std::string strValue;
	const bool overrideChannel = readXMLString(p, "override", strValue) && booleanString(strValue);
	if ((m_normalChannels.find(id) != m_normalChannels.end() || (id == CHANNEL_PRIVATE && dummyPrivate)) && !overrideChannel)
	{
		std::clog << "[Warning - Chat::loadFromXml] Duplicated channel with id: " << id << "." << std::endl;
		return false;
	}

	if (m_privateChannels.find(id) != m_privateChannels.end())
	{
		std::clog << "[Warning - Chat::loadFromXml] Channel id is already used by a private channel: " << id << "." << std::endl;
		return false;
	}

	if (!readXMLString(p, "name", strValue))
	{
		std::clog << "[Warning - Chat::loadFromXml] Missing name for channel with id: " << id << "." << std::endl;
		return false;
	}

	std::string name = strValue;
	uint16_t flags = ChatChannel::staticFlags;
	if (readXMLString(p, "enabled", strValue) && !booleanString(strValue))
		flags &= ~CHANNELFLAG_ENABLED;

	if (readXMLString(p, "active", strValue) && !booleanString(strValue))
		flags &= ~CHANNELFLAG_ACTIVE;

	if ((readXMLString(p, "logged", strValue) || readXMLString(p, "log", strValue)) && booleanString(strValue))
		flags |= CHANNELFLAG_LOGGED;

	uint32_t access = 0;
	if (readXMLInteger(p, "access", intValue))
		access = static_cast<uint32_t>(intValue);

	uint32_t level = 1;
	if (readXMLInteger(p, "level", intValue))
		level = static_cast<uint32_t>(intValue);

	int32_t conditionId = -1;
	std::string conditionMessage = "You are muted.";
	std::unique_ptr<Condition> condition;
	if (readXMLInteger(p, "muted", intValue))
	{
		conditionId = 3;
		if (intValue > std::numeric_limits<int32_t>::max() / 1000)
		{
			std::clog << "[Warning - Chat::parseChannelNode] Invalid muted duration: " << intValue << "." << std::endl;
			return false;
		}

		const int32_t tmp = intValue > 0 ? intValue * 1000 : 0;
		if (readXMLInteger(p, "conditionId", intValue))
		{
			conditionId = intValue;

			if (conditionId < 3)
				std::clog << "[Warning - Chat::parseChannelNode] Using reserved muted condition sub id (" << conditionId << ")"
					<< std::endl;
		}

		if (readXMLString(p, "conditionMessage", strValue))
			conditionMessage = strValue;

		if (tmp)
		{
			condition.reset(Condition::createCondition(CONDITIONID_DEFAULT, CONDITION_MUTED, tmp, 0, false, conditionId));
			if (!condition)
			{
				std::clog << "[Warning - Chat::parseChannelNode] Cannot create mute condition for channel " << id << "." << std::endl;
				return false;
			}
		}
	}

	StringVec vocStringVec;
	VocationMap vocMap;
	std::string error;
	for (pugi::xml_node tmpNode = p.child("vocation"); tmpNode; tmpNode = tmpNode.next_sibling("vocation"))
	{
		if (!parseVocationNode(tmpNode, vocMap, vocStringVec, error))
			std::clog << "[Warning - Chat::loadFromXml] " << error << std::endl;
	}

	std::unique_ptr<VocationMap> vocationMap;
	if (!vocMap.empty())
		vocationMap.reset(new VocationMap(vocMap));

	switch (id)
	{
		case CHANNEL_PARTY:
			partyName = name;
			break;

		case CHANNEL_LOOT:
			lootName = name;
			break;

		case CHANNEL_PRIVATE:
		{
			ChatChannel* newChannel = new PrivateChatChannel(CHANNEL_PRIVATE, name, flags);
			delete dummyPrivate;
			dummyPrivate = newChannel;
			break;
		}

		default:
		{
			std::unique_ptr<ChatChannel> newChannel(
				new ChatChannel(id, name, flags, access, level, condition.get(), conditionId, conditionMessage, vocationMap.get()));
			condition.release();
			vocationMap.release();
			auto existing = m_normalChannels.find(id);
			if (existing != m_normalChannels.end())
			{
				existing->second->closeChannel();
				delete existing->second;
				existing->second = newChannel.release();
			}
			else
			{
				m_normalChannels.emplace(id, newChannel.get());
				newChannel.release();
			}
			break;
		}
	}

	return true;
}

ChatChannel* Chat::createChannel(Player* player, uint16_t channelId)
{
	if (!player || player->isRemoved() || getChannel(player, channelId))
		return nullptr;

	switch (channelId)
	{
		case CHANNEL_GUILD:
		{
			ChatChannel* newChannel = new ChatChannel(channelId, player->getGuildName(), ChatChannel::staticFlags);
			if (newChannel)
				m_guildChannels[player->getGuildId()] = newChannel;

			return newChannel;
		}

		case CHANNEL_PARTY:
		{
			if (player->getParty())
			{
				ChatChannel* newChannel = new ChatChannel(channelId, partyName, ChatChannel::staticFlags);
				if (newChannel)
					m_partyChannels[player->getParty()] = newChannel;

				return newChannel;
			}
			break;
		}

		case CHANNEL_LOOT:
		{
			ChatChannel* newChannel = new ChatChannel(channelId, lootName, ChatChannel::staticFlags);
			if (newChannel)
				m_lootChannels[player->getGUID()] = newChannel;

			return newChannel;
		}

		case CHANNEL_PRIVATE:
		{
			if (getPrivateChannel(player))
				return nullptr;

			for (uint16_t i = 100; i < 10000; ++i)
			{
				if (m_privateChannels.find(i) != m_privateChannels.end() || m_normalChannels.find(i) != m_normalChannels.end())
					continue;

				uint16_t flags = dummyPrivate ? dummyPrivate->getFlags() : 0;
				PrivateChatChannel* newChannel = new PrivateChatChannel(i, player->getName() + "'s Channel", flags);
				if (newChannel)
				{
					newChannel->setOwner(player->getGUID());
					m_privateChannels[i] = newChannel;
				}

				return newChannel;
			}
			break;
		}

		default:
			break;
	}

	return nullptr;
}

bool Chat::deleteChannel(Player* player, uint16_t channelId)
{
	if (!player)
		return false;

	switch (channelId)
	{
		case CHANNEL_GUILD:
		{
			auto it = m_guildChannels.find(player->getGuildId());
			if (it == m_guildChannels.end())
				return false;

			it->second->closeChannel();
			delete it->second;
			m_guildChannels.erase(it);
			return true;
		}

		case CHANNEL_PARTY:
		{
			auto it = m_partyChannels.find(player->getParty());
			if (it == m_partyChannels.end())
				return false;

			it->second->closeChannel();
			delete it->second;
			m_partyChannels.erase(it);
			return true;
		}

		case CHANNEL_LOOT:
		{
			auto it = m_lootChannels.find(player->getGUID());
			if (it == m_lootChannels.end())
				return false;

			it->second->closeChannel();
			player->setGetLoot(false);
			delete it->second;
			m_lootChannels.erase(it);
			return true;
		}

		default:
		{
			auto it = m_privateChannels.find(channelId);
			if (it == m_privateChannels.end())
				return false;

			it->second->closeChannel();
			delete it->second;
			m_privateChannels.erase(it);
			return true;
		}
	}

	return false;
}

void Chat::deletePartyChannel(Party* party)
{
	auto it = m_partyChannels.find(party);
	if (it == m_partyChannels.end())
		return;

	it->second->closeChannel();
	delete it->second;
	m_partyChannels.erase(it);
}

ChatChannel* Chat::addUserToChannel(Player* player, uint16_t channelId)
{
	ChatChannel* channel = getChannel(player, channelId);
	if (!channel && player && !player->isRemoved())
	{
		if ((channelId == CHANNEL_PARTY && player->getParty()) ||
			(channelId == CHANNEL_GUILD && player->getGuildId() && !player->getGuildName().empty()) ||
			(channelId == CHANNEL_LOOT && player->getGUID()))
		{
			channel = createChannel(player, channelId);
		}
	}

	if (channel && channel->addUser(player, true))
		return channel;

	return nullptr;
}

void Chat::reOpenChannels(Player* player)
{
	if (!player || player->isRemoved())
		return;

	for (auto it = m_normalChannels.begin(); it != m_normalChannels.end(); ++it)
	{
		if (!it->second->hasUser(player))
			continue;

		if (it->second->getId() == CHANNEL_RVR)
			player->sendRuleViolationsChannel(it->second->getId());
		else
			player->sendChannel(it->second->getId(), it->second->getName());
	}

	for (auto it = m_partyChannels.begin(); it != m_partyChannels.end(); ++it)
		if (it->second->hasUser(player))
			player->sendChannel(it->second->getId(), it->second->getName());

	for (auto it = m_lootChannels.begin(); it != m_lootChannels.end(); ++it)
		if (it->second->hasUser(player))
			player->sendChannel(it->second->getId(), it->second->getName());

	for (auto it = m_guildChannels.begin(); it != m_guildChannels.end(); ++it)
		if (it->second->hasUser(player))
			player->sendChannel(it->second->getId(), it->second->getName());

	for (auto it = m_privateChannels.begin(); it != m_privateChannels.end(); ++it)
		if (it->second->hasUser(player))
			player->sendChannel(it->second->getId(), it->second->getName());
}

bool Chat::removeUserFromChannel(Player* player, uint16_t channelId)
{
	if (!player || player->isRemoved())
		return false;

	auto normal = m_normalChannels.find(channelId);
	ChatChannel* channel = normal != m_normalChannels.end() ? normal->second : getChannel(player, channelId);
	if (!channel || !channel->removeUser(player))
		return false;

	if (channel->getOwner() == player->getGUID())
		deleteChannel(player, channelId);

	return true;
}

void Chat::removeUserFromChannels(Player* player)
{
	if (!player || player->isRemoved())
		return;

	for (auto it = m_normalChannels.begin(); it != m_normalChannels.end(); ++it)
		it->second->removeUser(player);

	for (auto it = m_partyChannels.begin(); it != m_partyChannels.end(); ++it)
		it->second->removeUser(player);

	for (auto it = m_guildChannels.begin(); it != m_guildChannels.end(); ++it)
		it->second->removeUser(player);

	for (auto it = m_lootChannels.begin(); it != m_lootChannels.end(); ++it)
		it->second->removeUser(player);

	deleteChannel(player, CHANNEL_LOOT);

	const uint32_t playerGUID = player->getGUID();
	std::vector<uint16_t> channelsToDelete;

	for (auto it = m_privateChannels.begin(); it != m_privateChannels.end(); ++it)
	{
		PrivateChatChannel* channel = it->second;
		if (!channel)
			continue;

		channel->removeUser(player);

		if (channel->getOwner() == playerGUID)
			channelsToDelete.push_back(channel->getId());
	}

	for (uint16_t channelId : channelsToDelete)
		deleteChannel(player, channelId);
}

bool Chat::talk(Player* player, MessageClasses type, const std::string& text, uint16_t channelId, uint32_t statementId, bool anonymous,
	bool fakeChat)
{
	if (text.empty())
		return false;

	ChatChannel* channel = getChannel(player, channelId);
	if (!channel || !channel->hasUser(player))
		return false;

	if (!player->hasFlag(PlayerFlag_CannotBeMuted))
	{
		if (!channel->hasFlag(CHANNELFLAG_ACTIVE))
		{
			player->sendTextMessage(MSG_STATUS_SMALL, "You may not speak into this channel.");
			return true;
		}

		if (player->getLevel() < channel->getLevel())
		{
			std::ostringstream ss;
			ss << "You may not speak into this channel as long as you are on level " << channel->getLevel() << ".";
			player->sendCancel(ss.str());
			return true;
		}

		if (channel->getConditionId() >= 0 && player->hasCondition(CONDITION_MUTED, channel->getConditionId()))
		{
			player->sendCancel(channel->getConditionMessage());
			return true;
		}
	}

	if (channelId == CHANNEL_LOOT)
	{
		player->sendCancel("You may not speak in this channel.");
		return true;
	}

	if (isPublicChannel(channelId))
	{
		relayTalk(player->getID(), channelId, type, text);
	}

	if (channelId != CHANNEL_GUILD || !g_config.getBool(ConfigManager::INGAME_GUILD_MANAGEMENT) || (text[0] != '!' && text[0] != '/'))
	{
		if (channelId == CHANNEL_GUILD)
		{
			switch (player->getGuildLevel())
			{
				case GUILDLEVEL_VICE:
					return channel->talk(player, MSG_CHANNEL_HIGHLIGHT, text, statementId, fakeChat);

				case GUILDLEVEL_LEADER:
					return channel->talk(player, MSG_GAMEMASTER_CHANNEL, text, statementId, fakeChat);

				default:
					break;
			}
		}

		if (channelId == CHANNEL_PARTY && !anonymous)
		{
			Party* party = player->getParty();
			if (party && party->getLeader() == player)
				return channel->talk(player, MSG_GAMEMASTER_CHANNEL, text, statementId, fakeChat);
		}

		if (anonymous)
			return channel->talk("", type, text);

		return channel->talk(player, type, text, statementId, fakeChat);
	}

	if (!player->getGuildId())
	{
		player->sendCancel("You are not in a guild.");
		return true;
	}

	if (!IOGuild::getInstance()->guildExists(player->getGuildId()))
	{
		player->sendCancel("It seems like your guild does not exist anymore.");
		return true;
	}

	return false;
}

std::string Chat::getChannelName(Player* player, uint16_t channelId)
{
	if (ChatChannel* channel = getChannel(player, channelId))
		return channel->getName();

	return "";
}

ChannelsList Chat::getChannelList(Player* player)
{
	ChannelsList list;
	if (!player || player->isRemoved())
		return list;

	ChatChannel* channel = nullptr;

	if (player->getParty() && ((channel = getChannel(player, CHANNEL_PARTY)) || (channel = createChannel(player, CHANNEL_PARTY))))
		list.push_back(std::make_pair(channel->getId(), channel->getName()));

	if (player->getGuildId() && player->getGuildName().length() &&
		((channel = getChannel(player, CHANNEL_GUILD)) || (channel = createChannel(player, CHANNEL_GUILD))))
		list.push_back(std::make_pair(channel->getId(), channel->getName()));

	if (player->getGUID() && ((channel = getChannel(player, CHANNEL_LOOT)) || (channel = createChannel(player, CHANNEL_LOOT))))
		list.push_back(std::make_pair(channel->getId(), channel->getName()));

	for (auto it = m_normalChannels.begin(); it != m_normalChannels.end(); ++it)
	{
		if ((channel = getChannel(player, it->first)))
			list.push_back(std::make_pair(channel->getId(), channel->getName()));
	}

	bool hasPrivate = false;
	PrivateChatChannel* privateChannel = nullptr;
	for (auto pit = m_privateChannels.begin(); pit != m_privateChannels.end(); ++pit)
	{
		if (!(privateChannel = pit->second))
			continue;

		if (privateChannel->isInvited(player))
			list.push_back(std::make_pair(privateChannel->getId(), privateChannel->getName()));

		if (privateChannel->getOwner() == player->getGUID())
			hasPrivate = true;
	}

	if (!hasPrivate && dummyPrivate)
		list.push_front(std::make_pair(dummyPrivate->getId(), dummyPrivate->getName()));

	return list;
}

ChatChannel* Chat::getChannel(Player* player, uint16_t channelId)
{
	if (!player || player->isRemoved())
		return nullptr;

	if (channelId == CHANNEL_GUILD)
	{
		auto git = m_guildChannels.find(player->getGuildId());
		if (git != m_guildChannels.end())
			return git->second;

		return nullptr;
	}

	if (channelId == CHANNEL_PARTY)
	{
		if (player->getParty())
		{
			auto it = m_partyChannels.find(player->getParty());
			if (it != m_partyChannels.end())
				return it->second;
		}

		return nullptr;
	}

	if (channelId == CHANNEL_LOOT)
	{
		auto it = m_lootChannels.find(player->getGUID());
		if (it != m_lootChannels.end())
			return it->second;

		return nullptr;
	}

	auto nit = m_normalChannels.find(channelId);
	if (nit != m_normalChannels.end())
	{
		ChatChannel* tmpChannel = nit->second;
		if (!tmpChannel || !tmpChannel->hasFlag(CHANNELFLAG_ENABLED) || player->getAccess() < tmpChannel->getAccess() ||
			(!player->hasCustomFlag(PlayerCustomFlag_GamemasterPrivileges) && !tmpChannel->checkVocation(player->getVocationId())))
		{
			return nullptr;
		}

		if (channelId == CHANNEL_RVR && !player->hasFlag(PlayerFlag_CanAnswerRuleViolations))
			return nullptr;

		return tmpChannel;
	}

	auto pit = m_privateChannels.find(channelId);
	if (pit != m_privateChannels.end() && pit->second->isInvited(player))
		return pit->second;

	return nullptr;
}

ChatChannel* Chat::getChannelById(uint16_t channelId)
{
	auto it = m_normalChannels.find(channelId);
	if (it != m_normalChannels.end())
		return it->second;

	return nullptr;
}

PrivateChatChannel* Chat::getPrivateChannel(Player* player)
{
	if (!player || player->isRemoved())
		return nullptr;

	for (auto it = m_privateChannels.begin(); it != m_privateChannels.end(); ++it)
	{
		if (it->second && it->second->getOwner() == player->getGUID())
			return it->second;
	}

	return nullptr;
}

ChannelList Chat::getPublicChannels() const
{
	ChannelList list;
	for (auto it = m_normalChannels.begin(); it != m_normalChannels.end(); ++it)
	{
		if (isPublicChannel(it->first))
			list.push_back(it->second);
	}

	return list;
}
