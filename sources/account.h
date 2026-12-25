/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Account system: player account data, character lists,
 * and login server integration.
 */

#ifndef OTX_ACCOUNT_H
#define OTX_ACCOUNT_H

#include "otsystem.h"

class GameServer;

struct Character
{
	Character() = default;

	Character(const std::string& _name, GameServer* _server, int8_t _status) :
		name(_name),
		server(_server),
		status(_status)
	{
	}

	std::string name;
	GameServer* server = nullptr;
	int8_t status = 0;
};

using Characters = std::map<std::string, Character>;

class Account
{
	public:
		Account() = default;
		virtual ~Account() = default;

		uint16_t premiumDays = 0;
		uint16_t warnings = 0;

		uint32_t number = 0;
		uint32_t lastDay = 0;

		std::string name;
		std::string password;
		std::string recoveryKey;
		std::string salt;

		Characters charList;
};

#endif // OTX_ACCOUNT_H