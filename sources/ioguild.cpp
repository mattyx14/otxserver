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

#include "otpch.h"
#include "ioguild.h"
#include "database.h"
#include "player.h"
#include "configmanager.h"
#include "game.h"
#include "chat.h"

extern Chat g_chat;
extern Game g_game;
extern ConfigManager g_config;

class DBResultGuard
{
	DBResult* res;

	public:
		explicit DBResultGuard(DBResult* r) : res(r) {}
		~DBResultGuard()
		{
			if (res)
				res->free();
		}

		DBResult* get() const { return res; }
};

bool IOGuild::getGuildId(uint32_t& id, const std::string& name)
{
	auto db = Database::getInstance();
	std::string query = "SELECT id FROM guilds WHERE name " + db->getStringComparer() + db->escapeString(name) +
		" AND world_id = " + std::to_string(g_config.getNumber(ConfigManager::WORLD_ID)) + " LIMIT 1";

	DBResultGuard result(db->storeQuery(query));
	if (!result.get())
		return false;

	id = result.get()->getDataInt("id");
	return true;
}

bool IOGuild::getGuildById(std::string& name, uint32_t id)
{
	auto db = Database::getInstance();
	std::string query = "SELECT name FROM guilds WHERE id = " + std::to_string(id) +
		" AND world_id = " + std::to_string(g_config.getNumber(ConfigManager::WORLD_ID)) + " LIMIT 1";

	DBResultGuard result(db->storeQuery(query));
	if (!result.get())
		return false;

	name = result.get()->getDataString("name");
	return true;
}

bool IOGuild::swapGuildIdToOwner(uint32_t& value)
{
	auto db = Database::getInstance();
	std::string query = "SELECT ownerid FROM guilds WHERE id = " + std::to_string(value) +
		" AND world_id = " + std::to_string(g_config.getNumber(ConfigManager::WORLD_ID)) + " LIMIT 1";

	DBResultGuard result(db->storeQuery(query));
	if (!result.get())
		return false;

	value = result.get()->getDataInt("ownerid");
	return true;
}

bool IOGuild::guildExists(uint32_t guild)
{
	auto db = Database::getInstance();
	std::string query = "SELECT id FROM guilds WHERE id = " + std::to_string(guild) +
		" AND world_id = " + std::to_string(g_config.getNumber(ConfigManager::WORLD_ID)) + " LIMIT 1";

	DBResultGuard result(db->storeQuery(query));
	return result.get() != nullptr;
}

uint32_t IOGuild::getRankIdByName(uint32_t guild, const std::string& name)
{
	auto db = Database::getInstance();
	std::string query = "SELECT id FROM guild_ranks WHERE guild_id = " + std::to_string(guild) + " AND name " + db->getStringComparer() +
		db->escapeString(name) + " LIMIT 1";

	DBResultGuard result(db->storeQuery(query));
	if (!result.get())
		return 0;

	return result.get()->getDataInt("id");
}

bool IOGuild::getRankEx(uint32_t& id, std::string& name, uint32_t guild, GuildLevel_t level)
{
	auto db = Database::getInstance();
	std::string query =
		"SELECT id, name FROM guild_ranks WHERE guild_id = " + std::to_string(guild) + " AND level = " + std::to_string(level);

	if (id)
		query += " AND id = " + std::to_string(id);
	else
		query += " ORDER BY is_default DESC, id ASC";

	query += " LIMIT 1";

	DBResultGuard result(db->storeQuery(query));
	if (!result.get())
		return false;

	name = result.get()->getDataString("name");
	if (!id)
		id = result.get()->getDataInt("id");

	return true;
}

GuildCreateResult IOGuild::createGuild(Player* player)
{
	auto db = Database::getInstance();
	if (!player || player->isRemoved() || player->getGuildId())
		return GUILD_CREATE_FAILED;

	DBResultGuard tables(
		db->storeQuery("SELECT COUNT(*) AS `valid` FROM information_schema.TABLES WHERE TABLE_SCHEMA = DATABASE() "
			"AND TABLE_NAME IN ('guilds', 'guild_ranks', 'players') AND TABLE_TYPE = 'BASE TABLE' AND ENGINE = 'InnoDB'"));
	if (!tables.get() || tables.get()->getDataLong("valid") != 3)
	{
		std::clog << "[Error - IOGuild::createGuild] Guild and player tables must exist and use InnoDB." << std::endl;
		return GUILD_CREATE_FAILED;
	}

	DBTransaction transaction(db);
	if (!transaction.begin())
	{
		std::clog << "[Error - IOGuild::createGuild] Cannot begin guild creation transaction." << std::endl;
		return GUILD_CREATE_FAILED;
	}

	const uint32_t worldId = static_cast<uint32_t>(g_config.getNumber(ConfigManager::WORLD_ID));
	DBResultGuard buyer(db->storeQuery("SELECT id FROM players WHERE id = " + std::to_string(player->getGUID()) +
		" AND world_id = " + std::to_string(worldId) + " AND deleted = 0 AND rank_id = 0 FOR UPDATE"));
	if (!buyer.get())
	{
		std::clog << "[Error - IOGuild::createGuild] Cannot lock an eligible guild founder " << player->getGUID() << '.' << std::endl;
		return GUILD_CREATE_FAILED;
	}

	std::string insert = "INSERT INTO guilds (id, world_id, name, ownerid, creationdata, motd, checkdata) VALUES (NULL, " +
		std::to_string(worldId) + ", " + db->escapeString(player->getGuildName()) + ", " +
		std::to_string(player->getGUID()) + ", " + std::to_string(time(nullptr)) + ", " +
		db->escapeString("Welcome to the guild!") + ", 0)";

	if (!db->query(insert))
	{
		std::clog << "[Error - IOGuild::createGuild] Cannot insert guild for player " << player->getGUID() << '.' << std::endl;
		return GUILD_CREATE_FAILED;
	}

	const uint64_t insertedId = db->getLastInsertId();
	if (!insertedId || insertedId > static_cast<uint64_t>(std::numeric_limits<int32_t>::max()))
	{
		std::clog << "[Error - IOGuild::createGuild] Invalid inserted guild ID." << std::endl;
		return GUILD_CREATE_FAILED;
	}

	const uint32_t guildId = static_cast<uint32_t>(insertedId);
	DBResultGuard ranks(db->storeQuery("SELECT COUNT(DISTINCT level) AS `levels` FROM guild_ranks WHERE guild_id = " +
		std::to_string(guildId) + " AND level IN (1, 2, 3)"));
	if (!ranks.get() || ranks.get()->getDataLong("levels") != 3)
	{
		std::clog << "[Error - IOGuild::createGuild] Missing default ranks for guild " << guildId << '.' << std::endl;
		return GUILD_CREATE_FAILED;
	}

	DBResultGuard leader(
		db->storeQuery("SELECT id, name FROM guild_ranks WHERE guild_id = " + std::to_string(guildId) + " AND level = 3 LIMIT 1"));
	if (!leader.get())
	{
		std::clog << "[Error - IOGuild::createGuild] Cannot read leader rank for guild " << guildId << '.' << std::endl;
		return GUILD_CREATE_FAILED;
	}

	const int64_t rankValue = leader.get()->getDataLong("id");
	if (rankValue <= 0 || rankValue > std::numeric_limits<int32_t>::max())
	{
		std::clog << "[Error - IOGuild::createGuild] Invalid leader rank for guild " << guildId << '.' << std::endl;
		return GUILD_CREATE_FAILED;
	}

	const uint32_t rankId = static_cast<uint32_t>(rankValue);
	const std::string rankName = leader.get()->getDataString("name");

	if (!db->query("UPDATE players SET rank_id = " + std::to_string(rankId) + " WHERE id = " + std::to_string(player->getGUID()) +
		db->getUpdateLimiter()))
	{
		std::clog << "[Error - IOGuild::createGuild] Cannot assign the guild leader." << std::endl;
		return GUILD_CREATE_FAILED;
	}

	bool rolledBack = false;
	if (!transaction.commit(&rolledBack))
	{
		std::clog << "[Error - IOGuild::createGuild] Commit outcome uncertain for guild " << guildId
			<< "; stop the world and verify the database before further saves." << std::endl;
		return GUILD_CREATE_UNCERTAIN;
	}

	player->setGuildMembership(guildId, rankId, GUILDLEVEL_LEADER, rankName);
	player->invitationsList.clear();
	return GUILD_CREATE_SUCCESS;
}

bool IOGuild::joinGuild(Player* player, uint32_t guildId, bool creation)
{
	auto db = Database::getInstance();
	std::string query = "SELECT id FROM guild_ranks WHERE guild_id = " + std::to_string(guildId) +
		" AND level = " + (creation ? "3" : "1") + " ORDER BY is_default DESC, id ASC LIMIT 1";

	DBResultGuard result(db->storeQuery(query));
	if (!result.get())
		return false;

	const uint32_t rankId = result.get()->getDataInt("id");

	std::string guildName;
	if (!creation)
	{
		std::string q2 = "SELECT name FROM guilds WHERE id = " + std::to_string(guildId) +
			" AND world_id = " + std::to_string(g_config.getNumber(ConfigManager::WORLD_ID)) + " LIMIT 1";

		DBResultGuard res2(db->storeQuery(q2));
		if (!res2.get())
			return false;

		guildName = res2.get()->getDataString("name");
	}

	std::string update = "UPDATE players SET rank_id = " + std::to_string(rankId) + " WHERE id = " + std::to_string(player->getGUID()) +
		db->getUpdateLimiter();

	if (!db->query(update))
		return false;

	player->setGuildId(guildId);
	GuildLevel_t level = creation ? GUILDLEVEL_LEADER : GUILDLEVEL_MEMBER;

	if (!creation)
		player->setGuildName(guildName);

	player->setGuildLevel(level, rankId);
	player->invitationsList.clear();
	return true;
}

bool IOGuild::hasGuild(uint32_t guid)
{
	auto db = Database::getInstance();
	std::string query = "SELECT rank_id FROM players WHERE id = " + std::to_string(guid) + " LIMIT 1";

	DBResultGuard result(db->storeQuery(query));
	if (!result.get())
		return false;

	return result.get()->getDataInt("rank_id") != 0;
}

uint32_t IOGuild::getGuildId(uint32_t guid)
{
	auto db = Database::getInstance();
	std::string query = "SELECT guild_ranks.guild_id FROM players, guild_ranks WHERE players.id = " + std::to_string(guid) +
		" AND guild_ranks.id = players.rank_id LIMIT 1";

	DBResultGuard result(db->storeQuery(query));
	if (!result.get())
		return 0;

	return result.get()->getDataInt("guild_id");
}

GuildLevel_t IOGuild::getGuildLevel(uint32_t guid)
{
	auto db = Database::getInstance();
	std::string query = "SELECT guild_ranks.level FROM players, guild_ranks WHERE players.id = " + std::to_string(guid) +
		" AND guild_ranks.id = players.rank_id LIMIT 1";

	DBResultGuard result(db->storeQuery(query));
	if (!result.get())
		return GUILDLEVEL_NONE;

	return static_cast<GuildLevel_t>(result.get()->getDataInt("level"));
}

std::string IOGuild::getMotd(uint32_t guild)
{
	auto db = Database::getInstance();
	std::string query = "SELECT motd FROM guilds WHERE id = " + std::to_string(guild) +
		" AND world_id = " + std::to_string(g_config.getNumber(ConfigManager::WORLD_ID)) + " LIMIT 1";

	DBResultGuard result(db->storeQuery(query));
	if (!result.get())
		return "";

	return result.get()->getDataString("motd");
}

void IOGuild::checkWars()
{
	if (!g_config.getBool(ConfigManager::EXTERNAL_GUILD_WARS_MANAGEMENT))
		return;

	auto db = Database::getInstance();
	std::ostringstream s;
	const uint32_t tmpInterval = static_cast<uint32_t>(EVENT_WARSINTERVAL / 1000) + 10;

	std::string query = "SELECT g.name AS guild_name, e.name AS enemy_name, guild_wars.frags AS frags "
		"FROM guild_wars "
		"LEFT JOIN guilds AS g ON guild_wars.guild_id = g.id "
		"LEFT JOIN guilds AS e ON guild_wars.enemy_id = e.id "
		"WHERE (begin > 0 AND (begin + " +
		std::to_string(tmpInterval) +
		") > UNIX_TIMESTAMP()) "
		"AND status IN (0, 6)";

	DBResultGuard result(db->storeQuery(query));
	if (result.get())
	{
		do
		{
			s << result.get()->getDataString("guild_name") << " has invited " << result.get()->getDataString("enemy_name")
				<< " to war till " << result.get()->getDataInt("frags") << " frags.";
			g_game.broadcastMessage(s.str(), MSG_EVENT_ADVANCE);
			s.str("");
			s.clear();
		} while (result.get()->next());
	}

	db->query("UPDATE guild_wars SET begin = UNIX_TIMESTAMP(), "
		"end = ((end - begin) + UNIX_TIMESTAMP()), status = 1 WHERE status = 6");

	query = "SELECT g.name AS guild_name, e.name AS enemy_name, g.id AS guild_id, e.id AS enemy_id, guild_wars.* "
		"FROM guild_wars "
		"LEFT JOIN guilds AS g ON guild_wars.guild_id = g.id "
		"LEFT JOIN guilds AS e ON guild_wars.enemy_id = e.id "
		"WHERE (begin > 0 AND (begin + " +
		std::to_string(tmpInterval) +
		") > UNIX_TIMESTAMP()) "
		"AND status = 1";

	result = DBResultGuard(db->storeQuery(query));
	if (result.get())
	{
		do
		{
			s << result.get()->getDataString("enemy_name") << " accepted " << result.get()->getDataString("guild_name")
				<< " invitation to war.";
			g_game.broadcastMessage(s.str(), MSG_EVENT_ADVANCE);
			s.str("");
			s.clear();

			War_t tmp;
			tmp.war = result.get()->getDataInt("id");
			tmp.ids[WAR_GUILD] = result.get()->getDataInt("guild_id");
			tmp.ids[WAR_ENEMY] = result.get()->getDataInt("enemy_id");

			for (auto& it : Player::autoList)
			{
				if (it.second->isRemoved())
					continue;

				bool update = false;
				if (it.second->getGuildId() == tmp.ids[WAR_GUILD])
				{
					tmp.type = WAR_ENEMY;
					it.second->addEnemy(tmp.ids[WAR_ENEMY], tmp);
					update = true;
				}
				else if (it.second->getGuildId() == tmp.ids[WAR_ENEMY])
				{
					tmp.type = WAR_GUILD;
					it.second->addEnemy(tmp.ids[WAR_GUILD], tmp);
					update = true;
				}

				if (update)
					g_game.updateCreatureEmblem(it.second);
			}
		} while (result.get()->next());
	}

	query = "SELECT g.name AS guild_name, e.name AS enemy_name "
		"FROM guild_wars "
		"LEFT JOIN guilds AS g ON guild_wars.guild_id = g.id "
		"LEFT JOIN guilds AS e ON guild_wars.enemy_id = e.id "
		"WHERE (end > 0 AND (end + " +
		std::to_string(tmpInterval) +
		") > UNIX_TIMESTAMP()) "
		"AND status = 2";

	result = DBResultGuard(db->storeQuery(query));
	if (result.get())
	{
		do
		{
			s << result.get()->getDataString("enemy_name") << " rejected " << result.get()->getDataString("guild_name")
				<< " invitation to war.";
			g_game.broadcastMessage(s.str(), MSG_EVENT_ADVANCE);
			s.str("");
			s.clear();
		} while (result.get()->next());
	}

	query = "SELECT g.name AS guild_name, e.name AS enemy_name "
		"FROM guild_wars "
		"LEFT JOIN guilds AS g ON guild_wars.guild_id = g.id "
		"LEFT JOIN guilds AS e ON guild_wars.enemy_id = e.id "
		"WHERE (end > 0 AND (end + " +
		std::to_string(tmpInterval) +
		") > UNIX_TIMESTAMP()) "
		"AND status = 3";

	result = DBResultGuard(db->storeQuery(query));
	if (result.get())
	{
		do
		{
			s << result.get()->getDataString("guild_name") << " canceled invitation to a war with "
				<< result.get()->getDataString("enemy_name") << ".";
			g_game.broadcastMessage(s.str(), MSG_EVENT_ADVANCE);
			s.str("");
			s.clear();
		} while (result.get()->next());
	}

	query = "SELECT g.name AS guild_name, e.name AS enemy_name, guild_wars.status AS status, "
		"g.id AS guild_id, e.id AS enemy_id, guild_wars.* "
		"FROM guild_wars "
		"LEFT JOIN guilds AS g ON guild_wars.guild_id = g.id "
		"LEFT JOIN guilds AS e ON guild_wars.enemy_id = e.id "
		"WHERE (end > 0 AND (end + " +
		std::to_string(tmpInterval) +
		") > UNIX_TIMESTAMP()) "
		"AND status IN (7,8)";

	result = DBResultGuard(db->storeQuery(query));
	if (result.get())
	{
		do
		{
			if (result.get()->getDataInt("status") == 7)
				s << result.get()->getDataString("guild_name") << " has mend fences with " << result.get()->getDataString("enemy_name")
					<< ".";
			else
				s << result.get()->getDataString("guild_name") << " has ended up a war with " << result.get()->getDataString("enemy_name")
					<< ".";

			War_t tmp;
			tmp.war = result.get()->getDataInt("id");
			tmp.ids[WAR_GUILD] = result.get()->getDataInt("guild_id");
			tmp.ids[WAR_ENEMY] = result.get()->getDataInt("enemy_id");
			tmp.names[WAR_GUILD] = result.get()->getDataString("guild_name");
			tmp.names[WAR_ENEMY] = result.get()->getDataString("enemy_name");
			tmp.frags[WAR_GUILD] = result.get()->getDataInt("guild_kills");
			tmp.frags[WAR_ENEMY] = result.get()->getDataInt("enemy_kills");
			tmp.payment = result.get()->getDataLong("payment");
			finishWar(tmp, false);

			g_game.broadcastMessage(s.str(), MSG_EVENT_ADVANCE);
			s.str("");
			s.clear();
		} while (result.get()->next());
	}
}

void IOGuild::checkEndingWars()
{
	auto db = Database::getInstance();
	const auto now = time(nullptr);

	std::string query = "SELECT id, guild_id, enemy_id, guild_kills, enemy_kills, payment "
		"FROM guild_wars WHERE status IN (1,4) AND end > 0 AND end < " +
		std::to_string(now);

	DBResultGuard result(db->storeQuery(query));
	if (!result.get())
		return;

	War_t tmp;
	do
	{
		tmp.war = result.get()->getDataInt("id");
		tmp.ids[WAR_GUILD] = result.get()->getDataInt("guild_id");
		tmp.ids[WAR_ENEMY] = result.get()->getDataInt("enemy_id");
		tmp.frags[WAR_GUILD] = result.get()->getDataInt("guild_kills");
		tmp.frags[WAR_ENEMY] = result.get()->getDataInt("enemy_kills");
		tmp.payment = result.get()->getDataLong("payment");
		finishWar(tmp, false);
	} while (result.get()->next());
}

bool IOGuild::updateWar(War_t& war)
{
	auto db = Database::getInstance();
	std::string query = "SELECT g.name AS guild_name, e.name AS enemy_name, w.* "
		"FROM guild_wars w "
		"LEFT JOIN guilds g ON w.guild_id = g.id "
		"LEFT JOIN guilds e ON w.enemy_id = e.id "
		"WHERE w.id = " +
		std::to_string(war.war);

	DBResultGuard result(db->storeQuery(query));
	if (!result.get())
		return false;

	war.ids[WAR_GUILD] = result.get()->getDataInt("guild_id");
	war.ids[WAR_ENEMY] = result.get()->getDataInt("enemy_id");
	war.names[WAR_GUILD] = result.get()->getDataString("guild_name");
	war.names[WAR_ENEMY] = result.get()->getDataString("enemy_name");
	war.frags[WAR_GUILD] = result.get()->getDataInt("guild_kills");
	war.frags[WAR_ENEMY] = result.get()->getDataInt("enemy_kills");
	war.frags[war.type]++;
	war.limit = result.get()->getDataInt("frags");
	war.payment = result.get()->getDataInt("payment");

	if (war.frags[WAR_GUILD] >= war.limit || war.frags[WAR_ENEMY] >= war.limit)
	{
		auto finish = [this, war]()
		{
			finishWar(war, true);
		};
		g_scheduler.addEvent(createSchedulerTask(1000, std::move(finish)));
		return true;
	}

	std::string update = "UPDATE guild_wars SET guild_kills = " + std::to_string(war.frags[WAR_GUILD]) +
		", enemy_kills = " + std::to_string(war.frags[WAR_ENEMY]) + " WHERE id = " + std::to_string(war.war);

	return db->query(update);
}

void IOGuild::finishWar(War_t war, bool finished)
{
	auto db = Database::getInstance();
	const auto now = time(nullptr);

	if (!finished)
	{
		if (war.frags[WAR_ENEMY] > war.frags[WAR_GUILD])
			war.type = WAR_ENEMY;
		else
			war.type = WAR_GUILD;
	}

	if (war.payment > 0)
	{
		std::string balance = "UPDATE guilds SET balance = balance + " + std::to_string(war.payment << 1) +
			" WHERE id = " + std::to_string(war.ids[war.type]);
		db->query(balance);
	}

	std::string update = "UPDATE guild_wars SET ";

	if (finished)
		update += "guild_kills = " + std::to_string(war.frags[WAR_GUILD]) + ", enemy_kills = " + std::to_string(war.frags[WAR_ENEMY]) + ",";

	update += " end = " + std::to_string(now) + ", status = 5 WHERE id = " + std::to_string(war.war);

	db->query(update);

	for (auto& it : Player::autoList)
	{
		if (it.second->isRemoved())
			continue;

		bool updateEmblem = false;
		if (it.second->getGuildId() == war.ids[WAR_GUILD])
		{
			it.second->removeEnemy(war.ids[WAR_ENEMY]);
			updateEmblem = true;
		}
		else if (it.second->getGuildId() == war.ids[WAR_ENEMY])
		{
			it.second->removeEnemy(war.ids[WAR_GUILD]);
			updateEmblem = true;
		}

		if (updateEmblem)
			g_game.updateCreatureEmblem(it.second);
	}

	if (finished)
	{
		std::ostringstream s;
		const uint32_t opponentIndex = (war.type == WAR_GUILD ? WAR_ENEMY : WAR_GUILD);
		s << war.names[war.type] << " has just won the war against " << war.names[opponentIndex] << ".";
		g_game.broadcastMessage(s.str(), MSG_EVENT_ADVANCE);
	}
}

void IOGuild::frag(Player* player, uint64_t deathId, const DeathList& list, bool score)
{
	auto db = Database::getInstance();
	War_t war;
	std::ostringstream s;

	for (auto it = list.begin(); it != list.end();)
	{
		if (score)
		{
			if (it->isLast())
				war = it->getWar();
		}
		else if (!war.war)
		{
			war = it->getWar();
		}

		Creature* creature = it->getKillerCreature();
		if (it != list.begin())
		{
			++it;
			if (it == list.end())
				s << " and ";
			else
				s << ", ";
		}
		else
		{
			++it;
		}

		s << creature->getName();
	}

	if (!war.ids[war.type])
		return;

	const std::string killers = s.str();
	s.str("");
	s.clear();

	if (auto channel = g_chat.getChannel(player, CHANNEL_GUILD))
	{
		s << "Guild member " << player->getName() << " was killed by " << killers << ".";
		if (score)
		{
			s << " The new score is " << war.frags[war.type == WAR_GUILD] << ":" << war.frags[war.type] << " frags (limit " << war.limit
				<< ").";
		}

		channel->talk("", MSG_GAMEMASTER_CHANNEL, s.str());
	}

	s.str("");
	s.clear();

	if (auto channel = g_chat.getChannel(list[0].getKillerCreature()->getPlayer(), CHANNEL_GUILD))
	{
		s << "Opponent " << player->getName() << " was killed by " << killers << ".";
		if (score)
		{
			s << " The new score is " << war.frags[war.type] << ":" << war.frags[war.type == WAR_GUILD] << " frags (limit " << war.limit
				<< ").";
		}

		channel->talk("", MSG_CHANNEL_HIGHLIGHT, s.str());
	}

	std::string insert = "INSERT INTO guild_kills (guild_id, war_id, death_id) VALUES (" + std::to_string(war.ids[war.type]) + ", " +
		std::to_string(war.war) + ", " + std::to_string(deathId) + ")";

	db->query(insert);
}
