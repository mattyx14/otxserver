/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Main server bootstrap and lifecycle management.
 * Responsible for initializing core subsystems, loading configuration,
 * starting network services, and controlling the main execution flow.
 *
 * This file serves as the primary entry point of the application,
 * coordinating startup, shutdown, and global error handling for
 * all engine components.
 */

#include "otpch.h"
#include "xtea.h"
#include "crashsave.h"
#include "runtimepaths.h"
#include "otsystem.h"

#include <signal.h>
#include <iostream>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <cstdlib>
#include <ctime>
#include <exception>
#include <atomic>
#include <mutex>
#include <condition_variable>
#include <cstdio>

#if !defined(_WIN32)
#include <unistd.h>
#include <termios.h>
#include <sys/socket.h>
#include <sys/resource.h>
#else
#include <winsock2.h>
#include <ws2tcpip.h>
#include <conio.h>
#include <dbghelp.h>
#pragma comment(lib, "Dbghelp.lib")
#endif
#include "rsa.h"
#include "server.h"
#include "gameservers.h"
#include "networkmessage.h"
#include "game.h"
#include "chat.h"
#include "tools.h"
#include "protocollogin.h"
#include "protocolgame.h"
#include "status.h"
#include "configmanager.h"
#include "scriptmanager.h"
#include "databasemanager.h"
#include "reviewlock.h"
#include "iologindata.h"
#include "ioban.h"
#include "outfit.h"
#include "vocation.h"
#include "group.h"
#include "quests.h"
#include "raids.h"
#include "monsters.h"
#include "textlogger.h"
#if defined(_WIN32) && defined(OTX_ENABLE_WINDOWS_GUI)
#include "serialreviewplan.h"
#include "windows_gui.h"
#include "windows_console_commands.h"
#include "windows_console_streams.h"
#include "windows_managed_worlds.h"
#include "windows_interface_mode.h"
#include "windows_window_focus.h"
#endif
#include "player.h"

#if defined(_WIN32)
std::string getCrashBuildName()
{
	char modulePath[MAX_PATH] = {};
	if (GetModuleFileNameA(nullptr, modulePath, MAX_PATH) == 0)
	{
		return "unknown";
	}

	std::string name(modulePath);
	const std::string::size_type separator = name.find_last_of("\\/");
	if (separator != std::string::npos)
	{
		name.erase(0, separator + 1);
	}

	const std::string::size_type extension = name.rfind(".exe");
	if (extension != std::string::npos)
	{
		name.erase(extension);
	}

	return name;
}
#endif

Dispatcher g_dispatcher;
Scheduler g_scheduler;
Stats g_stats;
RSA g_RSA;
ConfigManager g_config;
Game g_game;
Chat g_chat;
Monsters g_monsters;
Npcs g_npcs;

// Shutdown state flags
bool g_serverFullyLoaded = false;
bool g_shutdownAlreadySaved = false;
std::atomic<bool> g_shuttingDown{false};
std::atomic<bool> g_startupConfigurationRejected{false};
std::atomic<bool> g_startupComplete{false};
std::atomic<bool> g_serialReviewFinished{false};

#if defined(_WIN32) && defined(OTX_ENABLE_WINDOWS_GUI)
std::atomic<bool> g_consoleMode{false};
std::atomic<bool> g_consoleShutdownRequested{false};
std::atomic<bool> g_consoleShutdownComplete{false};
std::atomic<DWORD> g_startupPromptThread{0};
#endif

#if defined(_WIN32) && defined(OTX_ENABLE_WINDOWS_GUI)
namespace
{
std::string runtimePresencePath;
std::atomic<bool> runtimePresenceStop{false};
std::thread runtimePresenceThread;
std::atomic<bool> environmentWatcherStop{false};
std::mutex worldProcessLock;
WindowsManagedWorlds worldProcesses;
std::atomic<bool> environmentShutdownStarted{false};

uint64_t processCreationTime(HANDLE process)
{
	FILETIME creationTime = {}, exitTime = {}, kernelTime = {}, userTime = {};
	if (!GetProcessTimes(process, &creationTime, &exitTime, &kernelTime, &userTime))
		return 0;

	ULARGE_INTEGER value = {};
	value.LowPart = creationTime.dwLowDateTime;
	value.HighPart = creationTime.dwHighDateTime;
	return value.QuadPart;
}

void removeRuntimePresence()
{
	if (!runtimePresencePath.empty())
		std::remove(runtimePresencePath.c_str());
}

bool isWorldPresenceActive(uint32_t worldId)
{
	const std::string fileName = RuntimePaths::heartbeat("world_" + std::to_string(worldId) + ".heartbeat");
	std::ifstream stream(fileName);
	unsigned long processId = 0;
	int32_t recordedWorldId = 0;
	uint64_t recordedCreationTime = 0;
	stream >> processId;
	stream >> recordedWorldId;
	stream >> recordedCreationTime;
	if (!processId || recordedWorldId != static_cast<int32_t>(worldId) || !recordedCreationTime)
	{
		std::remove(fileName.c_str());
		return false;
	}

	HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, processId);
	if (!process)
	{
		std::remove(fileName.c_str());
		return false;
	}
	DWORD exitCode = STILL_ACTIVE;
	GetExitCodeProcess(process, &exitCode);
	const uint64_t currentCreationTime = processCreationTime(process);
	CloseHandle(process);
	if (exitCode != STILL_ACTIVE || currentCreationTime != recordedCreationTime)
		std::remove(fileName.c_str());
	return exitCode == STILL_ACTIVE && currentCreationTime == recordedCreationTime;
}

std::vector<WindowsGui::WorldInfo> getWorldPresenceStates()
{
	std::vector<WindowsGui::WorldInfo> states;
	const GameServers* gameServers = GameServers::getInstance();
	for (auto it = gameServers->getFirstServer(); it != gameServers->getLastServer(); ++it)
		states.push_back({it->first, it->second->getName(), isWorldPresenceActive(it->first)});

	return states;
}

bool requestEnvironmentShutdown()
{
	std::lock_guard<std::mutex> lock(worldProcessLock);
	std::ofstream request(std::string(RuntimePaths::Root) + "/shutdown.request", std::ios::trunc);
	HANDLE currentProcess = GetCurrentProcess();
	const uint64_t creationTime = processCreationTime(currentProcess);
	request << GetCurrentProcessId() << "\n" << creationTime << "\n";
	request.close();
	if (!request || !creationTime)
		return false;

	environmentShutdownStarted.store(true);
	return true;
}

struct SerialReviewItem
{
	std::string source, serialHex, attributesHex, playerName, guildName;
	int64_t ownerId = 0, worldId = 0, tileId = 0, sid = 0, pid = 0;
	int64_t itemType = 0, count = 0, playerId = 0, accountId = 0, playerWorld = 0;
	int64_t houseId = 0, houseOwner = 0;
	bool houseGuild = false;
};

bool reviewScalar(Database* db, const std::string& sql, int64_t& value)
{
	DBResult* result = db->storeQuery(sql);
	if (!result)
		return false;
	value = result->getDataLong("value");
	result->free();
	return true;
}

bool isReviewHex(const std::string& text)
{
	if (text.size() % 2 != 0)
		return false;
	for (char c : text)
		if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'F')))
			return false;
	return true;
}

std::string serialReviewScope(const SerialReviewItem& item)
{
	return item.source == "tile_items" ?
		"world_id = " + std::to_string(item.worldId) + " AND tile_id = " + std::to_string(item.tileId) :
		"player_id = " + std::to_string(item.ownerId);
}

std::string serialReviewSnapshot(const SerialReviewItem& item)
{
	return serialReviewScope(item) + " AND sid = " + std::to_string(item.sid) + " AND pid = " + std::to_string(item.pid) +
		" AND itemtype = " + std::to_string(item.itemType) + " AND count = " + std::to_string(item.count) +
		" AND BINARY serial = UNHEX('" + item.serialHex + "') AND BINARY attributes = UNHEX('" + item.attributesHex + "')";
}

bool serialReviewOwnerMatches(Database* db, const SerialReviewItem& item)
{
	std::string from = " FROM (SELECT 1 AS marker) AS marker ";
	std::string playerId = std::to_string(item.ownerId);
	if (item.source == "tile_items")
	{
		from += "LEFT JOIN tiles AS t ON t.id = " + std::to_string(item.tileId) + " AND t.world_id = " + std::to_string(item.worldId) +
			" LEFT JOIN houses AS h ON h.id = t.house_id AND h.world_id = t.world_id "
			"LEFT JOIN guilds AS g ON h.guild = 1 AND g.id = h.owner AND g.world_id = h.world_id ";
		playerId = "CASE WHEN h.guild = 1 THEN g.ownerid ELSE h.owner END";
	}
	from += "LEFT JOIN players AS p ON p.id = " + playerId;
	std::string where = " WHERE COALESCE(p.id," + playerId + ",0) = " + std::to_string(item.playerId) +
		" AND BINARY COALESCE(p.name,'') = BINARY " + db->escapeString(item.playerName) +
		" AND COALESCE(p.account_id,0) = " + std::to_string(item.accountId) +
		" AND COALESCE(p.world_id,0) = " + std::to_string(item.playerWorld);
	if (item.source == "tile_items")
		where += " AND COALESCE(t.house_id,0) = " + std::to_string(item.houseId) +
			" AND COALESCE(h.owner,0) = " + std::to_string(item.houseOwner) +
			" AND COALESCE(h.guild,0) = " + std::to_string(item.houseGuild ? 1 : 0) +
			" AND BINARY COALESCE(g.name,'') = BINARY " + db->escapeString(item.guildName);
	int64_t matches = 0;
	return reviewScalar(db, "SELECT COUNT(*) AS value" + from + where, matches) && matches == 1;
}

bool deleteSerialReviewItem(Database* db, const SerialReviewItem& item, const std::vector<SerialReviewItem>& group,
	bool& hasChildren, std::string& error)
{
	hasChildren = false;
	if ((item.source != "player_items" && item.source != "player_depotitems" && item.source != "tile_items") ||
		item.serialHex.empty() || !isReviewHex(item.serialHex) || !isReviewHex(item.attributesHex))
	{
		error = "Invalid item snapshot; no item was deleted.";
		return false;
	}
	if (!ReviewLock::holdsAll(db, error) || !db->query("SET TRANSACTION ISOLATION LEVEL SERIALIZABLE"))
	{
		if (error.empty())
			error = "Unable to set the transaction isolation level.";
		return false;
	}
	DBTransaction transaction(db);
	if (!transaction.begin())
	{
		error = "Unable to begin the deletion transaction.";
		return false;
	}
	const std::string serial = "UNHEX('" + item.serialHex + "')";
	const std::string attributes = "UNHEX('" + item.attributesHex + "')";
	const char* tables[] = {"player_items", "player_depotitems", "tile_items"};
	for (const char* table : tables)
	{
		if (!db->query(std::string("SELECT sid FROM ") + table + " WHERE BINARY serial = " + serial + " FOR UPDATE"))
		{
			error = "Unable to lock the duplicate serial rows.";
			return false;
		}
	}
	int64_t copies = 0;
	if (!reviewScalar(db, "SELECT ((SELECT COUNT(*) FROM player_items WHERE BINARY serial = " + serial +
		") + (SELECT COUNT(*) FROM player_depotitems WHERE BINARY serial = " + serial +
		") + (SELECT COUNT(*) FROM tile_items WHERE BINARY serial = " + serial + ")) AS value", copies) ||
		copies < 2 || static_cast<uint64_t>(copies) != group.size())
	{
		error = "The duplicate group changed or no longer has at least two copies.";
		return false;
	}
	int64_t matches = 0;
	for (const SerialReviewItem& original : group)
	{
		if ((original.source != "player_items" && original.source != "player_depotitems" && original.source != "tile_items") ||
			original.serialHex != item.serialHex || !isReviewHex(original.attributesHex) ||
			!reviewScalar(db, "SELECT COUNT(*) AS value FROM " + original.source + " WHERE " + serialReviewSnapshot(original), matches) ||
			matches != 1 || !serialReviewOwnerMatches(db, original))
		{
			error = "A duplicate row or its displayed ownership changed or could not be verified.";
			return false;
		}
	}
	const std::string scope = serialReviewScope(item);
	const std::string snapshot = serialReviewSnapshot(item);
	if (!reviewScalar(db, "SELECT COUNT(*) AS value FROM " + item.source + " WHERE " + scope + " AND pid = " +
		std::to_string(item.sid), matches))
	{
		error = "Unable to check the selected item's contents.";
		return false;
	}
	if (matches != 0)
	{
		hasChildren = true;
		error = "This item contains other items and cannot be deleted by serial review. It was kept.";
		return false;
	}
	const std::string auditValues = "'" + item.source + "'," + std::to_string(item.ownerId) + "," +
		std::to_string(item.worldId) + "," + std::to_string(item.tileId) + ",";
	const std::string auditOwner = std::to_string(item.playerId) + "," + db->escapeString(item.playerName) + "," +
		std::to_string(item.accountId) + "," + std::to_string(item.playerWorld) + "," +
		std::to_string(item.houseId) + "," + std::to_string(item.houseOwner) + "," +
		std::to_string(item.houseGuild ? 1 : 0) + "," + db->escapeString(item.guildName);
	const std::string insert = "INSERT INTO otx_serial_review_audit "
		"(source,owner_id,world_id,tile_id,sid,pid,itemtype,item_count,player_id,player_name,account_id,player_world,"
		"house_id,house_owner,house_guild,guild_name,serial,attributes) SELECT " + auditValues +
		"sid,pid,itemtype,count," + auditOwner + ",BINARY serial,attributes FROM " + item.source + " WHERE " + snapshot;
	if (!db->query(insert))
	{
		error = "Unable to store the item in the audit table.";
		return false;
	}
	const uint64_t auditId = db->getLastInsertId();
	if (!reviewScalar(db, "SELECT ROW_COUNT() AS value", matches) || matches != 1)
	{
		error = "The audit insert did not affect exactly one row.";
		return false;
	}
	const std::string auditMatch = "id = " + std::to_string(auditId) + " AND BINARY source = '" + item.source +
		"' AND owner_id = " + std::to_string(item.ownerId) + " AND world_id = " + std::to_string(item.worldId) +
		" AND tile_id = " + std::to_string(item.tileId) + " AND sid = " + std::to_string(item.sid) +
		" AND pid = " + std::to_string(item.pid) + " AND itemtype = " + std::to_string(item.itemType) +
		" AND item_count = " + std::to_string(item.count) + " AND player_id = " + std::to_string(item.playerId) +
		" AND BINARY player_name = BINARY " + db->escapeString(item.playerName) + " AND account_id = " + std::to_string(item.accountId) +
		" AND player_world = " + std::to_string(item.playerWorld) + " AND house_id = " + std::to_string(item.houseId) +
		" AND house_owner = " + std::to_string(item.houseOwner) + " AND house_guild = " + std::to_string(item.houseGuild ? 1 : 0) +
		" AND BINARY guild_name = BINARY " + db->escapeString(item.guildName) + " AND BINARY serial = " + serial +
		" AND BINARY attributes = " + attributes;
	if (!auditId || !reviewScalar(db, "SELECT COUNT(*) AS value FROM otx_serial_review_audit WHERE " + auditMatch, matches) || matches != 1)
	{
		error = "The audit copy could not be verified; no item was deleted.";
		return false;
	}
	if (!ReviewLock::holdsAll(db, error) || !db->query("DELETE FROM " + item.source + " WHERE " + snapshot) ||
		!reviewScalar(db, "SELECT ROW_COUNT() AS value", matches) || matches != 1)
	{
		if (error.empty())
			error = "Unable to delete exactly the selected row; review the transaction log.";
		return false;
	}
	bool rolledBack = false;
	if (!transaction.commit(&rolledBack))
	{
		error = "Commit failed; the outcome is uncertain. Inspect the item and audit table before retrying.";
		return false;
	}
	return true;
}

bool listSerialReviewItems(Database* db, std::vector<SerialReviewItem>& items, int64_t& unidentified, std::string& error)
{
	const std::string serials = "SELECT serial FROM player_items UNION ALL SELECT serial FROM player_depotitems "
		"UNION ALL SELECT serial FROM tile_items";
	const std::string grouped = "SELECT BINARY serial AS serial, MAX(CHAR_LENGTH(serial)) AS serial_length, COUNT(*) AS copies "
		"FROM (" + serials + ") AS serials GROUP BY BINARY serial";
	int64_t groups = 0;
	if (!reviewScalar(db, "SELECT COALESCE(SUM(CASE WHEN serial_length <= 1 THEN copies ELSE 0 END), 0) AS value FROM (" +
		grouped + ") AS serial_groups", unidentified) ||
		!reviewScalar(db, "SELECT COUNT(*) AS value FROM (" + grouped +
		" HAVING serial_length > 1 AND COUNT(*) > 1) AS conflicts", groups))
	{
		error = "Unable to count duplicate serials.";
		return false;
	}
	if (groups == 0)
		return true;

	const std::string objects =
		"SELECT serial, attributes, 'player_items' AS source, player_id AS owner_id, 0 AS world_id, 0 AS tile_id, sid, pid, itemtype, count FROM player_items UNION ALL "
		"SELECT serial, attributes, 'player_depotitems' AS source, player_id AS owner_id, 0 AS world_id, 0 AS tile_id, sid, pid, itemtype, count FROM player_depotitems UNION ALL "
		"SELECT serial, attributes, 'tile_items' AS source, 0 AS owner_id, world_id, tile_id, sid, pid, itemtype, count FROM tile_items";
	const std::string query = "SELECT objects.source, HEX(objects.serial) AS serial_hex, HEX(objects.attributes) AS attributes_hex, "
		"objects.owner_id, objects.world_id, objects.tile_id, objects.sid, objects.pid, objects.itemtype, objects.count, "
		"COALESCE(t.house_id,0) AS house_id, COALESCE(h.guild,0) AS house_guild, COALESCE(h.owner,0) AS house_owner, "
		"COALESCE(g.name,'') AS guild_name, COALESCE(p.id, CASE WHEN objects.source <> 'tile_items' "
		"THEN objects.owner_id WHEN h.guild = 1 THEN g.ownerid ELSE h.owner END, 0) AS player_id, "
		"COALESCE(p.name,'') AS player_name, COALESCE(p.account_id,0) AS account_id, COALESCE(p.world_id,0) AS player_world "
		"FROM (" + objects + ") AS objects LEFT JOIN tiles AS t ON objects.source = 'tile_items' "
		"AND t.id = objects.tile_id AND t.world_id = objects.world_id "
		"LEFT JOIN houses AS h ON h.id = t.house_id AND h.world_id = t.world_id "
		"LEFT JOIN guilds AS g ON h.guild = 1 AND g.id = h.owner AND g.world_id = h.world_id "
		"LEFT JOIN players AS p ON p.id = CASE WHEN objects.source <> 'tile_items' THEN objects.owner_id "
		"WHEN h.guild = 1 THEN g.ownerid ELSE h.owner END WHERE BINARY objects.serial IN "
		"(SELECT serial FROM (" + grouped + " HAVING serial_length > 1 AND COUNT(*) > 1) AS conflicts) "
		"ORDER BY BINARY objects.serial, objects.source, objects.owner_id, objects.world_id, objects.tile_id, objects.sid";
	DBResult* result = db->storeQuery(query);
	if (!result)
	{
		error = "Unable to read duplicate serial details, or the database changed during review.";
		return false;
	}
	do
	{
		SerialReviewItem item;
		item.source = result->getDataString("source");
		item.serialHex = result->getDataString("serial_hex");
		item.attributesHex = result->getDataString("attributes_hex");
		item.playerName = result->getDataString("player_name");
		item.guildName = result->getDataString("guild_name");
		item.ownerId = result->getDataLong("owner_id");
		item.worldId = result->getDataLong("world_id");
		item.tileId = result->getDataLong("tile_id");
		item.sid = result->getDataLong("sid");
		item.pid = result->getDataLong("pid");
		item.itemType = result->getDataLong("itemtype");
		item.count = result->getDataLong("count");
		item.playerId = result->getDataLong("player_id");
		item.accountId = result->getDataLong("account_id");
		item.playerWorld = result->getDataLong("player_world");
		item.houseId = result->getDataLong("house_id");
		item.houseOwner = result->getDataLong("house_owner");
		item.houseGuild = result->getDataInt("house_guild") != 0;
		items.push_back(std::move(item));
	} while (result->next());
	result->free();
	return true;
}

bool managedWorldsRunning()
{
	std::lock_guard<std::mutex> lock(worldProcessLock);
	DWORD error = ERROR_SUCCESS;
	const bool remaining = worldProcesses.anyRemaining(error);
	if (error != ERROR_SUCCESS)
		std::clog << "[COORDINATOR] Unable to check a managed world process: " << error << "\n";
	return remaining;
}

bool environmentShutdownRequested()
{
	std::ifstream request(std::string(RuntimePaths::Root) + "/shutdown.request");
	unsigned long requestProcessId = 0;
	uint64_t requestCreationTime = 0;
	request >> requestProcessId >> requestCreationTime;
	if (!requestProcessId || !requestCreationTime)
		return false;

	std::ifstream loginPresence(RuntimePaths::heartbeat("login.heartbeat"));
	unsigned long loginProcessId = 0;
	int32_t recordedWorldId = 0;
	uint64_t recordedCreationTime = 0;
	loginPresence >> loginProcessId >> recordedWorldId >> recordedCreationTime;
	if (requestProcessId != loginProcessId || requestCreationTime != recordedCreationTime || recordedWorldId != -1 || !recordedCreationTime)
		return false;

	HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, loginProcessId);
	if (!process)
		return false;

	DWORD exitCode = STILL_ACTIVE;
	GetExitCodeProcess(process, &exitCode);
	const uint64_t currentCreationTime = processCreationTime(process);
	CloseHandle(process);
	return exitCode == STILL_ACTIVE && currentCreationTime == recordedCreationTime;
}

void stopRuntimePresence()
{
	runtimePresenceStop.store(true);
	if (runtimePresenceThread.joinable())
		runtimePresenceThread.join();

	removeRuntimePresence();
}

void startRuntimePresence(bool loginServerMode, uint32_t worldId, bool loginOnlyWithLoginServer)
{
	runtimePresenceStop.store(false);
	const DWORD processId = GetCurrentProcessId();
	HANDLE currentProcess = GetCurrentProcess();
	const uint64_t creationTime = processCreationTime(currentProcess);
	runtimePresencePath = loginServerMode ? RuntimePaths::heartbeat("login.heartbeat")
		: RuntimePaths::heartbeat("world_" + std::to_string(worldId) + ".heartbeat");
	const std::string presencePath = runtimePresencePath;
	auto updateRuntimePresence = [loginServerMode, loginOnlyWithLoginServer, processId, worldId, creationTime, presencePath]()
	{
		while (!runtimePresenceStop.load())
		{
			const std::string temporaryPath = presencePath + ".tmp";
			{
				std::ofstream file(temporaryPath, std::ios::trunc);
				file << processId << "\n"
					<< (loginServerMode ? -1 : static_cast<int32_t>(worldId)) << "\n"
					<< creationTime << "\n"
					<< (loginOnlyWithLoginServer ? 1 : 0) << "\n";
			}
			MoveFileExA(temporaryPath.c_str(), presencePath.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);

			if (!loginServerMode)
			{
				const std::string castsPath = RuntimePaths::cast("world_" + std::to_string(worldId) + ".casts");
				const std::string castsTemporaryPath = castsPath + ".tmp";
				{
					std::ofstream castsFile(castsTemporaryPath, std::ios::trunc);
					for (auto it = Player::autoList.begin(); it != Player::autoList.end(); ++it)
					{
						Player* player = it->second;
						if (!player || player->isRemoved() || !player->isBroadcasting())
							continue;

						castsFile << player->getName() << '\t' << player->getLevel() << '\t' << player->getVocationId() << '\t'
							<< player->getBroadcastViewerCount() << '\t' << (player->isBroadcastProtected() ? 1 : 0) << '\n';
					}
				}
				MoveFileExA(castsTemporaryPath.c_str(), castsPath.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
			}
			std::this_thread::sleep_for(std::chrono::seconds(1));
		}
	};
	runtimePresenceThread = std::thread(std::move(updateRuntimePresence));
}

bool hasActiveWorldPresence()
{
	WIN32_FIND_DATAA data = {};
	HANDLE find = FindFirstFileA("server-runtime\\heartbeats\\world_*.heartbeat", &data);
	if (find == INVALID_HANDLE_VALUE)
		return false;

	bool active = false;
	do
	{
		unsigned long processId = 0;
		int32_t recordedWorldId = 0;
		uint64_t recordedCreationTime = 0;
		std::ifstream stream(std::string(RuntimePaths::Heartbeats) + "/" + data.cFileName);
		stream >> processId >> recordedWorldId >> recordedCreationTime;
		if (!processId || recordedWorldId < 0 || !recordedCreationTime)
			continue;

		HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, processId);
		if (process)
		{
			DWORD exitCode = STILL_ACTIVE;
			const bool running =
				GetExitCodeProcess(process, &exitCode) && exitCode == STILL_ACTIVE && processCreationTime(process) == recordedCreationTime;
			CloseHandle(process);
			if (running)
			{
				active = true;
				break;
			}
		}
	} while (FindNextFileA(find, &data));

	FindClose(find);
	return active;
}

bool isLoginServerPresenceActive()
{
	std::ifstream stream(RuntimePaths::heartbeat("login.heartbeat"));
	unsigned long processId = 0;
	int32_t recordedWorldId = 0;
	uint64_t recordedCreationTime = 0;
	stream >> processId >> recordedWorldId >> recordedCreationTime;
	if (!processId || recordedWorldId != -1 || !recordedCreationTime)
		return false;

	HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, processId);
	if (!process)
		return false;

	DWORD exitCode = STILL_ACTIVE;
	GetExitCodeProcess(process, &exitCode);
	const uint64_t currentCreationTime = processCreationTime(process);
	CloseHandle(process);
	return exitCode == STILL_ACTIVE && currentCreationTime == recordedCreationTime;
}

bool isLoginServerConfigurationCompatible(bool configuredLoginOnly)
{
	if (isLoginServerPresenceActive())
	{
		std::ifstream stream(RuntimePaths::heartbeat("login.heartbeat"));
		unsigned long processId = 0;
		int32_t recordedWorldId = 0;
		uint64_t recordedCreationTime = 0;
		int recordedLoginOnly = 0;
		if (!(stream >> processId >> recordedWorldId >> recordedCreationTime >> recordedLoginOnly))
			return false;
		if (recordedLoginOnly != (configuredLoginOnly ? 1 : 0))
			return false;
	}

	WIN32_FIND_DATAA data = {};
	HANDLE find = FindFirstFileA("server-runtime\\heartbeats\\world_*.heartbeat", &data);
	if (find == INVALID_HANDLE_VALUE)
		return true;

	bool compatible = true;
	do
	{
		std::ifstream stream(std::string(RuntimePaths::Heartbeats) + "/" + data.cFileName);
		unsigned long processId = 0;
		int32_t recordedWorldId = 0;
		uint64_t recordedCreationTime = 0;
		int recordedLoginOnly = 0;
		if (!(stream >> processId >> recordedWorldId >> recordedCreationTime >> recordedLoginOnly))
			continue;

		HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, processId);
		if (!process)
			continue;

		DWORD exitCode = STILL_ACTIVE;
		GetExitCodeProcess(process, &exitCode);
		const uint64_t currentCreationTime = processCreationTime(process);
		CloseHandle(process);
		if (exitCode == STILL_ACTIVE && currentCreationTime == recordedCreationTime && (!configuredLoginOnly || recordedLoginOnly != 1))
		{
			compatible = false;
			break;
		}
	} while (FindNextFileA(find, &data));

	FindClose(find);
	return compatible;
}

bool reportLoginServerConfigurationMismatch(bool configuredLoginOnly)
{
	g_startupConfigurationRejected.store(true);
	const bool loginServerActive = isLoginServerPresenceActive();
	const std::string message =
		configuredLoginOnly ? "A standalone world is already running with loginOnlyWithLoginServer = false.\n\n"
			"Close all standalone worlds before changing this setting to true."
			: (loginServerActive ? "The Login Server is already running with loginOnlyWithLoginServer = true.\n\n"
				"Close the Login Server before changing this setting to false."
				: "A standalone world is already running with loginOnlyWithLoginServer = false.\n\n"
				"Only one standalone world process can run at a time.");
	std::clog << "[ERROR] " << message << "\n";
#if defined(OTX_ENABLE_WINDOWS_GUI)
	if (!g_consoleMode.load())
		MessageBoxA(nullptr, message.c_str(), "OTX Server - Configuration mismatch", MB_OK | MB_ICONERROR | MB_TOPMOST);
#endif
	return false;
}

void removeEnvironmentShutdownRequest()
{
	std::remove((std::string(RuntimePaths::Root) + "/shutdown.request").c_str());
}
}

#endif
static std::atomic<bool> g_loaderDone{false};
static std::atomic<bool> g_loaderActive{false};

struct StartupFailure final
{
};

void safeAutoRestart();

std::mutex g_loaderLock;
std::condition_variable g_loaderSignal;
std::unique_lock<std::mutex> g_loaderUniqueLock(g_loaderLock);
std::list<std::pair<uint32_t, uint32_t>> serverIps;

// Global flags for safe auto-restart
static std::atomic<bool> g_manualShutdown{false};
static std::atomic<int> g_restartAttempts{0};
static std::atomic<uint64_t> g_lastRestartAttempt{0};

inline std::ostream& tclog()
{
	return std::clog;
}

// WATCHDOG: Detect freeze del scheduler
void watchdogThread()
{
	// Initial time to avoid false positives
	uint64_t start = OTSYS_TIME();

	while (!g_shuttingDown.load())
	{
		uint64_t now = OTSYS_TIME();

		// Avoid freeze detection during startup
		if (!g_serverFullyLoaded || (now - start < 15000))
		{
			std::this_thread::sleep_for(std::chrono::seconds(1));
			continue;
		}

		uint64_t last = g_lastSchedulerTick.load();

		// If the scheduler hasn't ticked yet, ignore
		if (last == 0)
		{
			std::this_thread::sleep_for(std::chrono::seconds(1));
			continue;
		}

		// Actual freeze (only after startup)
		if (now - last > 5000 && !g_shuttingDown.load())
		{
			tclog() << "[WATCHDOG] Freeze detected — saving server state...\n";

			const bool saved = g_game.saveGameState(uint8_t(SAVE_PLAYERS) | uint8_t(SAVE_MAP) | uint8_t(SAVE_STATE));

			tclog() << (saved ? "[WATCHDOG] Save completed\n" : "[WATCHDOG] Save failed\n");

			safeAutoRestart();
		}

		std::this_thread::sleep_for(std::chrono::seconds(1));
	}
}

#if defined(_WIN32)
void writeCrashReport(const char* reason, EXCEPTION_POINTERS* exceptionInfo, const std::string& dumpPath)
{
	std::ofstream report(std::string(RuntimePaths::Crash) + "/crash_report.log", std::ios::app);
	if (!report.is_open())
	{
		return;
	}

	SYSTEMTIME utcTime = {};
	GetSystemTime(&utcTime);
	char executablePath[MAX_PATH] = {};
	GetModuleFileNameA(nullptr, executablePath, MAX_PATH);
	report << "\n========== OTX SERVER CRASH ==========" << std::endl;
	report << "Time (UTC): " << std::setfill('0') << std::setw(4) << utcTime.wYear << '-' << std::setw(2) << utcTime.wMonth << '-'
		<< std::setw(2) << utcTime.wDay << ' ' << std::setw(2) << utcTime.wHour << ':' << std::setw(2) << utcTime.wMinute << ':'
		<< std::setw(2) << utcTime.wSecond << '.' << std::setw(3) << utcTime.wMilliseconds << std::setfill(' ') << std::endl;
	report << "Reason: " << reason << std::endl;
	report << "Process ID: " << GetCurrentProcessId() << ", thread ID: " << GetCurrentThreadId() << std::endl;
	report << "Executable: " << executablePath << std::endl;
	report << "Build executable: " << getCrashBuildName() << std::endl;
	report << "Dump: " << dumpPath << std::endl;
	report << "Server fully loaded: " << (g_serverFullyLoaded ? "yes" : "no") << std::endl;
	report << "Shutdown in progress: " << (g_shuttingDown.load() ? "yes" : "no") << std::endl;
	report << "Scheduler tick: " << g_lastSchedulerTick.load() << std::endl;
	if (exceptionInfo && exceptionInfo->ExceptionRecord)
	{
		const EXCEPTION_RECORD* record = exceptionInfo->ExceptionRecord;
		report << "Exception code: 0x" << std::hex << record->ExceptionCode << std::dec << std::endl;
		report << "Exception address: " << record->ExceptionAddress << std::endl;
		report << "Exception flags: 0x" << std::hex << record->ExceptionFlags << std::dec << std::endl;
		report << "Exception parameters: " << record->NumberParameters << std::endl;
		for (DWORD i = 0; i < record->NumberParameters; ++i)
		{
			report << "  Parameter[" << i << "]: 0x" << std::hex << record->ExceptionInformation[i] << std::dec << std::endl;
		}
		if (record->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && record->NumberParameters >= 2)
		{
			const ULONG_PTR operation = record->ExceptionInformation[0];
			report << "Access: "
				<< (operation == 0 ? "read"
					: operation == 1 ? "write"
					: operation == 8 ? "execute"
					: "unknown")
				<< " at 0x" << std::hex << record->ExceptionInformation[1] << std::dec << std::endl;
		}
		HMODULE module = nullptr;
		if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
			reinterpret_cast<LPCSTR>(record->ExceptionAddress), &module))
		{
			char modulePath[MAX_PATH] = {};
			GetModuleFileNameA(module, modulePath, MAX_PATH);
			report << "Exception module: " << modulePath << ", offset: 0x" << std::hex
				<< (reinterpret_cast<uintptr_t>(record->ExceptionAddress) - reinterpret_cast<uintptr_t>(module)) << std::dec
				<< std::endl;
		}
	}
#if defined(_M_X64)
	if (exceptionInfo && exceptionInfo->ContextRecord)
	{
		const CONTEXT* context = exceptionInfo->ContextRecord;
		report << "Registers: RIP=0x" << std::hex << context->Rip << " RSP=0x" << context->Rsp << " RBP=0x" << context->Rbp << " RAX=0x"
			<< context->Rax << " RBX=0x" << context->Rbx << " RCX=0x" << context->Rcx << " RDX=0x" << context->Rdx << " RSI=0x"
			<< context->Rsi << " RDI=0x" << context->Rdi << std::dec << std::endl;
	}
#endif
	report << "======================================" << std::endl;
	report.flush();
}

void writeCrashDump(EXCEPTION_POINTERS* exceptionInfo, const std::string& dumpPath)
{
	HANDLE dumpFile = CreateFileA(dumpPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (dumpFile == INVALID_HANDLE_VALUE)
	{
		const DWORD error = GetLastError();
		std::ofstream report(std::string(RuntimePaths::Crash) + "/crash_report.log", std::ios::app);
		report << "Dump creation failed: " << dumpPath << ", error " << error << std::endl;
		return;
	}

	MINIDUMP_EXCEPTION_INFORMATION exceptionInformation;
	exceptionInformation.ThreadId = GetCurrentThreadId();
	exceptionInformation.ExceptionPointers = exceptionInfo;
	exceptionInformation.ClientPointers = FALSE;

	const BOOL written =
		MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), dumpFile,
			static_cast<MINIDUMP_TYPE>(MiniDumpWithDataSegs | MiniDumpWithHandleData | MiniDumpWithThreadInfo |
				MiniDumpWithIndirectlyReferencedMemory | MiniDumpWithUnloadedModules),
			exceptionInfo ? &exceptionInformation : nullptr, nullptr, nullptr);
	const DWORD dumpError = written ? ERROR_SUCCESS : GetLastError();
	CloseHandle(dumpFile);
	std::ofstream report(std::string(RuntimePaths::Crash) + "/crash_report.log", std::ios::app);
	if (!written)
	{
		report << "Dump write failed: " << dumpPath << ", error " << dumpError << std::endl;
		return;
	}

	const std::string latestPath = std::string(RuntimePaths::Crash) + "/crash_dump.dmp";
	if (!CopyFileA(dumpPath.c_str(), latestPath.c_str(), FALSE))
	{
		const DWORD copyError = GetLastError();
		report << "Latest dump copy failed: " << latestPath << ", error " << copyError << std::endl;
	}
	else
	{
		report << "Dump written: " << dumpPath << " (latest: " << latestPath << ')' << std::endl;
	}
}

LONG WINAPI CrashHandler(EXCEPTION_POINTERS* ExceptionInfo)
{
	if (g_shuttingDown.load())
	{
		tclog() << "[SHUTDOWN] Exception during normal shutdown ignored by crash diagnostics.\n";
		return EXCEPTION_EXECUTE_HANDLER;
	}

	FILETIME time = {};
	GetSystemTimeAsFileTime(&time);
	ULARGE_INTEGER stamp = {};
	stamp.LowPart = time.dwLowDateTime;
	stamp.HighPart = time.dwHighDateTime;
	const std::string buildName = getCrashBuildName();
	const std::string dumpPath = std::string(RuntimePaths::Crash) + "/crash_dump_" + buildName + "_" + std::to_string(stamp.QuadPart) +
		"_" + std::to_string(GetCurrentProcessId()) + "_" + std::to_string(GetCurrentThreadId()) + ".dmp";
	writeCrashReport("Unhandled Windows exception", ExceptionInfo, dumpPath);
	writeCrashDump(ExceptionInfo, dumpPath);
	tclog() << "[CRASH] Unhandled exception detected — evaluating safety...\n";
	CrashSave::save("Unhandled Windows exception", ExceptionInfo && ExceptionInfo->ExceptionRecord &&
		ExceptionInfo->ExceptionRecord->ExceptionCode == EXCEPTION_STACK_OVERFLOW);

	safeAutoRestart();
	return EXCEPTION_EXECUTE_HANDLER;
}
#endif

// PROTECTED AUTO-RESTART
bool canAutoRestart()
{
	uint64_t now = OTSYS_TIME();
	uint64_t last = g_lastRestartAttempt.load();

	int cfgCooldown = g_config.getNumber(ConfigManager::AUTO_RESTART_COOLDOWN);
	int cfgMaxAttempts = g_config.getNumber(ConfigManager::AUTO_RESTART_MAX_ATTEMPTS);

	// Reset if enough time has passed
	if (now - last > static_cast<uint64_t>(cfgCooldown) * 1000)
	{
		g_restartAttempts.store(0);
	}

	g_lastRestartAttempt.store(now);

	// Too many attempts
	if (g_restartAttempts.load() >= cfgMaxAttempts)
	{
		std::ofstream f(getFilePath(FILE_TYPE_LOG, "autorestart_blocked.log"), std::ios::app);
		f << "[BLOCKED] Auto-restart prevented due to repeated failures.\n";
		return false;
	}

	g_restartAttempts++;
	return true;
}

void safeAutoRestart()
{
	bool cfgAutoRestart = g_config.getBool(ConfigManager::AUTO_RESTART);

	// Auto-restart disabled
	if (!cfgAutoRestart)
	{
		tclog() << "[AUTORESTART] Disabled in config.lua\n";
		return;
	}

	// Do not restart if the server is starting up
	if (!g_serverFullyLoaded)
	{
		tclog() << "[AUTORESTART] Startup phase — restart cancelled\n";
		return;
	}

	// No reiniciar si shutdown fue manual
	if (g_manualShutdown.load())
	{
		tclog() << "[AUTORESTART] Manual shutdown detected — restart cancelled\n";
		return;
	}

	// Do not restart if the scheduler has not sent a heartbeat
	if (g_lastSchedulerTick.load() == 0)
	{
		tclog() << "[AUTORESTART] Scheduler not initialized — restart cancelled\n";
		return;
	}

	// Avoid loops
	if (!canAutoRestart())
	{
		tclog() << "[AUTORESTART] Blocked to avoid infinite restart loop\n";
		return;
	}

	tclog() << "[AUTORESTART] Restarting server safely...\n";

#if defined(_WIN32)
	STARTUPINFO si = {sizeof(STARTUPINFO)};
	PROCESS_INFORMATION pi;

	CreateProcess(nullptr, const_cast<char*>("otxserver.exe"), nullptr, nullptr, FALSE, CREATE_NEW_CONSOLE, nullptr, nullptr, &si, &pi);

	ExitProcess(0);
#else
	execl("./otxserver", "./otxserver", nullptr);
#endif
}

#if !defined(_WIN32)
__attribute__((used)) void saveServer()
{
	g_game.setGameState(GAMESTATE_SHUTDOWN);
}
#endif

static int32_t selectedWorldId = -1;
static bool roleSpecified = false;
static bool loginManagedWorld = false;
#if defined(_WIN32) && defined(OTX_ENABLE_WINDOWS_GUI)
static HANDLE managingLoginProcess = nullptr;

bool validateManagingLoginProcess()
{
	if (!managingLoginProcess || !GetProcessId(managingLoginProcess))
		return false;
	for (unsigned int attempt = 0; attempt < 30; ++attempt)
	{
		if (WaitForSingleObject(managingLoginProcess, 0) != WAIT_TIMEOUT)
			return false;
		std::ifstream presence(RuntimePaths::heartbeat("login.heartbeat"));
		unsigned long processId = 0;
		int32_t worldId = 0;
		uint64_t creation = 0;
		if ((presence >> processId >> worldId >> creation) && worldId == -1 && processId == GetProcessId(managingLoginProcess) &&
			creation != 0 && creation == processCreationTime(managingLoginProcess))
			return true;
		std::this_thread::sleep_for(std::chrono::milliseconds(100));
	}
	return false;
}
#endif

#if defined(_WIN32)
namespace
{
constexpr int SELECTOR_OK = 1001;
constexpr int SELECTOR_CANCEL = 1002;
constexpr int SELECTOR_TITLE = 1003;
constexpr int SELECTOR_SUBTITLE = 1004;
constexpr int SELECTOR_WORLD_FIRST = 1100;
constexpr wchar_t SELECTOR_WINDOW_TITLE[] = L"OTX Server - World Selection";
std::vector<bool> selectorWorldSelected;
std::vector<HWND> selectorWorldButtons;
HFONT selectorFont = nullptr;
HFONT selectorTitleFont = nullptr;
std::vector<uint32_t> availableWorldIds;
std::vector<uint32_t> startupSelectedWorldIds;

size_t selectorColumnCount()
{
	if (availableWorldIds.size() <= 2)
		return 1;

	if (availableWorldIds.size() <= 6)
		return 2;

	return 3;
}

void setSelectorFont(HWND control, HFONT font)
{
	if (control && font)
		SendMessage(control, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
}

void paintSelectorBackground(HWND window, HDC deviceContext)
{
	RECT clientRect = {};
	GetClientRect(window, &clientRect);
	HBRUSH background = CreateSolidBrush(RGB(24, 28, 36));
	FillRect(deviceContext, &clientRect, background);
	DeleteObject(background);
}

void drawSelectorButton(const DRAWITEMSTRUCT* drawItem)
{
	const int controlId = GetDlgCtrlID(drawItem->hwndItem);
	const bool primary = controlId == SELECTOR_OK;
	const bool worldButton = controlId >= SELECTOR_WORLD_FIRST;
	const size_t worldIndex = worldButton ? static_cast<size_t>(controlId - SELECTOR_WORLD_FIRST) : 0;
	const bool selected = worldButton && worldIndex < selectorWorldSelected.size() && selectorWorldSelected[worldIndex];
	const bool pressed = (drawItem->itemState & ODS_SELECTED) != 0;
	const bool focused = (drawItem->itemState & ODS_FOCUS) != 0;
	COLORREF fillColor = primary ? RGB(0, 120, 212) : selected ? RGB(0, 92, 166) : RGB(50, 56, 68);
	if (pressed)
		fillColor = primary ? RGB(0, 92, 166) : RGB(67, 74, 88);
	else if (drawItem->itemState & ODS_HOTLIGHT)
		fillColor = primary ? RGB(28, 140, 232) : RGB(64, 71, 84);

	HBRUSH fill = CreateSolidBrush(fillColor);
	HPEN border = CreatePen(PS_SOLID, focused ? 2 : 1, focused ? RGB(140, 200, 255) : fillColor);
	HGDIOBJ oldBrush = SelectObject(drawItem->hDC, fill);
	HGDIOBJ oldPen = SelectObject(drawItem->hDC, border);
	RECT rect = drawItem->rcItem;
	InflateRect(&rect, -1, -1);
	RoundRect(drawItem->hDC, rect.left, rect.top, rect.right, rect.bottom, 10, 10);

	SetBkMode(drawItem->hDC, TRANSPARENT);
	SetTextColor(drawItem->hDC, RGB(245, 247, 250));
	char text[64] = {};
	GetWindowTextA(drawItem->hwndItem, text, static_cast<int>(sizeof(text)));
	DrawTextA(drawItem->hDC, text, -1, &rect, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

	SelectObject(drawItem->hDC, oldPen);
	SelectObject(drawItem->hDC, oldBrush);
	DeleteObject(border);
	DeleteObject(fill);
}

bool isPortAvailable(uint32_t port)
{
	SOCKET socketHandle = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
	if (socketHandle == INVALID_SOCKET)
		return false;

	sockaddr_in endpoint = {};
	endpoint.sin_family = AF_INET;
	endpoint.sin_addr.s_addr = htonl(INADDR_ANY);
	endpoint.sin_port = htons(static_cast<u_short>(port));
	const bool available = bind(socketHandle, reinterpret_cast<sockaddr*>(&endpoint), sizeof(endpoint)) == 0;
	closesocket(socketHandle);
	return available;
}

LRESULT CALLBACK serverSelectorWindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
	switch (message)
	{
		case WM_CREATE:
		{
			SetWindowTextW(window, L"OTX Server - World Selection");
			selectorFont = CreateFontA(-16, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
				CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, "Segoe UI");
			selectorTitleFont = CreateFontA(-24, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
				CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, "Segoe UI");
			const size_t worldColumns = selectorColumnCount();
			const int buttonWidth = 300;
			const int buttonGap = 24;
			const int contentLeft = 48;
			const int contentTop = 104;
			const int contentWidth = static_cast<int>(worldColumns) * buttonWidth + static_cast<int>(worldColumns - 1) * buttonGap;

			HWND title =
				CreateWindowExA(0, "STATIC", "Select worlds to start", WS_CHILD | WS_VISIBLE, contentLeft, 24, contentWidth, 34, window,
					reinterpret_cast<HMENU>(static_cast<INT_PTR>(SELECTOR_TITLE)), GetModuleHandle(nullptr), nullptr);
			setSelectorFont(title, selectorTitleFont);

			HWND subtitle =
				CreateWindowExA(0, "STATIC", "The Login Server is already running. Choose an available world.", WS_CHILD | WS_VISIBLE,
					contentLeft, 66, contentWidth, 24, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(SELECTOR_SUBTITLE)),
					GetModuleHandle(nullptr), nullptr);
			setSelectorFont(subtitle, selectorFont);

			selectorWorldButtons.clear();
			const size_t worldRows = (availableWorldIds.size() + worldColumns - 1) / worldColumns;
			const int actionTop = contentTop + static_cast<int>(worldRows) * 54 + 24;
			const GameServers* gameServers = GameServers::getInstance();
			for (size_t i = 0; i < availableWorldIds.size(); ++i)
			{
				const GameServer* server = gameServers->getServerById(availableWorldIds[i]);
				if (!server)
					continue;

				const int column = static_cast<int>(i % worldColumns);
				const int row = static_cast<int>(i / worldColumns);
				HWND button = CreateWindowExA(0, "BUTTON", server->getName().c_str(), WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_TABSTOP,
					contentLeft + column * (buttonWidth + buttonGap), contentTop + row * 54, buttonWidth, 40,
					window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(SELECTOR_WORLD_FIRST + i)),
					GetModuleHandle(nullptr), nullptr);
				setSelectorFont(button, selectorFont);
				selectorWorldButtons.push_back(button);
			}

			const int actionsWidth = 192;
			const int actionsLeft = contentLeft + contentWidth - actionsWidth;
			HWND start = CreateWindowExA(0, "BUTTON", "Start Worlds", WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON | BS_OWNERDRAW | WS_TABSTOP,
				actionsLeft, actionTop, 120, 36, window,
				reinterpret_cast<HMENU>(static_cast<INT_PTR>(SELECTOR_OK)), GetModuleHandle(nullptr), nullptr);
			setSelectorFont(start, selectorFont);

			HWND cancel = CreateWindowExA(0, "BUTTON", "Cancel", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_TABSTOP, actionsLeft + 130,
				actionTop, 72, 36, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(SELECTOR_CANCEL)),
				GetModuleHandle(nullptr), nullptr);
			setSelectorFont(cancel, selectorFont);
			return 0;
		}

		case WM_CTLCOLORSTATIC:
		{
			HDC deviceContext = reinterpret_cast<HDC>(wParam);
			SetBkMode(deviceContext, TRANSPARENT);
			SetTextColor(deviceContext,
				GetDlgCtrlID(reinterpret_cast<HWND>(lParam)) == SELECTOR_TITLE ? RGB(242, 244, 248) : RGB(166, 174, 188));
			static HBRUSH background = CreateSolidBrush(RGB(24, 28, 36));
			return reinterpret_cast<INT_PTR>(background);
		}

		case WM_CTLCOLORLISTBOX:
		case WM_CTLCOLOREDIT:
		{
			HDC deviceContext = reinterpret_cast<HDC>(wParam);
			SetBkColor(deviceContext, RGB(39, 45, 56));
			SetTextColor(deviceContext, RGB(236, 239, 244));
			static HBRUSH controlBackground = CreateSolidBrush(RGB(39, 45, 56));
			return reinterpret_cast<INT_PTR>(controlBackground);
		}

		case WM_ERASEBKGND:
			paintSelectorBackground(window, reinterpret_cast<HDC>(wParam));
			return 1;

		case WM_DRAWITEM:
			if (wParam == SELECTOR_OK || wParam == SELECTOR_CANCEL || wParam >= SELECTOR_WORLD_FIRST)
			{
				drawSelectorButton(reinterpret_cast<const DRAWITEMSTRUCT*>(lParam));
				return TRUE;
			}
			break;

		case WM_COMMAND:
			if (HIWORD(wParam) == BN_CLICKED && lParam != 0)
			{
				const HWND clickedButton = reinterpret_cast<HWND>(lParam);
				auto buttonIt = std::find(selectorWorldButtons.begin(), selectorWorldButtons.end(), clickedButton);
				if (buttonIt != selectorWorldButtons.end())
				{
					const size_t index = static_cast<size_t>(std::distance(selectorWorldButtons.begin(), buttonIt));
					if (index < selectorWorldSelected.size())
					{
						selectorWorldSelected[index] = !selectorWorldSelected[index];
						InvalidateRect(clickedButton, nullptr, FALSE);
					}
					return 0;
				}
			}

			if (LOWORD(wParam) == SELECTOR_OK && HIWORD(wParam) == BN_CLICKED)
			{
				if (std::find(selectorWorldSelected.begin(), selectorWorldSelected.end(), true) != selectorWorldSelected.end())
					DestroyWindow(window);
				return 0;
			}
			if (LOWORD(wParam) == SELECTOR_CANCEL && HIWORD(wParam) == BN_CLICKED)
			{
				selectorWorldSelected.clear();
				DestroyWindow(window);
				return 0;
			}
			break;

		case WM_CLOSE:
			selectorWorldSelected.clear();
			DestroyWindow(window);
			return 0;

		case WM_DESTROY:
			if (selectorFont)
			{
				DeleteObject(selectorFont);
				selectorFont = nullptr;
			}
			if (selectorTitleFont)
			{
				DeleteObject(selectorTitleFont);
				selectorTitleFont = nullptr;
			}
			selectorWorldButtons.clear();
			PostQuitMessage(0);
			return 0;
	}
	return DefWindowProc(window, message, wParam, lParam);
}
}

bool launchWorldProcess(uint32_t worldId);

bool selectServerRole()
{
	if (roleSpecified)
		return true;

	const GameServers* gameServers = GameServers::getInstance();
	if (!g_config.getBool(ConfigManager::LOGIN_ONLY_LOGINSERVER))
	{
		g_loginServerMode = false;
		selectedWorldId = static_cast<int32_t>(g_config.getNumber(ConfigManager::WORLD_ID));
		if (!gameServers->getServerById(static_cast<uint32_t>(selectedWorldId)))
		{
			tclog() << "[SELECTOR] Standalone mode requires configured world " << selectedWorldId << " in servers.xml.\n";
#if defined(OTX_ENABLE_WINDOWS_GUI)
			if (!g_consoleMode.load())
				MessageBoxA(nullptr, "The worldId configured in config.lua is not present in servers.xml.", "OTX Server", MB_OK | MB_ICONERROR);
#endif
			return false;
		}
		tclog() << "[SELECTOR] Login Server requirement disabled. Starting configured world " << selectedWorldId << ".\n";
		removeEnvironmentShutdownRequest();
		return true;
	}

	if (isPortAvailable(gameServers->getLoginPort()) && isPortAvailable(gameServers->getStatusPort()))
	{
		g_loginServerMode = true;
		tclog() << "[SELECTOR] Login Server ports are available. Starting Login Server automatically.\n";
		return true;
	}

	tclog() << "[SELECTOR] Login Server is already running. World startup is managed exclusively by the Login Server.\n";
#if defined(OTX_ENABLE_WINDOWS_GUI)
	if (!g_consoleMode.load())
		MessageBoxA(nullptr,
			"The Login Server is already running and is the only manager allowed to start worlds.\n\n"
			"Start or restart worlds from the Login Server administration interface.",
			"OTX Server", MB_OK | MB_ICONINFORMATION | MB_TOPMOST);
#endif
	return false;

#if 0
	WCHAR className[] = L"TheOTXServerRoleSelector";
	WNDCLASSW windowClass = {};
	windowClass.lpfnWndProc = serverSelectorWindowProc;
	windowClass.hInstance = GetModuleHandle(nullptr);
	windowClass.hCursor = LoadCursor(nullptr, IDC_ARROW);
	windowClass.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
	windowClass.lpszClassName = className;
	RegisterClassW(&windowClass);

	const size_t worldColumns = selectorColumnCount();
	const size_t worldRows = (availableWorldIds.size() + worldColumns - 1) / worldColumns;
	const int selectorWidth = 96 + static_cast<int>(worldColumns) * 300 +
		static_cast<int>(worldColumns - 1) * 24;
	const int selectorHeight = 176 + static_cast<int>(worldRows) * 54 + 72;
	HWND window = CreateWindowExW(WS_EX_DLGMODALFRAME, className, L"OTX Server - World Selection",
		WS_CAPTION | WS_SYSMENU, CW_USEDEFAULT, CW_USEDEFAULT, selectorWidth, selectorHeight,
		nullptr, nullptr, GetModuleHandle(nullptr), nullptr);
	if (!window)
		return false;
	SetWindowTextW(window, L"OTX Server - World Selection");

	RECT desktop = {};
	SystemParametersInfoA(SPI_GETWORKAREA, 0, &desktop, 0);
	RECT windowRect = {};
	GetWindowRect(window, &windowRect);
	SetWindowPos(window, HWND_TOP,
		(desktop.right - desktop.left - (windowRect.right - windowRect.left)) / 2,
		(desktop.bottom - desktop.top - (windowRect.bottom - windowRect.top)) / 2,
		0, 0, SWP_NOSIZE | SWP_SHOWWINDOW);

	MSG message;
	while (IsWindow(window) && GetMessage(&message, nullptr, 0, 0) > 0) {
		TranslateMessage(&message);
		DispatchMessage(&message);
	}

	if (std::find(selectorWorldSelected.begin(), selectorWorldSelected.end(), true) == selectorWorldSelected.end())
		return false;

	startupSelectedWorldIds.clear();
	for (size_t i = 0; i < selectorWorldSelected.size(); ++i) {
		if (!selectorWorldSelected[i])
			continue;
		const uint32_t worldId = availableWorldIds[i];
		const GameServer* selectedServer = gameServers->getServerById(worldId);
		if (!selectedServer || !isPortAvailable(selectedServer->getStatusPort()))
			return false;
		for (const auto port : selectedServer->getPorts()) {
			if (!isPortAvailable(port))
				return false;
		}
		startupSelectedWorldIds.push_back(worldId);
	}
	if (startupSelectedWorldIds.empty())
		return false;

	g_loginServerMode = false;
	selectedWorldId = static_cast<int32_t>(startupSelectedWorldIds.front());
	tclog() << "[SELECTOR] Starting selected worlds.\n";
	return true;
#endif
}

bool launchWorldProcess(uint32_t worldId)
{
#if defined(OTX_ENABLE_WINDOWS_GUI)
	std::lock_guard<std::mutex> lock(worldProcessLock);
	if (environmentShutdownStarted.load())
	{
		tclog() << "[GUI] Cannot start a world while the environment is shutting down.\n";
		return false;
	}
#endif
	const GameServer* server = GameServers::getInstance()->getServerById(worldId);
	if (!server)
	{
		tclog() << "[GUI] World " << worldId << " is not configured in servers.xml.\n";
		return false;
	}

#if defined(OTX_ENABLE_WINDOWS_GUI)
	DWORD waitError = ERROR_SUCCESS;
	const ManagedWorldState state = worldProcesses.state(worldId, waitError);
	if (state == ManagedWorldState::Running)
	{
		tclog() << "[COORDINATOR] World " << worldId << " is already starting or running.\n";
		return false;
	}
	if (state == ManagedWorldState::WaitFailed)
	{
		tclog() << "[COORDINATOR] Unable to check world " << worldId << ": " << waitError << "\n";
		return false;
	}
#endif

	if (!isPortAvailable(server->getStatusPort()))
	{
		tclog() << "[GUI] World " << worldId << " is already running or its status port is unavailable.\n";
		return false;
	}
	for (const auto port : server->getPorts())
	{
		if (!isPortAvailable(static_cast<uint32_t>(port)))
		{
			tclog() << "[GUI] World " << worldId << " is already running or port " << port << " is unavailable.\n";
			return false;
		}
	}

	char executablePath[MAX_PATH] = {};
	const DWORD pathLength = GetModuleFileNameA(nullptr, executablePath, sizeof(executablePath));
	if (pathLength == 0 || pathLength >= sizeof(executablePath))
	{
		tclog() << "[GUI] Unable to locate the server executable.\n";
		return false;
	}

#if defined(OTX_ENABLE_WINDOWS_GUI)
	HANDLE parentHandle = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, TRUE, GetCurrentProcessId());
	if (!parentHandle)
	{
		tclog() << "[COORDINATOR] Unable to create a manager handle: " << GetLastError() << "\n";
		return false;
	}
	SIZE_T attributesSize = 0;
	InitializeProcThreadAttributeList(nullptr, 1, 0, &attributesSize);
	if (!attributesSize)
	{
		CloseHandle(parentHandle);
		tclog() << "[COORDINATOR] Unable to allocate the process handle list.\n";
		return false;
	}
	std::vector<unsigned char> attributesBuffer(attributesSize);
	auto attributes = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attributesBuffer.data());
	if (!InitializeProcThreadAttributeList(attributes, 1, 0, &attributesSize))
	{
		CloseHandle(parentHandle);
		tclog() << "[COORDINATOR] Unable to initialize the process handle list.\n";
		return false;
	}
	if (!UpdateProcThreadAttribute(attributes, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, &parentHandle, sizeof(parentHandle), nullptr, nullptr))
	{
		DeleteProcThreadAttributeList(attributes);
		CloseHandle(parentHandle);
		tclog() << "[COORDINATOR] Unable to pass the manager handle to the world.\n";
		return false;
	}
#endif
	std::string commandLine =
		"\"" + std::string(executablePath, pathLength) + "\" --world-id=" + std::to_string(worldId) + " --login-managed-world";
#if defined(OTX_ENABLE_WINDOWS_GUI)
	commandLine += " --login-manager-handle=" + std::to_string(reinterpret_cast<uintptr_t>(parentHandle));
	if (g_consoleMode.load())
		commandLine += " --console";
#endif
#if defined(OTX_ENABLE_WINDOWS_GUI)
	STARTUPINFOEXA startupInfo = {};
	startupInfo.StartupInfo.cb = sizeof(startupInfo);
	startupInfo.lpAttributeList = attributes;
#else
	STARTUPINFOA startupInfo = {};
	startupInfo.cb = sizeof(startupInfo);
#endif
	PROCESS_INFORMATION processInfo = {};
	std::vector<char> mutableCommandLine(commandLine.begin(), commandLine.end());
	mutableCommandLine.push_back('\0');
#if defined(OTX_ENABLE_WINDOWS_GUI)
	const BOOL created = CreateProcessA(executablePath, mutableCommandLine.data(), nullptr, nullptr, TRUE,
		CREATE_NEW_CONSOLE | CREATE_NEW_PROCESS_GROUP | EXTENDED_STARTUPINFO_PRESENT, nullptr, nullptr, &startupInfo.StartupInfo, &processInfo);
	const DWORD createError = created ? ERROR_SUCCESS : GetLastError();
	DeleteProcThreadAttributeList(attributes);
	CloseHandle(parentHandle);
#else
	const BOOL created = CreateProcessA(executablePath, mutableCommandLine.data(), nullptr, nullptr, FALSE,
		CREATE_NEW_CONSOLE | CREATE_NEW_PROCESS_GROUP, nullptr, nullptr, &startupInfo, &processInfo);
	const DWORD createError = created ? ERROR_SUCCESS : GetLastError();
#endif
	if (!created)
	{
		tclog() << "[GUI] Failed to start world " << worldId << ": " << createError << "\n";
		return false;
	}

	CloseHandle(processInfo.hThread);
#if defined(OTX_ENABLE_WINDOWS_GUI)
	if (!worldProcesses.add(worldId, processInfo.hProcess))
	{
		CloseHandle(processInfo.hProcess);
		tclog() << "[COORDINATOR] Unable to track world " << worldId << "; its new process may still be running.\n";
		return false;
	}
#else
	CloseHandle(processInfo.hProcess);
#endif
	tclog() << "[GUI] Starting world " << worldId << " - " << server->getName() << ".\n";
	return true;
}
#endif

bool argumentsHandler(const StringVec& args)
{
	StringVec tmp;

	for (const auto& arg : args)
	{
		if (arg == "--help")
		{
			std::clog << "Usage:\n\n"
				<< "\t--config=$1\n"
				<< "\t--data-directory=$1\n"
				<< "\t--logs-directory=$1\n"
				<< "\t--ip=$1\n"
				<< "\t--login-port=$1\n"
				<< "\t--game-port=$1\n"
				<< "\t--status-port=$1\n";
			std::clog << "\t--world-id=$1\n";
			std::clog << "\t--login-server\n";
#if defined(_WIN32) && defined(OTX_ENABLE_WINDOWS_GUI)
			std::clog << "\t--gui\n\t--console\n";
#endif
#if !defined(_WIN32)
			std::clog << "\t--runfile=$1\n";
#endif
			std::clog << "\t--log=$1\n"
				<< "\t--closed\n"
				<< "\t--no-script\n";
			return false;
		}

		if (arg == "--version" || arg == "-v")
		{
			std::string serverDiag = "no", loginServer = "no";
#ifdef __ENABLE_SERVER_DIAGNOSTIC__
			serverDiag = "yes";
#endif
			loginServer = g_loginServerMode ? "yes" : "no";
			std::clog << "The " << SOFTWARE_NAME << " Version: (" << SOFTWARE_VERSION << "." << MINOR_VERSION << ") - Codename: ("
				<< SOFTWARE_CODENAME << ")\n"
				<< "Compiled with " << OTX_COMPILER_INFO << " for arch 64 Bits\n";

			std::clog << "Build date: " << __DATE__ << " " << __TIME__ << "\n\n"
				<< "Lua Version: " << LUA_RELEASE << "\n"
				<< "XML Version: pugixml 1.16\n"
				<< "Network: standalone Asio (C++14)\n"
				<< "ServerDiag: " << serverDiag << "\n"
				<< "LoginServer: " << loginServer << "\n\n"
				<< "Developers: " SOFTWARE_DEVELOPERS "\n"
				<< "Repository: " GIT_REPO "\n\n";
			return false;
		}

		tmp = explodeString(arg, "=");
		if (tmp.empty())
			continue;

		if (tmp[0] == "--config" && tmp.size() > 1)
			g_config.setString(ConfigManager::CONFIG_FILE, tmp[1]);
		else if (tmp[0] == "--data-directory" && tmp.size() > 1)
			g_config.setString(ConfigManager::DATA_DIRECTORY, tmp[1]);
		else if (tmp[0] == "--logs-directory" && tmp.size() > 1)
			g_config.setString(ConfigManager::LOGS_DIRECTORY, tmp[1]);
		else if (tmp[0] == "--ip" && tmp.size() > 1)
			g_config.setString(ConfigManager::IP, tmp[1]);
		else if (tmp[0] == "--login-port" && tmp.size() > 1)
			g_config.setNumber(ConfigManager::LOGIN_PORT, std::atoi(tmp[1].c_str()));
		else if (tmp[0] == "--game-port" && tmp.size() > 1)
			g_config.setString(ConfigManager::GAME_PORT, tmp[1]);
		else if (tmp[0] == "--status-port" && tmp.size() > 1)
			g_config.setNumber(ConfigManager::STATUS_PORT, std::atoi(tmp[1].c_str()));
		else if (tmp[0] == "--world-id" && tmp.size() > 1)
		{
			selectedWorldId = std::atoi(tmp[1].c_str());
			roleSpecified = true;
		}
		else if (tmp[0] == "--login-managed-world")
			loginManagedWorld = true;
#if defined(_WIN32) && defined(OTX_ENABLE_WINDOWS_GUI)
		else if (tmp[0] == "--login-manager-handle" && tmp.size() > 1)
		{
			char* end = nullptr;
			const unsigned long long value = std::strtoull(tmp[1].c_str(), &end, 10);
			if (end && *end == '\0' && value != 0 && value <= UINTPTR_MAX)
				managingLoginProcess = reinterpret_cast<HANDLE>(static_cast<uintptr_t>(value));
		}
#endif
		else if (tmp[0] == "--login-server")
		{
			g_loginServerMode = true;
			roleSpecified = true;
		}
#if !defined(_WIN32)
		else if ((tmp[0] == "--runfile" || tmp[0] == "--pidfile") && tmp.size() > 1)
			g_config.setString(ConfigManager::RUNFILE, tmp[1]);
		else if (tmp[0] == "--daemon")
			g_config.setBool(ConfigManager::DAEMONIZE, true);
#endif
		else if (tmp[0] == "--log" && tmp.size() > 1)
			g_config.setString(ConfigManager::OUTPUT_LOG, tmp[1]);
		else if (tmp[0] == "--closed")
			g_config.setBool(ConfigManager::START_CLOSED, true);
		else if (tmp[0] == "--no-script")
			g_config.setBool(ConfigManager::SCRIPT_SYSTEM, false);
	}

	return true;
}

#if !defined(_WIN32)
int32_t OTSYS_getch()
{
	termios oldt;
	tcgetattr(STDIN_FILENO, &oldt);
	termios newt = oldt;
	newt.c_lflag &= ~(ICANON | ECHO);
	tcsetattr(STDIN_FILENO, TCSANOW, &newt);
	int32_t ch = getchar();
	tcsetattr(STDIN_FILENO, TCSANOW, &oldt);
	return ch;
}
#else
int32_t OTSYS_getch()
{
	return static_cast<int32_t>(getchar());
}
#endif

void allocationHandler()
{
	std::clog << "Allocation failed, server out of memory!\n";
#if defined(_WIN32) && defined(OTX_ENABLE_WINDOWS_GUI)
	if (!g_consoleMode.load())
#endif
	OTSYS_getch();
	std::exit(-1);
}

void startupErrorMessage(const std::string& error = std::string())
{
	if (!error.empty())
	{
		tclog() << "[ERROR] " << error << "\n";
		std::clog.flush();
	}
	if (g_loaderActive.load())
		throw StartupFailure{};

#if defined(_WIN32) && defined(OTX_ENABLE_WINDOWS_GUI)
	if (HWND consoleWindow = GetConsoleWindow())
		ShowWindow(consoleWindow, SW_SHOW);
#else
	OTSYS_getch();
#endif
	std::exit(-1);
}

bool confirmStartupContinuation()
{
#if defined(_WIN32) && defined(OTX_ENABLE_WINDOWS_GUI)
	std::clog.flush();
	if (g_consoleShutdownRequested.load())
		return false;
	g_startupPromptThread.store(GetCurrentThreadId());
	std::string response;
	const bool accepted = static_cast<bool>(std::getline(std::cin, response)) && !response.empty() &&
		(response[0] == 'y' || response[0] == 'Y');
	g_startupPromptThread.store(0);
	return accepted && !g_consoleShutdownRequested.load();
#else
	const int32_t response = OTSYS_getch();
	return response == 'y' || response == 'Y';
#endif
}

void runfileHandler()
{
	std::ofstream f(g_config.getString(ConfigManager::RUNFILE), std::ios::trunc);
}

// Forward declaration (required because main() calls otserv())
void otserv(StringVec args, ServiceManager* services);

// WINDOWS CTRL + C HANDLER
#if defined(_WIN32)
#include <Windows.h>

BOOL WINAPI ConsoleCtrlHandler(DWORD ctrlType)
{
#if defined(OTX_ENABLE_WINDOWS_GUI)
	if (ctrlType == CTRL_C_EVENT || ctrlType == CTRL_BREAK_EVENT || ctrlType == CTRL_CLOSE_EVENT ||
		ctrlType == CTRL_LOGOFF_EVENT || ctrlType == CTRL_SHUTDOWN_EVENT)
	{
		g_consoleShutdownRequested.store(true);
		if (ctrlType != CTRL_C_EVENT && ctrlType != CTRL_BREAK_EVENT)
		{
			for (unsigned int i = 0; i < 250 && !g_consoleShutdownComplete.load(); ++i)
				Sleep(100);
		}
		return TRUE;
	}
	return FALSE;
#else
	switch (ctrlType)
	{
		case CTRL_C_EVENT:
		case CTRL_CLOSE_EVENT:
		case CTRL_LOGOFF_EVENT:
		case CTRL_SHUTDOWN_EVENT:
		{
			// The server cannot perform an orderly game shutdown until loading
			// has completed. Exit directly for a console close event instead of
			// entering the normal save-and-shutdown flow.
			if (!g_startupComplete.load())
			{
				if (ctrlType == CTRL_CLOSE_EVENT)
				{
					tclog() << "[SHUTDOWN] Window close detected while the server is starting up\n";
					ExitProcess(0);
					return TRUE;
				}

				if (ctrlType == CTRL_C_EVENT)
					tclog() << "[SHUTDOWN] Ctrl + C ignored — server is still starting up\n";
				else if (ctrlType == CTRL_LOGOFF_EVENT)
					tclog() << "[SHUTDOWN] Logoff ignored — server is still starting up\n";
				else if (ctrlType == CTRL_SHUTDOWN_EVENT)
					tclog() << "[SHUTDOWN] System shutdown ignored — server is still starting up\n";

				return TRUE;
			}

			// Check manual shutdown → avoid auto-restart
			g_manualShutdown.store(true);

			// Prevent multiple shutdown attempts
			if (g_shuttingDown.exchange(true))
				return TRUE;

			// Message based on the event type
			if (ctrlType == CTRL_CLOSE_EVENT)
				tclog() << "[SHUTDOWN] Window close detected — saving server state...\n";
			else if (ctrlType == CTRL_C_EVENT)
				tclog() << "[SHUTDOWN] Ctrl + C detected — saving server state...\n";
			else if (ctrlType == CTRL_LOGOFF_EVENT)
				tclog() << "[SHUTDOWN] User logoff detected — saving server state...\n";
			else if (ctrlType == CTRL_SHUTDOWN_EVENT)
				tclog() << "[SHUTDOWN] System shutdown detected — saving server state...\n";

			// Save only once
			if (!g_shutdownAlreadySaved)
			{
				g_shutdownAlreadySaved = true;

				const bool saved = g_game.saveGameState(uint8_t(SAVE_PLAYERS) | uint8_t(SAVE_MAP) | uint8_t(SAVE_STATE));

				tclog() << (saved ? "[SHUTDOWN] Save completed successfully\n" : "[SHUTDOWN] Save failed\n");
			}

			tclog() << "[SHUTDOWN] Server will shut down in 2 seconds...\n";
			std::this_thread::sleep_for(std::chrono::seconds(2));

			g_game.setGameState(GAMESTATE_SHUTDOWN_NOW);
			return TRUE;
		}
	}

	return FALSE;
#endif
}
#endif

// LINUX SIGNAL HANDLER
#if !defined(_WIN32)
void signalHandler(int32_t sig)
{
	// Prevent multiple shutdown signals
	if (g_shuttingDown.exchange(true))
		return;

	switch (sig)
	{
		case SIGHUP:
		{
			auto saveGame = [&]()
			{
				g_game.saveGameState(uint8_t(SAVE_PLAYERS) | uint8_t(SAVE_MAP) | uint8_t(SAVE_STATE));
			};
			g_dispatcher.addTask(createTask(std::move(saveGame)));
			break;
		}

		case SIGTRAP:
			g_game.cleanMap();
			break;

		case SIGCHLD:
			g_game.proceduralRefresh();
			break;

		case SIGUSR1:
		{
			auto closeGame = [&]()
			{
				g_game.setGameState(GAMESTATE_CLOSED);
			};
			g_dispatcher.addTask(createTask(std::move(closeGame)));
			break;
		}

		case SIGUSR2:
			g_game.setGameState(GAMESTATE_NORMAL);
			break;

		case SIGCONT:
		{
			auto reload = [&]()
			{
				g_game.reloadInfo(RELOAD_ALL, 0, false);
			};
			g_dispatcher.addTask(createTask(std::move(reload)));
			break;
		}

		case SIGQUIT:
		{
			auto shutdown = [&]()
			{
				g_game.setGameState(GAMESTATE_SHUTDOWN);
			};
			g_dispatcher.addTask(createTask(std::move(shutdown)));
			break;
		}

		case SIGTERM:
		{
			auto shutdown = [&]()
			{
				g_game.shutdown();
			};
			g_dispatcher.addTask(createTask(std::move(shutdown)));
			g_dispatcher.stop();
			g_scheduler.stop();
			g_stats.stop();
			break;
		}

		case SIGINT:
		{
			auto saveAndShutdown = [&]()
			{
				tclog() << "[SHUTDOWN] Ctrl + C detected — saving server state...\n";

				const bool saved = g_game.saveGameState(uint8_t(SAVE_PLAYERS) | uint8_t(SAVE_MAP) | uint8_t(SAVE_STATE));

				tclog() << (saved ? "[SHUTDOWN] Save completed. Shutting down in 2 seconds...\n"
					: "[SHUTDOWN] Save failed. Shutting down in 2 seconds...\n");
				std::this_thread::sleep_for(std::chrono::seconds(2));

				g_game.setGameState(GAMESTATE_SHUTDOWN);
			};
			g_dispatcher.addTask(createTask(std::move(saveAndShutdown)));
			break;
		}

		default:
			break;
	}
}
#endif

int main(int argc, char* argv[])
{
#if defined(_WIN32)
	RuntimePaths::ensureDirectories();
	SetUnhandledExceptionFilter(CrashHandler);
#if defined(OTX_ENABLE_WINDOWS_GUI)
	const bool consoleAvailable = windows_console::prepareConsoleStreams();
	const WindowsInterfacePreference interfacePreference = parseWindowsInterfacePreference(argc, argv);
	if (interfacePreference == WindowsInterfacePreference::Conflict)
	{
		std::cerr << "[ERROR] Choose either --gui or --console, not both.\n";
		return 1;
	}
	g_consoleMode.store(interfacePreference == WindowsInterfacePreference::Console);
	if (!consoleAvailable)
	{
		std::cerr << "[ERROR] Startup requires usable standard input, output and error streams for prompts and recovery.\n";
		return 1;
	}
	SetConsoleOutputCP(CP_UTF8);
	SetConsoleCP(CP_UTF8);
#endif
#endif
	CrashSave::install();

	std::srand(static_cast<uint32_t>(OTSYS_TIME()));

	StringVec args(argv, argv + argc);
	if (argc > 1 && !argumentsHandler(args))
		return 0;

	std::set_new_handler(allocationHandler);

	ServiceManager servicer;
	g_config.startup();

#if defined(_WIN32)
	WSADATA wsa;
	if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0)
	{
		startupErrorMessage("Windows networking initialization failed (WSAStartup). Restart Windows or verify that the Winsock networking "
			"components are available before starting the server.");
		return 0;
	}

	SetConsoleCtrlHandler(ConsoleCtrlHandler, TRUE);
#endif

#if !defined(_WIN32)
	struct sigaction sa;
	sigemptyset(&sa.sa_mask);
	sa.sa_flags = 0;

	sa.sa_handler = SIG_IGN;
	sigaction(SIGPIPE, &sa, nullptr);

	sa.sa_handler = signalHandler;
	sigaction(SIGHUP, &sa, nullptr);
	sigaction(SIGTRAP, &sa, nullptr);
	sigaction(SIGCHLD, &sa, nullptr);
	sigaction(SIGUSR1, &sa, nullptr);
	sigaction(SIGUSR2, &sa, nullptr);
	sigaction(SIGCONT, &sa, nullptr);
	sigaction(SIGQUIT, &sa, nullptr);
	sigaction(SIGTERM, &sa, nullptr);
	sigaction(SIGINT, &sa, nullptr);
#endif

	// Start core threads BEFORE loading the server
	g_dispatcher.start();
	g_scheduler.start();
	g_stats.start();

	// Watchdog thread
	std::thread(watchdogThread).detach();

	// Initialize output handler
	OutputHandler::getInstance();

#if defined(_WIN32) && defined(OTX_ENABLE_WINDOWS_GUI)
	WindowsGui windowsGui;
	if (!g_consoleMode.load() && !windowsGui.start(g_loginServerMode))
	{
		g_consoleMode.store(true);
		tclog() << "[GUI] Initialization failed; switching to console mode. See the preceding GUI error.\n";
	}
	if (g_consoleMode.load() && !consoleAvailable)
	{
		std::cerr << "[ERROR] Console control is unavailable; startup aborted.\n";
		g_dispatcher.shutdown();
		g_scheduler.shutdown();
		g_stats.shutdown();
		g_dispatcher.join();
		g_scheduler.join();
		g_stats.join();
		WSACleanup();
		return 1;
	}
	if (!g_consoleMode.load())
	{
		USEROBJECTFLAGS flags = {};
		DWORD length = 0;
		if (!GetUserObjectInformationA(GetProcessWindowStation(), UOI_FLAGS, &flags, sizeof(flags), &length) ||
			!(flags.dwFlags & WSF_VISIBLE))
		{
			windowsGui.stop();
			g_consoleMode.store(true);
			tclog() << "[GUI] No interactive window station is available; starting in console mode.\n";
		}
	}
	if (!g_consoleMode.load() && !windowsGui.isRunning())
	{
		if (HWND consoleWindow = GetConsoleWindow())
			ShowWindow(consoleWindow, SW_SHOW);
		tclog() << "[GUI] Administration stopped during initialization; startup aborted.\n";
		windowsGui.stop();
		g_dispatcher.shutdown();
		g_scheduler.shutdown();
		g_stats.shutdown();
		g_dispatcher.join();
		g_scheduler.join();
		g_stats.join();
		WSACleanup();
		return 1;
	}
	windowsGui.setStartupComplete(false);
	std::thread loginPresenceWatcher;
	std::thread worldShutdownWatcher;
	std::thread consoleInput;
	std::atomic<bool> controlStop{false};
	std::atomic<bool> shutdownQueued{false};
	auto handleCommand = [](WindowsGui::Command command)
	{
		g_dispatcher.addTask(createTask(std::move(command), "Windows GUI command", ""));
	};
	windowsGui.setCommandSink(std::move(handleCommand));
	auto handleShutdown = []()
	{
		g_consoleShutdownRequested.store(true);
	};
	windowsGui.setShutdownSink(std::move(handleShutdown));
	auto activateConsole = []()
	{
		if (HWND consoleWindow = GetConsoleWindow())
		{
			if (!showAndFocusWindow(consoleWindow))
				tclog() << "[CONSOLE] Windows did not grant foreground focus; select the console from the taskbar.\n";
		}
		OutputHandler::getInstance()->writePlain("Dedicated console mode. Special GUI functions are unavailable.\n"
			"Commands: help, worlds, start <world id>, shutdown.\n\n");
	};
	if (g_consoleMode.load())
		activateConsole();
	auto monitorControls = [&]()
	{
		bool inputFailed = false;
		bool guiFailureReported = false;
		auto nextShutdownAttempt = std::chrono::steady_clock::now();
		while (!controlStop.load())
		{
			const DWORD promptThreadId = g_startupPromptThread.load();
			if (g_consoleShutdownRequested.load() && promptThreadId)
			{
				HANDLE promptThread = OpenThread(THREAD_TERMINATE, FALSE, promptThreadId);
				if (promptThread)
				{
					CancelSynchronousIo(promptThread);
					CloseHandle(promptThread);
				}
			}
			if (!g_consoleMode.load() && windowsGui.takeConsoleModeRequest() &&
				g_startupComplete.load() && !g_consoleShutdownRequested.load() && windowsGui.isRunning())
			{
				if (!GetConsoleWindow())
					tclog() << "[CONSOLE] Cannot switch: no console window is available. The GUI remains active.\n";
				else if (!windows_console::interactiveConsoleStreams())
					tclog() << "[CONSOLE] Cannot switch: standard streams are redirected or unavailable. The GUI remains active.\n";
				else
				{
					g_consoleMode.store(true);
					activateConsole();
					windowsGui.stop();
				}
			}
			if (!g_consoleMode.load() && !windowsGui.isRunning() && !guiFailureReported)
			{
				guiFailureReported = true;
				if (HWND consoleWindow = GetConsoleWindow())
					ShowWindow(consoleWindow, SW_SHOW);
				tclog() << "[GUI] Administration stopped unexpectedly; requesting server shutdown. "
					<< "Restart the server to restore the interface.\n";
				g_consoleShutdownRequested.store(true);
			}
			if (g_consoleMode.load() && consoleAvailable && g_startupComplete.load() && !consoleInput.joinable() && !inputFailed)
			{
				auto readCommands = [&]()
				{
					std::string line;
					while (!controlStop.load() && std::getline(std::cin, line))
					{
						const ConsoleCommand command = parseConsoleCommand(line);
						if (command.kind == ConsoleCommandKind::Empty)
							continue;
						if (command.kind == ConsoleCommandKind::Shutdown)
							g_consoleShutdownRequested.store(true);
						else if (command.kind == ConsoleCommandKind::Help)
							tclog() << "[CONSOLE] help | worlds | start <world id> | shutdown\n";
						else if (command.kind == ConsoleCommandKind::Worlds)
						{
							g_dispatcher.addTask(createTask([]()
							{
								if (!g_loginServerMode)
								{
									tclog() << "[CONSOLE] World management is available only in the Login Server.\n";
									return;
								}
								for (const auto& world : getWorldPresenceStates())
									tclog() << "[WORLD] " << world.id << " - " << world.name << (world.open ? " OPEN\n" : " CLOSED\n");
							}, "Console worlds", ""));
						}
						else if (command.kind == ConsoleCommandKind::Start)
						{
							g_dispatcher.addTask(createTask([id = command.worldId]()
							{
								if (g_loginServerMode)
									launchWorldProcess(id);
								else
									tclog() << "[CONSOLE] Only the Login Server can start worlds.\n";
							}, "Console start world", ""));
						}
						else
							tclog() << "[CONSOLE] Unknown command. Type help.\n";
					}
					if (!controlStop.load())
					{
						tclog() << "[CONSOLE] Standard input closed; requesting shutdown.\n";
						g_consoleShutdownRequested.store(true);
					}
				};
				try
				{
					consoleInput = std::thread(std::move(readCommands));
				}
				catch (const std::exception& error)
				{
					inputFailed = true;
					tclog() << "[CONSOLE] Cannot start input thread: " << error.what() << "; requesting shutdown.\n";
					g_consoleShutdownRequested.store(true);
				}
			}
			if (g_startupComplete.load() && g_consoleShutdownRequested.load() &&
				std::chrono::steady_clock::now() >= nextShutdownAttempt && !shutdownQueued.exchange(true))
			{
				nextShutdownAttempt = std::chrono::steady_clock::now() + std::chrono::seconds(1);
				g_dispatcher.addTask(createTask([&]()
				{
					if (g_loginServerMode)
					{
						if (!requestEnvironmentShutdown())
						{
							tclog() << "[SHUTDOWN] Unable to write the environment shutdown request; retry required.\n";
							if (!g_consoleMode.load() && windowsGui.isRunning())
								g_consoleShutdownRequested.store(false);
							shutdownQueued.store(false);
							windowsGui.allowShutdownRetry();
							return;
						}
						g_manualShutdown.store(true);
						g_shuttingDown.store(true);
						tclog() << "[SHUTDOWN] Environment shutdown requested; waiting for worlds.\n";
						servicer.post([&servicer]() { servicer.stop(); });
					}
					else
					{
						g_manualShutdown.store(true);
						tclog() << "[SHUTDOWN] Saving and stopping the world.\n";
						g_game.setGameState(GAMESTATE_SHUTDOWN);
					}
				}, "Windows coordinated shutdown", ""));
			}
			std::this_thread::sleep_for(std::chrono::milliseconds(100));
		}
	};
	std::thread controlMonitor;
	try
	{
		controlMonitor = std::thread(std::move(monitorControls));
	}
	catch (const std::exception& error)
	{
		tclog() << "[ERROR] Cannot start the control monitor: " << error.what() << "\n";
		windowsGui.stop();
		g_dispatcher.shutdown();
		g_scheduler.shutdown();
		g_stats.shutdown();
		g_dispatcher.join();
		g_scheduler.join();
		g_stats.join();
		WSACleanup();
		return 1;
	}

	std::ostringstream startupBanner;
	startupBanner << "The " << SOFTWARE_NAME << " Version: (" << SOFTWARE_VERSION << "." << MINOR_VERSION << ") - Codename: ("
		<< SOFTWARE_CODENAME << ")\n"
		<< "Compiled with " << OTX_COMPILER_INFO << " for arch 64 Bits"
		<< " at " << __DATE__ << " " << __TIME__ << "\n\n"
		<< "Lua Version: " << LUA_RELEASE << "\n"
		<< "XML Version: pugixml 1.16\n"
		<< "Network: standalone Asio (C++14)\n\n";
	OutputHandler::getInstance()->writePlain(startupBanner.str());
#endif

	// Run otserv() synchronously but WITHOUT blocking the console window
	g_loaderDone.store(false);
	g_loaderActive.store(true);
#if defined(_WIN32) && defined(OTX_ENABLE_WINDOWS_GUI)
	std::atomic<bool> loaderFailed{false};
#endif

	auto loadServer = [&]()
	{
		try
		{
			otserv(args, &servicer);
		}
		catch (const StartupFailure&)
		{
#if defined(_WIN32) && defined(OTX_ENABLE_WINDOWS_GUI)
			loaderFailed.store(true);
#endif
			servicer.stop();
		}
#if defined(_WIN32) && defined(OTX_ENABLE_WINDOWS_GUI)
		catch (const std::exception& error)
		{
			tclog() << "[ERROR] Unexpected startup exception: " << error.what() << "\n";
			loaderFailed.store(true);
			servicer.stop();
		}
		catch (...)
		{
			tclog() << "[ERROR] Unknown startup exception.\n";
			loaderFailed.store(true);
			servicer.stop();
		}
#endif
		g_loaderActive.store(false);
		g_loaderDone.store(true);
		g_loaderSignal.notify_one();
	};
	g_dispatcher.addTask(createTask(std::move(loadServer)));

	// Soft wait: does NOT freeze the window
	while (!g_loaderDone.load())
	{
		std::this_thread::sleep_for(std::chrono::milliseconds(50));
	}

	// Server loaded
#if defined(_WIN32) && defined(OTX_ENABLE_WINDOWS_GUI)
	const bool serverStarted = !loaderFailed.load() && servicer.is_running();
#else
	const bool serverStarted = servicer.is_running();
#endif
	if (serverStarted)
	{
		g_serverFullyLoaded = !g_loginServerMode;
#if !defined(_WIN32) || !defined(OTX_ENABLE_WINDOWS_GUI)
		g_startupComplete.store(true);
#endif
#if defined(_WIN32) && defined(OTX_ENABLE_WINDOWS_GUI)
		if (g_loginServerMode)
			removeEnvironmentShutdownRequest();
		startRuntimePresence(g_loginServerMode, selectedWorldId >= 0 ? static_cast<uint32_t>(selectedWorldId) : 0,
			g_config.getBool(ConfigManager::LOGIN_ONLY_LOGINSERVER));
#endif

		tclog() << "[READY] " << g_config.getString(ConfigManager::SERVER_NAME) << " is ONLINE\n\n";

#if defined(_WIN32) && defined(OTX_ENABLE_WINDOWS_GUI)
		if (!g_loginServerMode && startupSelectedWorldIds.size() > 1)
		{
			for (size_t i = 1; i < startupSelectedWorldIds.size(); ++i)
				launchWorldProcess(startupSelectedWorldIds[i]);
		}

		if (g_loginServerMode)
		{
			std::vector<WindowsGui::WorldInfo> configuredWorlds;
			const GameServers* gameServers = GameServers::getInstance();
			for (auto it = gameServers->getFirstServer(); it != gameServers->getLastServer(); ++it)
				configuredWorlds.push_back({it->first, it->second->getName(), false});
			windowsGui.setWorlds(configuredWorlds);
			windowsGui.setWorldStates(getWorldPresenceStates());
			auto launchWorld = [](uint32_t worldId)
			{
				launchWorldProcess(worldId);
			};
			windowsGui.setWorldLaunchSink(std::move(launchWorld));
		}
		if (g_loginServerMode)
		{
			auto watchLoginPresence = [&windowsGui]()
			{
				std::map<uint32_t, bool> previousStates;
				bool firstSample = true;
				bool lastAllOpen = false;
				while (!environmentWatcherStop.load() && !g_shuttingDown.load())
				{
					const std::vector<WindowsGui::WorldInfo> states = getWorldPresenceStates();
					auto isWorldOpen = [](const WindowsGui::WorldInfo& world)
					{
						return world.open;
					};
					const bool active = !states.empty() && std::all_of(states.begin(), states.end(), std::move(isWorldOpen));
					windowsGui.setWorldStates(states);
					for (const WindowsGui::WorldInfo& world : states)
					{
						auto previous = previousStates.find(world.id);
						if (previous == previousStates.end() || previous->second != world.open)
						{
							tclog() << "[WORLD] World " << world.id << " - " << world.name
								<< (world.open ? " is OPEN.\n" : " is CLOSED.\n");
						}
						previousStates[world.id] = world.open;
					}
					if (firstSample || active != lastAllOpen)
					{
						windowsGui.setVisible(!active);
						lastAllOpen = active;
						firstSample = false;
					}
					std::this_thread::sleep_for(std::chrono::seconds(1));
				}
			};
			loginPresenceWatcher = std::thread(std::move(watchLoginPresence));
		}
		else
		{
			auto watchWorldShutdown = [&servicer]()
			{
				while (!environmentWatcherStop.load())
				{
					if (environmentShutdownRequested() ||
						(loginManagedWorld && managingLoginProcess && WaitForSingleObject(managingLoginProcess, 0) != WAIT_TIMEOUT))
					{
						tclog() << "[COORDINATOR] Environment shutdown requested by Login Server.\n";
						auto postShutdown = []()
						{
							auto shutdown = []()
							{
								g_manualShutdown.store(true);
								g_game.setGameState(GAMESTATE_SHUTDOWN);
							};
							g_dispatcher.addTask(createTask(std::move(shutdown), "Environment shutdown", ""));
						};
						servicer.post(std::move(postShutdown));
						return;
					}
					std::this_thread::sleep_for(std::chrono::seconds(1));
				}
			};
			worldShutdownWatcher = std::thread(std::move(watchWorldShutdown));
		}
#endif
		g_startupComplete.store(true);
#if defined(_WIN32) && defined(OTX_ENABLE_WINDOWS_GUI)
		windowsGui.setStartupComplete(true);
#endif

		servicer.run();
#if defined(_WIN32) && defined(OTX_ENABLE_WINDOWS_GUI)
		environmentWatcherStop.store(true);
		if (loginPresenceWatcher.joinable())
			loginPresenceWatcher.join();
		if (worldShutdownWatcher.joinable())
			worldShutdownWatcher.join();
		if (g_loginServerMode && environmentShutdownStarted.load())
		{
			tclog() << "[SHUTDOWN] Waiting for managed world processes to exit.\n";
			while (managedWorldsRunning() || hasActiveWorldPresence())
				std::this_thread::sleep_for(std::chrono::seconds(1));
		}
#endif
		if (g_loginServerMode)
		{
			tclog() << "[SHUTDOWN] Login Server services stopped. Shutting down support threads.\n";
			g_scheduler.shutdown();
			g_dispatcher.shutdown();
			g_stats.shutdown();
		}
	}
	else
	{
		g_startupComplete.store(false);
#if defined(_WIN32) && defined(OTX_ENABLE_WINDOWS_GUI)
		if (loginPresenceWatcher.joinable())
			loginPresenceWatcher.join();
#endif
		g_dispatcher.shutdown();
		g_scheduler.shutdown();
		g_stats.shutdown();
#if defined(_WIN32) && defined(OTX_ENABLE_WINDOWS_GUI)
		if (g_startupConfigurationRejected.load() || g_serialReviewFinished.load())
		{
			windowsGui.stop();
		}
		else
		{
			windowsGui.setStartupFailed();
			while (windowsGui.isRunning())
				std::this_thread::sleep_for(std::chrono::milliseconds(50));
		}
#endif
	}

#if defined(_WIN32) && defined(OTX_ENABLE_WINDOWS_GUI)
	g_startupComplete.store(false);
	controlStop.store(true);
	controlMonitor.join();
	if (consoleInput.joinable())
	{
		HANDLE inputThread = consoleInput.native_handle();
		while (WaitForSingleObject(inputThread, 50) == WAIT_TIMEOUT)
			CancelSynchronousIo(inputThread);
		consoleInput.join();
	}
#endif

	g_scheduler.join();
	g_dispatcher.join();
	g_stats.join();

#if defined(_WIN32) && defined(OTX_ENABLE_WINDOWS_GUI)
	windowsGui.stop();
#endif

#if defined(_WIN32) && defined(OTX_ENABLE_WINDOWS_GUI)
	stopRuntimePresence();
	if (managingLoginProcess)
		CloseHandle(managingLoginProcess);
#endif

#if defined(_WIN32)
#if defined(OTX_ENABLE_WINDOWS_GUI)
	g_consoleShutdownComplete.store(true);
#endif
	SetConsoleCtrlHandler(ConsoleCtrlHandler, FALSE);
	WSACleanup();
#endif

#if defined(_WIN32) && defined(OTX_ENABLE_WINDOWS_GUI)
	return serverStarted || g_serialReviewFinished.load() ? 0 : 1;
#else
	return 0;
#endif
}

#if defined(_WIN32) && defined(OTX_ENABLE_WINDOWS_GUI)
int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int)
{
	return main(__argc, __argv);
}
#endif

static Database* connectConfiguredDatabase()
{
	Database* db = Database::getInstance();
	const int64_t reconnectAttempts = std::max<int64_t>(0, g_config.getNumber(ConfigManager::MYSQL_RECONNECTION_ATTEMPTS));
	for (int64_t attempt = 0; db && attempt <= reconnectAttempts; ++attempt)
	{
		if (db->connect())
			return db;
		if (attempt < reconnectAttempts)
		{
			tclog() << "[SQL] Connection attempt " << (attempt + 1) << " failed; retrying...\n";
			std::this_thread::sleep_for(std::chrono::seconds(1));
		}
	}
	startupErrorMessage("Couldn't establish SQL connection. Check sqlHost, sqlPort, sqlUser, sqlPass, and sqlDatabase in "
		"config.lua, then verify that the database server is running and accepting connections.");
	return nullptr;
}

#if defined(_WIN32) && defined(OTX_ENABLE_WINDOWS_GUI)
namespace
{
bool prepareSerialReviewAudit(Database* db, std::string& error)
{
	const std::string grantee = "CONCAT(QUOTE(SUBSTRING_INDEX(CURRENT_USER(),'@',1)),'@',"
		"QUOTE(SUBSTRING_INDEX(CURRENT_USER(),'@',-1)))";
	const auto hasSchemaPrivilege = [&](const std::string& privilege)
	{
		int64_t count = 0;
		return reviewScalar(db, "SELECT ((SELECT COUNT(*) FROM information_schema.user_privileges WHERE grantee = " + grantee +
			" AND privilege_type = '" + privilege + "') + (SELECT COUNT(*) FROM information_schema.schema_privileges WHERE grantee = " +
			grantee + " AND table_schema = DATABASE() AND privilege_type = '" + privilege + "')) AS value", count) && count > 0;
	};
	if (!hasSchemaPrivilege("SELECT") || !hasSchemaPrivilege("TRIGGER"))
	{
		error = "Serial review requires SELECT and TRIGGER privileges granted directly on the database or globally "
			"to verify all foreign keys and triggers.";
		return false;
	}
	const std::string create = "CREATE TABLE IF NOT EXISTS otx_serial_review_audit ("
		"id BIGINT UNSIGNED NOT NULL AUTO_INCREMENT PRIMARY KEY, "
		"recorded_at TIMESTAMP NOT NULL DEFAULT CURRENT_TIMESTAMP, "
		"source VARCHAR(32) NOT NULL, owner_id BIGINT NOT NULL, world_id BIGINT NOT NULL, "
		"tile_id BIGINT NOT NULL, sid BIGINT NOT NULL, pid BIGINT NOT NULL, "
		"itemtype BIGINT NOT NULL, item_count BIGINT NOT NULL, "
		"player_id BIGINT NOT NULL, player_name TEXT NOT NULL, account_id BIGINT NOT NULL, player_world BIGINT NOT NULL, "
		"house_id BIGINT NOT NULL, house_owner BIGINT NOT NULL, house_guild TINYINT NOT NULL, guild_name TEXT NOT NULL, "
		"serial VARBINARY(1020) NOT NULL, attributes LONGBLOB NOT NULL) ENGINE=InnoDB";
	if (!db->query(create))
	{
		error = "Unable to create the serial review audit table.";
		return false;
	}
	int64_t count = 0;
	if (!reviewScalar(db, "SELECT COUNT(*) AS value FROM information_schema.tables WHERE table_schema = DATABASE() "
		"AND table_name IN ('player_items','player_depotitems','tile_items','otx_serial_review_audit') "
		"AND engine = 'InnoDB' AND table_type = 'BASE TABLE'", count) || count != 4)
	{
		error = "All item and audit tables must exist and use InnoDB.";
		return false;
	}
	if (!reviewScalar(db, "SELECT COUNT(*) AS value FROM information_schema.triggers WHERE trigger_schema = DATABASE() "
		"AND event_object_table IN ('player_items','player_depotitems','tile_items','otx_serial_review_audit')", count) || count != 0)
	{
		error = "Item or audit table triggers prevent safe review.";
		return false;
	}
	if (!reviewScalar(db, "SELECT COUNT(*) AS value FROM information_schema.referential_constraints WHERE "
		"unique_constraint_schema = DATABASE() AND referenced_table_name IN "
		"('player_items','player_depotitems','tile_items','otx_serial_review_audit')", count) || count != 0)
	{
		error = "Foreign keys referencing item or audit rows prevent safe review.";
		return false;
	}
	return true;
}

std::string serialReviewLabel(const SerialReviewItem& item)
{
	std::ostringstream out;
	out << "Player: " << (item.playerName.empty() ? "unavailable" : item.playerName)
		<< " (ID " << item.playerId << ", account " << item.accountId << ", world " << item.playerWorld << ")\n"
		<< "Role: " << (item.source != "tile_items" ? "storage owner" : (item.houseGuild ? "current guild leader" : "current house owner"))
		<< " | Table: " << item.source << "\n";
	if (item.source == "tile_items")
		out << "House: " << item.houseId << " | Owner " << (item.houseGuild ? "guild" : "player") << " ID: " << item.houseOwner
			<< " | Guild: " << (item.guildName.empty() ? "unavailable" : item.guildName)
			<< " | World: " << item.worldId << " | Tile: " << item.tileId << "\n";
	out << "SID: " << item.sid << " | PID: " << item.pid << " | Item: " << item.itemType << " | Count: " << item.count;
	return out.str();
}

std::string readableReviewSerial(const std::string& hex)
{
	if (!isReviewHex(hex))
		return "[invalid serial encoding]";
	std::string value;
	for (size_t i = 0; i < hex.size(); i += 2)
	{
		const auto digit = [](char c) { return c <= '9' ? c - '0' : c - 'A' + 10; };
		const int c = digit(hex[i]) * 16 + digit(hex[i + 1]);
		if (c < 32 || c > 126)
			return "HEX " + hex;
		value += static_cast<char>(c);
	}
	return value;
}

bool runSerialReview(Database* db, std::string& error)
{
	if (!ReviewLock::acquireAll(db, error))
		return false;
	struct LockGuard
	{
		Database* db;
		~LockGuard()
		{
			if (db->isConnected())
				ReviewLock::releaseAll(db);
			else
				std::clog << "[SERIAL REVIEW] Database connection lost; session locks are released when the session ends.\n";
		}
	} guard{db};

	if (!ReviewLock::holdsAll(db, error) || !prepareSerialReviewAudit(db, error))
		return false;
	std::vector<SerialReviewItem> items;
	int64_t unidentified = 0;
	if (!listSerialReviewItems(db, items, unidentified, error))
		return false;
	tclog() << "[SERIAL REVIEW] " << items.size() << " duplicate rows; " << unidentified
		<< " rows with empty or one-character serials cannot be reviewed.\n";
	std::vector<std::vector<SerialReviewItem>> groups;
	for (size_t begin = 0; begin < items.size();)
	{
		size_t end = begin + 1;
		while (end < items.size() && items[end].serialHex == items[begin].serialHex)
			++end;
		groups.emplace_back(items.begin() + begin, items.begin() + end);
		begin = end;
	}
	size_t deleted = 0;
	for (size_t groupIndex = 0; groupIndex < groups.size(); ++groupIndex)
	{
		std::vector<SerialReviewItem>& group = groups[groupIndex];
		size_t selected = 0;
		while (selected < group.size() && group.size() > 1)
		{
			std::ostringstream message;
			message << "Serial: " << readableReviewSerial(group[selected].serialHex) << "\n"
				<< "Repeated serials do not prove illicit duplication. Review every location before deciding.\n"
				<< "Keep all other servers and external database writers stopped; make a database backup.\n\n"
				<< ">>> SELECTED ROW <<<\n" << serialReviewLabel(group[selected]) << "\n\n";
			for (size_t i = 0; i < group.size(); ++i)
				if (i != selected)
					message << "Other row:\n" << serialReviewLabel(group[i]) << "\n\n";
			const DuplicateReviewDecision decision = windowsGuiReviewPrompt(DuplicateReviewPrompt::Item, message.str());
			if (decision == DuplicateReviewDecision::Stop)
			{
				tclog() << "[SERIAL REVIEW] Review stopped by operator; " << deleted << " rows deleted.\n";
				return true;
			}
			if (decision == DuplicateReviewDecision::Keep)
			{
				++selected;
				continue;
			}
			if (decision == DuplicateReviewDecision::DeletePlayer)
			{
				const int64_t playerId = group[selected].playerId;
				if (playerId <= 0 || group[selected].playerName.empty())
				{
					if (windowsGuiReviewPrompt(DuplicateReviewPrompt::Notice, "The selected row has no identified player; it must be reviewed individually.") != DuplicateReviewDecision::Proceed)
						return true;
					continue;
				}
				const std::vector<std::pair<size_t, size_t>> planned = serialreview::planPlayerRows(groups, groupIndex, selected, playerId);
				std::ostringstream preview;
				preview << "Player batch: " << group[selected].playerName << " (ID " << playerId << ")\n"
					<< "Only pending rows for this player are included. Previously kept rows are excluded. "
					<< "At least one copy per serial is retained. House and guild roles identify current owners, not who placed an item.\n"
					<< "Each row is committed separately; errors can leave a partially completed batch. Containers with contents are kept.\n\n";
				size_t plannedIndex = 0;
				for (size_t g = groupIndex; g < groups.size() && plannedIndex < planned.size(); ++g)
				{
					if (planned[plannedIndex].first != g)
						continue;
					preview << "Serial: " << readableReviewSerial(groups[g][0].serialHex) << "\n";
					for (size_t i = 0; i < groups[g].size(); ++i)
					{
						const bool remove = plannedIndex < planned.size() && planned[plannedIndex].first == g && planned[plannedIndex].second == i;
						if (remove)
							++plannedIndex;
						preview << (remove ? "DELETE:\n" : "KEEP:\n") << serialReviewLabel(groups[g][i]) << "\n\n";
					}
				}
				if (planned.empty())
				{
					if (windowsGuiReviewPrompt(DuplicateReviewPrompt::Notice, "There are no pending removable rows for this player.") != DuplicateReviewDecision::Proceed)
						return true;
					continue;
				}
				const DuplicateReviewDecision batchDecision = windowsGuiReviewPrompt(DuplicateReviewPrompt::PlayerBatch, preview.str());
				if (batchDecision == DuplicateReviewDecision::Stop)
					return true;
				if (batchDecision == DuplicateReviewDecision::Keep)
					continue;
				if (batchDecision != DuplicateReviewDecision::Delete)
				{
					error = "Unexpected player batch decision; no batch items were deleted.";
					return false;
				}
				size_t skipped = 0;
				for (auto it = planned.rbegin(); it != planned.rend(); ++it)
				{
					std::vector<SerialReviewItem>& batchGroup = groups[it->first];
					const SerialReviewItem& item = batchGroup[it->second];
					bool hasChildren = false;
					if (!deleteSerialReviewItem(db, item, batchGroup, hasChildren, error))
					{
						if (!hasChildren || !db->isConnected())
							return false;
						tclog() << "[SERIAL REVIEW] Batch item kept: " << serialReviewLabel(item) << " | Serial: "
							<< readableReviewSerial(item.serialHex) << " | " << error << "\n";
						error.clear();
						++skipped;
						continue;
					}
					tclog() << "[SERIAL REVIEW] Batch item deleted: " << serialReviewLabel(item) << " | Serial: "
						<< readableReviewSerial(item.serialHex) << "\n";
					++deleted;
					batchGroup.erase(batchGroup.begin() + it->second);
				}
				std::ostringstream result;
				result << "Player batch finished. Deleted: " << planned.size() - skipped << "; containers kept: " << skipped << ".";
				if (windowsGuiReviewPrompt(DuplicateReviewPrompt::Notice, result.str()) != DuplicateReviewDecision::Proceed)
					return true;
				continue;
			}
			if (decision != DuplicateReviewDecision::Delete)
			{
				error = "Unexpected review decision; no item was deleted.";
				return false;
			}
			bool hasChildren = false;
			if (!deleteSerialReviewItem(db, group[selected], group, hasChildren, error))
			{
				if (!hasChildren || !db->isConnected())
					return false;
				tclog() << "[SERIAL REVIEW] " << error << "\n";
				const DuplicateReviewDecision acknowledgement = windowsGuiReviewPrompt(DuplicateReviewPrompt::Notice, error);
				error.clear();
				if (acknowledgement != DuplicateReviewDecision::Proceed)
				{
					tclog() << "[SERIAL REVIEW] Review stopped by operator; " << deleted << " rows deleted.\n";
					return true;
				}
				++selected;
				continue;
			}
			tclog() << "[SERIAL REVIEW] Deleted after confirmation: " << serialReviewLabel(group[selected])
				<< " | Serial: " << readableReviewSerial(group[selected].serialHex) << "\n";
			++deleted;
			group.erase(group.begin() + selected);
		}
	}
	tclog() << "[SERIAL REVIEW] Review finished; " << deleted << " rows deleted.\n";
	windowsGuiReviewPrompt(DuplicateReviewPrompt::Notice, "Serial review finished. Deleted rows: " + std::to_string(deleted) +
		". Rows without usable serials: " + std::to_string(unidentified) + ".");
	return true;
}
}
#endif

void otserv(StringVec, ServiceManager* services)
{
#if defined(_WIN32)
	SetConsoleTitle(SOFTWARE_NAME);
#endif

	if (!g_loginServerMode)
		g_game.setGameState(GAMESTATE_STARTUP);

#if !defined(_WIN32) || !defined(OTX_ENABLE_WINDOWS_GUI)
	std::string serverDiag = "no", loginServer = "no";
#ifdef __ENABLE_SERVER_DIAGNOSTIC__
	serverDiag = "yes";
#endif
	loginServer = g_loginServerMode ? "yes" : "no";

	std::cout << SOFTWARE_NAME << " " << SOFTWARE_VERSION << "." << MINOR_VERSION << " - " << SOFTWARE_CODENAME << "\n\n";

	std::cout << "Compiled with: " << OTX_COMPILER_INFO << "\n";

	std::cout << "Architecture: 64 Bits\n";

	std::cout << "Build date: " << __DATE__ << " " << __TIME__ << "\n\n";

	std::cout << "Lua: " << LUA_RELEASE << "\n";
	std::cout << "XML: pugixml 1.16\n";
	std::cout << "Network: standalone Asio (C++14)\n";
	std::cout << "ServerDiag: " << serverDiag << "\n";
	std::cout << "LoginServer: " << loginServer << "\n\n";

	std::cout << "Developers: " << SOFTWARE_DEVELOPERS << "\n";
	std::cout << "Repository: " << GIT_REPO << "\n\n";
#endif

	tclog() << "[CONFIG] Loading: " << g_config.getString(ConfigManager::CONFIG_FILE) << "\n";

	if (!g_config.load())
		startupErrorMessage("Unable to load configuration file '" + g_config.getString(ConfigManager::CONFIG_FILE) +
			"'. Verify that the file exists in the server root, is readable, and contains valid Lua syntax.");

	if (g_config.getBool(ConfigManager::SERIAL_REVIEW_MODE))
	{
#if defined(_WIN32) && defined(OTX_ENABLE_WINDOWS_GUI)
		windowsGuiSetSerialReviewMode();
		const DuplicateReviewDecision choice = windowsGuiReviewPrompt(DuplicateReviewPrompt::Prerequisites,
			"Stop every server and external application using this database and create a database backup before proceeding. "
			"Database locks only coordinate updated OTX servers; older servers and external writers are not blocked.\n\n"
			"A repeated serial does not prove illicit duplication. No item or player batch will be deleted without confirmation.\n\n"
			"Select Start review only after stopping all other database users and making a backup.");
		if (choice == DuplicateReviewDecision::Proceed)
		{
			Database* db = connectConfiguredDatabase();
			std::string error;
			if (!runSerialReview(db, error))
				startupErrorMessage("Serial review stopped: " + error + " Inspect the server log and audit table before retrying.");
		}
		else
			tclog() << "[SERIAL REVIEW] Cancelled before connecting to the database.\n";
		g_serialReviewFinished.store(true);
		return;
#else
		startupErrorMessage("Serial review requires the Windows administration GUI. No world was started and no items were deleted.");
#endif
	}

	const std::string logsDirectory = g_config.getString(ConfigManager::LOGS_DIRECTORY);
	if (logsDirectory.empty())
		g_config.setString(ConfigManager::LOGS_DIRECTORY, "server-runtime/logs/");

	if (!GameServers::getInstance()->loadFromXml(g_loginServerMode))
		startupErrorMessage("Unable to load game servers from data/XML/servers.xml. Verify that the file exists, is valid XML, and "
			"contains the configured world IDs and names.");

#if defined(_WIN32)
	if (!isLoginServerConfigurationCompatible(g_config.getBool(ConfigManager::LOGIN_ONLY_LOGINSERVER)))
	{
		reportLoginServerConfigurationMismatch(g_config.getBool(ConfigManager::LOGIN_ONLY_LOGINSERVER));
		throw StartupFailure{};
	}

	if (!g_config.getBool(ConfigManager::LOGIN_ONLY_LOGINSERVER))
	{
		g_loginServerMode = false;
		selectedWorldId = static_cast<int32_t>(g_config.getNumber(ConfigManager::WORLD_ID));
		if (!GameServers::getInstance()->getServerById(static_cast<uint32_t>(selectedWorldId)))
		{
			startupErrorMessage("The configured worldId " + std::to_string(selectedWorldId) +
				" is not present in data/XML/servers.xml. Add that world ID to the file or change worldId in config.lua to "
				"an existing world.");
			return;
		}
		tclog() << "[SELECTOR] Login Server requirement disabled. Starting configured world " << selectedWorldId << ".\n";
		removeEnvironmentShutdownRequest();
	}
	else
	{
		if (!selectServerRole())
		{
			tclog() << "[INFO] No server instance selected. Closing.\n";
			return;
		}
	}
#endif

#if defined(_WIN32) && defined(OTX_ENABLE_WINDOWS_GUI)
	windowsGuiSetStartupMode(g_loginServerMode);
#endif

	if (g_loginServerMode)
	{
		if (!GameServers::getInstance()->applyLoginConfig())
			startupErrorMessage("Unable to apply the Login Server configuration from servers.xml. Check that the login server entry has "
				"valid ports, addresses, and required XML attributes.");
		if (selectedWorldId >= 0)
			tclog() << "[WARN] --login-server ignores --world-id; only the login registry will be loaded.\n";
	}
	else
	{
		uint32_t worldId = selectedWorldId >= 0 ? static_cast<uint32_t>(selectedWorldId)
			: static_cast<uint32_t>(g_config.getNumber(ConfigManager::WORLD_ID));
		if (g_config.getBool(ConfigManager::LOGIN_ONLY_LOGINSERVER) &&
			(!loginManagedWorld
#if defined(_WIN32) && defined(OTX_ENABLE_WINDOWS_GUI)
				|| !validateManagingLoginProcess()
#endif
			))
		{
			startupErrorMessage("This world cannot be started directly. The Login Server is the exclusive manager for world startup; use "
				"its administration interface to start this world.");
			return;
		}
		if (g_config.getBool(ConfigManager::LOGIN_ONLY_LOGINSERVER)
#if !defined(_WIN32) || !defined(OTX_ENABLE_WINDOWS_GUI)
			&& worldId != 0
#endif
			)
		{
#if defined(_WIN32) && defined(OTX_ENABLE_WINDOWS_GUI)
			if (!isLoginServerPresenceActive())
			{
				startupErrorMessage(
					"World " + std::to_string(worldId) +
					" requires an active Login Server. Start the Login Server first, keep its process running, and then start this world.");
				return;
			}
#endif
			tclog() << "[COORDINATOR] Login Server presence validated for world " << worldId << ".\n";
		}
		if (selectedWorldId < 0)
			tclog() << "[WARN] No --world-id was configured; only world " << worldId << " will be loaded.\n";
		if (g_config.getBool(ConfigManager::LOGIN_ONLY_LOGINSERVER))
		{
			if (!GameServers::getInstance()->applyWorldConfig(worldId))
				startupErrorMessage(
					"Unable to apply the configuration for world " + std::to_string(worldId) +
					" from servers.xml. Check that the world entry exists and its ports, address, and required attributes are valid.");
		}
		else
		{
			tclog() << "[CONFIG] Standalone mode: using config.lua for world " << worldId << "; servers.xml world settings are ignored.\n";
		}
	}

#if !defined(_WIN32)
	if (g_config.getBool(ConfigManager::DAEMONIZE))
	{
		tclog() << "[SYSTEM] Daemonizing...\n";
		if (fork())
		{
			tclog() << "[SYSTEM] Daemon created, exiting parent.\n";
			std::exit(0);
		}
		else
		{
			tclog() << "[SYSTEM] Continuing in daemon mode.\n";
		}
	}
#endif

	// Normalize paths
	std::string path = g_config.getString(ConfigManager::DATA_DIRECTORY);
	if (!path.empty())
	{
		path.erase(path.find_last_not_of("/") + 1);
		g_config.setString(ConfigManager::DATA_DIRECTORY, path + "/");
	}

	path = g_config.getString(ConfigManager::LOGS_DIRECTORY);
	if (!path.empty())
	{
		path.erase(path.find_last_not_of("/") + 1);
		g_config.setString(ConfigManager::LOGS_DIRECTORY, path + "/");
	}

	// Basic path validation
	auto validatePath = [](const std::string& p, const std::string& label)
	{
		if (p.find("..") != std::string::npos)
			startupErrorMessage(
				"Invalid " + label + " path '" + p +
				"': parent-directory segments ('..') are not allowed. Set a safe path relative to the server root in config.lua.");

#if defined(_WIN32)
		if (p.find(":\\") != std::string::npos)
			startupErrorMessage("Invalid " + label + " path '" + p +
				"': absolute Windows paths are not allowed. Configure a path relative to the server root in config.lua.");
#else
		if (!p.empty() && p[0] == '/')
			startupErrorMessage("Invalid " + label + " path '" + p +
				"': absolute Linux paths are not allowed. Configure a path relative to the server root in config.lua.");
#endif
	};

	validatePath(g_config.getString(ConfigManager::DATA_DIRECTORY), "data-directory");
	validatePath(g_config.getString(ConfigManager::LOGS_DIRECTORY), "logs-directory");

	tclog() << "[CONFIG] Opening logs\n";
	Logger::getInstance()->open();

	const std::string runPath = g_config.getString(ConfigManager::RUNFILE);
	if (!runPath.empty() && runPath.length() > 2)
	{
		std::ofstream f(runPath, std::ios::trunc);
		if (f.is_open())
		{
#if defined(_WIN32)
			f << GetCurrentProcessId();
#else
			f << getpid();
#endif
			atexit(runfileHandler);
		}
	}

	// CPU affinity
	IntegerVec cores = vectorAtoi(explodeString(g_config.getString(ConfigManager::CORES_USED), ","));
	if (!cores.empty() && cores[0] != -1)
	{
#if defined(_WIN32)
		int32_t mask = 0;
		const uint32_t processorCount = std::thread::hardware_concurrency();
		for (int32_t c : cores)
		{
			if (c >= 0 && (processorCount == 0 || static_cast<uint32_t>(c) < processorCount) && c < 32)
				mask |= (1u << c);
		}

		if (mask != 0 && !SetProcessAffinityMask(GetCurrentProcess(), mask))
			startupErrorMessage(
				"Unable to apply the configured CPU affinity. Check that coresUsed contains valid processor indexes for this system.");

		std::ostringstream mutexName;
		mutexName << "otxserver_" << g_config.getNumber(ConfigManager::WORLD_ID);
		CreateMutex(nullptr, FALSE, mutexName.str().c_str());
		if (GetLastError() == ERROR_ALREADY_EXISTS)
			startupErrorMessage("Another server instance is already running for worldId " +
				std::to_string(g_config.getNumber(ConfigManager::WORLD_ID)) +
				". Close the existing process or select a different worldId before starting this instance.");

#else
		cpu_set_t mask;
		CPU_ZERO(&mask);
		const long processorCount = sysconf(_SC_NPROCESSORS_ONLN);
		for (int32_t c : cores)
		{
			if (c >= 0 && (processorCount <= 0 || c < processorCount) && c < CPU_SETSIZE)
				CPU_SET(c, &mask);
		}
		if (CPU_COUNT(&mask) > 0)
			sched_setaffinity(getpid(), sizeof(mask), &mask);
#endif
	}

	// Process priority
#if defined(_WIN32)
	const std::string priority = asLowerCaseString(g_config.getString(ConfigManager::DEFAULT_PRIORITY));
	DWORD priorityClass = 0;
	if (priority == "realtime" || priority == "real")
		priorityClass = REALTIME_PRIORITY_CLASS;
	else if (priority == "high" || priority == "regular")
		priorityClass = HIGH_PRIORITY_CLASS;
	else if (priority == "higher" || priority == "above" || priority == "normal")
		priorityClass = ABOVE_NORMAL_PRIORITY_CLASS;

	if (priorityClass != 0 && !SetPriorityClass(GetCurrentProcess(), priorityClass))
		startupErrorMessage(
			"Unable to apply the configured process priority. Check defaultPriority and the permissions of the server process.");
#else
	const int targetNice = static_cast<int>(std::max<int64_t>(-20, std::min<int64_t>(19, g_config.getNumber(ConfigManager::NICE_LEVEL))));
	if (setpriority(PRIO_PROCESS, 0, targetNice) != 0)
		startupErrorMessage(
			"Unable to apply niceLevel. Check the process permissions and use a non-negative value for an unprivileged server.");
#endif

	tclog() << "[CONFIG] Loading password encryption\n";
	std::string enc = asLowerCaseString(g_config.getString(ConfigManager::ENCRYPTION_TYPE));

	if (enc == "sha1")
	{
		g_config.setNumber(ConfigManager::ENCRYPTION, ENCRYPTION_SHA1);
		tclog() << "[CONFIG] Using SHA1\n";
	}
	else
	{
		g_config.setNumber(ConfigManager::ENCRYPTION, ENCRYPTION_PLAIN);
		tclog() << "[CONFIG] Using plaintext\n";
	}

	tclog() << "[INIT] Loading RSA key\n";

	const char* p = "1429962396241639952007017738289889555079540334546615321747051608293473758277603888296721338620460067414539284585385921"
		"7990626450972452084065728686565928113";
	const char* q = "7630979195970404721891201847792002125535401292779123937207447574596692788513647179235335529307251350570728407373705564"
		"708871762033017096809910315212884101";
	const char* d = "4673033022358411862216018001503683214873298680851934467521055526294025873980576686022461064691960586020632802432670336"
		"1630109888417839241959507572247284807035235569619173792292786907845791904955103601652822519121908367187885509270025388"
		"641700821735345222087940578381210879116823013776808975766851829020659073";

	if (!g_RSA.initialize(p, q, d))
		startupErrorMessage("Unable to initialize the built-in RSA key used for login packet encryption. Verify that the executable is "
			"complete and not corrupted, then rebuild or reinstall the server.");

	tclog() << "[SQL] Connecting to database\n";

	Database* db = connectConfiguredDatabase();

	const int64_t worldIdForLock = g_config.getNumber(ConfigManager::WORLD_ID);
	if (!g_loginServerMode && (worldIdForLock < 0 || worldIdForLock >= ReviewLock::LOGIN_SERVER))
		startupErrorMessage("The configured world ID is outside the database world range (0-255).");
	std::string lockError;
	if (!ReviewLock::acquire(db, g_loginServerMode ? ReviewLock::LOGIN_SERVER : static_cast<uint32_t>(worldIdForLock), lockError))
		startupErrorMessage(lockError + " Stop the maintenance review or the other instance and try again.");

	tclog() << "[SQL] Running database manager:\n";

	if (DatabaseManager::getInstance()->isDatabaseSetup())
	{
		uint32_t version = 0;
		do
		{
			version = DatabaseManager::getInstance()->updateDatabase();
			if (version == 0)
				break;

			tclog() << "[SQL] Updated to version: " << version << "\n";
#if VERSION_DATABASE > 0
		} while (version < VERSION_DATABASE);
#else
		} while (false);
#endif
	}
	else
	{
		const std::string databaseName = g_config.getString(ConfigManager::SQL_DB);
		if (databaseName.empty())
		{
			startupErrorMessage("No SQL database is selected. The sqlDatabase value in config.lua is empty, so MySQL reports 'No database "
				"selected'. Set sqlDatabase to the name of an existing database before starting the server.");
		}
		else
		{
			startupErrorMessage("The SQL database '" + databaseName +
				"' is reachable but has no OTX tables. Create/select this database and import the matching "
				"schemas/<engine>.sql file, then start the server again.");
		}
	}

	if (!DatabaseManager::getInstance()->ensureGuildRankDefault())
		startupErrorMessage(
			"Guild rank defaults could not be verified or upgraded. Check the server log and repair the database before starting.");
	if (!DatabaseManager::getInstance()->ensureGuildRankOrder())
		startupErrorMessage(
			"Guild rank order could not be verified or upgraded. Check the server log and repair the database before starting.");
	DatabaseManager::getInstance()->checkTriggers();
	DatabaseManager::getInstance()->checkSupplementalTables();
	if (!DatabaseManager::getInstance()->ensureHouseTransactionTables())
		startupErrorMessage(
			"House transaction tables could not be verified. Check the server log and repair the database before starting.");
	if (!DatabaseManager::getInstance()->ensureWorldScopedTileItems())
		startupErrorMessage(
			"House item storage could not be verified or upgraded. Check the server log and repair the database before starting.");
	DatabaseManager::getInstance()->checkEncryption();

	if (g_config.getBool(ConfigManager::OPTIMIZE_DATABASE) && !DatabaseManager::getInstance()->optimizeTables())
	{
		tclog() << "[SQL] No tables optimized\n";
	}

	if (!g_loginServerMode)
	{
		tclog() << "[SQL] Checking for duplicate item serials:\n";
		const std::string serials = "SELECT serial FROM player_items UNION ALL "
			"SELECT serial FROM player_depotitems UNION ALL SELECT serial FROM tile_items";
		const std::string grouped = "SELECT BINARY serial AS serial, MAX(CHAR_LENGTH(serial)) AS serial_length, COUNT(*) AS copies FROM (" + serials +
			") AS serials GROUP BY BINARY serial";
		const std::string conflicts = grouped + " HAVING serial_length > 1 AND COUNT(*) > 1";
		DBResult* summary = db->storeQuery("SELECT "
			"COALESCE(SUM(CASE WHEN serial_length > 1 AND copies > 1 THEN 1 ELSE 0 END), 0) AS groups_found, "
			"COALESCE(SUM(CASE WHEN serial_length > 1 AND copies > 1 THEN copies ELSE 0 END), 0) AS rows_found, "
			"COALESCE(SUM(CASE WHEN serial_length <= 1 THEN copies ELSE 0 END), 0) AS unidentified "
			"FROM (" + grouped + ") AS grouped_serials");
		if (!summary)
		{
			tclog() << "[SQL] Duplicate serial check failed; no items were removed.\n";
		}
		else
		{
			const int64_t groups = summary->getDataLong("groups_found");
			const int64_t rows = summary->getDataLong("rows_found");
			const int64_t unidentified = summary->getDataLong("unidentified");
			summary->free();
			if (unidentified > 0)
				tclog() << "[SQL] " << unidentified << " item rows have an empty or one-character serial and cannot be checked for duplicates.\n";
			if (groups == 0)
			{
				tclog() << "[SQL] No duplicate item serials found.\n";
			}
			else
			{
				tclog() << "[SQL] Found " << groups << " duplicate serials across " << rows
					<< " rows. No items were removed; review anti_dupe.log and a database backup.\n";
				const std::string objects =
					"SELECT serial, 'player_items' AS source, player_id AS owner_id, 0 AS world_id, 0 AS tile_id, sid, pid, itemtype, count FROM player_items UNION ALL "
					"SELECT serial, 'player_depotitems' AS source, player_id AS owner_id, 0 AS world_id, 0 AS tile_id, sid, pid, itemtype, count FROM player_depotitems UNION ALL "
					"SELECT serial, 'tile_items' AS source, 0 AS owner_id, world_id, tile_id, sid, pid, itemtype, count FROM tile_items";
				DBResult* details = db->storeQuery("SELECT objects.*, COALESCE(t.house_id, 0) AS house_id, "
					"COALESCE(h.guild, 0) AS house_guild, COALESCE(h.owner, 0) AS house_owner, "
					"COALESCE(g.name, '') AS guild_name, COALESCE(p.id, CASE WHEN objects.source <> 'tile_items' "
					"THEN objects.owner_id WHEN h.guild = 1 THEN g.ownerid ELSE h.owner END, 0) AS player_id, "
					"COALESCE(p.name, '') AS player_name, COALESCE(p.account_id, 0) AS account_id, "
					"COALESCE(p.world_id, 0) AS player_world FROM (" + objects +
					") AS objects LEFT JOIN tiles AS t ON objects.source = 'tile_items' "
					"AND t.id = objects.tile_id AND t.world_id = objects.world_id "
					"LEFT JOIN houses AS h ON h.id = t.house_id AND h.world_id = t.world_id "
					"LEFT JOIN guilds AS g ON h.guild = 1 AND g.id = h.owner AND g.world_id = h.world_id "
					"LEFT JOIN players AS p ON p.id = CASE WHEN objects.source <> 'tile_items' THEN objects.owner_id "
					"WHEN h.guild = 1 THEN g.ownerid ELSE h.owner END "
					"WHERE BINARY objects.serial IN (SELECT serial FROM (" + conflicts +
					") AS conflicts) ORDER BY BINARY objects.serial, objects.source, objects.owner_id, objects.world_id, objects.tile_id, objects.sid");
				if (!details)
				{
					tclog() << "[SQL] Could not retrieve duplicate serial details, or the conflicts changed during the check.\n";
				}
				else
				{
					do
					{
						const std::string source = details->getDataString("source");
						const std::string playerName = details->getDataString("player_name");
						const std::string guildName = details->getDataString("guild_name");
						const std::string message = "Possible duplicate PLAYER NAME [" + (playerName.empty() ? "unavailable" : playerName) +
							"] PLAYER ID [" + std::to_string(details->getDataInt("player_id")) + "] PLAYER ROLE [" +
							(source != "tile_items" ? "storage owner" : (details->getDataInt("house_guild") ? "current guild leader" : "current house owner")) +
							"] SERIAL [" + details->getDataString("serial") + "] TABLE [" + source + "] ACCOUNT ID [" +
							std::to_string(details->getDataInt("account_id")) + "] PLAYER WORLD [" +
							std::to_string(details->getDataInt("player_world")) + "] HOUSE [" +
							std::to_string(details->getDataLong("house_id")) + "] HOUSE OWNER TYPE [" +
							(source != "tile_items" ? "not applicable" : (details->getDataInt("house_guild") ? "guild" : "player")) +
							"] HOUSE OWNER ID [" + std::to_string(details->getDataLong("house_owner")) + "] GUILD NAME [" +
							(guildName.empty() ? "not applicable or unavailable" : guildName) +
							"] WORLD [" + std::to_string(details->getDataInt(source == "tile_items" ? "world_id" : "player_world")) + "] TILE [" +
							std::to_string(details->getDataLong("tile_id")) + "] SID [" + std::to_string(details->getDataInt("sid")) +
							"] PID [" + std::to_string(details->getDataInt("pid")) + "] ITEM [" +
							std::to_string(details->getDataInt("itemtype")) + "] COUNT [" + std::to_string(details->getDataInt("count")) + "]";
						tclog() << "[SQL] " << message << '\n';
						Logger::getInstance()->eFile("anti_dupe.log", message, true);
					} while (details->next());
					details->free();
				}
			}
		}

		tclog() << "[LOAD] Items (OTB)\n";

		const std::string otbPath = getFilePath(FILE_TYPE_OTHER, "items/items.otb");
		if (!fileExists(otbPath))
		{
			startupErrorMessage("The items OTB file was not found at '" + otbPath +
				"'. Verify the data directory and restore the matching items.otb file before starting the server.");
		}

		if (Item::items.loadFromOtb(otbPath))
		{
			startupErrorMessage("Unable to load the items OTB file at '" + otbPath +
				"'. Verify that it is readable and compatible with the server version and items XML definitions.");
		}

		tclog() << "[LOAD] Items (XML)\n";
		if (!Item::items.loadFromXml())
		{
			tclog() << "[WARN] Unable to load item definitions from data/items/items.xml. The file may be missing, invalid, or "
				"incompatible. Continue? (y/N)\n";
			if (!confirmStartupContinuation())
			{
				startupErrorMessage("Item definitions could not be loaded from data/items/items.xml. Check that the file exists, is valid "
					"XML, and matches the items.otb version. Startup was stopped because the response was not Y.");
			}
			else
			{
				tclog() << "[WARN] Continuing despite XML item load errors.\n";
			}
		}

		tclog() << "[LOAD] Groups\n";
		if (!Groups::getInstance()->loadFromXml())
			startupErrorMessage("Unable to load group definitions from data/XML/groups.xml. Verify that the file exists and contains valid "
				"XML and group IDs.");

		tclog() << "[LOAD] Outfits\n";
		if (!Outfits::getInstance()->loadFromXml())
			startupErrorMessage("Unable to load outfit definitions from data/XML/outfits.xml. Verify that the file exists, is valid XML, "
				"and references valid outfit resources.");

		tclog() << "[LOAD] Quests\n";
		if (!Quests::getInstance()->loadFromXml())
			startupErrorMessage(
				"Unable to load quest definitions from data/XML/quests.xml. Verify that the file exists and contains valid XML.");

		tclog() << "[LOAD] Raids\n";
		if (!Raids::getInstance()->loadFromXml())
			startupErrorMessage("Unable to load raid definitions from data/XML/raids.xml. Verify that the file exists, is valid XML, and "
				"references available raid files.");

		tclog() << "[LOAD] Vocations\n";
		if (!Vocations::getInstance()->loadFromXml())
			startupErrorMessage("Unable to load vocation definitions from data/XML/vocations.xml. Verify that the file exists, is valid "
				"XML, and contains valid vocation IDs.");

		tclog() << "[LOAD] Chat Channels\n";
		if (!g_chat.loadFromXml())
			startupErrorMessage("Unable to load chat channel definitions. Verify the chat configuration XML files and their syntax.");

		tclog() << "[LOAD] Experience Stages\n";
		if (!g_game.loadExperienceStages())
			startupErrorMessage(
				"Unable to load experience stages from config.lua. Verify the experience stages configuration and its Lua syntax.");

		if (!ScriptManager::getInstance()->loadMods())
			startupErrorMessage(
				"Unable to load server mods. Check the scripts/mods directory, mod XML/Lua syntax, and any referenced files.");

		if (g_config.getBool(ConfigManager::SCRIPT_SYSTEM))
		{
			tclog() << "[LOAD] Script System:\n";
			if (!ScriptManager::getInstance()->loadSystem())
				startupErrorMessage("Unable to load the script system. Check data/scripts, libraries, and Lua/XML syntax, then review the "
					"preceding error lines for the failing script.");
		}
		else
		{
			ScriptManager::getInstance();
		}

		tclog() << "[LOAD] Monsters\n";
		if (!g_monsters.loadFromXml())
		{
			tclog() << "[WARN] One or more individual monster XML definitions under data/monster/ could not be loaded. Review the "
				"preceding warning for the exact file path and XML error. Continue? (y/N)\n";
			if (!confirmStartupContinuation())
			{
				startupErrorMessage("One or more individual monster XML definitions under data/monster/ could not be loaded. The exact "
					"failing file and parser error are shown in the preceding warning. Correct that individual file and "
					"restart; startup was stopped because the response was not Y.");
			}
			else
			{
				tclog() << "[WARN] Continuing despite individual monster XML load errors.\n";
			}
		}

		tclog() << "[LOAD] NPCs\n";
		if (!g_npcs.loadFromXml())
		{
			tclog() << "[WARN] One or more individual NPC XML definitions under data/npc/ could not be loaded. Review the preceding "
				"warning for the exact file path and XML error. Continue? (y/N)\n";
			if (!confirmStartupContinuation())
			{
				startupErrorMessage("One or more individual NPC XML definitions under data/npc/ could not be loaded. The exact failing "
					"file and parser error are shown in the preceding warning. Correct that individual file and restart; "
					"startup was stopped because the response was not Y.");
			}
			else
			{
				tclog() << "[WARN] Continuing despite individual NPC XML load errors.\n";
			}
		}

		tclog() << "[LOAD] Raids (Second Pass)\n";
		Raids::getInstance()->loadFromXml();

		tclog() << "[LOAD] Map and spawns\n";

		const std::string mapName = g_config.getString(ConfigManager::MAP_NAME);
		if (mapName.empty())
		{
			startupErrorMessage("The map name is not configured. MAP_NAME in config.lua is empty, so the server does not know which map to "
				"load. Set MAP_NAME to the map filename located in the configured data directory, for example "
				"'forgotten.otbm', and verify that the file exists.");
		}

		if (!g_game.loadMap(mapName))
		{
			startupErrorMessage("Unable to load map '" + mapName +
				"'. Check that MAP_NAME in config.lua matches an existing .otbm file, that the data directory is correct, "
				"and that the file is readable and not corrupted.");
		}
	}

	tclog() << "[NETWORK] Packet encryption: XTEA (" << getXteaImplementationName() << ")\n";

	if (!g_loginServerMode)
	{
		tclog() << "[WORLD] Type: ";
		std::string worldType = asLowerCaseString(g_config.getString(ConfigManager::WORLD_TYPE));
		if (worldType == "open" || worldType == "2" || worldType == "openpvp")
		{
			g_game.setWorldType(WORLDTYPE_OPEN);
			tclog() << "Open PvP\n";
		}
		else if (worldType == "optional" || worldType == "1" || worldType == "optionalpvp")
		{
			g_game.setWorldType(WORLDTYPE_OPTIONAL);
			tclog() << "Optional PvP\n";
		}
		else if (worldType == "hardcore" || worldType == "3" || worldType == "hardcorepvp")
		{
			g_game.setWorldType(WORLDTYPE_HARDCORE);
			tclog() << "Hardcore PvP\n";
		}
		else
		{
			tclog() << "\n";
			startupErrorMessage("Unknown world type '" + g_config.getString(ConfigManager::WORLD_TYPE) +
				"'. Set worldType in config.lua to optional, open, hardcore, or the supported numeric value.");
		}
	}

	tclog() << "[WORLD] Initializing world\n";
	tclog() << "[NETWORK] Binding services\n";

	if (!g_loginServerMode)
		g_game.setGameState(GAMESTATE_INIT);

	services->add<ProtocolStatus>(g_config.getNumber(ConfigManager::STATUS_PORT));

	if (g_loginServerMode || !g_config.getBool(ConfigManager::LOGIN_ONLY_LOGINSERVER))
	{
		services->add<ProtocolLogin>(g_config.getNumber(ConfigManager::LOGIN_PORT));
	}

	// GAME PORTS
	if (!g_loginServerMode)
	{
		IntegerVec games = vectorAtoi(explodeString(g_config.getString(ConfigManager::GAME_PORT), ","));
		for (const auto port : games)
		{
			services->add<ProtocolGame>(port);
			break;
		}
	}

	auto pushIp = [&](uint32_t ip, uint32_t mask)
	{
		serverIps.emplace_back(ip, mask);
	};

	pushIp(inet_addr("127.0.0.1"), 0xFFFFFFFF);

	if (g_config.getString(ConfigManager::IP).empty())
	{
		char hostName[128];
		if (gethostname(hostName, sizeof(hostName)) == 0)
		{
			if (hostent* he = gethostbyname(hostName))
			{
				auto** addr = reinterpret_cast<unsigned char**>(he->h_addr_list);
				while (*addr != nullptr)
				{
					pushIp(*reinterpret_cast<uint32_t*>(*addr), 0xFFFFFFFF);
					++addr;
				}
			}
		}
	}

	std::string ip = g_config.getString(ConfigManager::IP);
	if (ip.empty())
		ip = "0.0.0.0";

	uint32_t resolvedIp = inet_addr(ip.c_str());

	if (resolvedIp == INADDR_NONE)
	{
		if (hostent* he = gethostbyname(ip.c_str()))
		{
			resolvedIp = *reinterpret_cast<uint32_t*>(he->h_addr);
		}
		else
		{
			startupErrorMessage("Cannot resolve IP/hostname '" + ip +
				"'. Set ip in config.lua to a valid local IP address, resolvable hostname, or 0.0.0.0, then verify "
				"DNS/network connectivity.");
			return;
		}
	}

	pushIp(resolvedIp, 0);

	tclog() << "[READY] Everything looks good -> starting game engine\n";

	if (g_loginServerMode)
	{
		tclog() << "[READY] Login services initialized without game engine\n";
	}
	else
	{
		try
		{
			g_game.start(services);
		}
		catch (...)
		{
			startupErrorMessage("The game engine failed during startup. Review the preceding [ERROR] and resource-loading messages for the "
				"first failure, then verify the map, scripts, database, and world configuration before restarting.");
		}

		g_game.setGameState(g_config.getBool(ConfigManager::START_CLOSED) ? GAMESTATE_CLOSED : GAMESTATE_NORMAL);
	}

	g_loaderDone.store(true);
	g_loaderSignal.notify_all();
}
