/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * IOBan system: database-backed ban management for IPs, players,
 * accounts, notations, and statements. Provides queries, insertion,
 * removal, and housekeeping of bans with expiration handling.
 */

#include "otpch.h"
#include "ioban.h"

#include "game.h"
#include "player.h"

#include "tools.h"
#include "database.h"
#include "iologindata.h"

extern Game g_game;

bool IOBan::isIpBanished(uint32_t ip, uint32_t mask) const
{
	if (!ip)
		return false;

	auto* db = Database::getInstance();
	const std::string query =
		"SELECT `value`, `param`, `expires` FROM `bans` WHERE `type` = " + std::to_string(BAN_IP) + " AND `active` = 1";

	DBResult* result = db->storeQuery(query);
	if (!result)
		return false;

	bool ret = false;
	const int32_t now = static_cast<int32_t>(time(nullptr));
	do
	{
		const uint32_t value = result->getDataInt("value");
		const uint32_t param = result->getDataInt("param");
		const int32_t expires = static_cast<int32_t>(result->getDataLong("expires"));

		if ((ip & mask & param) == (value & param & mask))
		{
			if (expires >= 0 && expires <= now)
				removeIpBanishment(value, param);
			else
				ret = true;
		}
	} while (result->next());

	result->free();
	return ret;
}

bool IOBan::isPlayerBanished(uint32_t playerId, PlayerBan_t type) const
{
	auto* db = Database::getInstance();
	const std::string query = "SELECT `id` FROM `bans` WHERE `type` = " + std::to_string(BAN_PLAYER) +
		" AND `value` = " + std::to_string(playerId) + " AND `param` = " + std::to_string(type) +
		" AND `active` = 1 LIMIT 1";

	DBResult* result = db->storeQuery(query);
	if (!result)
		return false;

	result->free();
	return true;
}

bool IOBan::isPlayerBanished(const std::string& name, PlayerBan_t type) const
{
	uint32_t _guid;
	std::string tmp = name;
	return IOLoginData::getInstance()->getGuidByName(_guid, tmp) && isPlayerBanished(_guid, type);
}

bool IOBan::isAccountBanished(uint32_t account, uint32_t playerId) const
{
	auto* db = Database::getInstance();
	std::ostringstream query;
	query << "SELECT `expires` FROM `bans` WHERE `type` = " << BAN_ACCOUNT << " AND `value` = " << account;

	if (playerId > 0)
		query << " AND `param` = " << playerId;

	query << " AND `active` = 1 LIMIT 1";

	DBResult* result = db->storeQuery(query.str());
	if (!result)
		return false;

	const int32_t expires = result->getDataInt("expires");
	result->free();

	if (expires <= 0 || expires > static_cast<int32_t>(time(nullptr)))
		return true;

	removeAccountBanishment(account);
	return false;
}

bool IOBan::addIpBanishment(uint32_t ip, int64_t banTime, uint32_t reasonId, const std::string& comment, uint32_t gamemaster, uint32_t mask,
	const std::string& statement) const
{
	if (isIpBanished(ip))
		return false;

	const PlayerVector players = g_game.getPlayersByIP(ip, mask);
	if (!players.empty())
	{
		for (auto* p : players)
		{
			p->kick(true, true);
		}
	}

	auto* db = Database::getInstance();
	std::ostringstream query;
	query << "INSERT INTO `bans` (`id`, `type`, `value`, `param`, `expires`, `added`, `admin_id`, `comment`, `reason`, `statement`) VALUES "
		"(NULL, "
		<< BAN_IP << ", " << ip << ", " << mask << ", " << banTime << ", " << time(nullptr) << ", " << gamemaster << ", "
		<< db->escapeString(comment.c_str()) << ", " << reasonId << ", " << db->escapeString(statement.c_str()) << ")";

	return db->query(query.str());
}

bool IOBan::addPlayerBanishment(uint32_t playerId, int64_t banTime, uint32_t reasonId, ViolationAction_t actionId,
	const std::string& comment, uint32_t gamemaster, PlayerBan_t type, const std::string& statement) const
{
	if (isPlayerBanished(playerId, type))
		return false;

	auto* db = Database::getInstance();
	const std::string query = "INSERT INTO `bans` (`id`, `type`, `value`, `param`, `expires`, `added`, `admin_id`, `comment`, `reason`, "
		"`action`, `statement`) VALUES (NULL, " +
		std::to_string(BAN_PLAYER) + ", " + std::to_string(playerId) + ", " + std::to_string(type) + ", " + std::to_string(banTime) + ", " +
		std::to_string(time(nullptr)) + ", " + std::to_string(gamemaster) + ", " + db->escapeString(comment.c_str()) + ", " +
		std::to_string(reasonId) + ", " + std::to_string(actionId) + ", " + db->escapeString(statement.c_str()) + ")";

	return db->query(query);
}

bool IOBan::addPlayerBanishment(const std::string& name, int64_t banTime, uint32_t reasonId, ViolationAction_t actionId,
	const std::string& comment, uint32_t gamemaster, PlayerBan_t type, const std::string& statement) const
{
	uint32_t _guid;
	std::string tmp = name;
	return IOLoginData::getInstance()->getGuidByName(_guid, tmp) &&
		addPlayerBanishment(_guid, banTime, reasonId, actionId, comment, gamemaster, type, statement);
}

bool IOBan::addAccountBanishment(uint32_t account, int64_t banTime, uint32_t reasonId, ViolationAction_t actionId,
	const std::string& comment, uint32_t gamemaster, uint32_t playerId, const std::string& statement) const
{
	if (isAccountBanished(account))
		return false;

	auto* db = Database::getInstance();
	std::ostringstream query;
	query << "INSERT INTO `bans` (`id`, `type`, `value`, `param`, `expires`, `added`, `admin_id`, `comment`, `reason`, `action`, "
		"`statement`) VALUES (NULL, "
		<< BAN_ACCOUNT << ", " << account << ", " << playerId << ", " << banTime << ", " << time(nullptr) << ", " << gamemaster << ", "
		<< db->escapeString(comment.c_str()) << ", " << reasonId << ", " << actionId << ", " << db->escapeString(statement.c_str())
		<< ")";

	return db->query(query.str());
}

bool IOBan::addNotation(uint32_t account, uint32_t reasonId, const std::string& comment, uint32_t gamemaster, uint32_t playerId,
	const std::string& statement) const
{
	auto* db = Database::getInstance();
	std::ostringstream query;
	query << "INSERT INTO `bans` (`id`, `type`, `value`, `param`, `expires`, `added`, `admin_id`, `comment`, `reason`, `statement`) VALUES "
		"(NULL, "
		<< BAN_NOTATION << ", " << account << ", " << playerId << ", '-1', " << time(nullptr) << ", " << gamemaster << ", "
		<< db->escapeString(comment.c_str()) << ", " << reasonId << ", " << db->escapeString(statement.c_str()) << ")";

	return db->query(query.str());
}

bool IOBan::addStatement(uint32_t playerId, uint32_t reasonId, const std::string& comment, uint32_t gamemaster, int16_t channelId,
	const std::string& statement) const
{
	auto* db = Database::getInstance();
	std::ostringstream query;
	query << "INSERT INTO `bans` (`id`, `type`, `value`, ";

	if (channelId >= 0)
		query << "`param`, ";

	query << "`expires`, `added`, `admin_id`, `comment`, `reason`, `statement`) VALUES (NULL, " << BAN_STATEMENT << ", " << playerId;

	if (channelId >= 0)
		query << ", " << channelId;

	query << ", '-1', " << time(nullptr) << ", " << gamemaster << ", " << db->escapeString(comment.c_str()) << ", " << reasonId << ", "
		<< db->escapeString(statement.c_str()) << ")";

	return db->query(query.str());
}

bool IOBan::addStatement(const std::string& name, uint32_t reasonId, const std::string& comment, uint32_t gamemaster, int16_t channelId,
	const std::string& statement) const
{
	uint32_t _guid;
	std::string tmp = name;
	return IOLoginData::getInstance()->getGuidByName(_guid, tmp) &&
		addStatement(_guid, reasonId, comment, gamemaster, channelId, statement);
}

bool IOBan::removeIpBanishment(uint32_t ip, uint32_t mask) const
{
	auto* db = Database::getInstance();
	std::ostringstream query;

	query << "UPDATE `bans` SET `active` = 0 WHERE `value` = " << ip << " AND `param` = " << mask << " AND `type` = " << BAN_IP
		<< " AND `active` = 1" << db->getUpdateLimiter();

	return db->query(query.str());
}

bool IOBan::removePlayerBanishment(uint32_t guid, PlayerBan_t type) const
{
	auto* db = Database::getInstance();
	std::ostringstream query;

	query << "UPDATE `bans` SET `active` = 0 WHERE `value` = " << guid << " AND `param` = " << type << " AND `type` = " << BAN_PLAYER
		<< " AND `active` = 1" << db->getUpdateLimiter();

	return db->query(query.str());
}

bool IOBan::removePlayerBanishment(const std::string& name, PlayerBan_t type) const
{
	uint32_t _guid;
	std::string tmp = name;
	return IOLoginData::getInstance()->getGuidByName(_guid, tmp) && removePlayerBanishment(_guid, type);
}

bool IOBan::removeAccountBanishment(uint32_t account, uint32_t playerId) const
{
	auto* db = Database::getInstance();
	std::ostringstream query;

	query << "UPDATE `bans` SET `active` = 0 WHERE `value` = " << account;

	if (playerId > 0)
		query << " AND `param` = " << playerId;

	query << " AND `type` = " << BAN_ACCOUNT << " AND `active` = 1" << db->getUpdateLimiter();

	return db->query(query.str());
}

bool IOBan::removeNotations(uint32_t account, uint32_t playerId) const
{
	auto* db = Database::getInstance();
	std::ostringstream query;

	query << "UPDATE `bans` SET `active` = 0 WHERE `value` = " << account;

	if (playerId > 0)
		query << " AND `param` = " << playerId;

	query << " AND `type` = " << BAN_NOTATION << " AND `active` = 1";

	return db->query(query.str());
}

bool IOBan::removeStatements(uint32_t playerId, int16_t channelId) const
{
	auto* db = Database::getInstance();
	std::ostringstream query;

	query << "UPDATE `bans` SET `active` = 0 WHERE `value` = " << playerId;

	if (channelId >= 0)
		query << " AND `param` = " << channelId;

	query << " AND `type` = " << BAN_STATEMENT << " AND `active` = 1";

	return db->query(query.str());
}

bool IOBan::removeStatements(const std::string& name, int16_t channelId) const
{
	uint32_t _guid;
	std::string tmp = name;
	return IOLoginData::getInstance()->getGuidByName(_guid, tmp) && removeStatements(_guid, channelId);
}

uint32_t IOBan::getNotationsCount(uint32_t account, uint32_t playerId) const
{
	auto* db = Database::getInstance();
	std::ostringstream query;

	query << "SELECT COUNT(`id`) AS `count` FROM `bans` WHERE `value` = " << account;

	if (playerId > 0)
		query << " AND `param` = " << playerId;

	query << " AND `type` = " << BAN_NOTATION << " AND `active` = 1";
	DBResult* result = db->storeQuery(query.str());
	if (!result)
		return 0;

	const uint32_t count = result->getDataInt("count");
	result->free();
	return count;
}

uint32_t IOBan::getStatementsCount(uint32_t playerId, int16_t channelId) const
{
	auto* db = Database::getInstance();
	std::ostringstream query;

	query << "SELECT COUNT(`id`) AS `count` FROM `bans` WHERE `value` = " << playerId;

	if (channelId >= 0)
		query << " AND `param` = " << channelId;

	query << " AND `type` = " << BAN_STATEMENT << " AND `active` = 1";
	DBResult* result = db->storeQuery(query.str());
	if (!result)
		return 0;

	const uint32_t count = result->getDataInt("count");
	result->free();
	return count;
}

uint32_t IOBan::getStatementsCount(const std::string& name, int16_t channelId) const
{
	uint32_t _guid;
	std::string tmp = name;
	if (!IOLoginData::getInstance()->getGuidByName(_guid, tmp))
		return 0;

	return getStatementsCount(_guid, channelId);
}

bool IOBan::getData(Ban& ban) const
{
	auto* db = Database::getInstance();
	std::ostringstream query;

	query << "SELECT * FROM `bans` WHERE `value` = " << ban.value;

	if (ban.param != 0)
		query << " AND `param` = " << ban.param;

	if (ban.type != BAN_NONE)
		query << " AND `type` = " << ban.type;

	query << " AND `active` = 1 AND (`expires` > " << time(nullptr) << " OR `expires` <= 0) LIMIT 1";
	DBResult* result = db->storeQuery(query.str());
	if (!result)
		return false;

	ban.id = result->getDataInt("id");
	ban.type = static_cast<Ban_t>(result->getDataInt("type"));
	ban.value = result->getDataInt("value");
	ban.param = result->getDataInt("param");
	ban.expires = result->getDataLong("expires");
	ban.added = result->getDataLong("added");
	ban.adminId = result->getDataInt("admin_id");
	ban.comment = result->getDataString("comment");
	ban.reason = result->getDataInt("reason");
	ban.action = static_cast<ViolationAction_t>(result->getDataInt("action"));
	ban.statement = result->getDataString("statement");

	result->free();
	return true;
}

BansVec IOBan::getList(Ban_t type, uint32_t value, uint32_t param)
{
	auto* db = Database::getInstance();
	std::ostringstream query;

	query << "SELECT * FROM `bans` WHERE ";

	if (value != 0)
		query << "`value` = " << value << " AND ";

	if (param != 0)
		query << "`param` = " << param << " AND ";

	query << "`type` = " << type << " AND `active` = 1 AND (`expires` > " << time(nullptr) << " OR `expires` <= 0)";
	DBResult* result = db->storeQuery(query.str());
	BansVec data;
	if (result)
	{
		Ban tmp;
		do
		{
			tmp.id = result->getDataInt("id");
			tmp.type = static_cast<Ban_t>(result->getDataInt("type"));
			tmp.value = result->getDataInt("value");
			tmp.param = result->getDataInt("param");
			tmp.expires = result->getDataLong("expires");
			tmp.added = result->getDataLong("added");
			tmp.adminId = result->getDataInt("admin_id");
			tmp.comment = result->getDataString("comment");
			tmp.reason = result->getDataInt("reason");
			tmp.action = static_cast<ViolationAction_t>(result->getDataInt("action"));
			tmp.statement = result->getDataString("statement");
			data.push_back(tmp);
		} while (result->next());

		result->free();
	}

	return data;
}

bool IOBan::clearTemporials() const
{
	auto* db = Database::getInstance();
	std::ostringstream query;

	query << "UPDATE `bans` SET `active` = 0 WHERE `expires` <= " << time(nullptr) << " AND `expires` >= 0 AND `active` = 1"
		<< db->getUpdateLimiter();

	return db->query(query.str());
}
