/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Spectators: Handles spectator management, stream viewers, authentication,
 * private chat interaction, and look/examine forwarding.
 */

#include "otpch.h"
#include "spectators.h"
#include "configmanager.h"

#include "player.h"
#include "chat.h"

#include "database.h"
#include "tools.h"

#include "game.h"

extern Game g_game;
extern ConfigManager g_config;
extern Chat g_chat;

std::map<ProtocolGame*, Spectators*> Spectators::s_registry;
CastRewardsConfig Spectators::rewardsConfig;

const char* Spectators::getBonusModeName() const
{
	switch (bonusMode)
	{
		case CAST_BONUS_LOOT:
			return "loot";
		case CAST_BONUS_EXPERIENCE:
		default:
			return "experience";
	}
}

bool Spectators::parseBonusMode(const std::string& value, CastBonusMode& result)
{
	const std::string mode = asLowerCaseString(value);
	if (mode == "experience" || mode == "exp")
	{
		result = CAST_BONUS_EXPERIENCE;
	}
	else if (mode == "loot")
	{
		result = CAST_BONUS_LOOT;
	}
	else
	{
		return false;
	}

	return true;
}

bool Spectators::setBonusMode(const std::string& value)
{
	CastBonusMode mode;
	if (!parseBonusMode(value, mode))
		return false;

	setBonusMode(mode);
	return true;
}

bool Spectators::parseRewardsConfig(pugi::xml_node node)
{
	if (std::strcmp(node.name(), "castRewards") != 0)
		return false;

	auto readBool = [](pugi::xml_attribute attribute, bool& value)
	{
		if (attribute)
			value = booleanString(attribute.value());
	};
	auto readUInt = [](pugi::xml_attribute attribute, uint32_t& value)
	{
		if (attribute)
			value = static_cast<uint32_t>(std::strtoul(attribute.value(), nullptr, 10));
	};

	readBool(node.attribute("enabled"), rewardsConfig.enabled);
	readUInt(node.attribute("viewerBlockSize"), rewardsConfig.viewerBlockSize);
	readUInt(node.attribute("bonusPercentPerBlock"), rewardsConfig.bonusPercentPerBlock);
	readUInt(node.attribute("maxBonusBlocks"), rewardsConfig.maxBonusBlocks);
	readUInt(node.attribute("accountMinimumPlayerLevel"), rewardsConfig.accountMinimumPlayerLevel);

	rewardsConfig.viewerBlockSize = std::max<uint32_t>(1, rewardsConfig.viewerBlockSize);
	rewardsConfig.bonusPercentPerBlock = std::min<uint32_t>(rewardsConfig.bonusPercentPerBlock, 500);
	rewardsConfig.maxBonusBlocks = std::min<uint32_t>(rewardsConfig.maxBonusBlocks, 100);
	return true;
}

double Spectators::getOwnerLootMultiplier() const
{
	if (bonusMode != CAST_BONUS_LOOT || !rewardsConfig.enabled)
		return 1.0;

	const uint32_t blocks = std::min<uint32_t>(getValidViewerCount() / rewardsConfig.viewerBlockSize, rewardsConfig.maxBonusBlocks);
	const uint32_t bonus = blocks * rewardsConfig.bonusPercentPerBlock;
	return 1.0 + (bonus / 100.0);
}

void Spectators::registerSpectators(Spectators* spec)
{
	if (!spec || !spec->owner)
		return;

	ProtocolGame* ownerClient = spec->owner.get();
	if (!ownerClient)
		return;

	s_registry[ownerClient] = spec;
}

void Spectators::unregisterSpectators(Spectators* spec)
{
	if (!spec || !spec->owner)
		return;

	ProtocolGame* ownerClient = spec->owner.get();
	if (!ownerClient)
		return;

	auto it = s_registry.find(ownerClient);
	if (it != s_registry.end() && it->second == spec)
		s_registry.erase(it);
}

Spectators* Spectators::findBySpectator(ProtocolGame* spectator)
{
	if (!spectator)
		return nullptr;

	// iterate all registered Spectators and check their map
	for (auto& kv : s_registry)
	{
		Spectators* spec = kv.second;
		if (!spec)
			continue;

		auto sit = spec->spectators.find(spectator);
		if (sit != spec->spectators.end())
			return spec;
	}

	return nullptr;
}

Spectators::~Spectators()
{
	unregisterSpectators(this);
}

bool Spectators::check(const std::string& _password)
{
	if (password.empty())
		return true;

	std::string t = _password;
	return trimString(t) == password;
}

void Spectators::sendLook(ProtocolGame* client, const Position& pos, uint16_t spriteId, int16_t stackpos)
{
	if (!owner || !client || !client->player)
		return;

	auto sit = spectators.find(client);
	if (sit == spectators.end())
		return;

	Thing* thing = g_game.internalGetThing(client->player, pos, stackpos, spriteId, STACKPOS_LOOK);
	if (!thing)
		return;

	Position thingPos = pos;
	if (pos.x == 0xFFFF)
		thingPos = thing->getPosition();

	Position playerPos = client->player->getPosition();
	int32_t lookDistance = -1;

	if (thing != client->player)
	{
		lookDistance = std::max(std::abs(playerPos.x - thingPos.x), std::abs(playerPos.y - thingPos.y));
		if (playerPos.z != thingPos.z)
			lookDistance += 15;
	}

	std::ostringstream ss;
	ss << "You see " << thing->getDescription(lookDistance);

	if (Item* item = thing->getItem())
	{
		if (client->player->hasCustomFlag(PlayerCustomFlag_CanSeeItemDetails))
		{
			ss << ".";
			const ItemType& it = Item::items[item->getID()];

			if (it.transformEquipTo)
				ss << "\nTransformTo: [" << it.transformEquipTo << "] (onEquip).";
			else if (it.transformDeEquipTo)
				ss << "\nTransformTo: [" << it.transformDeEquipTo << "] (onDeEquip).";

			if (it.transformUseTo)
				ss << "\nTransformTo: [" << it.transformUseTo << "] (onUse).";

			if (it.decayTo != -1)
				ss << "\nDecayTo: [" << it.decayTo << "].";
		}
	}

	client->sendTextMessage(MSG_INFO_DESCR, ss.str());
}

void Spectators::handle(ProtocolGame* client, const std::string& text, uint16_t channelId)
{
	if (!owner || !client)
		return;

	auto sit = spectators.find(client);
	if (sit == spectators.end())
		return;

	Player* ownerPlayer = owner->getPlayer();
	if (!ownerPlayer)
		return;

	PrivateChatChannel* channel = g_chat.getPrivateChannel(ownerPlayer);

	// Viewer commands use '!' while slash commands remain reserved for administration.
	if (!text.empty() && (text[0] == '/' || text[0] == '!'))
	{
		const char commandPrefix = text[0];
		StringVec t = explodeString(text.substr(1), " ", true, 1);
		if (t.empty())
		{
			client->sendCreatureSay(ownerPlayer, MSG_PRIVATE, "Command not found.", nullptr, 0);
			return;
		}

		toLowerCaseString(t[0]);

		if (commandPrefix == '!' && t[0] != "auth")
		{
			client->sendCreatureSay(ownerPlayer, MSG_PRIVATE, "Use !auth <account> to authenticate for this cast.", nullptr, 0);
			return;
		}

		// /show
		if (t[0] == "show")
		{
			std::ostringstream s;
			s << spectators.size() << " spectators. ";

			for (auto it = spectators.begin(); it != spectators.end(); ++it)
			{
				if (!it->first->spy)
				{
					if (it != spectators.begin())
						s << " ,";

					s << it->second.first;
				}
			}

			s << ".";
			client->sendCreatureSay(ownerPlayer, MSG_PRIVATE, s.str(), nullptr, 0);
			return;
		}

		// /name
		if (t[0] == "name")
		{
			if (t.size() <= 1)
			{
				client->sendCreatureSay(ownerPlayer, MSG_PRIVATE, "Not enough param(s) given.", nullptr, 0);
				return;
			}

			if (t[1].length() <= 2)
			{
				client->sendCreatureSay(ownerPlayer, MSG_PRIVATE, "Specified name is too short.", nullptr, 0);
				return;
			}

			if (t[1].length() >= 26)
			{
				client->sendCreatureSay(ownerPlayer, MSG_PRIVATE, "Specified name is too long.", nullptr, 0);
				return;
			}

			t[1] += " [G]";
			bool found = false;

			for (auto& iit : spectators)
			{
				if (asLowerCaseString(iit.second.first) == asLowerCaseString(t[1]))
				{
					found = true;
					break;
				}
			}

			if (found)
			{
				client->sendCreatureSay(ownerPlayer, MSG_PRIVATE, "Specified name is already taken.", nullptr, 0);
				return;
			}

			client->sendCreatureSay(ownerPlayer, MSG_PRIVATE, "Your name has been set to " + t[1] + ".", nullptr, 0);

			if (!auth && channel)
				sendChannelMessage("", sit->second.first + " is now known as " + t[1] + ".", MSG_GAMEMASTER_CHANNEL, channel->getId());

			auto mit = std::find(mutes.begin(), mutes.end(), asLowerCaseString(sit->second.first));
			if (mit != mutes.end())
				*mit = asLowerCaseString(t[1]);

			sit->second.first = t[1];
			sit->second.second = false;
			return;
		}

		// !auth <account>: authenticate the viewer privately using the account
		// name or number and the IP saved by the account's previous login.
		if (commandPrefix == '!' && t[0] == "auth")
		{
			auto now = std::time(nullptr);
			if ((now - client->lastCastMsg) < 5)
			{
				client->sendCreatureSay(ownerPlayer, MSG_PRIVATE, "You need to wait a bit before trying to authenticate again.", nullptr,
					0);
				return;
			}

			client->lastCastMsg = now;

			if (t.size() <= 1)
			{
				client->sendCreatureSay(ownerPlayer, MSG_PRIVATE, "Use !auth <account> to authenticate for this cast.", nullptr, 0);
				return;
			}

			Database* db = Database::getInstance();
			std::ostringstream query;

			const std::string account = t[1];
			query << "SELECT `id` FROM `accounts` WHERE `name` " << db->getStringComparer() << db->escapeString(account);
			bool numericAccount = !account.empty();
			for (char character : account)
			{
				if (character < '0' || character > '9')
				{
					numericAccount = false;
					break;
				}
			}

			if (numericAccount)
				query << " OR `id` = " << account;

			query << " LIMIT 1";

			if (DBResult* result = db->storeQuery(query.str()))
			{
				const uint32_t accountId = result->getDataInt("id");
				result->free();

				if (ownerPlayer->getAccount() == accountId)
				{
					rewardStates.erase(client);
					client->sendCreatureSay(ownerPlayer, MSG_PRIVATE, "You cannot authenticate the owner's account as a cast viewer.",
						nullptr, 0);
					return;
				}

				query.str("");
				query << "SELECT `name`, `level` FROM `players` WHERE `account_id` = " << accountId
					<< " AND `world_id` = " << g_config.getNumber(ConfigManager::WORLD_ID) << " AND `lastip` = " << client->getIP()
					<< " AND `deleted` = 0 ORDER BY `level` DESC LIMIT 1";

				if ((result = db->storeQuery(query.str())))
				{
					std::string nickname = result->getDataString("name");
					uint32_t level = result->getDataInt("level");
					result->free();

					CastViewerRewardState& state = rewardStates[client];
					state.accountId = accountId;
					state.ip = client->getIP();
					state.level = level;
					state.eligible = rewardsConfig.enabled && level >= rewardsConfig.accountMinimumPlayerLevel;

					client->sendCreatureSay(
						ownerPlayer, MSG_PRIVATE,
						state.eligible ? "Authentication successful. You count toward the owner's cast bonus only (no personal rewards)."
							: "Authentication successful, but your account does not meet the configured level to count toward "
								"the owner's cast bonus.",
						nullptr, 0);

					auto mit = std::find(mutes.begin(), mutes.end(), asLowerCaseString(sit->second.first));
					if (mit != mutes.end())
						*mit = asLowerCaseString(nickname);

					sit->second.first = nickname;
					sit->second.second = true;
				}
				else
				{
					client->sendCreatureSay(ownerPlayer, MSG_PRIVATE,
						"No character from this account has logged in from your current IP. Log in with the account "
						"first, then use !auth <account> again.", nullptr, 0);
				}
			}
			else
			{
				client->sendCreatureSay(ownerPlayer, MSG_PRIVATE, "Invalid account name.", nullptr, 0);
			}

			return;
		}

		client->sendCreatureSay(ownerPlayer, MSG_PRIVATE, "Command not found.", nullptr, 0);
		return;
	}

	// Normal chat
	if (!auth || sit->second.second)
	{
		auto mit = std::find(mutes.begin(), mutes.end(), asLowerCaseString(sit->second.first));
		if (mit == mutes.end())
		{
			if (channel && channel->getId() == channelId)
			{
				uint16_t exhaust = g_config.getNumber(ConfigManager::EXHAUST_SPECTATOR_SAY);
				if (exhaust <= 2)
					exhaust = 2;

				auto now = std::time(nullptr);
				if ((now - client->lastCastMsg) < exhaust)
				{
					uint16_t timeToSpeak = static_cast<uint16_t>(client->lastCastMsg - now + exhaust);
					client->sendCreatureSay(ownerPlayer, MSG_PRIVATE,
						"You are exhausted, wait " + std::to_string(timeToSpeak) + " second" +
							(timeToSpeak > 1 ? "s" : "") + " to talk again!",
						nullptr, 0);
					return;
				}

				client->lastCastMsg = now;

				std::string _text = asLowerCaseString(text);
				StringVec prohibitedWords = explodeString(g_config.getString(ConfigManager::ADVERTISING_BLOCK), ";");

				bool fakeChat = false;
				std::string concatenatedText = g_game.removeNonAlphabetic(_text);

				if (!prohibitedWords.empty() && !_text.empty())
				{
					for (const auto& prohibitedWord : prohibitedWords)
					{
						if (prohibitedWord.empty())
							continue;

						std::string normalizedWord = g_game.removeNonAlphabetic(asLowerCaseString(prohibitedWord));
						if (!normalizedWord.empty() && concatenatedText.find(normalizedWord) != std::string::npos)
						{
							fakeChat = true;
							break;
						}
					}
				}

				channel->talk(sit->second.first, MSG_CHANNEL_HIGHLIGHT, text, fakeChat, client->getIP());
			}
		}
		else
		{
			client->sendCreatureSay(ownerPlayer, MSG_PRIVATE, "You are muted.", nullptr, 0);
		}
	}
	else
	{
		client->sendCreatureSay(ownerPlayer, MSG_PRIVATE, "This chat is protected, you have to authenticate first.", nullptr, 0);
	}
}

void Spectators::chat(uint16_t channelId)
{
	if (!owner)
		return;

	Player* ownerPlayer = owner->getPlayer();
	if (!ownerPlayer)
		return;

	for (auto& spectator : spectators)
	{
		spectator.first->sendClosePrivate(channelId);

		// idk why cast channelId is 100
		if (channelId == 100)
			spectator.first->sendCreatureSay(ownerPlayer, MSG_PRIVATE, "Chat has been disabled.", nullptr, 0);
	}
}

void Spectators::kick(StringVec list)
{
	std::vector<ProtocolGame*> targets;
	for (const auto& name : list)
	{
		std::string loweredName = asLowerCaseString(name);
		for (const auto& spectator : spectators)
		{
			if (!spectator.first->spy && asLowerCaseString(spectator.second.first) == loweredName)
				targets.push_back(spectator.first);
		}
	}

	for (ProtocolGame* target : targets)
		if (target)
			target->disconnect();
}

void Spectators::ban(StringVec _bans)
{
	// Normalize ban names to lowercase
	StringVec normalizedBans;
	normalizedBans.reserve(_bans.size());
	for (const auto& b : _bans)
		normalizedBans.push_back(asLowerCaseString(b));

	for (auto bit = bans.begin(); bit != bans.end();)
	{
		auto it = std::find(normalizedBans.begin(), normalizedBans.end(), asLowerCaseString(bit->first));
		if (it == normalizedBans.end())
			bit = bans.erase(bit);
		else
			++bit;
	}

	std::vector<std::tuple<ProtocolGame*, std::string, uint32_t>> targets;
	for (const auto& ban : normalizedBans)
	{
		for (const auto& spectator : spectators)
		{
			if (asLowerCaseString(spectator.second.first) == ban)
			{
				targets.emplace_back(spectator.first, ban, spectator.first->getIP());
			}
		}
	}

	for (const auto& target : targets)
	{
		bans[std::get<1>(target)] = std::get<2>(target);
		if (std::get<0>(target))
			std::get<0>(target)->disconnect();
	}
}

void Spectators::addSpectator(ProtocolGame* client, std::string name, bool spy)
{
	if (++id == 65536)
		id = 1;

	std::ostringstream s;
	if (name.empty())
	{
		s << "Spectator " << id;
	}
	else
	{
		s << name << " (Telescope)";
		for (const auto& it : spectators)
		{
			if (it.second.first == name)
				s << " " << id;
		}
	}

	spectators[client] = std::make_pair(s.str(), spy);
	if (!spy)
		updateViewerCount();

	if (!spy)
	{
		sendTextMessage(MSG_EVENT_ORANGE, s.str() + " has entered the cast.");

		Player* ownerPlayer = owner ? owner->getPlayer() : nullptr;
		if (!ownerPlayer)
			return;

		Database* db = Database::getInstance();
		std::ostringstream query;

		query << "SELECT `castDescription` FROM `players` WHERE `id` = " << ownerPlayer->getGUID() << ";";
		if (DBResult* result = db->storeQuery(query.str()))
		{
			std::string comment = result->getDataString("castDescription");
			result->free();

			if (!comment.empty())
				client->sendCreatureSay(ownerPlayer, MSG_STATUS_WARNING, comment, nullptr, 0);
		}
	}
}

void Spectators::removeSpectator(ProtocolGame* client, bool spy)
{
	auto it = spectators.find(client);
	if (it == spectators.end())
		return;

	// always use lowercase for consistency
	mutes.erase(std::remove(mutes.begin(), mutes.end(), asLowerCaseString(it->second.first)), mutes.end());

	if (!spy)
		sendTextMessage(MSG_STATUS_CONSOLE_RED, it->second.first + " has left the cast.");

	spectators.erase(it);
	rewardStates.erase(client);
	if (!client->spy)
		updateViewerCount();
}

void Spectators::updateViewerCount()
{
	if (!owner || !owner->getPlayer())
		return;

	Database* db = Database::getInstance();
	std::ostringstream query;
	uint32_t viewerCount = 0;
	for (const auto& spectator : spectators)
	{
		if (!spectator.first->spy)
			++viewerCount;
	}

	query << "UPDATE `players` SET `viewers` = " << viewerCount << " WHERE `id` = " << owner->getPlayer()->getGUID();
	db->query(query.str());
}

uint32_t Spectators::getValidViewerCount() const
{
	if (!rewardsConfig.enabled)
		return 0;

	std::set<uint32_t> accounts;
	std::set<uint32_t> ips;
	if (owner && owner->getIP() != 0)
		ips.insert(owner->getIP());

	const uint32_t ownerAccountId = owner && owner->getPlayer() ? owner->getPlayer()->getAccount() : 0;
	for (const auto& entry : rewardStates)
	{
		const CastViewerRewardState& state = entry.second;
		if (state.eligible && state.accountId != 0 && state.ip != 0 && state.accountId != ownerAccountId &&
			ips.find(state.ip) == ips.end() && accounts.find(state.accountId) == accounts.end())
		{
			accounts.insert(state.accountId);
			ips.insert(state.ip);
		}
	}

	return static_cast<uint32_t>(std::min(accounts.size(), ips.size()));
}

double Spectators::getOwnerExperienceMultiplier() const
{
	if (bonusMode != CAST_BONUS_EXPERIENCE || !rewardsConfig.enabled)
		return 1.0;

	const uint32_t blocks = std::min<uint32_t>(getValidViewerCount() / rewardsConfig.viewerBlockSize, rewardsConfig.maxBonusBlocks);
	const uint32_t bonus = blocks * rewardsConfig.bonusPercentPerBlock;
	return 1.0 + (bonus / 100.0);
}

void Spectators::sendChannelMessage(std::string author, std::string text, MessageClasses type, uint16_t channel, bool fakeChat, uint32_t ip)
{
	if (!owner)
		return;

	Player* ownerPlayer = owner->getPlayer();
	if (!ownerPlayer)
		return;

	if (!fakeChat)
		owner->sendChannelMessage(author, text, type, channel);

	PrivateChatChannel* tmp = g_chat.getPrivateChannel(ownerPlayer);
	if (!tmp || tmp->getId() != channel)
		return;

	for (auto& spectator : spectators)
	{
		if (fakeChat && spectator.first->getIP() != ip)
			continue;

		spectator.first->sendChannelMessage(author, text, type, channel);
	}
}

void Spectators::sendCreatureSay(const Creature* creature, MessageClasses type, const std::string& text, Position* pos,
	uint32_t statementId, bool fakeChat)
{
	if (!owner)
		return;

	Player* ownerPlayer = owner->getPlayer();
	if (!ownerPlayer)
		return;

	owner->sendCreatureSay(creature, type, text, pos, statementId);

	// Private messages must NOT be forwarded to spectators
	if (type == MSG_PRIVATE || type == MSG_GAMEMASTER_PRIVATE || type == MSG_NPC_TO)
		return;

	for (auto& spectator : spectators)
	{
		if (fakeChat && spectator.first->getIP() != owner->getIP())
			continue;

		spectator.first->sendCreatureSay(creature, type, text, pos, statementId);
	}
}

void Spectators::sendCreatureChannelSay(const Creature* creature, MessageClasses type, const std::string& text, uint16_t channelId,
	uint32_t statementId, bool fakeChat)
{
	if (!owner)
		return;

	Player* ownerPlayer = owner->getPlayer();
	if (!ownerPlayer)
		return;

	owner->sendCreatureChannelSay(creature, type, text, channelId, statementId);

	PrivateChatChannel* tmp = g_chat.getPrivateChannel(ownerPlayer);
	if (!tmp || tmp->getId() != channelId)
		return;

	for (const auto& spectator : spectators)
	{
		if (fakeChat && spectator.first->getIP() != owner->getIP())
			continue;

		spectator.first->sendCreatureChannelSay(creature, type, text, channelId, statementId);
	}
}

void Spectators::sendClosePrivate(uint16_t channelId)
{
	if (!owner)
		return;

	Player* ownerPlayer = owner->getPlayer();
	if (!ownerPlayer)
		return;

	owner->sendClosePrivate(channelId);

	PrivateChatChannel* tmp = g_chat.getPrivateChannel(ownerPlayer);
	if (!tmp || tmp->getId() != channelId)
		return;

	for (const auto& spectator : spectators)
	{
		spectator.first->sendClosePrivate(channelId);
		spectator.first->sendCreatureSay(ownerPlayer, MSG_PRIVATE, "Chat has been disabled.", nullptr, 0);
	}
}

void Spectators::sendCreatePrivateChannel(uint16_t channelId, const std::string& channelName)
{
	if (!owner)
		return;

	Player* ownerPlayer = owner->getPlayer();
	if (!ownerPlayer)
		return;

	owner->sendCreatePrivateChannel(channelId, channelName);

	PrivateChatChannel* tmp = g_chat.getPrivateChannel(ownerPlayer);
	if (!tmp || tmp->getId() != channelId)
		return;

	for (const auto& spectator : spectators)
	{
		spectator.first->sendCreatePrivateChannel(channelId, channelName);
		spectator.first->sendCreatureSay(ownerPlayer, MSG_PRIVATE, "Chat has been enabled.", nullptr, 0);
	}
}
