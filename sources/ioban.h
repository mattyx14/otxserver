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

#ifndef OTX_IOBAN_H
#define OTX_IOBAN_H
#include "otsystem.h"
#include "enums.h"

enum Ban_t
{
	BAN_NONE = 0,
	BAN_IP = 1,
	BAN_PLAYER = 2,
	BAN_ACCOUNT = 3,
	BAN_NOTATION = 4,
	BAN_STATEMENT = 5
};

enum PlayerBan_t
{
	PLAYERBAN_NONE = 0,
	PLAYERBAN_REPORT = 1,
	PLAYERBAN_LOCK = 2,
	PLAYERBAN_BANISHMENT = 3
};

struct Ban
{
	Ban_t type;
	ViolationAction_t action;
	uint32_t id, value, param, added, adminId, reason;
	int32_t expires;
	std::string comment, statement;

	Ban()
	{
		type = BAN_NONE;
		action = ACTION_PLACEHOLDER;
		id = value = param = added = adminId = reason = expires = 0;
	}
};

typedef std::vector<Ban> BansVec;

class IOBan
{
	protected:
		IOBan() {}

	public:
		virtual ~IOBan() {}

		static IOBan* getInstance()
		{
			static IOBan instance;
			return &instance;
		}

		bool isIpBanished(uint32_t ip, uint32_t mask = 0xFFFFFFFF) const;
		bool isPlayerBanished(uint32_t guid, PlayerBan_t type) const;
		bool isPlayerBanished(const std::string& name, PlayerBan_t type) const;
		bool isAccountBanished(uint32_t account, uint32_t playerId = 0) const;

		bool addIpBanishment(uint32_t ip, int64_t banTime, uint32_t reasonId, const std::string& comment, uint32_t gamemaster,
			uint32_t mask = 0xFFFFFFFF, const std::string& statement = "") const;
		bool addPlayerBanishment(uint32_t playerId, int64_t banTime, uint32_t reasonId, ViolationAction_t actionId,
			const std::string& comment, uint32_t gamemaster, PlayerBan_t type, const std::string& statement = "") const;
		bool addPlayerBanishment(const std::string& name, int64_t banTime, uint32_t reasonId, ViolationAction_t actionId,
			const std::string& comment, uint32_t gamemaster, PlayerBan_t type, const std::string& statement = "") const;
		bool addAccountBanishment(uint32_t account, int64_t banTime, uint32_t reasonId, ViolationAction_t actionId,
			const std::string& comment, uint32_t gamemaster, uint32_t playerId, const std::string& statement = "") const;
		bool addNotation(uint32_t account, uint32_t reasonId, const std::string& comment, uint32_t gamemaster, uint32_t playerId,
			const std::string& statement = "") const;
		bool addStatement(uint32_t playerId, uint32_t reasonId, const std::string& comment, uint32_t gamemaster, int16_t channelId = -1,
			const std::string& statement = "") const;
		bool addStatement(const std::string& name, uint32_t reasonId, const std::string& comment, uint32_t gamemaster,
			int16_t channelId = -1, const std::string& statement = "") const;

		bool removeIpBanishment(uint32_t ip, uint32_t mask = 0xFFFFFFFF) const;
		bool removePlayerBanishment(uint32_t guid, PlayerBan_t type) const;
		bool removePlayerBanishment(const std::string& name, PlayerBan_t type) const;
		bool removeAccountBanishment(uint32_t account, uint32_t playerId = 0) const;
		bool removeNotations(uint32_t account, uint32_t playerId = 0) const;
		bool removeStatements(uint32_t playerId, int16_t channelId = -1) const;
		bool removeStatements(const std::string& name, int16_t channelId = -1) const;

		bool getData(Ban& ban) const;
		std::vector<Ban> getList(Ban_t type, uint32_t value = 0, uint32_t param = 0);

		uint32_t getNotationsCount(uint32_t account, uint32_t playerId = 0) const;
		uint32_t getStatementsCount(uint32_t playerId, int16_t channelId = -1) const;
		uint32_t getStatementsCount(const std::string& name, int16_t channelId = -1) const;

		bool clearTemporials() const;
};

#endif // OTX_IOBAN_H
