/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * IOGuild system: database-backed guild management.
 * Provides queries and operations for guilds, ranks, and membership.
 * Supports creation, loading, updating, and removal of guild data,
 * ensuring persistence and consistency across the server.
 */

#ifndef OTX_IOGUILD_H
#define OTX_IOGUILD_H

#include "otsystem.h"
#include "enums.h"

struct DeathEntry;
using DeathList = std::vector<DeathEntry>;

class Player;

enum GuildCreateResult
{
	GUILD_CREATE_SUCCESS,
	GUILD_CREATE_FAILED,
	GUILD_CREATE_UNCERTAIN
};

class IOGuild
{
	public:
		virtual ~IOGuild() {}

		static IOGuild* getInstance()
		{
			static IOGuild instance;
			return &instance;
		}

		bool guildExists(uint32_t guild);
		GuildCreateResult createGuild(Player* player);

		std::string getMotd(uint32_t guild);

		GuildLevel_t getGuildLevel(uint32_t guid);

		bool joinGuild(Player* player, uint32_t guildId, bool creation = false);

		bool hasGuild(uint32_t guid);

		bool getGuildId(uint32_t& id, const std::string& name);
		bool getGuildById(std::string& name, uint32_t id);

		uint32_t getRankIdByName(uint32_t guild, const std::string& name);
		bool getRankEx(uint32_t& id, std::string& name, uint32_t guild, GuildLevel_t level);

		uint32_t getGuildId(uint32_t guid);

		bool swapGuildIdToOwner(uint32_t& value);

		void checkWars();
		void checkEndingWars();
		bool updateWar(War_t& war);
		void finishWar(War_t war, bool finished);
		void frag(Player* player, uint64_t deathId, const DeathList& list, bool score);

	private:
		IOGuild() {}
};

#endif // OTX_IOGUILD_H
