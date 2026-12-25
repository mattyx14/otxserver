/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Modernized party system with dynamic vocation detection,
 * optimized icon dispatching, shared experience validation,
 * and extended compatibility for custom vocations and roles.
 */

#include "otpch.h"
#include "party.h"

#include "player.h"
#include "chat.h"
#include "game.h"
#include "configmanager.h"

extern Game g_game;
extern Chat g_chat;
extern ConfigManager g_config;

Party::Party(Player* _leader)
{
	sharedExpActive = false;
	sharedExpEnabled = false;
	currentExpMultiplier = 1;

	if (_leader)
	{
		leader = _leader;
		leader->setParty(this);
		leader->sendPlayerIcons(leader);
	}
	else
	{
		leader = nullptr;
	}
}

void Party::disband()
{
	if (!leader)
	{
		g_chat.deletePartyChannel(this);
		delete this;
		return;
	}

	g_chat.removeUserFromChannel(leader, CHANNEL_PARTY);
	leader->sendClosePrivate(CHANNEL_PARTY);
	leader->setParty(nullptr);
	leader->sendTextMessage(MSG_PARTY, "Your party has been disbanded.");
	leader->sendPlayerIcons(leader);

	for (auto player : inviteList)
	{
		player->removePartyInvitation(this);
		player->sendPlayerIcons(leader);
		player->sendPlayerIcons(player);
		leader->sendPlayerIcons(player);
	}

	inviteList.clear();

	for (auto player : memberList)
	{
		g_chat.removeUserFromChannel(player, CHANNEL_PARTY);
		player->sendClosePrivate(CHANNEL_PARTY);
		player->setParty(nullptr);
		player->sendTextMessage(MSG_PARTY, "Your party has been disbanded.");

		player->sendPlayerIcons(player);
		player->sendPlayerIcons(leader);
		leader->sendPlayerIcons(player);
	}

	memberList.clear();

	leader = nullptr;

	g_chat.deletePartyChannel(this);
	delete this;
}

bool Party::leave(Player* player)
{
	if (!player || player->isRemoved())
		return false;

	if (!isPlayerMember(player) && player != leader)
		return false;

	bool missingLeader = false;

	if (leader == player)
	{
		if (memberList.empty())
		{
			missingLeader = true;
		}
		else
		{
			passLeadership(memberList.front());
		}
	}

	auto it = std::find(memberList.begin(), memberList.end(), player);
	if (it != memberList.end())
		memberList.erase(it);

	it = std::find(inviteList.begin(), inviteList.end(), player);
	if (it != inviteList.end())
		inviteList.erase(it);

	g_chat.removeUserFromChannel(player, CHANNEL_PARTY);
	player->sendClosePrivate(CHANNEL_PARTY);
	player->setParty(nullptr);
	player->sendTextMessage(MSG_PARTY, "You have left the party.");
	player->sendPlayerIcons(player);

	updateSharedExperience();
	updateIcons(player);
	clearPlayerPoints(player);

	if (g_config.getBool(ConfigManager::PARTY_VOCATION_MULT))
		updateExperienceMult();

	char buffer[105];
	sprintf(buffer, "%s has left the party.", player->getName().c_str());
	broadcastMessage(MSG_PARTY, buffer);

	if (missingLeader || canDisband())
		disband();

	return true;
}

void Party::updateExperienceMult()
{
	if (!sharedExpActive)
	{
		currentExpMultiplier = 1;
		return;
	}

	// Detect existing vocations (dynamic)
	std::unordered_set<uint16_t> vocationsPresent;

	auto addVoc = [&](Player* p)
	{
		if (!p)
			return;

		uint16_t vocId = p->getVocationId();
		if (vocId > 0)
		{
			vocationsPresent.insert(vocId);
		}
	};

	addVoc(leader);
	for (auto m : memberList)
		addVoc(m);

	// Count different vocations
	const int distinctCount = vocationsPresent.size();

	// Apply multiplier based on different vocations
	if (distinctCount <= 1)
	{
		currentExpMultiplier = 1;
	}
	else if (distinctCount == 2)
	{
		currentExpMultiplier = g_config.getDouble(ConfigManager::TWO_VOCATION_PARTY);
	}
	else if (distinctCount == 3)
	{
		currentExpMultiplier = g_config.getDouble(ConfigManager::THREE_VOCATION_PARTY);
	}
	else if (distinctCount >= 4)
	{
		// Maximum value even if there are 5+ different vocations
		currentExpMultiplier = g_config.getDouble(ConfigManager::FOUR_VOCATION_PARTY);
	}
	else
	{
		currentExpMultiplier = 1;
	}
}

bool Party::passLeadership(Player* player)
{
	if (!isPlayerMember(player) || player == leader)
		return false;

	auto it = std::find(memberList.begin(), memberList.end(), player);
	if (it != memberList.end())
		memberList.erase(it);

	Player* oldLeader = leader;
	leader = player;
	memberList.insert(memberList.begin(), oldLeader);

	char buffer[125];
	sprintf(buffer, "%s is now the leader of the party.", player->getName().c_str());
	broadcastMessage(MSG_PARTY, buffer, true);

	player->sendTextMessage(MSG_PARTY, "You are now the leader of the party.");

	updateSharedExperience();
	updateIcons(oldLeader);
	updateIcons(player);

	return true;
}

bool Party::join(Player* player)
{
	if (!player || player->isRemoved())
		return false;

	if (isPlayerMember(player) || !isPlayerInvited(player))
		return false;

	const bool firstMember = memberList.empty();
	memberList.push_back(player);
	player->setParty(this);

	player->removePartyInvitation(this);

	auto it = std::find(inviteList.begin(), inviteList.end(), player);
	if (it != inviteList.end())
		inviteList.erase(it);

	char buffer[200];
	sprintf(buffer, "%s has joined the party.", player->getName().c_str());
	broadcastMessage(MSG_PARTY, buffer);

	sprintf(buffer, "You have joined %s'%s party.\n", leader->getName().c_str(), (leader->getName().back() == 's' ? "" : "s"));
	player->sendTextMessage(MSG_PARTY, buffer);

	updateSharedExperience();
	updateIcons(player);

	if (g_config.getBool(ConfigManager::PARTY_VOCATION_MULT))
		updateExperienceMult();

	if (firstMember)
	{
		ChatChannel* channel = g_chat.getChannel(leader, CHANNEL_PARTY);
		if (!channel || !channel->hasUser(leader))
			g_game.playerOpenChannel(leader->getID(), CHANNEL_PARTY);
	}

	if (player->getParty() == this)
		g_game.playerOpenChannel(player->getID(), CHANNEL_PARTY);

	return true;
}

bool Party::removeInvite(Player* player)
{
	if (!isPlayerInvited(player))
		return false;

	auto it = std::find(inviteList.begin(), inviteList.end(), player);
	if (it != inviteList.end())
		inviteList.erase(it);

	leader->sendPlayerIcons(player);
	player->sendPlayerIcons(leader);

	player->removePartyInvitation(this);

	if (canDisband())
		disband();

	return true;
}

void Party::revokeInvitation(Player* player)
{
	if (!player || player->isRemoved())
		return;

	char buffer[150];
	sprintf(buffer, "%s has revoked %s invitation.", leader->getName().c_str(), (leader->getSex(false) ? "his" : "her"));
	player->sendTextMessage(MSG_PARTY, buffer);

	sprintf(buffer, "Invitation for %s has been revoked.", player->getName().c_str());
	leader->sendTextMessage(MSG_PARTY, buffer);

	removeInvite(player);
}

bool Party::invitePlayer(Player* player)
{
	if (isPlayerMember(player))
		return false;

	if (isPlayerInvited(player))
		return false;

	inviteList.push_back(player);
	player->addPartyInvitation(this);

	char buffer[150];
	sprintf(buffer, "%s has been invited.%s", player->getName().c_str(), (!memberList.size() ? "\n(!party)" : ""));
	leader->sendTextMessage(MSG_PARTY, buffer);

	sprintf(buffer, "%s has invited you to %s party.", leader->getName().c_str(), (leader->getSex(false) ? "his" : "her"));
	player->sendTextMessage(MSG_PARTY, buffer);

	leader->sendPlayerIcons(player);
	player->sendPlayerIcons(leader);

	return true;
}

void Party::updateIcons(Player* player)
{
	if (!player || player->isRemoved())
		return;

	for (auto m : memberList)
	{
		m->sendPlayerIcons(player);
		player->sendPlayerIcons(m);
	}

	for (auto i : inviteList)
	{
		i->sendPlayerIcons(player);
		player->sendPlayerIcons(i);
	}

	leader->sendPlayerIcons(player);
	player->sendPlayerIcons(leader);
}

void Party::updateAllIcons()
{
	// Icons between members
	for (auto m : memberList)
	{
		// Member sees all members
		for (auto other : memberList)
			m->sendPlayerIcons(other);

		// Member sees the leader
		m->sendPlayerIcons(leader);
	}

	// Leader sees all members
	for (auto m : memberList)
		leader->sendPlayerIcons(m);

	// Leader sees all members
	leader->sendPlayerIcons(leader);

	// Guests see the leader, and the leader sees them.
	for (auto i : inviteList)
	{
		i->sendPlayerIcons(leader);
		leader->sendPlayerIcons(i);
	}
}

void Party::broadcastMessage(MessageClasses messageClass, const std::string& text, bool sendToInvitations)
{
	for (auto m : memberList)
		m->sendTextMessage(messageClass, text);

	leader->sendTextMessage(messageClass, text);

	if (sendToInvitations)
	{
		for (auto i : inviteList)
			i->sendTextMessage(messageClass, text);
	}
}

void Party::updateSharedExperience()
{
	if (!sharedExpActive)
		return;

	bool result = canEnableSharedExperience();

	if (g_config.getBool(ConfigManager::PARTY_VOCATION_MULT))
		updateExperienceMult();

	sharedExpEnabled = result;

	updateAllIcons();
}

bool Party::setSharedExperience(Player* player, bool _sharedExpActive)
{
	if (!player || player->isRemoved() || player != leader)
		return false;

	if (sharedExpActive == _sharedExpActive)
		return true;

	sharedExpActive = _sharedExpActive;

	if (sharedExpActive)
	{
		sharedExpEnabled = canEnableSharedExperience();
		if (sharedExpEnabled)
			leader->sendTextMessage(MSG_PARTY_MANAGEMENT, "Shared Experience is now active.");
		else
			leader->sendTextMessage(MSG_PARTY_MANAGEMENT, "Shared Experience has been activated.\n*Bonus Party*: Actived!");
	}
	else
	{
		leader->sendTextMessage(MSG_PARTY_MANAGEMENT, "Shared Experience has been deactivated.\n*Bonus Party*: Disabled!");
	}

	updateAllIcons();
	return true;
}

void Party::shareExperience(double experience, Creature* target, bool multiplied)
{
	double shareExperience = experience;
	const size_t count = memberList.size() + 1;

	if (count < 4)
		shareExperience /= count;
	else
		shareExperience /= (count * 0.5);

	double tmpExperience = shareExperience * currentExpMultiplier;

	if (leader->getZone() != ZONE_PROTECTION)
		leader->onGainSharedExperience(tmpExperience, target, multiplied);

	for (auto m : memberList)
	{
		if (m->getZone() != ZONE_PROTECTION)
		{
			double exp = shareExperience * currentExpMultiplier;
			m->onGainSharedExperience(exp, target, multiplied);
		}
	}
}

bool Party::canUseSharedExperience(const Player* player, uint32_t highestLevel) const
{
	if (!player || player->isRemoved() || memberList.empty())
		return false;

	if (!highestLevel)
	{
		highestLevel = leader->getLevel();
		for (auto m : memberList)
			if (m->getLevel() > highestLevel)
				highestLevel = m->getLevel();
	}

	if (player->getZone() == ZONE_PROTECTION)
		return false;

	if (player->getLevel() < uint32_t(std::ceil(highestLevel * g_config.getDouble(ConfigManager::PARTY_DIFFERENCE))))
		return false;

	if (!Position::areInRange(Position(g_config.getNumber(ConfigManager::PARTY_RADIUS_X), g_config.getNumber(ConfigManager::PARTY_RADIUS_Y),
			g_config.getNumber(ConfigManager::PARTY_RADIUS_Z)),
			leader->getPosition(), player->getPosition()))
		return false;

	auto it = pointMap.find(player->getID());
	return it != pointMap.end() && (OTSYS_TIME() - it->second.ticks) <= g_config.getNumber(ConfigManager::EXPERIENCE_SHARE_ACTIVITY);
}

bool Party::canEnableSharedExperience()
{
	if (memberList.empty())
		return false;

	uint32_t highestLevel = leader->getLevel();
	for (auto m : memberList)
		if (m->getLevel() > highestLevel)
			highestLevel = m->getLevel();

	if (!canUseSharedExperience(leader, highestLevel))
	{
		leader->sendTextMessage(MSG_PARTY_MANAGEMENT, "Shared Experience cannot be activated because you do not meet the requirements.");
		return false;
	}

	for (auto m : memberList)
	{
		if (!canUseSharedExperience(m, highestLevel))
		{
			leader->sendTextMessage(MSG_PARTY_MANAGEMENT,
				"Shared Experience cannot be activated because a party member does not meet the requirements.");
			return false;
		}
	}

	return true;
}

void Party::addPlayerHealedMember(Player* player, uint32_t points)
{
	auto it = pointMap.find(player->getID());
	if (it != pointMap.end())
	{
		it->second.totalHeal += points;
		it->second.ticks = OTSYS_TIME();
	}
	else
	{
		pointMap[player->getID()] = CountBlock_t(points, 0);
	}

	updateSharedExperience();
}

void Party::addPlayerDamageMonster(Player* player, uint32_t points)
{
	auto it = pointMap.find(player->getID());
	if (it != pointMap.end())
	{
		it->second.totalDamage += points;
		it->second.ticks = OTSYS_TIME();
	}
	else
	{
		pointMap[player->getID()] = CountBlock_t(0, points);
	}

	updateSharedExperience();
}

void Party::clearPlayerPoints(Player* player)
{
	auto it = pointMap.find(player->getID());
	if (it != pointMap.end())
		pointMap.erase(it);

	updateSharedExperience();
	updateAllIcons();
}

bool Party::isPlayerMember(const Player* player, bool result) const
{
	if (!player || player->isRemoved())
		return result;

	return std::find(memberList.begin(), memberList.end(), player) != memberList.end();
}

bool Party::isPlayerInvited(const Player* player, bool result) const
{
	if (!player || player->isRemoved())
		return result;

	return std::find(inviteList.begin(), inviteList.end(), player) != inviteList.end();
}

bool Party::canOpenCorpse(uint32_t ownerId)
{
	if (leader->getGUID() == ownerId)
		return true;

	Player* owner = g_game.getPlayerByGuid(ownerId);
	if (!owner)
		return false;

	return isPlayerMember(owner);
}
