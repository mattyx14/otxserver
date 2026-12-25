/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Game: core server logic for creatures, players, combat, movement, events and persistence.
 */

#include "otpch.h"
#include "game.h"

#include "configmanager.h"
#include "gameservers.h"
#include "server.h"
#include "chat.h"

#include "luascript.h"
#include "creature.h"
#include "combat.h"
#include "tile.h"

#include "database.h"
#include "networkmessage.h"
#include "iologindata.h"
#include "ioban.h"
#include "ioguild.h"

#include "items.h"
#include "trashholder.h"
#include "container.h"
#include "monsters.h"
#include "mailbox.h"

#include "house.h"
#include "quests.h"

extern std::atomic<bool> g_shuttingDown;

#include "actions.h"
#include "globalevent.h"
#include "movement.h"
#include "raids.h"
#include "scriptmanager.h"
#include "spells.h"
#include "talkaction.h"

#include "equipment.h"

#include "teleport.h"
#include "textlogger.h"
#include "vocation.h"
#include "group.h"

extern ConfigManager g_config;
extern Actions* g_actions;
extern Monsters g_monsters;
extern Npcs g_npcs;
extern Chat g_chat;
extern TalkActions* g_talkActions;
extern Spells* g_spells;
extern MoveEvents* g_moveEvents;
extern Equipment* g_equipment;
extern CreatureEvents* g_creatureEvents;
extern GlobalEvents* g_globalEvents;

Game::Game()
{
	gameState = GAMESTATE_NORMAL;
	worldType = WORLDTYPE_OPEN;
	map = nullptr;
	playersRecord = 0;
	lastStageLevel = 0;

	lightHourDelta = 1440 * 10 / 3600;
	lightHour = SUNRISE + (SUNSET - SUNRISE) / 2;
	lightLevel = LIGHT_LEVEL_DAY;
	lightState = LIGHT_STATE_DAY;

	lastBucket = 0;
	checkCreatureLastIndex = 0;
	checkLightEvent = 0;
	checkCreatureEvent = 0;
	checkDecayEvent = 0;
	saveEvent = 0;
	checkWarsEvent = 0;
	checkEndingWars = false;
}

Game::~Game()
{
	delete map;
}

WorldType_t Game::getWorldType(const Player* player, const Player* target) const
{
	std::string value;
	return g_config.getBool(ConfigManager::OPTIONAL_PROTECTION) &&
		((player && player->getStorage("protected", value) && booleanString(value)) ||
			(player && target && target->getStorage("protected", value) && booleanString(value) &&
				!player->hasCustomFlag(PlayerCustomFlag_GamemasterPrivileges)))
		? WORLDTYPE_OPTIONAL
		: worldType;
}

void Game::start(ServiceManager* servicer)
{
	auto decay = [this]()
	{
		checkDecay();
	};
	checkDecayEvent = g_scheduler.addEvent(createSchedulerTask(EVENT_DECAYINTERVAL, std::move(decay)));
	auto creatures = [this]()
	{
		checkCreatures();
	};
	checkCreatureEvent = g_scheduler.addEvent(createSchedulerTask(EVENT_CREATURE_THINK_INTERVAL, std::move(creatures)));
	auto light = [this]()
	{
		checkLight();
	};
	checkLightEvent = g_scheduler.addEvent(createSchedulerTask(EVENT_LIGHTINTERVAL, std::move(light)));
	auto wars = [this]()
	{
		checkWars();
	};
	checkWarsEvent = g_scheduler.addEvent(createSchedulerTask(EVENT_WARSINTERVAL, std::move(wars)));

	services = servicer;
	if (!g_config.getBool(ConfigManager::GLOBALSAVE_ENABLED))
		return;

	int32_t prepareHour = g_config.getNumber(ConfigManager::GLOBALSAVE_H);
	int32_t prepareMinute = g_config.getNumber(ConfigManager::GLOBALSAVE_M);

	if (prepareHour < 0 || prepareHour > 23)
	{
		std::clog << "> WARNING: No valid hour (" << prepareHour << ") for a global save, should be between 0-23. Global save disabled."
			<< std::endl;
		return;
	}

	if (prepareMinute < 0 || prepareMinute > 59)
	{
		std::clog << "> WARNING: No valid minute (" << prepareMinute << ") for a global save, should be between 0-59. Global save disabled."
			<< std::endl;
		return;
	}

	time_t timeNow = time(nullptr);
	const tm* theTime = localtime(&timeNow);

	int32_t hour = theTime->tm_hour;
	int32_t minute = theTime->tm_min;
	int32_t second = theTime->tm_sec;
	int32_t hoursLeft{0}, minutesLeft{0}, broadcast{5};

	if (!prepareHour)
		prepareHour = 24;

	if (hour != prepareHour)
	{
		if (prepareMinute >= 5)
			prepareMinute -= 5;
		else
		{
			prepareHour--;
			prepareMinute = 55 + prepareMinute;
		}

		if (hour > prepareHour)
			hoursLeft = 24 - (hour - prepareHour);
		else
			hoursLeft = prepareHour - hour;

		if (minute > prepareMinute)
		{
			minutesLeft = 60 - (minute - prepareMinute);
			hoursLeft--;
		}
		else if (minute != prepareMinute)
		{
			minutesLeft = prepareMinute - minute;
		}
	}
	else
	{
		if (minute > prepareMinute)
		{
			minutesLeft = 55 - (minute - prepareMinute);
			hoursLeft = 23;
		}
		else
		{
			minutesLeft = prepareMinute - minute;
			if (minutesLeft >= 5)
			{
				minutesLeft -= 5;
			}
			else if (minutesLeft == 3 || minutesLeft == 1)
			{
				prepareGlobalSave(minutesLeft);
				return;
			}
			else if (minutesLeft > 0)
			{
				broadcast = (minutesLeft == 2 ? 1 : 3);
				minutesLeft = 1;
			}
		}
	}

	uint64_t timeLeft = (uint64_t(hoursLeft) * 3600000ULL) + (uint64_t(minutesLeft) * 60000ULL);
	if (timeLeft > 0)
	{
		timeLeft -= second * 1000;
		nextGlobalSaveCountdown = static_cast<uint64_t>(OTSYS_TIME()) + timeLeft;
		auto prepareSave = [this, broadcast]()
		{
			prepareGlobalSave(broadcast);
		};
		saveEvent = g_scheduler.addEvent(createSchedulerTask(timeLeft, std::move(prepareSave)));
	}
}

void Game::loadGameState()
{
	ScriptEnviroment::loadGameState();
	loadPlayersRecord();
	loadMotd();
	checkHighscores();
}

void Game::setGameState(GameState_t newState)
{
	if (gameState == GAMESTATE_SHUTDOWN_NOW)
		return;

	if (globalSaveAccessBlocked && (newState == GAMESTATE_NORMAL || (newState == GAMESTATE_CLOSED && !globalSaveFinalizing)))
	{
		std::clog << "[Warning - Game::setGameState] Cannot change the world state during a global save." << std::endl;
		return;
	}

	if (globalSaveAccessBlocked && newState == GAMESTATE_SHUTDOWN && !globalSaveFinalizing)
	{
		std::clog << "[Warning - Game::setGameState] Stopping without another save during global save preparation." << std::endl;
		setGameState(GAMESTATE_SHUTDOWN_NOW);
		return;
	}

	if (gameState != newState)
	{
		if (newState == GAMESTATE_SHUTDOWN || newState == GAMESTATE_SHUTDOWN_NOW)
			g_shuttingDown.store(true);

		gameState = newState;

		switch (newState)
		{

			case GAMESTATE_INIT:
			{
				Spawns::getInstance()->startup();
				Raids::getInstance()->startup();

				loadGameState();

				g_globalEvents->startup();
				if (g_config.getBool(ConfigManager::INIT_PREMIUM_UPDATE))
					IOLoginData::getInstance()->updatePremiumDays();

				IOGuild::getInstance()->checkWars();
				IOGuild::getInstance()->checkEndingWars();

				loadNamesFromXml();
				break;
			}

			case GAMESTATE_SHUTDOWN:
			{
				g_globalEvents->execute(GLOBALEVENT_SHUTDOWN);

				if (!disconnectPlayers(true) || (processingGlobalPurchases && globalSaveLogoutFailed))
				{
					std::clog << "[Error - Game::setGameState] Players could not be disconnected safely; skipping the shutdown save."
						<< std::endl;
					shutdown();
					break;
				}

				Houses::getInstance()->check();
				const bool saved = saveGameState(uint8_t(SAVE_PLAYERS | SAVE_MAP | SAVE_STATE));
				if (processingGlobalPurchases)
					finishGlobalPurchaseSave(saved);

				shutdown();
				break;
			}

			case GAMESTATE_SHUTDOWN_NOW:
			{
				g_globalEvents->execute(GLOBALEVENT_SHUTDOWN);

				disconnectPlayers(true);

				shutdown();
				break;
			}

			case GAMESTATE_CLOSED:
			{
				if (!disconnectPlayers(processingGlobalPurchases) || (processingGlobalPurchases && globalSaveLogoutFailed))
				{
					std::clog << "[Error - Game::setGameState] Players could not be disconnected safely." << std::endl;
					if (processingGlobalPurchases)
						setGameState(GAMESTATE_SHUTDOWN_NOW);

					return;
				}

				const bool auctionsUpdated = map && map->updateAuctions();
				if (!auctionsUpdated)
					std::clog << "[Error - Game::setGameState] Failed to update house auctions." << std::endl;

				const bool saved = saveGameState(uint8_t(SAVE_PLAYERS | SAVE_MAP | SAVE_STATE));
				if (processingGlobalPurchases && !finishGlobalPurchaseSave(saved && auctionsUpdated))
				{
					setGameState(GAMESTATE_SHUTDOWN_NOW);
					return;
				}

				break;
			}

			case GAMESTATE_STARTUP:
			case GAMESTATE_NORMAL:
			case GAMESTATE_MAINTAIN:
			case GAMESTATE_CLOSING:
			default:
				break;
		}
	}
}

bool Game::saveGameState(uint8_t flags)
{
	static bool savingNow = false;

	if (savingNow)
	{
		std::clog << "> WARNING: saveGameState skipped (already saving)" << std::endl;
		return false;
	}

	savingNow = true;

	std::clog << "> Saving server..." << std::endl;
	uint64_t start = OTSYS_TIME();
	bool success = true;
	if (gameState == GAMESTATE_NORMAL)
		setGameState(GAMESTATE_MAINTAIN);

	if (hasBitSet(SAVE_PLAYERS, flags))
	{
		IOLoginData* io = IOLoginData::getInstance();
		for (auto& it : Player::autoList)
		{
			it.second->loginPosition = it.second->getPosition();
			if (!io->savePlayer(it.second, false, hasBitSet(SAVE_PLAYERS_SHALLOW, flags)))
			{
				std::clog << "[Error - Game::saveGameState] Failed to save player " << it.second->getName() << std::endl;
				success = false;
			}
		}
	}

	if (hasBitSet(SAVE_MAP, flags) && (!map || !map->saveMap()))
	{
		std::clog << "[Error - Game::saveGameState] Failed to save the map." << std::endl;
		success = false;
	}

	if (hasBitSet(SAVE_STATE, flags) && !ScriptEnviroment::saveGameState())
	{
		std::clog << "[Error - Game::saveGameState] Failed to save global storage." << std::endl;
		success = false;
	}

	if (gameState == GAMESTATE_MAINTAIN)
		setGameState(GAMESTATE_NORMAL);

	std::clog << "> SAVE: " << (success ? "Complete" : "Failed") << " in " << (OTSYS_TIME() - start) / 1000.0
		<< " seconds using relational house storage." << std::endl;

	savingNow = false;
	return success;
}

void Game::recordGlobalSaveLogoutFailure()
{
	if (processingGlobalPurchases)
		globalSaveLogoutFailed = true;
}

bool Game::disconnectPlayers(bool includePrivileged)
{
	std::vector<uint32_t> players;
	for (const auto& entry : Player::autoList)
	{
		if (includePrivileged || !entry.second->hasFlag(PlayerFlag_CanAlwaysLogin))
			players.push_back(entry.first);
	}

	bool success = true;
	for (uint32_t id : players)
	{
		Player* player = getPlayerByID(id);
		if (!player)
			continue;

		player->kick(true, true);

		if (getPlayerByID(id))
		{
			std::clog << "[Error - Game::disconnectPlayers] Could not disconnect player " << id << std::endl;
			success = false;
		}
	}

	return success && (!includePrivileged || Player::autoList.empty());
}

bool Game::finishGlobalPurchaseSave(bool saved)
{
	if (!saved || globalSaveLogoutFailed)
	{
		std::clog << "[Error - Game::finishGlobalPurchaseSave] Server save failed; house transactions remain pending." << std::endl;
		return false;
	}

	const HousePurchaseBatchResult result = Houses::getInstance()->processPurchases();
	if (result != HOUSE_PURCHASE_BATCH_COMPLETE)
	{
		std::clog << "[Error - Game::finishGlobalPurchaseSave] House purchase processing failed; inspect the database before restarting."
			<< std::endl;
		return false;
	}

	if (Houses::getInstance()->processSales() != HOUSE_PURCHASE_BATCH_COMPLETE)
	{
		std::clog << "[Error - Game::finishGlobalPurchaseSave] House sale processing failed; inspect the database before restarting."
			<< std::endl;
		return false;
	}

	return true;
}

int32_t Game::loadMap(const std::string& filename)
{
	if (!map)
		map = new Map;

	std::string file = getFilePath(FILE_TYPE_CONFIG, "world/" + filename);
	if (!fileExists(file))
		file = getFilePath(FILE_TYPE_OTHER, "world/" + filename);

	return map->loadMap(file);
}

void Game::cleanMapEx(uint32_t& count)
{
	if (!map)
	{
		count = 0;
		return;
	}

	uint64_t start = OTSYS_TIME();
	uint32_t tiles{0};
	count = 0;

	int32_t marked{-1};
	if (gameState == GAMESTATE_NORMAL)
		setGameState(GAMESTATE_MAINTAIN);

	Tile* tile = nullptr;
	if (g_config.getBool(ConfigManager::STORE_TRASH))
	{
		marked = static_cast<int32_t>(trash.size());
		for (auto it = trash.begin(); it != trash.end(); ++it)
		{
			tile = getTile(*it);
			if (!tile)
				continue;

			tile->resetFlag(TILESTATE_TRASHED);
			if ((g_config.getBool(ConfigManager::CLEAN_PROTECTED_ZONES) && tile->hasFlag(TILESTATE_HOUSE)) ||
				(!g_config.getBool(ConfigManager::CLEAN_PROTECTED_ZONES) && tile->hasFlag(TILESTATE_PROTECTIONZONE)) ||
				!tile->getItemList())
				continue;

			++tiles;
			auto tit = tile->getItemList()->begin();
			while (tile->getItemList() && tit != tile->getItemList()->end())
			{
				if ((*tit)->isMovable() && !(*tit)->isLoadedFromMap() && !(*tit)->isScriptProtected())
				{
					internalRemoveItem(nullptr, *tit);
					if (tile->getItemList())
						tit = tile->getItemList()->begin();

					++count;
				}
				else
				{
					++tit;
				}
			}
		}

		trash.clear();
	}
	else
	{
		for (uint16_t z = 0; z < MAP_MAX_LAYERS; ++z)
		{
			for (uint16_t y = 1; y <= map->mapHeight; ++y)
			{
				for (uint16_t x = 1; x <= map->mapWidth; ++x)
				{
					tile = getTile(x, y, z);
					if (!tile || !tile->getItemList())
						continue;

					if ((g_config.getBool(ConfigManager::CLEAN_PROTECTED_ZONES) && tile->hasFlag(TILESTATE_HOUSE)) ||
						(!g_config.getBool(ConfigManager::CLEAN_PROTECTED_ZONES) && tile->hasFlag(TILESTATE_PROTECTIONZONE)))
						continue;

					++tiles;
					auto tit = tile->getItemList()->begin();
					while (tile->getItemList() && tit != tile->getItemList()->end())
					{
						if ((*tit)->isMovable() && !(*tit)->isLoadedFromMap() && !(*tit)->isScriptProtected())
						{
							internalRemoveItem(nullptr, *tit);
							if (tile->getItemList())
								tit = tile->getItemList()->begin();

							++count;
						}
						else
						{
							++tit;
						}
					}
				}
			}
		}
	}

	if (gameState == GAMESTATE_MAINTAIN)
		setGameState(GAMESTATE_NORMAL);

	std::clog << "> CLEAN: Removed " << count << " item" << (count != 1 ? "s" : "") << " from " << tiles << " tile"
		<< (tiles != 1 ? "s" : "");

	if (marked >= 0)
		std::clog << " (" << marked << " were marked)";

	std::clog << " in " << (OTSYS_TIME() - start) / 1000.0 << " seconds." << std::endl;
}

void Game::cleanMap()
{
	if (!map)
		return;

	uint32_t dummy{0};
	cleanMapEx(dummy);
}

void Game::proceduralRefresh(RefreshTiles::iterator* it)
{
	if (!map || refreshTiles.empty())
	{
		return;
	}

	if (!it)
		it = new RefreshTiles::iterator(refreshTiles.begin());

	refreshMap(it, 250);
	if ((*it) != refreshTiles.end())
	{
		delete it;
		return;
	}

	auto refresh = [this, it]()
	{
		proceduralRefresh(it);
	};
	g_scheduler.addEvent(createSchedulerTask(SCHEDULER_MINTICKS, std::move(refresh)));
}

void Game::refreshMap(RefreshTiles::iterator* it, uint32_t limit)
{
	if (!map)
		return;

	RefreshTiles::iterator end = refreshTiles.end();
	if (!it)
	{
		RefreshTiles::iterator begin = refreshTiles.begin();
		it = &begin;
	}

	Tile* tile{nullptr};
	TileItemVector* items{nullptr};
	Item* item{nullptr};

	for (uint32_t cleaned = 0, downItemsSize = 0; (*it) != end && (limit ? (cleaned < limit) : true); ++(*it), ++cleaned)
	{
		if (!(tile = (*it)->first))
			continue;

		if ((items = tile->getItemList()))
		{
			downItemsSize = tile->getDownItemCount();
			if (downItemsSize == 0)
				continue;

			for (uint32_t i = downItemsSize - 1; i > 0; --i)
			{
				if ((item = items->at(i)))
				{
					if (internalRemoveItem(nullptr, item) != RET_NOERROR)
					{
						std::clog << "> WARNING: Could not refresh item: " << item->getID();
						std::clog << " at position: " << tile->getPosition() << std::endl;
					}
				}
			}
		}

		cleanup();
		TileItemVector list = (*it)->second.list;
		for (auto rit = list.rbegin(); rit != list.rend(); ++rit)
		{
			Item* cloned = (*rit)->clone();
			if (internalAddItem(nullptr, tile, cloned, INDEX_WHEREEVER, FLAG_NOLIMIT) == RET_NOERROR)
			{
				if (cloned->getUniqueId())
					ScriptEnviroment::addUniqueThing(cloned);

				startDecay(cloned);
			}
			else
			{
				std::clog << "> WARNING: Could not refresh item: " << cloned->getID() << " at position: " << tile->getPosition()
					<< std::endl;
				delete cloned;
			}
		}
	}
}

bool Game::isSwimmingPool(Item* item, const Tile* tile, bool checkProtection) const
{
	if (!tile)
		return false;

	TrashHolder* trashHolder{nullptr};
	trashHolder = item ? item->getTrashHolder() : tile->getTrashHolder();

	return trashHolder && trashHolder->getEffect() == MAGIC_EFFECT_LOSE_ENERGY &&
		(!checkProtection || tile->getZone() == ZONE_PROTECTION || tile->getZone() == ZONE_OPTIONAL);
}

Cylinder* Game::internalGetCylinder(Player* player, const Position& pos)
{
	if (pos.x != 0xFFFF)
		return getTile(pos);

	if (pos.y & 0x40)
		return player->getContainer(static_cast<uint8_t>(pos.y & 0x0F));

	return player;
}

Thing* Game::internalGetThing(Player* player, const Position& pos, int32_t index, uint32_t spriteId, stackposType_t type)
{
	if (pos.x != 0xFFFF)
	{
		Tile* tile = getTile(pos);
		if (!tile)
			return nullptr;

		if (type == STACKPOS_LOOK)
			return tile->getTopVisibleThing(player);

		Thing* thing{nullptr};
		switch (type)
		{
			case STACKPOS_MOVE:
			{
				Item* item = tile->getTopDownItem();
				if (item && item->isMovable())
					thing = item;
				else
					thing = tile->getTopVisibleCreature(player);

				break;
			}

			case STACKPOS_USE:
			{
				thing = tile->getTopDownItem();
				break;
			}

			case STACKPOS_USEITEM:
			{
				Item* downItem = tile->getTopDownItem();
				Item* item = tile->getItemByTopOrder(2);
				if (item && g_actions->hasAction(item))
				{
					const ItemType& it = Item::items[item->getID()];
					if (!downItem || (!it.hasHeight && !it.allowPickupable))
						thing = item;
				}

				if (!thing)
					thing = downItem;

				if (!thing)
					thing = tile->getTopTopItem();

				if (!thing)
					thing = tile->ground;

				break;
			}

			default:
				thing = tile->__getThing(index);
				break;
		}

		if (player && thing && thing->getItem())
		{
			if (tile->hasProperty(ISVERTICAL))
			{
				if (player->getPosition().x + 1 == tile->getPosition().x)
					thing = nullptr;
			}
			else if (tile->hasProperty(ISHORIZONTAL) && player->getPosition().y + 1 == tile->getPosition().y)
			{
				thing = nullptr;
			}
		}

		return thing;
	}
	else if (pos.y & 0x40)
	{
		uint8_t fromCid = pos.y & 0x0F;
		uint8_t slot = pos.z;
		if (Container* parentcontainer = player->getContainer(fromCid))
			return parentcontainer->getItem(slot);
	}
	else if (!pos.y && !pos.z)
	{
		const ItemType& it = Item::items.getItemIdByClientId(spriteId);
		if (!it.id)
			return nullptr;

		int32_t subType{-1};
		if (it.isFluidContainer() && index < static_cast<int32_t>(sizeof(reverseFluidMap) / sizeof(uint8_t)))
			subType = reverseFluidMap[index];

		return findItemOfType(player, it.id, true, subType);
	}

	return player->getInventoryItem(static_cast<slots_t>(static_cast<uint8_t>(pos.y)));
}

void Game::internalGetPosition(Item* item, Position& pos, int16_t& stackpos)
{
	if (!item)
		return;

	pos.x = pos.y = pos.z = stackpos = 0;
	if (Cylinder* topParent = item->getTopParent())
	{
		if (auto* player = dynamic_cast<Player*>(topParent))
		{
			pos.x = 0xFFFF;

			if (auto* container = dynamic_cast<Container*>(item->getParent()))
			{
				pos.y = static_cast<uint16_t>(0x40) | static_cast<uint16_t>(player->getContainerID(container));
				pos.z = container->__getIndexOfThing(item);
				stackpos = pos.z;
			}
			else
			{
				pos.y = player->__getIndexOfThing(item);
				stackpos = pos.y;
			}
		}
		else if (Tile* tile = topParent->getTile())
		{
			pos = tile->getPosition();
			stackpos = tile->__getIndexOfThing(item);
		}
	}
}

void Game::loadNamesFromXml()
{
	std::map<std::string, bool> monsterNames;
	for (const std::string& name : g_monsters.getMonsterNames())
		monsterNames[name] = true;

	monsterNamesMap_ = std::move(monsterNames);

	std::clog << "[LOAD] Monster names cached\n";
}

bool Game::existMonsterByName(const std::string& name)
{
	if (name.empty())
		return false;

	std::string forbiddenNames = g_config.getString(ConfigManager::FORBIDDEN_NAMES);
	StringVec forbiddenNamesVec = explodeString(forbiddenNames, ";");
	if (std::find(forbiddenNamesVec.begin(), forbiddenNamesVec.end(), asLowerCaseString(name)) != forbiddenNamesVec.end())
		return true;

	return monsterNamesMap_.find(asLowerCaseString(name)) != monsterNamesMap_.end();
}

Creature* Game::getCreatureByID(uint32_t id)
{
	if (!id)
		return nullptr;

	if (id <= Player::playerAutoID)
	{
		return getPlayerByID(id);
	}
	else if (id <= Monster::monsterAutoID)
	{
		auto it = Monster::autoList.find(id);
		if (it != Monster::autoList.end())
			return it->second;
	}
	else if (id <= Npc::npcAutoID)
	{
		auto it = Npc::autoList.find(id);
		if (it != Npc::autoList.end())
			return it->second;
	}

	return nullptr;
}

Player* Game::getPlayerByID(uint32_t id)
{
	if (!id)
		return nullptr;

	auto it = Player::autoList.find(id);
	if (it != Player::autoList.end() && !it->second->isRemoved())
		return it->second;

	return nullptr;
}

Player* Game::getPlayerByGUID(uint32_t guid)
{
	if (!guid)
		return nullptr;

	for (auto& it : Player::autoList)
	{
		Player* player = it.second;
		if (!player->isRemoved() && guid == player->getGUID())
			return player;
	}

	return nullptr;
}

Creature* Game::getCreatureByName(const std::string& s)
{
	if (s.empty())
		return nullptr;

	std::string name = s;
	toLowerCaseString(name);
	for (auto& it : autoList)
	{
		if (!it.second->isRemoved() && asLowerCaseString(it.second->getName()) == name)
			return it.second;
	}

	return nullptr;
}

Player* Game::getPlayerByName(const std::string& s)
{
	if (s.empty())
		return nullptr;

	std::string name = s;
	toLowerCaseString(name);
	for (auto& it : Player::autoList)
	{
		if (!it.second->isRemoved() && asLowerCaseString(it.second->getName()) == name)
			return it.second;
	}

	return nullptr;
}

Player* Game::getPlayerByNameEx(const std::string& s)
{
	Player* player = getPlayerByName(s);
	if (player)
		return player;

	std::string name = s;
	if (!IOLoginData::getInstance()->playerExists(name))
		return nullptr;

	player = new Player(name, nullptr);
	if (IOLoginData::getInstance()->loadPlayer(player, name))
		return player;

	delete player;
	return nullptr;
}

Player* Game::getPlayerByGuid(uint32_t guid)
{
	if (!guid)
		return nullptr;

	for (auto it = Player::autoList.begin(); it != Player::autoList.end(); ++it)
	{
		if (!it->second->isRemoved() && it->second->getGUID() == guid)
			return it->second;
	}

	return nullptr;
}

Player* Game::getPlayerByGuidEx(uint32_t guid)
{
	Player* player = getPlayerByGuid(guid);
	if (player)
		return player;

	std::string name;
	if (!IOLoginData::getInstance()->getNameByGuid(guid, name))
		return nullptr;

	player = new Player(name, nullptr);
	if (IOLoginData::getInstance()->loadPlayer(player, name))
		return player;

	delete player;
	return nullptr;
}

ReturnValue Game::getPlayerByNameWildcard(const std::string& s, Player*& player)
{
	player = nullptr;
	if (s.empty())
		return RET_PLAYERWITHTHISNAMEISNOTONLINE;

	char tmp = *s.rbegin();
	if (tmp != '~' && tmp != '*')
	{
		player = getPlayerByName(s);
		if (!player)
			return RET_PLAYERWITHTHISNAMEISNOTONLINE;

		return RET_NOERROR;
	}

	Player* last = nullptr;

	std::string namePattern = s.substr(0, s.length() - 1);
	toLowerCaseString(namePattern);
	for (auto it = Player::autoList.begin(); it != Player::autoList.end(); ++it)
	{
		if (it->second->isRemoved())
			continue;

		std::string name = asLowerCaseString(it->second->getName());
		if (name.substr(0, namePattern.length()) != namePattern)
			continue;

		if (last)
			return RET_NAMEISTOOAMBIGUOUS;

		last = it->second;
	}

	if (!last)
		return RET_PLAYERWITHTHISNAMEISNOTONLINE;

	player = last;
	return RET_NOERROR;
}

Player* Game::getPlayerByAccount(uint32_t acc)
{
	for (auto it = Player::autoList.begin(); it != Player::autoList.end(); ++it)
	{
		if (!it->second->isRemoved() && it->second->getAccount() == acc)
			return it->second;
	}

	return nullptr;
}

PlayerVector Game::getPlayersByName(const std::string& s)
{
	std::string name = s;
	toLowerCaseString(name);
	PlayerVector players;
	for (auto it = Player::autoList.begin(); it != Player::autoList.end(); ++it)
	{
		if (!it->second->isRemoved() && asLowerCaseString(it->second->getName()) == name)
			players.push_back(it->second);
	}

	return players;
}

PlayerVector Game::getPlayersByAccount(uint32_t acc)
{
	PlayerVector players;
	for (auto it = Player::autoList.begin(); it != Player::autoList.end(); ++it)
	{
		if (!it->second->isRemoved() && it->second->getAccount() == acc)
			players.push_back(it->second);
	}

	return players;
}

PlayerVector Game::getPlayersByIP(uint32_t ip, const uint32_t mask)
{
	PlayerVector players;
	for (auto it = Player::autoList.begin(); it != Player::autoList.end(); ++it)
	{
		if (!it->second->isRemoved() && (it->second->getIP() & mask) == (ip & mask))
			players.push_back(it->second);
	}

	return players;
}

bool Game::internalPlaceCreature(Creature* creature, const Position& pos, bool extendedPos, bool forced)
{
	if (creature->getParent())
		return false;

	if (!map->placeCreature(pos, creature, extendedPos, forced))
		return false;

	creature->addRef();
	creature->setID();

	autoList[creature->getID()] = creature;
	creature->addList();
	return true;
}

bool Game::placeCreature(Creature* creature, const Position& pos, bool extendedPos, bool forced)
{
	if (!internalPlaceCreature(creature, pos, extendedPos, forced))
		return false;

	Player* tmpPlayer = creature->getPlayer();
	if (tmpPlayer && !tmpPlayer->storedConditionList.empty())
	{
		for (auto it = tmpPlayer->storedConditionList.begin(); it != tmpPlayer->storedConditionList.end(); ++it)
		{
			if ((*it)->getType() == CONDITION_MUTED && (*it)->getTicks() != -1 &&
				(*it)->getTicks() - ((time(nullptr) - tmpPlayer->getLastLogout()) * 1000) <= 0)
				continue;

			tmpPlayer->addCondition(*it);
		}

		tmpPlayer->storedConditionList.clear();
	}

	if (tmpPlayer)
		tmpPlayer->onXLogPlaced();

	SpectatorVec list;
	getSpectators(list, creature->getPosition(), true, false);

	for (auto& spectator : list)
	{
		if (Player* sp = spectator->getPlayer())
			sp->sendCreatureAppear(creature);
	}

	for (auto& spectator : list)
		spectator->onCreatureAppear(creature);

	creature->setLastPosition(pos);
	creature->getParent()->postAddNotification(nullptr, creature, nullptr, creature->getParent()->__getIndexOfThing(creature));

	addCreatureCheck(creature);
	creature->onPlacedCreature();

	return true;
}

ReturnValue Game::placeSummon(Creature* creature, const std::string& name)
{
	Monster* monster = Monster::createMonster(name);
	if (!monster)
		return RET_NOTPOSSIBLE;

	creature->addSummon(monster);
	if (placeCreature(monster, creature->getPosition(), true))
	{
		addMagicEffect(monster->getPosition(), MAGIC_EFFECT_TELEPORT);
		return RET_NOERROR;
	}

	creature->removeSummon(monster);
	return RET_NOTENOUGHROOM;
}

bool Game::removeCreature(Creature* creature, bool isLogout)
{
	if (creature->isRemoved())
		return false;

	Tile* tile = creature->getTile();
	SpectatorVec list;
	getSpectators(list, tile->getPosition(), true, false);

	for (auto& spectator : list)
		spectator->onCreatureDisappear(creature, isLogout);

	Tile* newTile = creature->getTile();
	if (!newTile)
		return true;

	if (tile != newTile)
	{
		list.clear();
		tile = newTile;
		getSpectators(list, tile->getPosition(), true, false);
	}

	Player* player{nullptr};
	std::vector<uint32_t> oldStackPosVector;
	for (auto& spectator : list)
	{
		if ((player = spectator->getPlayer()) && player->canSeeCreature(creature))
			oldStackPosVector.push_back(tile->getClientIndexOfThing(player, creature));
	}

	int32_t oldIndex = tile->__getIndexOfThing(creature);
	if (!map->removeCreature(creature))
		return false;
	if (Player* manager = creature->getPlayer())
	{
		if (manager->isAccountManager())
			g_creatureEvents->accountManager(manager, nullptr);
	}

	uint32_t i{0};
	for (auto& spectator : list)
	{
		if (creature != spectator)
			spectator->updateTileCache(tile);

		if (!(player = spectator->getPlayer()) || !player->canSeeCreature(creature))
			continue;

		player->setWalkthrough(creature, false);
		player->sendCreatureDisappear(creature, oldStackPosVector[i]);
		++i;
	}

	creature->getParent()->postRemoveNotification(nullptr, creature, nullptr, oldIndex, true);
	creature->onRemovedCreature();

	autoList.erase(creature->getID());
	freeThing(creature);

	removeCreatureCheck(creature);
	for (auto it = creature->summons.begin(); it != creature->summons.end(); ++it)
		removeCreature(*it);

	return true;
}

bool Game::playerMoveThing(uint32_t playerId, const Position& fromPos, uint16_t spriteId, int16_t fromStackpos, const Position& toPos,
	uint8_t count)
{
	Player* player = getPlayerByID(playerId);
	if (!player || player->isRemoved())
		return false;

	if (player->getNoMove())
	{
		player->sendCancelMessage(RET_NOTPOSSIBLE);
		return false;
	}

	uint8_t fromIndex{0};

	if (fromPos.x == 0xFFFF)
	{
		if (fromPos.y & 0x40)
			fromIndex = static_cast<uint8_t>(fromPos.z);
		else
			fromIndex = static_cast<uint8_t>(fromPos.y);
	}
	else
	{
		fromIndex = static_cast<uint8_t>(fromStackpos);
	}

	Thing* thing = internalGetThing(player, fromPos, fromIndex, spriteId, STACKPOS_MOVE);
	Cylinder* toCylinder = internalGetCylinder(player, toPos);
	if (!thing || !toCylinder)
	{
		player->sendCancelMessage(RET_NOTPOSSIBLE);
		return false;
	}

	if (Creature* movingCreature = thing->getCreature())
	{
		const bool delay = !player->hasCustomFlag(PlayerCustomFlag_CanMoveFromFar);
		playerMoveCreature(playerId, movingCreature->getID(), movingCreature->getPosition(), toCylinder->getPosition(), delay);
	}
	else if (thing->getItem())
	{
		playerMoveItem(playerId, fromPos, spriteId, fromStackpos, toPos, count);
	}

	return true;
}

bool Game::playerMoveCreature(uint32_t playerId, uint32_t movingCreatureId, const Position& movingCreaturePos, const Position& toPos,
	bool delay)
{
	Player* player = getPlayerByID(playerId);
	if (!player || player->isRemoved() || player->hasFlag(PlayerFlag_CannotMoveCreatures))
		return false;

	if (!player->canDoAction() && !g_config.getBool(ConfigManager::ALLOW_INDEPENDENT_PUSH))
	{
		auto moveCreature = [this, playerId, movingCreatureId, movingCreaturePos, toPos]()
		{
			playerMoveCreature(playerId, movingCreatureId, movingCreaturePos, toPos, false);
		};
		SchedulerTask* task = createSchedulerTask(1500, std::move(moveCreature));

		player->setNextActionTask(task);
		return false;
	}

	Creature* movingCreature = getCreatureByID(movingCreatureId);
	if (!movingCreature || movingCreature->isRemoved() || !player->canSeeCreature(movingCreature))
		return false;

	player->setNextActionTask(nullptr);

	if (!Position::areInRange<1, 1, 0>(movingCreaturePos, player->getPosition()) && !player->hasCustomFlag(PlayerCustomFlag_CanMoveFromFar))
	{
		std::list<Direction> listDir;
		if (getPathToEx(player, movingCreaturePos, listDir, 0, 1, true, true))
		{
			auto autoWalk = [this, playerId, listDir]()
			{
				playerAutoWalk(playerId, listDir);
			};
			g_dispatcher.addTask(createTask(std::move(autoWalk)));
			auto moveCreature = [this, playerId, movingCreatureId, movingCreaturePos, toPos]()
			{
				playerMoveCreature(playerId, movingCreatureId, movingCreaturePos, toPos, false);
			};
			SchedulerTask* task = createSchedulerTask(100, std::move(moveCreature));

			player->setNextWalkActionTask(task);
			return true;
		}

		player->sendCancelMessage(RET_THEREISNOWAY);
		return false;
	}
	else if (delay)
	{
		uint32_t delayTime = g_config.getNumber(ConfigManager::PUSH_CREATURE_DELAY);

		if (delayTime > 0)
		{
			auto moveCreature = [this, playerId, movingCreatureId, movingCreaturePos, toPos]()
			{
				playerMoveCreature(playerId, movingCreatureId, movingCreaturePos, toPos, false);
			};
			SchedulerTask* task = createSchedulerTask(delayTime, std::move(moveCreature));

			player->setNextActionTask(task);
			return true;
		}
	}

	Tile* toTile = map->getTile(toPos);
	if (!toTile)
	{
		player->sendCancelMessage(RET_NOTPOSSIBLE);
		return false;
	}

	if (Npc* npc = movingCreature->getNpc())
	{
		if (!npc->isInSpawnZone(toPos) || toTile->floorChange() || toTile->positionChange())
		{
			player->sendCancelMessage(RET_NOTPOSSIBLE);
			return false;
		}
	}

	if (!player->hasFlag(PlayerFlag_CanPushAllCreatures) || movingCreature->getNpc())
	{
		if (!movingCreature->getNpc() && !movingCreature->isPushable())
		{
			player->sendCancelMessage(RET_NOTMOVABLE);
			return false;
		}

		if (movingCreature->getNoMove())
		{
			player->sendCancelMessage(RET_NOTPOSSIBLE);
			return false;
		}

		if (toTile->hasBlockingPropertyForCreature(BLOCKPATH, movingCreature))
		{
			player->sendCancelMessage(RET_NOTENOUGHROOM);
			return false;
		}
	}

	const Position& pos = movingCreature->getPosition();
	if (!player->hasCustomFlag(PlayerCustomFlag_CanThrowAnywhere) &&
		((std::abs(pos.x - toPos.x) > movingCreature->getThrowRange()) || (std::abs(pos.y - toPos.y) > movingCreature->getThrowRange()) ||
			(std::abs(pos.z - toPos.z) * 4 > movingCreature->getThrowRange())))
	{
		player->sendCancelMessage(RET_DESTINATIONOUTOFREACH);
		return false;
	}

	if (player != movingCreature)
	{
		if (!player->hasFlag(PlayerFlag_IgnoreProtectionZone) &&
			(movingCreature->getZone() == ZONE_PROTECTION || movingCreature->getZone() == ZONE_OPTIONAL) &&
			!toTile->hasFlag(TILESTATE_OPTIONALZONE) && !toTile->hasFlag(TILESTATE_PROTECTIONZONE))
		{
			player->sendCancelMessage(RET_ACTIONNOTPERMITTEDINANOPVPZONE);
			return false;
		}

		if (!player->hasFlag(PlayerFlag_IgnoreProtectionZone) && movingCreature->getZone() == ZONE_PROTECTION &&
			!g_config.getBool(ConfigManager::PUSH_IN_PZ))
		{
			player->sendCancelMessage(RET_NOTPOSSIBLE);
			return false;
		}

		if (!player->hasFlag(PlayerFlag_CanPushAllCreatures))
		{
			if (!movingCreature->getTile()->ground ||
				(toTile->getCreatureCount() && !Item::items[movingCreature->getTile()->ground->getID()].walkStack))
			{
				player->sendCancelMessage(RET_NOTENOUGHROOM);
				return false;
			}

			auto isBlockingField = [&](const MagicField* field)
			{
				const bool passableWall = field->canPlayerPassThrough(movingCreature);
				return !passableWall && ((field->isUnstepable() && !movingCreature->getPlayer()) ||
					field->isBlocking(movingCreature) || !movingCreature->isImmune(field->getCombatType()));
			};
			if (toTile->hasFieldMatching(std::move(isBlockingField)))
			{
				player->sendCancelMessage(RET_NOTPOSSIBLE);
				return false;
			}

			if (Player* movingPlayer = movingCreature->getPlayer())
			{
				if ((player->isProtected() && !movingPlayer->isProtected()) ||
					(getWorldType(player) == WORLDTYPE_OPTIONAL && getWorldType(movingPlayer) != WORLDTYPE_OPTIONAL &&
						!player->isEnemy(movingPlayer, true) && !player->isAlly(movingPlayer)))
				{
					player->sendCancelMessage(RET_NOTMOVABLE);
					return false;
				}
			}
		}
	}

	bool deny{false};
	CreatureEventList pushEvents = player->getCreatureEvents(CREATURE_EVENT_PUSH);
	for (auto& event : pushEvents)
	{
		if (!event->executePush(player, movingCreature, toTile) && !deny)
			deny = true;
	}

	if (deny)
		return false;

	ReturnValue ret = internalMoveCreature(player, movingCreature, movingCreature->getTile(), toTile);
	if (ret != RET_NOERROR)
	{
		if (movingCreature->getNpc() || !player->hasCustomFlag(PlayerCustomFlag_CanMoveAnywhere))
		{
			player->sendCancelMessage(ret);
			return false;
		}

		if (!toTile->ground)
		{
			player->sendCancelMessage(RET_NOTPOSSIBLE);
			return false;
		}

		internalTeleport(movingCreature, toTile->getPosition(), false);
	}
	else if (Player* movingPlayer = movingCreature->getPlayer())
	{
		uint64_t delayTime = OTSYS_TIME() + movingPlayer->getStepDuration();
		if (delayTime > movingPlayer->getNextActionTime(false))
			movingPlayer->setNextAction(delayTime);
	}

	return true;
}

ReturnValue Game::internalMoveCreature(Creature* creature, Direction direction, uint32_t flags)
{
	if (creature->getNoMove())
		return RET_NOTPOSSIBLE;

	const Position& currentPos = creature->getPosition();
	Cylinder* fromTile = creature->getTile();
	Cylinder* toTile{nullptr};

	Position destPos = getNextPosition(direction, currentPos);

	if (direction < SOUTHWEST && creature->getPlayer())
	{
		Tile* tmpTile{nullptr};
		if (currentPos.z != 8 && creature->getTile()->hasHeight(3))
		{
			if ((!(tmpTile = map->getTile(Position(currentPos.x, currentPos.y, currentPos.z - 1)))) ||
				(!tmpTile->ground && !tmpTile->hasProperty(BLOCKSOLID)))
			{
				if ((tmpTile = map->getTile(Position(destPos.x, destPos.y, destPos.z - 1))) && tmpTile->ground &&
					!tmpTile->hasProperty(BLOCKSOLID) && !tmpTile->hasProperty(FLOORCHANGEDOWN))
				{
					flags |= FLAG_IGNOREBLOCKITEM | FLAG_IGNOREBLOCKCREATURE;
					destPos.z--;
				}
			}
		}
		else if (currentPos.z != 7 && (!(tmpTile = map->getTile(destPos)) || (!tmpTile->ground && !tmpTile->hasProperty(BLOCKSOLID))) &&
			(tmpTile = map->getTile(Position(destPos.x, destPos.y, destPos.z + 1))) && tmpTile->hasHeight(3))
		{
			flags |= FLAG_IGNOREBLOCKITEM | FLAG_IGNOREBLOCKCREATURE;
			destPos.z++;
		}
	}

	ReturnValue ret = RET_NOTPOSSIBLE;
	if ((toTile = map->getTile(destPos)))
	{
		if (!creature->getPlayer() || g_moveEvents->onCreatureMove(nullptr, creature, fromTile->getTile(), toTile->getTile(), true, true))
			ret = internalMoveCreature(nullptr, creature, fromTile, toTile, flags);
	}

	if (ret == RET_NOERROR)
	{
		if (Player* player = creature->getPlayer())
			player->cancelLoginProtection();

		return RET_NOERROR;
	}

	if (Player* player = creature->getPlayer())
	{
		player->sendCancelMessage(ret);
		player->sendCancelWalk();
	}

	return ret;
}

ReturnValue Game::internalMoveCreature(
	Creature* actor, Creature* creature, Cylinder* fromCylinder, Cylinder* toCylinder, uint32_t flags, bool forceTeleport)
{
	Tile* toTileFix = toCylinder->getTile();
	if (toTileFix)
	{
		const Player* movingPlayer = creature->getPlayer();
		const bool privilegedPlayer = movingPlayer &&
			(movingPlayer->getGroup()->getId() >= 3 || movingPlayer->hasCustomFlag(PlayerCustomFlag_GamemasterPrivileges) ||
				movingPlayer->hasFlag(PlayerFlag_CanPassThroughAllCreatures));

		if (!privilegedPlayer && toTileFix->getCreatureCount() > 0)
		{
			Creature* topCreature = toTileFix->getTopCreature();

			if (topCreature && !topCreature->getPlayer())
			{
				if (toTileFix->ground && !Item::items[toTileFix->ground->getID()].walkStack)
				{
					return RET_NOTENOUGHROOM;
				}

				if (topCreature->getMonster() || topCreature->isSummon())
				{
					return RET_NOTENOUGHROOM;
				}
			}
		}
	}

	ReturnValue ret = toCylinder->__queryAdd(0, creature, 1, flags, actor);
	if (ret != RET_NOERROR)
		return ret;

	fromCylinder->getTile()->moveCreature(actor, creature, toCylinder, forceTeleport);
	if (creature->getParent() != toCylinder)
		return RET_NOERROR;

	Item* toItem{nullptr};
	Cylinder* subCylinder{nullptr};

	int32_t n{0}, tmp{0};
	while ((subCylinder = toCylinder->__queryDestination(tmp, creature, &toItem, flags)) != toCylinder)
	{
		internalCreatureTurn(creature, getDirectionTo(toCylinder->getTile()->getPosition(), subCylinder->getTile()->getPosition(), false));

		toCylinder->getTile()->moveCreature(actor, creature, subCylinder);
		if (creature->getParent() != subCylinder)
			break;

		toCylinder = subCylinder;
		flags = 0;
		if (++n >= MAP_MAX_LAYERS)
			break;
	}

	return RET_NOERROR;
}

bool Game::playerMoveItem(uint32_t playerId, const Position& fromPos, uint16_t spriteId, int16_t fromStackpos, const Position& toPos,
	uint8_t count)
{
	Player* player = getPlayerByID(playerId);
	if (!player || player->isRemoved() || player->hasFlag(PlayerFlag_CannotMoveItems))
		return false;

	if (!player->canDoAction())
	{
		auto moveItem = [this, playerId, fromPos, spriteId, fromStackpos, toPos, count]()
		{
			playerMoveItem(playerId, fromPos, spriteId, fromStackpos, toPos, count);
		};
		SchedulerTask* task = createSchedulerTask(player->getNextActionTime(), std::move(moveItem));

		player->setNextActionTask(task);
		return false;
	}

	player->setNextActionTask(nullptr);
	Cylinder* fromCylinder = internalGetCylinder(player, fromPos);

	uint8_t fromIndex{0};
	if (fromPos.x == 0xFFFF)
	{
		if (fromPos.y & 0x40)
			fromIndex = static_cast<uint8_t>(fromPos.z);
		else
			fromIndex = static_cast<uint8_t>(fromPos.y);
	}
	else
	{
		fromIndex = static_cast<uint8_t>(fromStackpos);
	}

	Thing* thing = internalGetThing(player, fromPos, fromIndex, spriteId, STACKPOS_MOVE);
	if (!thing || !thing->getItem())
	{
		player->sendCancelMessage(RET_NOTPOSSIBLE);
		return false;
	}

	Item* item = thing->getItem();
	Cylinder* toCylinder = internalGetCylinder(player, toPos);

	uint8_t toIndex{0};
	if (toPos.x == 0xFFFF)
	{
		if (toPos.y & 0x40)
			toIndex = static_cast<uint8_t>(toPos.z);
		else
			toIndex = static_cast<uint8_t>(toPos.y);
	}

	if (!fromCylinder || !toCylinder || !item || item->getClientID() != spriteId)
	{
		player->sendCancelMessage(RET_NOTPOSSIBLE);
		return false;
	}

	if (!player->hasCustomFlag(PlayerCustomFlag_CanPushAllItems) &&
		(!item->isPushable() || (item->isLoadedFromMap() && (item->getUniqueId() || (item->getActionId() && item->getContainer())))))
	{
		player->sendCancelMessage(RET_NOTMOVABLE);
		return false;
	}

	Mailbox* mailbox = toPos.x == 0xFFFF ? nullptr : toCylinder->getTile()->getMailbox();
	// Keep virtual container moves on the cylinder path, except when the map
	// destination is a mailbox and must be processed before moving the item.
	if (!mailbox && (dynamic_cast<Container*>(fromCylinder) || dynamic_cast<Container*>(toCylinder)))
	{
		const ReturnValue ret = internalMoveItem(player, fromCylinder, toCylinder, toIndex, item, count, nullptr);
		if (ret != RET_NOERROR)
		{
			player->sendCancelMessage(ret);
			return false;
		}

		player->setNextAction(OTSYS_TIME() + g_config.getNumber(ConfigManager::ACTIONS_DELAY_INTERVAL) - 10);
		return true;
	}

	const Position& mapToPos = toCylinder->getTile()->getPosition();
	const Position& playerPos = player->getPosition();
	const Position& mapFromPos = fromPos.x == 0xFFFF ? playerPos : fromCylinder->getTile()->getPosition();

	if (playerPos.z > mapFromPos.z && !player->hasCustomFlag(PlayerCustomFlag_CanThrowAnywhere))
	{
		player->sendCancelMessage(RET_FIRSTGOUPSTAIRS);
		return false;
	}

	if (playerPos.z < mapFromPos.z && !player->hasCustomFlag(PlayerCustomFlag_CanThrowAnywhere))
	{
		player->sendCancelMessage(RET_FIRSTGODOWNSTAIRS);
		return false;
	}

	if (!Position::areInRange<1, 1, 0>(playerPos, mapFromPos) && !player->hasCustomFlag(PlayerCustomFlag_CanMoveFromFar))
	{
		std::list<Direction> listDir;
		if (getPathToEx(player, item->getPosition(), listDir, 0, 1, true, true))
		{
			auto autoWalk = [this, playerId, listDir]()
			{
				playerAutoWalk(playerId, listDir);
			};
			g_dispatcher.addTask(createTask(std::move(autoWalk)));
			auto moveItem = [this, playerId, fromPos, spriteId, fromStackpos, toPos, count]()
			{
				playerMoveItem(playerId, fromPos, spriteId, fromStackpos, toPos, count);
			};
			SchedulerTask* task = createSchedulerTask(std::max<int64_t>(SCHEDULER_MINTICKS, player->getStepDuration()), std::move(moveItem));

			player->setNextWalkActionTask(task);
			return true;
		}

		player->sendCancelMessage(RET_THEREISNOWAY);
		return false;
	}

	if (item->isHangable() && toCylinder->getTile()->hasProperty(SUPPORTHANGABLE))
	{
		if (toCylinder->getTile()->hasProperty(ISVERTICAL))
		{
			if (player->getPosition().x + 1 == mapToPos.x)
			{
				player->sendCancelMessage(RET_NOTPOSSIBLE);
				return false;
			}
		}
		else if (toCylinder->getTile()->hasProperty(ISHORIZONTAL))
		{
			if (player->getPosition().y + 1 == mapToPos.y)
			{
				player->sendCancelMessage(RET_NOTPOSSIBLE);
				return false;
			}
		}

		if (!Position::areInRange<1, 1, 0>(playerPos, mapToPos) && !player->hasCustomFlag(PlayerCustomFlag_CanMoveFromFar))
		{
			Position walkPos = mapToPos;
			if (toCylinder->getTile()->hasProperty(ISVERTICAL))
				walkPos.x += 1;

			if (toCylinder->getTile()->hasProperty(ISHORIZONTAL))
				walkPos.y += 1;

			Position itemPos = fromPos;
			int16_t itemStackpos = fromStackpos;
			if (fromPos.x != 0xFFFF && Position::areInRange<1, 1, 0>(mapFromPos, player->getPosition()) &&
				!Position::areInRange<1, 1, 0>(mapFromPos, walkPos))
			{
				Item* moveItem = nullptr;
				ReturnValue ret = internalMoveItem(player, fromCylinder, player, INDEX_WHEREEVER, item, count, &moveItem);

				if (ret != RET_NOERROR)
				{
					player->sendCancelMessage(ret);
					return false;
				}

				internalGetPosition(moveItem, itemPos, itemStackpos);
			}

			std::list<Direction> listDir;
			if (map->getPathTo(player, walkPos, listDir))
			{
				auto autoWalk = [this, playerId, listDir]()
				{
					playerAutoWalk(playerId, listDir);
				};
				g_dispatcher.addTask(createTask(std::move(autoWalk)));
				auto moveItem = [this, playerId, itemPos, itemStackpos, toPos, count, spriteId]()
				{
					playerMoveItem(playerId, itemPos, spriteId, itemStackpos, toPos, count);
				};
				SchedulerTask* task = createSchedulerTask(std::max<int64_t>(SCHEDULER_MINTICKS, player->getStepDuration()), std::move(moveItem));

				player->setNextWalkActionTask(task);
				return true;
			}

			player->sendCancelMessage(RET_THEREISNOWAY);
			return false;
		}
	}

	if (!player->hasCustomFlag(PlayerCustomFlag_CanThrowAnywhere))
	{
		if ((std::abs(playerPos.x - mapToPos.x) > item->getThrowRange()) || (std::abs(playerPos.y - mapToPos.y) > item->getThrowRange()) ||
			(std::abs(mapFromPos.z - mapToPos.z) * 4 > item->getThrowRange()))
		{
			player->sendCancelMessage(RET_DESTINATIONOUTOFREACH);
			return false;
		}
	}

	if (!canThrowObjectTo(mapFromPos, mapToPos) && !player->hasCustomFlag(PlayerCustomFlag_CanThrowAnywhere))
	{
		player->sendCancelMessage(RET_CANNOTTHROW);
		return false;
	}

	if (mailbox)
	{
		const ReturnValue mailResult = mailbox->sendItemResult(player, item);
		if (mailResult != RET_NOERROR)
		{
			player->sendCancelMessage(mailResult);
			return false;
		}

		player->setNextAction(OTSYS_TIME() + g_config.getNumber(ConfigManager::ACTIONS_DELAY_INTERVAL) - 10);
		return true;
	}

	if (!g_creatureEvents->executeMoveItems(player, item, mapFromPos, mapToPos))
		return false;

	bool deny{false};
	CreatureEventList throwEvents = player->getCreatureEvents(CREATURE_EVENT_THROW);
	for (auto& event : throwEvents)
	{
		if (!event->executeThrow(player, item, fromPos, toPos) && !deny)
			deny = true;
	}

	if (deny)
		return false;

	ReturnValue ret = internalMoveItem(player, fromCylinder, toCylinder, toIndex, item, count, nullptr);
	if (ret != RET_NOERROR)
	{
		player->sendCancelMessage(ret);
		return false;
	}

	player->setNextAction(OTSYS_TIME() + g_config.getNumber(ConfigManager::ACTIONS_DELAY_INTERVAL) - 10);
	return true;
}

ReturnValue Game::internalMoveItem(Creature* actor, Cylinder* fromCylinder, Cylinder* toCylinder, int32_t index, Item* item, uint32_t count,
	Item** _moveItem, uint32_t flags, Item* tradeItem)
{
	Player* player = actor ? actor->getPlayer() : nullptr;
	auto notifyOpenContainer = [player](Container* container, int32_t slot, Item* changedItem, bool removed, bool updated)
	{
		if (!player || !container || player->getContainerID(container) == -1 ||
			container->isItemNotificationRecipient(player, !removed && !updated))
			return;

		if (removed)
			player->sendRemoveContainerItem(container, static_cast<uint8_t>(slot), changedItem);
		else if (updated)
			player->sendUpdateContainerItem(container, static_cast<uint8_t>(slot), nullptr, changedItem);
		else
			player->sendAddContainerItem(container, changedItem);
	};

	if (!toCylinder)
		return RET_NOTPOSSIBLE;

	if (!item->getParent())
	{
		assert(fromCylinder == item->getParent());
		return internalAddItem(actor, toCylinder, item, INDEX_WHEREEVER, FLAG_NOLIMIT);
	}

	Item* toItem{nullptr};
	Cylinder* subCylinder{nullptr};
	int32_t floor{0};
	while ((subCylinder = toCylinder->__queryDestination(index, item, &toItem, flags)) != toCylinder)
	{
		flags &= FLAG_IGNOREAUTOSTACK;
		toCylinder = subCylinder;
		if (++floor >= MAP_MAX_LAYERS)
			break;
	}

	if (item == toItem)
		return RET_NOERROR;

	if (fromCylinder == toCylinder && toItem && item->canStackWith(*toItem) && toItem->getItemCount() == 100 &&
		count == item->getItemCount())
	{
		if (Container* container = dynamic_cast<Container*>(fromCylinder))
		{
			const int32_t fromIndex = container->__getIndexOfThing(item);
			const int32_t toIndex = container->__getIndexOfThing(toItem);
			if (fromIndex >= 0 && toIndex >= 0)
			{
				container->swapItems(static_cast<uint32_t>(fromIndex), static_cast<uint32_t>(toIndex));
				container->normalizePartialStack(item);
				return RET_NOERROR;
			}
		}
	}

	// Container destinations are not map tiles. Avoid walking their parent chain
	// through getTile(), especially for the global depot inbox.
	if (!dynamic_cast<Container*>(toCylinder) && toCylinder->getTile() && toCylinder->getTile()->hasFlag(TILESTATE_TELEPORT))
	{
		if (Teleport* teleport = toCylinder->getTile()->getTeleportItem())
		{
			Position dest = teleport->getDestination();
			if (dest.x != 0 && dest.y != 0)
			{
				if (Tile* tile = map->getTile(dest))
				{
					if ((tile->hasFlag(TILESTATE_BLOCKSOLID) || tile->getTopCreature()) && item->hasProperty(BLOCKSOLID))
						return RET_NOTPOSSIBLE;
				}
			}
		}
	}

	ReturnValue ret = toCylinder->__queryAdd(index, item, count, flags, actor);
	if (ret == RET_NEEDEXCHANGE)
	{
		int32_t fromIndex = fromCylinder->__getIndexOfThing(item);
		if (fromCylinder == toCylinder && fromIndex >= 0 && count == item->getItemCount())
		{
			if (Container* container = dynamic_cast<Container*>(fromCylinder))
			{
				const int32_t toIndex = container->__getIndexOfThing(toItem);
				if (toIndex >= 0)
				{
					container->swapItems(static_cast<uint32_t>(fromIndex), static_cast<uint32_t>(toIndex));
					return RET_NOERROR;
				}
			}
		}

		if ((ret = fromCylinder->__queryAdd(fromIndex, toItem, toItem->getItemCount(), FLAG_NOLIMIT, actor)) == RET_NOERROR)
		{
			uint32_t maxExchangeQueryCount{0};
			ReturnValue retExchangeMaxCount =
				fromCylinder->__queryMaxCount(INDEX_WHEREEVER, toItem, toItem->getItemCount(), maxExchangeQueryCount, FLAG_NOLIMIT);
			if (retExchangeMaxCount != RET_NOERROR && !maxExchangeQueryCount)
				return retExchangeMaxCount;

			if ((toCylinder->__queryRemove(toItem, toItem->getItemCount(), flags, actor) == RET_NOERROR) && ret == RET_NOERROR)
			{
				int32_t oldToItemIndex = toCylinder->__getIndexOfThing(toItem);
				toCylinder->__removeThing(toItem, toItem->getItemCount());

				fromCylinder->__addThing(actor, toItem);
				if (oldToItemIndex != -1)
					toCylinder->postRemoveNotification(actor, toItem, fromCylinder, oldToItemIndex, true);

				if (oldToItemIndex != -1)
					notifyOpenContainer(dynamic_cast<Container*>(toCylinder), oldToItemIndex, toItem, true, false);

				int32_t newToItemIndex = fromCylinder->__getIndexOfThing(toItem);
				if (newToItemIndex != -1)
					fromCylinder->postAddNotification(actor, toItem, toCylinder, newToItemIndex);

				if (newToItemIndex != -1)
					notifyOpenContainer(dynamic_cast<Container*>(fromCylinder), newToItemIndex, toItem, false, false);

				ret = toCylinder->__queryAdd(index, item, count, flags, actor);
				toItem = nullptr;
			}
		}
	}

	if (ret != RET_NOERROR)
		return ret;

	uint32_t maxQueryCount{0};
	ReturnValue retMaxCount = toCylinder->__queryMaxCount(index, item, count, maxQueryCount, flags);
	if (retMaxCount != RET_NOERROR && !maxQueryCount)
		return retMaxCount;

	uint32_t m = item->isStackable() ? std::min(count, maxQueryCount) : maxQueryCount;

	Item* moveItem = item;
	if ((ret = fromCylinder->__queryRemove(item, m, flags, actor)) != RET_NOERROR)
		return ret;

	if (tradeItem)
	{
		if (toCylinder->getItem() == tradeItem)
			return RET_NOTENOUGHROOM;

		for (Cylinder* tmpCylinder = toCylinder->getParent(); tmpCylinder; tmpCylinder = tmpCylinder->getParent())
		{
			if (tmpCylinder->getItem() == tradeItem)
				return RET_NOTENOUGHROOM;
		}
	}

	uint32_t mergedCount = 0;
	Item* stackRemainder = nullptr;
	DecayList* stackDecayList = nullptr;
	if (item->isStackable())
	{
		if (toItem && item->canStackWith(*toItem))
			mergedCount = std::min<uint32_t>(100 - toItem->getItemCount(), m);

		if (m > mergedCount && (m != item->getItemCount() || mergedCount != 0))
		{
			stackRemainder = item->cloneStack(m - mergedCount);
			if (!stackRemainder)
				return RET_NOTPOSSIBLE;
			if (item->getDecaying() == DECAYING_TRUE && !(stackDecayList = findDecayList(item)))
			{
				std::clog << "[Error - Game::internalMoveItem] Decay schedule not found for stack." << std::endl;
				delete stackRemainder;
				return RET_NOTPOSSIBLE;
			}
		}
	}

	int32_t itemIndex = fromCylinder->__getIndexOfThing(item);
	fromCylinder->__removeThing(item, m);
	bool isCompleteRemoval = item->isRemoved();

	Item* updateItem{nullptr};
	if (item->isStackable())
	{
		if (mergedCount)
		{
			toCylinder->__updateStackCount(toItem, toItem->getItemCount() + mergedCount);
			updateItem = toItem;
		}

		if (m > mergedCount)
			moveItem = stackRemainder ? stackRemainder : item;
		else
			moveItem = nullptr;

		if (item->isRemoved() && moveItem != item)
			freeThing(item);
	}

	if (moveItem)
	{
		toCylinder->__addThing(actor, index, moveItem);
	}

	if (itemIndex != -1)
		fromCylinder->postRemoveNotification(actor, item, toCylinder, itemIndex, isCompleteRemoval);

	if (itemIndex != -1)
		notifyOpenContainer(dynamic_cast<Container*>(fromCylinder), itemIndex, item, isCompleteRemoval, !isCompleteRemoval);

	if (moveItem)
	{
		int32_t moveItemIndex = toCylinder->__getIndexOfThing(moveItem);
		if (moveItemIndex != -1)
			toCylinder->postAddNotification(actor, moveItem, fromCylinder, moveItemIndex);

		if (moveItemIndex != -1)
			notifyOpenContainer(dynamic_cast<Container*>(toCylinder), moveItemIndex, moveItem, false, false);
	}

	if (updateItem)
	{
		int32_t updateItemIndex = toCylinder->__getIndexOfThing(updateItem);
		if (updateItemIndex != -1)
			toCylinder->postAddNotification(actor, updateItem, fromCylinder, updateItemIndex);

		if (updateItemIndex != -1)
			notifyOpenContainer(dynamic_cast<Container*>(toCylinder), updateItemIndex, updateItem, false, true);
	}

	if (fromCylinder == toCylinder)
	{
		if (Container* container = dynamic_cast<Container*>(fromCylinder))
		{
			Item* partialStack = nullptr;
			if (!item->isRemoved() && item->getItemCount() < 100)
				partialStack = item;
			else if (updateItem && updateItem->getItemCount() < 100)
				partialStack = updateItem;

			container->normalizePartialStack(partialStack);
		}
	}

	if (player && isCompleteRemoval && fromCylinder != toCylinder && fromCylinder == player->getHouseInbox(false))
		player->refillHouseInbox();

	if (_moveItem)
		*_moveItem = moveItem ? moveItem : (updateItem ? updateItem : item);
	if (stackDecayList && stackRemainder->getParent())
	{
		stackRemainder->addRef();
		stackRemainder->setDecaying(DECAYING_TRUE);
		stackDecayList->push_back(stackRemainder);
	}

	return ret;
}

ReturnValue Game::internalMoveTradeItem(Creature* actor, Cylinder* fromCylinder, Cylinder* toCylinder, int32_t index, Item* item,
	Item* tradeItem, uint32_t count, Item** _moveItem, uint32_t flags)
{
	if (!toCylinder)
		return RET_NOTPOSSIBLE;

	if (!item->getParent())
	{
		assert(fromCylinder == item->getParent());
		return internalAddItem(actor, toCylinder, item, INDEX_WHEREEVER, FLAG_NOLIMIT);
	}

	Item* toItem{nullptr};
	Cylinder* subCylinder{nullptr};

	int32_t floor{0};
	while ((subCylinder = toCylinder->__queryDestination(index, item, &toItem, flags)) != toCylinder)
	{
		flags &= FLAG_IGNOREAUTOSTACK;
		toCylinder = subCylinder;
		if (++floor >= MAP_MAX_LAYERS)
			break;
	}

	if (item == toItem)
		return RET_NOERROR;

	ReturnValue ret = toCylinder->__queryAdd(index, item, count, flags, actor);
	if (ret == RET_NEEDEXCHANGE)
	{
		int32_t fromIndex = fromCylinder->__getIndexOfThing(item);
		if ((ret = fromCylinder->__queryAdd(fromIndex, toItem, toItem->getItemCount(), 0, actor)) == RET_NOERROR)
		{
			uint32_t maxExchangeQueryCount{0};
			ReturnValue retExchangeMaxCount =
				fromCylinder->__queryMaxCount(INDEX_WHEREEVER, toItem, toItem->getItemCount(), maxExchangeQueryCount, 0);
			if (retExchangeMaxCount != RET_NOERROR && maxExchangeQueryCount == 0)
				return retExchangeMaxCount;

			if ((toCylinder->__queryRemove(toItem, toItem->getItemCount(), flags, actor) == RET_NOERROR) && ret == RET_NOERROR)
			{
				int32_t oldToItemIndex = toCylinder->__getIndexOfThing(toItem);
				toCylinder->__removeThing(toItem, toItem->getItemCount());

				fromCylinder->__addThing(actor, toItem);
				if (oldToItemIndex != -1)
					toCylinder->postRemoveNotification(actor, toItem, fromCylinder, oldToItemIndex, true);

				int32_t newToItemIndex = fromCylinder->__getIndexOfThing(toItem);
				if (newToItemIndex != -1)
					fromCylinder->postAddNotification(actor, toItem, toCylinder, newToItemIndex);

				ret = toCylinder->__queryAdd(index, item, count, flags, actor);
				toItem = nullptr;
			}
		}
	}

	if (ret != RET_NOERROR)
		return ret;

	uint32_t maxQueryCount{0};
	ReturnValue retMaxCount = toCylinder->__queryMaxCount(index, item, count, maxQueryCount, flags);
	if (retMaxCount != RET_NOERROR && !maxQueryCount)
		return retMaxCount;

	uint32_t m = item->isStackable() ? std::min(count, maxQueryCount) : maxQueryCount;

	Item* moveItem = item;
	if ((ret = fromCylinder->__queryRemove(item, m, flags, actor)) != RET_NOERROR)
		return ret;

	if (tradeItem)
	{
		if (toCylinder->getItem() == tradeItem)
			return RET_NOTENOUGHROOM;

		for (Cylinder* tmpCylinder = toCylinder->getParent(); tmpCylinder; tmpCylinder = tmpCylinder->getParent())
		{
			if (tmpCylinder->getItem() == tradeItem)
				return RET_NOTENOUGHROOM;
		}
	}

	uint32_t mergedCount = 0;
	Item* stackRemainder = nullptr;
	DecayList* stackDecayList = nullptr;
	if (item->isStackable())
	{
		if (toItem && item->canStackWith(*toItem))
			mergedCount = std::min<uint32_t>(100 - toItem->getItemCount(), m);

		if (m > mergedCount && (m != item->getItemCount() || mergedCount != 0))
		{
			stackRemainder = item->cloneStack(m - mergedCount);
			if (!stackRemainder)
				return RET_NOTPOSSIBLE;
			if (item->getDecaying() == DECAYING_TRUE && !(stackDecayList = findDecayList(item)))
			{
				std::clog << "[Error - Game::internalMoveTradeItem] Decay schedule not found for stack." << std::endl;
				delete stackRemainder;
				return RET_NOTPOSSIBLE;
			}
		}
	}

	int32_t itemIndex = fromCylinder->__getIndexOfThing(item);
	fromCylinder->__removeThing(item, m);
	bool isCompleteRemoval = item->isRemoved();

	Item* updateItem{nullptr};
	if (item->isStackable())
	{
		if (mergedCount)
		{
			toCylinder->__updateStackCount(toItem, toItem->getItemCount() + mergedCount);
			updateItem = toItem;
		}

		if (m > mergedCount)
			moveItem = stackRemainder ? stackRemainder : item;
		else
			moveItem = nullptr;

		if (item->isRemoved() && moveItem != item)
			freeThing(item);
	}

	if (moveItem)
		toCylinder->__addThing(actor, index, moveItem);

	if (itemIndex != -1)
		fromCylinder->postRemoveNotification(actor, item, toCylinder, itemIndex, isCompleteRemoval);

	if (moveItem)
	{
		int32_t moveItemIndex = toCylinder->__getIndexOfThing(moveItem);
		if (moveItemIndex != -1)
			toCylinder->postAddNotification(actor, moveItem, fromCylinder, moveItemIndex);
	}

	if (updateItem)
	{
		int32_t updateItemIndex = toCylinder->__getIndexOfThing(updateItem);
		if (updateItemIndex != -1)
			toCylinder->postAddNotification(actor, updateItem, fromCylinder, updateItemIndex);
	}

	if (_moveItem)
		*_moveItem = moveItem ? moveItem : (updateItem ? updateItem : item);
	if (stackDecayList && stackRemainder->getParent())
	{
		stackRemainder->addRef();
		stackRemainder->setDecaying(DECAYING_TRUE);
		stackDecayList->push_back(stackRemainder);
	}

	if (item->isStackable() && maxQueryCount < count)
		return retMaxCount;

	return ret;
}

ReturnValue Game::internalAddItem(Creature* actor, Cylinder* toCylinder, Item* item, int32_t index, uint32_t flags, bool test)
{
	uint32_t remainderCount{0};
	return internalAddItem(actor, toCylinder, item, index, flags, test, remainderCount);
}

ReturnValue Game::internalAddItem(
	Creature* actor, Cylinder* toCylinder, Item* item, int32_t index, uint32_t flags, bool test, uint32_t& remainderCount)
{
	Item* stackItem{nullptr};
	return internalAddItem(actor, toCylinder, item, index, flags, test, remainderCount, &stackItem);
}

ReturnValue Game::internalAddItem(
	Creature* actor, Cylinder* toCylinder, Item* item, int32_t index, uint32_t flags, bool test, uint32_t& remainderCount, Item** stackItem)
{
	*stackItem = nullptr;
	remainderCount = 0;
	if (!toCylinder || !item)
		return RET_NOTPOSSIBLE;

	Cylinder* destCylinder = toCylinder;
	const int32_t requestedIndex = index;
	toCylinder = toCylinder->__queryDestination(index, item, stackItem, flags);
	if (!toCylinder)
	{
		std::clog << "[Error - Game::internalAddItem] Invalid destination." << std::endl;
		return RET_NOTPOSSIBLE;
	}

	if (dynamic_cast<Tile*>(destCylinder) && dynamic_cast<Tile*>(toCylinder))
		destCylinder = toCylinder;

	if (toCylinder != destCylinder && toCylinder->getItem() && toCylinder->getItem()->getContainer() &&
		requestedIndex != INDEX_WHEREEVER && !(dynamic_cast<Player*>(destCylinder) && requestedIndex == SLOT_WHEREEVER))
	{
		destCylinder = toCylinder;
	}

	int32_t depth = 0;
	while (toCylinder->getItem() && toCylinder->getItem()->getContainer())
	{
		Cylinder* nextCylinder = toCylinder->__queryDestination(index, item, stackItem, flags);
		if (!nextCylinder)
		{
			std::clog << "[Error - Game::internalAddItem] Invalid destination." << std::endl;
			return RET_NOTPOSSIBLE;
		}
		if (nextCylinder == toCylinder)
			break;
		if (++depth >= MAP_MAX_LAYERS)
		{
			std::clog << "[Error - Game::internalAddItem] Destination nesting limit exceeded." << std::endl;
			return RET_NOTPOSSIBLE;
		}
		toCylinder = nextCylinder;
	}

	ReturnValue ret = toCylinder->__queryAdd(index, item, item->getItemCount(), flags, actor);
	if (ret != RET_NOERROR)
		return ret;

	uint32_t maxQueryCount{0};
	if (hasBitSet(FLAG_IGNOREAUTOSTACK, flags) && *stackItem && item->canStackWith(**stackItem))
		ret = toCylinder->__queryMaxCount(index, item, item->getItemCount(), maxQueryCount, flags);
	else
		ret = destCylinder->__queryMaxCount(INDEX_WHEREEVER, item, item->getItemCount(), maxQueryCount, flags);
	if (ret != RET_NOERROR)
		return ret;

	if (test)
		return RET_NOERROR;

	Item* toItem = *stackItem;
	if (toItem && item->canStackWith(*toItem))
	{
		const uint32_t previousCount = toItem->getItemCount();
		const uint32_t mergedCount = std::min<uint32_t>(100 - previousCount, item->getItemCount());
		const uint32_t remaining = item->getItemCount() - mergedCount;
		if (mergedCount && remaining)
		{
			Item* remainderItem = item->cloneStack(remaining);
			if (!remainderItem)
			{
				std::clog << "[Error - Game::internalAddItem] Cannot split item stack." << std::endl;
				return RET_NOTPOSSIBLE;
			}

			toCylinder->__updateStackCount(toItem, previousCount + mergedCount);
			ret = internalAddItem(actor, destCylinder, remainderItem, INDEX_WHEREEVER, flags, false);
			if (ret != RET_NOERROR)
			{
				toCylinder->__updateStackCount(toItem, previousCount);
				delete remainderItem;
				return ret;
			}
		}
		else if (mergedCount)
		{
			toCylinder->__updateStackCount(toItem, previousCount + mergedCount);
		}

		if (mergedCount)
		{
			const int32_t stackIndex = toCylinder->__getIndexOfThing(toItem);
			if (stackIndex != -1)
				toCylinder->postAddNotification(actor, toItem, nullptr, stackIndex);

			if (item->getParent() == VirtualCylinder::virtualCylinder)
				item->setParent(nullptr);
			item->onRemoved();
			freeThing(item);
			return RET_NOERROR;
		}
	}

	toCylinder->__addThing(nullptr, index, item);
	int32_t itemIndex = toCylinder->__getIndexOfThing(item);
	if (itemIndex == -1 && item->getMagicField() && toCylinder->getTile() == toCylinder)
		return RET_NOTPOSSIBLE;

	if (itemIndex != -1)
		toCylinder->postAddNotification(actor, item, nullptr, itemIndex);

	return RET_NOERROR;
}

ReturnValue Game::internalRemoveItem(Creature* actor, Item* item, int32_t count, bool test, uint32_t flags)
{
	Cylinder* cylinder = item->getParent();
	if (!cylinder)
		return RET_NOTPOSSIBLE;

	if (count == -1)
		count = item->getItemCount();

	ReturnValue ret = cylinder->__queryRemove(item, count, flags | FLAG_IGNORENOTMOVABLE, actor);
	if (ret != RET_NOERROR)
		return ret;

	if (!item->canRemove())
		return RET_NOTPOSSIBLE;

	if (cylinder == VirtualCylinder::virtualCylinder &&
		(count <= 0 || (item->isStackable() && count > item->getItemCount())))
		return RET_NOTPOSSIBLE;

	if (!test)
	{
		int32_t index = cylinder->__getIndexOfThing(item);
		if (cylinder == VirtualCylinder::virtualCylinder)
		{
			if (item->isStackable() && count < item->getItemCount())
				item->setItemCount(static_cast<uint16_t>(item->getItemCount() - count));
			else
				item->setParent(nullptr);
		}
		else
		{
			cylinder->__removeThing(item, count);
		}

		cylinder->postRemoveNotification(actor, item, nullptr, index, item->isRemoved());
		if (Player* player = actor ? actor->getPlayer() : nullptr)
		{
			if (item->isRemoved() && cylinder == player->getHouseInbox(false))
				player->refillHouseInbox();
		}

		if (item->isRemoved())
		{
			item->onRemoved();
			freeThing(item);
		}
	}

	return RET_NOERROR;
}

ReturnValue Game::internalPlayerAddItem(Creature* actor, Player* player, Item* item, bool dropOnMap, slots_t slot)
{
	Item* toItem{nullptr};
	return internalPlayerAddItem(actor, player, item, dropOnMap, slot, &toItem);
}

ReturnValue Game::internalPlayerAddItem(Creature* actor, Player* player, Item* item, bool dropOnMap, slots_t slot, Item** toItem)
{
	uint32_t remainderCount{0};
	uint32_t count = item->getItemCount();
	ReturnValue ret = internalAddItem(actor, player, item, static_cast<int32_t>(slot), 0, false, remainderCount, toItem);
	if (ret == RET_NOERROR)
		return RET_NOERROR;

	if (dropOnMap)
	{
		if (!remainderCount)
			return internalAddItem(actor, player->getTile(), item, static_cast<int32_t>(slot), FLAG_NOLIMIT);

		Item* remainderItem = Item::CreateItem(item->getID(), remainderCount);
		if (internalAddItem(actor, player->getTile(), remainderItem, INDEX_WHEREEVER, FLAG_NOLIMIT) == RET_NOERROR)
			return RET_NOERROR;

		delete remainderItem;
	}

	if (remainderCount && toItem)
		transformItem(*toItem, (*toItem)->getID(), (*toItem)->getItemCount() - (count - remainderCount));

	return ret;
}

Item* Game::findItemOfType(Cylinder* cylinder, uint16_t itemId, bool depthSearch, int32_t subType)
{
	if (!cylinder)
		return nullptr;

	std::list<Container*> listContainer;
	Container* tmpContainer{nullptr};
	Item* item{nullptr};

	for (int32_t i = cylinder->__getFirstIndex(); i < cylinder->__getLastIndex();)
	{
		if (Thing* thing = cylinder->__getThing(i))
		{
			if ((item = thing->getItem()))
			{
				if (item->getID() == itemId && (subType == -1 || subType == item->getSubType()))
					return item;

				++i;
				if (depthSearch && (tmpContainer = item->getContainer()))
					listContainer.push_back(tmpContainer);
			}
			else
			{
				++i;
			}
		}
		else
		{
			++i;
		}
	}

	while (!listContainer.empty())
	{
		Container* container = listContainer.front();
		listContainer.pop_front();
		for (int32_t i = 0; i < static_cast<int32_t>(container->size());)
		{
			if ((item = container->getItem(i)))
			{
				if (item->getID() == itemId && (subType == -1 || subType == item->getSubType()))
					return item;

				++i;
				if ((tmpContainer = item->getContainer()))
					listContainer.push_back(tmpContainer);
			}
			else
			{
				++i;
			}
		}
	}

	return nullptr;
}

bool Game::removeItemOfType(Cylinder* cylinder, uint16_t itemId, int32_t count, int32_t subType, bool onlyContainers)
{
	if (!cylinder || static_cast<int32_t>(cylinder->__getItemTypeCount(itemId, subType)) < count)
		return false;

	if (count <= 0)
		return true;

	std::list<Container*> listContainer;
	Container* tmpContainer{nullptr};
	Item* item{nullptr};

	for (int32_t i = cylinder->__getFirstIndex(); i < cylinder->__getLastIndex() && count > 0;)
	{
		if (Thing* thing = cylinder->__getThing(i))
		{
			if ((item = thing->getItem()))
			{
				if (!onlyContainers && item->getID() == itemId)
				{
					if (item->isStackable() && (subType == -1 || subType == item->getSubType()))
					{
						if (item->getItemCount() > count)
						{
							internalRemoveItem(nullptr, item, count);
							count = 0;
						}
						else
						{
							count -= item->getItemCount();
							internalRemoveItem(nullptr, item);
						}
					}
					else if (!item->isStackable() && (subType == -1 || subType == item->getSubType()))
					{
						--count;
						internalRemoveItem(nullptr, item);
					}
					else
					{
						++i;
					}
				}
				else
				{
					++i;
					if ((tmpContainer = item->getContainer()))
						listContainer.push_back(tmpContainer);
				}
			}
			else
			{
				++i;
			}
		}
		else
		{
			++i;
		}
	}

	while (!listContainer.empty() && count > 0)
	{
		Container* container = listContainer.front();
		listContainer.pop_front();
		for (int32_t i = 0; i < static_cast<int32_t>(container->size()) && count > 0;)
		{
			if ((item = container->getItem(i)))
			{
				if (item->getID() == itemId)
				{
					if (item->isStackable() && (subType == -1 || subType == item->getSubType()))
					{
						if (item->getItemCount() > count)
						{
							internalRemoveItem(nullptr, item, count);
							count = 0;
						}
						else
						{
							count -= item->getItemCount();
							internalRemoveItem(nullptr, item);
						}
					}
					else if (!item->isStackable() && (subType == -1 || subType == item->getSubType()))
					{
						--count;
						internalRemoveItem(nullptr, item);
					}
					else
					{
						++i;
					}
				}
				else
				{
					++i;
					if ((tmpContainer = item->getContainer()))
						listContainer.push_back(tmpContainer);
				}
			}
			else
			{
				++i;
			}
		}
	}

	return count == 0;
}

uint64_t Game::getMoney(const Cylinder* cylinder)
{
	if (!cylinder)
		return 0;

	std::list<Container*> listContainer;
	Container* tmpContainer{nullptr};
	Item* item{nullptr};

	uint64_t moneyCount{0};
	for (int32_t i = cylinder->__getFirstIndex(); i < cylinder->__getLastIndex(); ++i)
	{
		if (Thing* thing = cylinder->__getThing(i))
		{
			if ((item = thing->getItem()))
			{
				if ((tmpContainer = item->getContainer()))
				{
					listContainer.push_back(tmpContainer);
				}
				else if (item->getWorth())
				{
					moneyCount += item->getWorth();
				}
			}
		}
	}

	while (!listContainer.empty())
	{
		Container* container = listContainer.front();
		listContainer.pop_front();
		for (auto it = container->getItems(); it != container->getEnd(); ++it)
		{
			item = *it;
			if ((tmpContainer = item->getContainer()))
			{
				listContainer.push_back(tmpContainer);
			}
			else if (item->getWorth())
			{
				moneyCount += item->getWorth();
			}
		}
	}

	if (const Player* p = dynamic_cast<const Player*>(cylinder))
		moneyCount += p->balance;

	return moneyCount;
}

bool Game::removeMoney(Cylinder* cylinder, int64_t money, uint32_t flags, bool canDrop, bool balanceFirst)
{
	if (!cylinder)
		return false;

	if (money <= 0)
		return true;

	using MoneyMultiMap = std::multimap<int32_t, Item*, std::greater<int32_t>>;
	MoneyMultiMap moneyMap;

	std::list<Container*> listContainer;
	Container* tmpContainer{nullptr};
	Item* item{nullptr};

	int64_t moneyCount{0};
	for (int32_t i = cylinder->__getFirstIndex(); i < cylinder->__getLastIndex(); ++i)
	{
		if (Thing* thing = cylinder->__getThing(i))
		{
			if ((item = thing->getItem()))
			{
				if ((tmpContainer = item->getContainer()))
				{
					listContainer.push_back(tmpContainer);
				}
				else if (item->getWorth())
				{
					moneyCount += item->getWorth();
					moneyMap.insert(std::make_pair(item->getWorth(), item));
				}
			}
		}
	}

	while (!listContainer.empty())
	{
		Container* container = listContainer.front();
		listContainer.pop_front();
		for (int32_t i = 0; i < static_cast<int32_t>(container->size()); ++i)
		{
			Item* itItem = container->getItem(i);
			if ((tmpContainer = itItem->getContainer()))
			{
				listContainer.push_back(tmpContainer);
			}
			else if (itItem->getWorth())
			{
				moneyCount += itItem->getWorth();
				moneyMap.insert(std::make_pair(itItem->getWorth(), itItem));
			}
		}
	}

	Player* p = dynamic_cast<Player*>(cylinder);
	uint64_t bankPayment = 0;
	if (balanceFirst && p)
	{
		bankPayment = std::min<uint64_t>(p->balance, static_cast<uint64_t>(money));
		p->balance -= bankPayment;
		money -= static_cast<int64_t>(bankPayment);
	}

	if (moneyCount < money)
	{
		if (balanceFirst && p)
		{
			p->balance += bankPayment;
		}

		return false;
	}

	for (auto mit = moneyMap.begin(); mit != moneyMap.end() && money > 0; ++mit)
	{
		if (!(item = mit->second))
			continue;

		internalRemoveItem(nullptr, item);
		if (mit->first > money)
		{
			bool ret = addMoney(cylinder, static_cast<int64_t>(item->getWorth() - money), flags, canDrop);
			if (!ret)
			{
				std::clog << "[Error - Game::removeMoney] Change delivery failed; payment state is uncertain."
					<< std::endl;
				return false;
			}

			money = 0;
		}
		else
		{
			money -= mit->first;
		}

		mit->second = nullptr;
	}

	moneyMap.clear();

	if (balanceFirst && money == 0)
	{
		if (p && bankPayment > 0)
		{
			std::ostringstream ss;
			ss.imbue(std::locale(""));
			ss << "Paid " << bankPayment << " gold from bank account. Your account balance is now " << p->balance << " gold.";
			p->sendTextMessage(MSG_INFO_DESCR, ss.str());
		}

		if (Creature* creature = cylinder->getCreature())
		{
			if (Player* player = creature->getPlayer())
			{
				player->updateInventoryWeight();
				player->sendStats();
			}
		}

		return true;
	}

	if (balanceFirst && p && bankPayment > 0)
	{
		p->balance += bankPayment;
	}

	if (money > 0 && p && static_cast<int64_t>(p->balance) >= money)
	{
		p->balance -= money;
		std::ostringstream ss;
		ss.imbue(std::locale(""));
		ss << "Paid " << money << " gold from bank account. Your account balance is now " << p->balance << " gold.";
		p->sendTextMessage(MSG_INFO_DESCR, ss.str());
		return true;
	}

	if (Creature* creature = cylinder->getCreature())
	{
		if (Player* player = creature->getPlayer())
		{
			player->updateInventoryWeight();
			player->sendStats();
		}
	}

	return money == 0;
}

bool Game::addMoney(Cylinder* cylinder, int64_t money, uint32_t flags, bool canDrop)
{
	if (money < 0)
	{
		std::clog << "[Error - Game::addMoney] Cannot add a negative amount." << std::endl;
		return false;
	}
	if (money == 0)
		return true;

	IntegerMap moneyMap = Item::items.getMoneyMap();
	for (auto it = moneyMap.rbegin(); it != moneyMap.rend(); ++it)
	{
		int64_t tmp = money / it->first;
		money -= tmp * it->first;
		if (!tmp)
			continue;

		do
		{
			uint32_t remainderCount{0};
			Item* item = Item::CreateItem(it->second, static_cast<uint16_t>(std::min<int64_t>(100, tmp)));
			if (internalAddItem(nullptr, cylinder, item, INDEX_WHEREEVER, flags, false, remainderCount) != RET_NOERROR)
			{
				if (!canDrop)
				{
					delete item;
					return false;
				}
				else
				{
					if (remainderCount)
					{
						delete item;
						item = Item::CreateItem(it->second, remainderCount);
					}

					const ReturnValue dropResult = internalAddItem(nullptr, cylinder->getTile(), item, INDEX_WHEREEVER, FLAG_NOLIMIT);
					if (dropResult != RET_NOERROR)
					{
						delete item;
						std::clog << "[Error - Game::addMoney] Could not deliver money to inventory or ground, error "
							<< dropResult << "; delivery may be partial." << std::endl;
						return false;
					}
				}
			}

			tmp -= std::min<int64_t>(100, tmp);
		} while (tmp > 0);
	}

	if (Creature* creature = cylinder->getCreature())
	{
		if (Player* player = creature->getPlayer())
		{
			player->updateInventoryWeight();
			player->sendStats();
		}
	}

	return true;
}

Item* Game::transformStackCount(Item* item, uint32_t count)
{
	if (!item || !item->isStackable() || count > item->getItemCount())
	{
		std::clog << "[Error - Game::transformStackCount] Invalid stack or count." << std::endl;
		return nullptr;
	}
	if (count == item->getItemCount())
		return item;
	Cylinder* cylinder = item->getParent();
	const int32_t index = cylinder ? cylinder->__getIndexOfThing(item) : -1;
	if (!cylinder || index == -1)
	{
		std::clog << "[Error - Game::transformStackCount] Item has no valid parent." << std::endl;
		return nullptr;
	}
	if (!item->canTransform())
		return item;
	if (!count)
	{
		if (internalRemoveItem(nullptr, item) != RET_NOERROR)
		{
			std::clog << "[Error - Game::transformStackCount] Could not remove item." << std::endl;
			return item;
		}
		return nullptr;
	}

	cylinder->postRemoveNotification(nullptr, item, cylinder, index, false);
	cylinder->__updateStackCount(item, count);
	cylinder->postAddNotification(nullptr, item, cylinder, index);
	return item;
}

Item* Game::transformItem(Item* item, uint16_t newId, int32_t newCount)
{
	if (item->getID() == newId && (newCount == -1 || (newCount == item->getSubType() && newCount)))
		return item;

	Cylinder* cylinder = item->getParent();
	if (!cylinder)
		return nullptr;

	int32_t itemIndex = cylinder->__getIndexOfThing(item);
	if (itemIndex == -1)
		return item;

	if (!item->canTransform())
		return item;

	const ItemType& curType = Item::items[item->getID()];
	const ItemType& newType = Item::items[newId];

	if (newType.stackable && !newType.charges && item->getID() == newId && newCount > 0)
	{
		for (int32_t i = cylinder->__getFirstIndex(); i < cylinder->__getLastIndex(); ++i)
		{
			Thing* thing = cylinder->__getThing(i);
			Item* stackItem = thing ? thing->getItem() : nullptr;
			if (stackItem && stackItem != item && item->canStackWith(*stackItem) && stackItem->getItemCount() < 100)
			{
				const uint32_t amount = std::min<uint32_t>(newCount, 100 - stackItem->getItemCount());
				if (amount == static_cast<uint32_t>(newCount))
				{
					const int32_t oldIndex = itemIndex;
					if (internalRemoveItem(nullptr, item, item->getItemCount()) != RET_NOERROR)
						return item;

					cylinder->__updateStackCount(stackItem, stackItem->getItemCount() + amount);
					cylinder->postAddNotification(nullptr, stackItem, cylinder, cylinder->__getIndexOfThing(stackItem));
					if (oldIndex != -1)
						cylinder->postRemoveNotification(nullptr, item, cylinder, oldIndex, true);

					return stackItem;
				}
			}
		}
	}

	if ((item->isContainer() && !newType.isContainer()) || (curType.alwaysOnTop != newType.alwaysOnTop))
	{
		ReturnValue ret = internalRemoveItem(nullptr, item);
		if (ret != RET_NOERROR)
			return item;

		Item* newItem = (newCount == -1) ? Item::CreateItem(newId) : Item::CreateItem(newId, newCount);
		if (!newItem)
			return nullptr;

		newItem->copyAttributes(item);
		newItem->setLoadedFromMap(item->isLoadedFromMap());
		if (internalAddItem(nullptr, cylinder, newItem, INDEX_WHEREEVER, FLAG_NOLIMIT) != RET_NOERROR)
		{
			delete newItem;
			return nullptr;
		}

		newItem->makeUnique(item);
		return newItem;
	}

	if (curType.type == newType.type)
	{
		if (!newCount && (item->isStackable() || item->hasCharges()))
		{
			if (!item->isStackable() && (!item->getDefaultDuration() || item->getDuration() <= 0))
			{
				int16_t tmp = (curType.id == newId) ? curType.decayTo : newId;
				if (tmp != -1)
					return transformItem(item, tmp);
			}

			internalRemoveItem(nullptr, item);
			return nullptr;
		}

		cylinder->postRemoveNotification(nullptr, item, cylinder, itemIndex, false);
		uint16_t tmp = (curType.id != newId) ? newId : item->getID();
		if (newType.group != curType.group)
			item->setDefaultSubtype();

		if (curType.hasSubType() && !newType.hasSubType())
		{
			item->resetFluidType();
			item->resetCharges();
		}

		int32_t count = (newCount != -1 && newType.hasSubType()) ? newCount : item->getSubType();
		cylinder->__updateThing(item, tmp, count);
		cylinder->postAddNotification(nullptr, item, cylinder, itemIndex);
		return item;
	}

	Item* newItem = (newCount == -1) ? Item::CreateItem(newId) : Item::CreateItem(newId, newCount);
	if (!newItem)
		return nullptr;

	newItem->copyAttributes(item);
	newItem->setLoadedFromMap(item->isLoadedFromMap());
	newItem->makeUnique(item);
	cylinder->__replaceThing(itemIndex, newItem);

	cylinder->postAddNotification(nullptr, newItem, cylinder, itemIndex);
	item->setParent(nullptr);
	cylinder->postRemoveNotification(nullptr, item, cylinder, itemIndex, true);

	if (item->getBed())
		item->onRemoved();

	freeThing(item);
	return newItem;
}

ReturnValue Game::internalTeleport(Thing* thing, const Position& newPos, bool forceTeleport, uint32_t flags, bool fullTeleport)
{
	if (newPos == thing->getPosition())
		return RET_NOERROR;

	if (thing->isRemoved())
		return RET_NOTPOSSIBLE;

	if (Tile* toTile = map->getTile(newPos))
	{
		if (Creature* creature = thing->getCreature())
		{
			if (fullTeleport)
				return internalMoveCreature(nullptr, creature, creature->getParent(), toTile, flags, forceTeleport);

			creature->getTile()->moveCreature(nullptr, creature, toTile, forceTeleport);
			return RET_NOERROR;
		}

		if (Item* item = thing->getItem())
			return internalMoveItem(nullptr, item->getParent(), toTile, INDEX_WHEREEVER, item, item->getItemCount(), nullptr, flags);
	}

	return RET_NOTPOSSIBLE;
}

bool Game::playerMove(uint32_t playerId, Direction dir)
{
	Player* player = getPlayerByID(playerId);
	if (!player || player->isRemoved())
		return false;

	player->setIdleTime(0);
	if (player->getNoMove())
	{
		player->sendCancelWalk();
		return false;
	}

	std::list<Direction> dirs{dir};

	if (g_config.getBool(ConfigManager::DIAGONAL_PUSH))
		return player->startAutoWalk(dirs);

	player->setNextWalkActionTask(nullptr);
	return player->startAutoWalk(dirs);
}

bool Game::playerBroadcastMessage(Player* player, MessageClasses type, const std::string& text, uint32_t statementId)
{
	if (!player->hasFlag(PlayerFlag_CanBroadcast) ||
		!((type >= MSG_SPEAK_FIRST && type <= MSG_SPEAK_LAST) || (type >= MSG_SPEAK_MONSTER_FIRST && type <= MSG_SPEAK_MONSTER_LAST)))
		return false;

	Logger::getInstance()->eFile("talkactions/" + player->getName() + ".log", "#b " + text, true);
	for (auto it = Player::autoList.begin(); it != Player::autoList.end(); ++it)
		it->second->sendCreatureSay(player, type, text, nullptr, statementId);

	std::clog << "> " << player->getName() << " broadcasted: \"" << text << "\"." << std::endl;
	return true;
}

bool Game::playerCreatePrivateChannel(uint32_t playerId)
{
	Player* player = getPlayerByID(playerId);
	if (!player || player->isRemoved())
		return false;

	ChatChannel* channel = g_chat.createChannel(player, 0xFFFF);
	if (!channel)
		return false;

	const uint16_t channelId = channel->getId();
	player->sendCreatePrivateChannel(channelId, channel->getName());
	if (!channel->addUser(player))
	{
		g_chat.deleteChannel(player, channelId);
		player->sendClosePrivate(channelId);
		return false;
	}

	return true;
}

bool Game::playerChannelInvite(uint32_t playerId, const std::string& name)
{
	Player* player = getPlayerByID(playerId);
	if (!player || player->isRemoved())
		return false;

	PrivateChatChannel* channel = g_chat.getPrivateChannel(player);
	if (!channel)
		return false;

	Player* invitePlayer = getPlayerByName(name);
	if (!invitePlayer)
		return false;

	channel->invitePlayer(player, invitePlayer);
	return true;
}

bool Game::playerChannelExclude(uint32_t playerId, const std::string& name)
{
	Player* player = getPlayerByID(playerId);
	if (!player || player->isRemoved())
		return false;

	PrivateChatChannel* channel = g_chat.getPrivateChannel(player);
	if (!channel)
		return false;

	Player* excludePlayer = getPlayerByName(name);
	if (!excludePlayer)
		return false;

	channel->excludePlayer(player, excludePlayer);
	return true;
}

bool Game::playerRequestChannels(uint32_t playerId)
{
	Player* player = getPlayerByID(playerId);
	if (!player || player->isRemoved())
		return false;

	player->sendChannelsDialog(g_chat.getChannelList(player));
	player->setSentChat(true);
	return true;
}

bool Game::playerOpenChannel(uint32_t playerId, uint16_t channelId, bool notify)
{
	Player* player = getPlayerByID(playerId);
	if (!player || player->isRemoved())
		return false;

	bool deny{false};
	CreatureEventList openEvents = player->getCreatureEvents(CREATURE_EVENT_CHANNEL_REQUEST);
	for (auto& event : openEvents)
	{
		if (!event->executeChannelRequest(player, asString(channelId), false, !player->hasSentChat()) && !deny)
			deny = true;
	}

	player->setSentChat(false);
	if (deny)
		return false;

	ChatChannel* channel = g_chat.addUserToChannel(player, channelId);
	if (!channel || !(channel = g_chat.getChannel(player, channelId)) || !channel->hasUser(player))
	{
		return false;
	}

	if (channelId == CHANNEL_LOOT)
	{
		player->setGetLoot(true);
		if (notify)
			player->sendTextMessage(MSG_STATUS_DEFAULT, "You open Loot Channel.\nThe Loot Drop messages appear this channel.");
	}

	return true;
}

bool Game::playerCloseChannel(uint32_t playerId, uint16_t channelId)
{
	Player* player = getPlayerByID(playerId);
	if (!player || player->isRemoved())
		return false;

	g_chat.removeUserFromChannel(player, channelId);
	if (channelId == CHANNEL_LOOT)
	{
		player->setGetLoot(false);
		player->sendTextMessage(MSG_STATUS_DEFAULT, "You closed the Loot Channel.\nThe Loot Drop messages appear in Server Log.");
	}

	player->client->chat(channelId);
	return true;
}

bool Game::playerProcessRuleViolation(uint32_t playerId, const std::string& name)
{
	Player* player = getPlayerByID(playerId);
	if (!player || player->isRemoved())
		return false;

	if (!player->hasFlag(PlayerFlag_CanAnswerRuleViolations))
		return false;

	Player* reporter = getPlayerByName(name);
	if (!reporter)
		return false;

	auto it = ruleViolations.find(reporter->getID());
	if (it == ruleViolations.end())
		return false;

	RuleViolation& rvr = *it->second;
	if (!rvr.isOpen)
		return false;

	rvr.isOpen = false;
	rvr.gamemaster = player;
	if (ChatChannel* channel = g_chat.getChannelById(CHANNEL_RVR))
	{
		UsersMap tmpMap = channel->getUsers();
		for (auto& entry : tmpMap)
			entry.second->sendRemoveReport(reporter->getName());
	}

	return true;
}

bool Game::playerCloseRuleViolation(uint32_t playerId, const std::string& name)
{
	Player* player = getPlayerByID(playerId);
	if (!player || player->isRemoved())
		return false;

	Player* reporter = getPlayerByName(name);
	if (!reporter)
		return false;

	return closeRuleViolation(reporter);
}

bool Game::playerCancelRuleViolation(uint32_t playerId)
{
	Player* player = getPlayerByID(playerId);
	if (!player || player->isRemoved())
		return false;

	return cancelRuleViolation(player);
}

bool Game::playerOpenPrivateChannel(uint32_t playerId, std::string& receiver)
{
	Player* player = getPlayerByID(playerId);
	if (!player || player->isRemoved())
		return false;

	if (player->hasCondition(CONDITION_EXHAUST, EXHAUST_PLAYEROPENCHANNEL))
	{
		player->sendTextMessage(MSG_STATUS_SMALL, "Please wait a few seconds.");
		return false;
	}

	if (Condition* privCondition =
		Condition::createCondition(CONDITIONID_DEFAULT, CONDITION_EXHAUST, 500, 0, false, EXHAUST_PLAYEROPENCHANNEL))
	{
		player->addCondition(privCondition);
	}

	bool deny{false};
	CreatureEventList openEvents = player->getCreatureEvents(CREATURE_EVENT_CHANNEL_REQUEST);
	for (auto& event : openEvents)
	{
		if (!event->executeChannelRequest(player, receiver, true, !player->hasSentChat()) && !deny)
			deny = true;
	}

	player->setSentChat(false);
	if (deny)
		return false;

	if (IOLoginData::getInstance()->playerExists(receiver))
		player->sendOpenPrivateChannel(receiver);
	else
		player->sendCancel("A player with this name does not exist.");

	return true;
}

bool Game::playerCloseNpcChannel(uint32_t playerId)
{
	Player* player = getPlayerByID(playerId);
	if (!player || player->isRemoved())
		return false;

	SpectatorVec list;
	getSpectators(list, player->getPosition());

	for (auto spectator : list)
	{
		if (Npc* npc = spectator->getNpc())
			npc->onPlayerCloseChannel(player);
	}

	return true;
}

bool Game::playerReceivePing(uint32_t playerId)
{
	Player* player = getPlayerByID(playerId);
	if (!player || player->isRemoved())
		return false;

	player->receivePing();
	return true;
}

bool Game::playerAutoWalk(uint32_t playerId, const std::list<Direction>& listDir)
{
	Player* player = getPlayerByID(playerId);
	if (!player || player->isRemoved())
		return false;

	player->setIdleTime(0);
	if (player->getNoMove())
	{
		player->sendCancelWalk();
		return false;
	}

	if (player->hasCondition(CONDITION_GAMEMASTER, GAMEMASTER_TELEPORT))
	{
		Position pos = player->getPosition();
		for (auto dir : listDir)
			pos = getNextPosition(dir, pos);

		pos = getClosestFreeTile(player, pos, true, false);
		if (!pos.x || !pos.y)
		{
			player->sendCancelWalk();
			return false;
		}

		internalCreatureTurn(player, getDirectionTo(player->getPosition(), pos, false));
		internalTeleport(player, pos, true);
		return true;
	}

	player->setNextWalkTask(nullptr);
	std::list<Direction> tmp = listDir;
	return player->startAutoWalk(tmp);
}

bool Game::playerStopAutoWalk(uint32_t playerId)
{
	Player* player = getPlayerByID(playerId);
	if (!player || player->isRemoved())
		return false;

	player->stopWalk();
	return true;
}

bool Game::playerUseItemEx(uint32_t playerId, const Position& fromPos, int16_t fromStackpos, uint16_t fromSpriteId, const Position& toPos,
	int16_t toStackpos, uint16_t toSpriteId, bool isHotkey)
{
	Player* player = getPlayerByID(playerId);
	if (!player || player->isRemoved())
		return false;

	if (isHotkey && !g_config.getBool(ConfigManager::AIMBOT_HOTKEY_ENABLED))
		return false;

	Thing* thing = internalGetThing(player, fromPos, fromStackpos, fromSpriteId, STACKPOS_USEITEM);
	if (!thing)
	{
		player->sendCancelMessage(RET_NOTPOSSIBLE);
		return false;
	}

	Item* item = thing->getItem();
	if (!item || !item->isUsable())
	{
		player->sendCancelMessage(RET_CANNOTUSETHISOBJECT);
		return false;
	}

	Position walkToPos = fromPos;
	ReturnValue ret = g_actions->canUse(player, fromPos);
	if (ret == RET_NOERROR)
	{
		ret = g_actions->canUseEx(player, toPos, item);
		if (ret == RET_TOOFARAWAY)
			walkToPos = toPos;
	}

	if (ret != RET_NOERROR)
	{
		if (ret == RET_TOOFARAWAY)
		{
			Position itemPos = fromPos;
			int16_t itemStackpos = fromStackpos;
			if (fromPos.x != 0xFFFF && toPos.x != 0xFFFF && Position::areInRange<1, 1, 0>(fromPos, player->getPosition()) &&
				!Position::areInRange<1, 1, 0>(fromPos, toPos))
			{
				Item* moveItem = nullptr;
				ReturnValue retTmp =
					internalMoveItem(player, item->getParent(), player, INDEX_WHEREEVER, item, item->getItemCount(), &moveItem);

				if (retTmp != RET_NOERROR)
				{
					player->sendCancelMessage(retTmp);
					return false;
				}

				internalGetPosition(moveItem, itemPos, itemStackpos);
			}

			if (player->getNoMove())
			{
				player->sendCancelMessage(RET_NOTPOSSIBLE);
				return false;
			}

			std::list<Direction> listDir;
			if (getPathToEx(player, walkToPos, listDir, 0, 1, true, true, 10))
			{
				auto autoWalk = [this, playerId, listDir]()
				{
					playerAutoWalk(playerId, listDir);
				};
				g_dispatcher.addTask(createTask(std::move(autoWalk)));

				auto useItem = [this, playerId, itemPos, itemStackpos, toPos, toStackpos, fromSpriteId, toSpriteId, isHotkey]()
				{
					playerUseItemEx(playerId, itemPos, itemStackpos, fromSpriteId, toPos, toStackpos, toSpriteId, isHotkey);
				};
				SchedulerTask* task = createSchedulerTask(std::max<int64_t>(SCHEDULER_MINTICKS, player->getStepDuration()), std::move(useItem));

				player->setNextWalkActionTask(task);
				return true;
			}

			ret = RET_THEREISNOWAY;
		}

		player->sendCancelMessage(ret);
		return false;
	}

	if (!player->canDoAction())
	{
		auto useItem = [this, playerId, fromPos, fromStackpos, fromSpriteId, toPos, toStackpos, toSpriteId, isHotkey]()
		{
			playerUseItemEx(playerId, fromPos, fromStackpos, fromSpriteId, toPos, toStackpos, toSpriteId, isHotkey);
		};
		SchedulerTask* task = createSchedulerTask(player->getNextActionTime(), std::move(useItem));

		player->setNextActionTask(task);
		return false;
	}

	player->setIdleTime(0);
	player->setNextActionTask(nullptr);
	if (isHotkey)
		showHotkeyUseMessage(player, item);

	return g_actions->useItemEx(player, fromPos, toPos, toStackpos, item, isHotkey);
}

bool Game::playerUseItem(uint32_t playerId, const Position& pos, int16_t stackpos, uint8_t index, uint16_t spriteId, bool isHotkey)
{
	Player* player = getPlayerByID(playerId);
	if (!player || player->isRemoved())
		return false;

	if (isHotkey && !g_config.getBool(ConfigManager::AIMBOT_HOTKEY_ENABLED))
		return false;

	Thing* thing = internalGetThing(player, pos, stackpos, spriteId, STACKPOS_USEITEM);
	if (!thing)
	{
		player->sendCancelMessage(RET_NOTPOSSIBLE);
		return false;
	}

	Item* item = thing->getItem();
	if (!item || item->isUsable())
	{
		player->sendCancelMessage(RET_CANNOTUSETHISOBJECT);
		return false;
	}

	ReturnValue ret = g_actions->canUse(player, pos);

	if (ret != RET_NOERROR)
	{
		if (ret == RET_TOOFARAWAY)
		{
			if (player->getNoMove())
			{
				player->sendCancelMessage(RET_NOTPOSSIBLE);
				return false;
			}

			std::list<Direction> listDir;
			if (getPathToEx(player, pos, listDir, 0, 1, true, true))
			{
				auto autoWalk = [this, playerId, listDir]()
				{
					playerAutoWalk(playerId, listDir);
				};
				g_dispatcher.addTask(createTask(std::move(autoWalk)));

				auto useItem = [this, playerId, pos, stackpos, index, spriteId, isHotkey]()
				{
					playerUseItem(playerId, pos, stackpos, index, spriteId, isHotkey);
				};
				SchedulerTask* task = createSchedulerTask(std::max<int64_t>(SCHEDULER_MINTICKS, player->getStepDuration()), std::move(useItem));

				player->setNextWalkActionTask(task);
				return true;
			}

			ret = RET_THEREISNOWAY;
		}

		player->sendCancelMessage(ret);
		return false;
	}

	if (!player->canDoAction())
	{
		auto useItem = [this, playerId, pos, stackpos, index, spriteId, isHotkey]()
		{
			playerUseItem(playerId, pos, stackpos, index, spriteId, isHotkey);
		};
		SchedulerTask* task = createSchedulerTask(player->getNextActionTime(), std::move(useItem));

		player->setNextActionTask(task);
		return false;
	}

	player->setIdleTime(0);
	player->setNextActionTask(nullptr);
	if (isHotkey)
		showHotkeyUseMessage(player, item);

	return g_actions->useItem(player, pos, index, item);
}

bool Game::playerUseBattleWindow(uint32_t playerId, const Position& pos, int16_t stackpos, uint32_t creatureId, uint16_t spriteId,
	bool isHotkey)
{
	Player* player = getPlayerByID(playerId);
	if (!player || player->isRemoved())
		return false;

	Creature* creature = getCreatureByID(creatureId);
	if (!creature)
		return false;

	if (!Position::areInRange<7, 5, 0>(creature->getPosition(), player->getPosition()))
		return false;

	if (!g_config.getBool(ConfigManager::AIMBOT_HOTKEY_ENABLED) && (creature->getPlayer() || isHotkey))
	{
		player->sendCancelMessage(RET_DIRECTPLAYERSHOOT);
		return false;
	}

	Thing* thing = internalGetThing(player, pos, stackpos, spriteId, STACKPOS_USEITEM);
	if (!thing)
	{
		player->sendCancelMessage(RET_NOTPOSSIBLE);
		return false;
	}

	Item* item = thing->getItem();
	if (!item || item->getClientID() != spriteId || !item->isPickupable() ||
		(item->isLoadedFromMap() && (item->getUniqueId() || (item->getActionId() && item->getContainer()))))
	{
		player->sendCancelMessage(RET_NOTPOSSIBLE);
		return false;
	}

	ReturnValue ret = g_actions->canUse(player, pos);
	if (ret != RET_NOERROR)
	{
		if (ret == RET_TOOFARAWAY)
		{
			if (player->getNoMove())
			{
				player->sendCancelMessage(RET_NOTPOSSIBLE);
				return false;
			}

			std::list<Direction> listDir;
			if (getPathToEx(player, item->getPosition(), listDir, 0, 1, true, true))
			{
				auto autoWalk = [this, playerId, listDir]()
				{
					playerAutoWalk(playerId, listDir);
				};
				g_dispatcher.addTask(createTask(std::move(autoWalk)));
				auto useBattleWindow = [this, playerId, pos, stackpos, creatureId, spriteId, isHotkey]()
				{
					playerUseBattleWindow(playerId, pos, stackpos, creatureId, spriteId, isHotkey);
				};
				SchedulerTask* task = createSchedulerTask(std::max<int64_t>(SCHEDULER_MINTICKS, player->getStepDuration()), std::move(useBattleWindow));

				player->setNextWalkActionTask(task);
				return true;
			}

			ret = RET_THEREISNOWAY;
		}

		player->sendCancelMessage(ret);
		return false;
	}

	if (!player->canDoAction())
	{
		auto useBattleWindow = [this, playerId, pos, stackpos, creatureId, spriteId, isHotkey]()
		{
			playerUseBattleWindow(playerId, pos, stackpos, creatureId, spriteId, isHotkey);
		};
		SchedulerTask* task = createSchedulerTask(player->getNextActionTime(), std::move(useBattleWindow));

		player->setNextActionTask(task);
		return false;
	}

	player->setIdleTime(0);
	player->setNextActionTask(nullptr);
	if (isHotkey)
		showHotkeyUseMessage(player, item);

	return g_actions->useItemEx(
		player, pos, creature->getPosition(), creature->getParent()->__getIndexOfThing(creature), item, isHotkey, creatureId);
}

bool Game::playerCloseContainer(uint32_t playerId, uint8_t cid)
{
	Player* player = getPlayerByID(playerId);
	if (!player || player->isRemoved())
		return false;

	player->closeContainer(cid);
	player->sendCloseContainer(cid);
	return true;
}

bool Game::playerMoveUpContainer(uint32_t playerId, uint8_t cid)
{
	Player* player = getPlayerByID(playerId);
	if (!player || player->isRemoved())
		return false;

	Container* container = player->getContainer(cid);
	if (!container)
		return false;

	Container* parentContainer = dynamic_cast<Container*>(container->getParent());
	if (!parentContainer)
		return false;

	player->addContainer(cid, parentContainer);
	player->sendContainer(cid, parentContainer, (dynamic_cast<const Container*>(parentContainer->getParent()) != nullptr));
	return true;
}

bool Game::playerUpdateTile(uint32_t playerId, const Position& pos)
{
	Player* player = getPlayerByID(playerId);
	if (!player || player->isRemoved())
		return false;

	if (!player->canSee(pos))
		return false;

	if (Tile* tile = getTile(pos))
		player->sendUpdateTile(tile, pos);

	return true;
}

bool Game::playerUpdateContainer(uint32_t playerId, uint8_t cid)
{
	Player* player = getPlayerByID(playerId);
	if (!player || player->isRemoved())
		return false;

	Container* container = player->getContainer(cid);
	if (!container)
		return false;

	player->sendContainer(cid, container, (dynamic_cast<const Container*>(container->getParent()) != nullptr));
	return true;
}

bool Game::playerRotateItem(uint32_t playerId, const Position& pos, int16_t stackpos, uint16_t spriteId)
{
	Player* player = getPlayerByID(playerId);
	if (!player || player->isRemoved())
		return false;

	Thing* thing = internalGetThing(player, pos, stackpos);
	if (!thing)
		return false;

	Item* item = thing->getItem();
	if (!item || item->getClientID() != spriteId || !item->isRotatable() ||
		(item->isLoadedFromMap() && (item->getUniqueId() || (item->getActionId() && item->getContainer()))))
	{
		player->sendCancelMessage(RET_NOTPOSSIBLE);
		return false;
	}

	if (pos.x != 0xFFFF && !Position::areInRange<1, 1, 0>(pos, player->getPosition()))
	{
		if (player->getNoMove())
		{
			player->sendCancelMessage(RET_NOTPOSSIBLE);
			return false;
		}

		std::list<Direction> listDir;
		if (getPathToEx(player, pos, listDir, 0, 1, true, true))
		{
			auto autoWalk = [this, playerId, listDir]()
			{
				playerAutoWalk(playerId, listDir);
			};
			g_dispatcher.addTask(createTask(std::move(autoWalk)));

			auto rotateItem = [this, playerId, pos, stackpos, spriteId]()
			{
				playerRotateItem(playerId, pos, stackpos, spriteId);
			};
			SchedulerTask* task = createSchedulerTask(std::max<int64_t>(SCHEDULER_MINTICKS, player->getStepDuration()), std::move(rotateItem));

			player->setNextWalkActionTask(task);
			return true;
		}

		player->sendCancelMessage(RET_THEREISNOWAY);
		return false;
	}

	uint16_t newId = Item::items[item->getID()].rotateTo;
	if (newId)
		transformItem(item, newId);

	return true;
}

bool Game::playerWriteItem(uint32_t playerId, uint32_t windowTextId, const std::string& text)
{
	Player* player = getPlayerByID(playerId);
	if (!player || player->isRemoved())
		return false;

	uint16_t maxTextLength{0};
	uint32_t internalWindowTextId{0};

	Item* writeItem = player->getWriteItem(internalWindowTextId, maxTextLength);
	if (text.length() > maxTextLength || windowTextId != internalWindowTextId)
		return false;

	if (!writeItem || writeItem->isRemoved())
	{
		player->sendCancelMessage(RET_NOTPOSSIBLE);
		return false;
	}

	Cylinder* topParent = writeItem->getTopParent();
	Player* owner = dynamic_cast<Player*>(topParent);
	if (owner && owner != player)
	{
		player->sendCancelMessage(RET_NOTPOSSIBLE);
		return false;
	}

	if (!Position::areInRange<1, 1, 0>(writeItem->getPosition(), player->getPosition()))
	{
		player->sendCancelMessage(RET_NOTPOSSIBLE);
		return false;
	}

	const bool ordinaryItem = writeItem->getParent() != &player->transferContainer;
	std::unique_ptr<Player, void (*)(Player*)> playerGuard(nullptr, [](Player* heldPlayer) { heldPlayer->unRef(); });
	std::unique_ptr<Item, void (*)(Item*)> itemGuard(nullptr, [](Item* heldItem) { heldItem->unRef(); });
	std::string previousText;
	uint16_t previousId{0};
	if (ordinaryItem)
	{
		player->addRef();
		playerGuard.reset(player);
		writeItem->addRef();
		itemGuard.reset(writeItem);
		previousText = writeItem->getText();
		previousId = writeItem->getID();
		player->setWriteItem(nullptr);
	}

	bool deny{false};
	CreatureEventList textEditEvents = player->getCreatureEvents(CREATURE_EVENT_TEXTEDIT);
	for (auto& event : textEditEvents)
	{
		if (!event->executeTextEdit(player, writeItem, text))
			deny = true;
		if (ordinaryItem && (player->isRemoved() || writeItem->isRemoved()))
			return false;
	}

	if (!ordinaryItem)
		player->setWriteItem(nullptr);
	if (!ordinaryItem && writeItem->getParent() == &player->transferContainer)
	{
		player->transferContainer.setParent(nullptr);
		player->transferContainer.__removeThing(writeItem, writeItem->getItemCount());

		freeThing(writeItem);
		return true;
	}

	if (deny)
		return false;

	if (ordinaryItem)
	{
		owner = dynamic_cast<Player*>(writeItem->getTopParent());
		if ((owner && owner != player) ||
			!Position::areInRange<1, 1, 0>(writeItem->getPosition(), player->getPosition()) ||
			writeItem->getID() != previousId || writeItem->getText() != previousText)
		{
			player->sendCancelMessage(RET_NOTPOSSIBLE);
			return false;
		}
	}

	if (!text.empty())
	{
		if (writeItem->getText() != text)
		{
			writeItem->setText(text);
			writeItem->setWriter(player->getName());
			writeItem->setDate(std::time(nullptr));
		}
	}
	else
	{
		writeItem->resetText();
		writeItem->resetWriter();
		writeItem->resetDate();
	}

	uint16_t newId = Item::items[writeItem->getID()].writeOnceItemId;
	if (newId)
		transformItem(writeItem, newId);

	return true;
}

bool Game::playerUpdateHouseWindow(const uint32_t& playerId, const uint8_t&, const uint32_t& windowTextId, const std::string& text)
{
	Player* player = getPlayerByID(playerId);
	if (!player || player->isRemoved())
		return false;

	uint32_t internalWindowTextId{0};
	uint32_t internalListId{0};

	House* house = player->getEditHouse(internalWindowTextId, internalListId);
	if (!house || internalWindowTextId != windowTextId)
		return true;
	if (text.size() > NetworkMessage::MAX_STRING_LENGTH)
	{
		std::clog << "[Error - Game::playerUpdateHouseWindow] Access list exceeds the protocol string limit." << std::endl;
		player->sendCancelMessage(RET_NOTPOSSIBLE);
		return false;
	}

	player->addRef();
	std::unique_ptr<Player, void (*)(Player*)> playerGuard(player, [](Player* heldPlayer) { heldPlayer->unRef(); });
	player->setEditHouse(nullptr);
	std::string previousList;
	if (!house->canEditAccessList(internalListId, player) || !house->getAccessList(internalListId, previousList))
	{
		player->sendCancelMessage(RET_NOTPOSSIBLE);
		return false;
	}

	bool deny{false};
	for (auto& event : player->getCreatureEvents(CREATURE_EVENT_HOUSEEDIT))
	{
		if (!event->executeHouseEdit(player, house->getId(), internalListId, text))
			deny = true;
		if (player->isRemoved())
			return false;
	}

	if (deny)
		return false;
	std::string currentList;
	if (!house->canEditAccessList(internalListId, player) || !house->getAccessList(internalListId, currentList) || currentList != previousList)
	{
		player->sendCancelMessage(RET_NOTPOSSIBLE);
		return false;
	}

	if (!house->setAccessList(internalListId, text))
	{
		std::clog << "[Error - Game::playerUpdateHouseWindow] Access list no longer exists for house " << house->getId() << "." << std::endl;
		player->sendCancelMessage(RET_NOTPOSSIBLE);
		return false;
	}
	if (!house->updateAccessListInDB(internalListId))
	{
		if (!player->isRemoved())
			player->sendTextMessage(MSG_STATUS_WARNING, "The access list changed, but saving it could not be confirmed. Contact an administrator.");
		return false;
	}
	return true;
}

bool Game::playerRequestTrade(uint32_t playerId, const Position& pos, int16_t stackpos, uint32_t tradePlayerId, uint16_t spriteId)
{
	Player* player = getPlayerByID(playerId);
	if (!player || player->isRemoved())
		return false;

	if (player->hasCondition(CONDITION_EXHAUST, EXHAUST_PLAYERTRADE))
	{
		player->sendTextMessage(MSG_STATUS_SMALL, "You have to wait a bit before you can trade again.");
		return false;
	}

	if (Condition* conditiontrade = Condition::createCondition(CONDITIONID_DEFAULT, CONDITION_EXHAUST, 500, 0, false, EXHAUST_PLAYERTRADE))
	{
		player->addCondition(conditiontrade);
	}

	Player* tradePartner = getPlayerByID(tradePlayerId);
	if (!tradePartner || tradePartner == player)
	{
		player->sendCancelMessage(RET_NOTPOSSIBLE);
		return false;
	}

	if (!Position::areInRange<2, 2, 0>(tradePartner->getPosition(), player->getPosition()))
	{
		player->sendCancelMessage(RET_DESTINATIONOUTOFREACH);
		return false;
	}

	if (!canThrowObjectTo(tradePartner->getPosition(), player->getPosition()) && !player->hasCustomFlag(PlayerCustomFlag_CanThrowAnywhere))
	{
		player->sendCancelMessage(RET_CANNOTTHROW);
		return false;
	}

	Item* tradeItem = dynamic_cast<Item*>(internalGetThing(player, pos, stackpos, spriteId, STACKPOS_USE));
	if (!tradeItem || tradeItem->getClientID() != spriteId || !tradeItem->isPickupable() ||
		(tradeItem->isLoadedFromMap() && (tradeItem->getUniqueId() || (tradeItem->getActionId() && tradeItem->getContainer()))))
	{
		player->sendCancelMessage(RET_NOTPOSSIBLE);
		return false;
	}

	if (player->getPosition().z > tradeItem->getPosition().z)
	{
		player->sendCancelMessage(RET_FIRSTGOUPSTAIRS);
		return false;
	}

	if (player->getPosition().z < tradeItem->getPosition().z)
	{
		player->sendCancelMessage(RET_FIRSTGODOWNSTAIRS);
		return false;
	}

	if (HouseTile* houseTile = dynamic_cast<HouseTile*>(tradeItem->getParent()))
	{
		if (houseTile->getHouse() && !houseTile->getHouse()->isInvited(player))
		{
			player->sendCancelMessage(RET_PLAYERISNOTINVITED);
			return false;
		}
	}

	if (const Tile* tile = dynamic_cast<const Tile*>(tradeItem->getTopParent()))
	{
		if (const HouseTile* houseTile = tile->getHouseTile())
		{
			const ReturnValue access = houseTile->queryItemAccess(player);
			if (access != RET_NOERROR)
			{
				player->sendCancelMessage(access);
				return false;
			}
		}
	}

	if (!Position::areInRange<1, 1, 0>(tradeItem->getPosition(), player->getPosition()))
	{
		if (player->getNoMove())
		{
			player->sendCancelMessage(RET_NOTPOSSIBLE);
			return false;
		}

		std::list<Direction> listDir;
		if (getPathToEx(player, pos, listDir, 0, 1, true, true))
		{
			auto autoWalk = [this, playerId, listDir]()
			{
				playerAutoWalk(playerId, listDir);
			};
			g_dispatcher.addTask(createTask(std::move(autoWalk)));

			auto requestTrade = [this, playerId, pos, stackpos, tradePlayerId, spriteId]()
			{
				playerRequestTrade(playerId, pos, stackpos, tradePlayerId, spriteId);
			};
			SchedulerTask* task = createSchedulerTask(std::max<int64_t>(SCHEDULER_MINTICKS, player->getStepDuration()), std::move(requestTrade));

			player->setNextWalkActionTask(task);
			return true;
		}

		player->sendCancelMessage(RET_THEREISNOWAY);
		return false;
	}

	const Container* container{nullptr};
	for (auto it = tradeItems.begin(); it != tradeItems.end(); ++it)
	{
		if (tradeItem == it->first || ((container = dynamic_cast<const Container*>(tradeItem)) && container->isHoldingItem(it->first)) ||
			((container = dynamic_cast<const Container*>(it->first)) && container->isHoldingItem(tradeItem)))
		{
			player->sendCancelMessage(RET_YOUAREALREADYTRADING);
			return false;
		}
	}

	if (Container* tradeContainer = tradeItem->getContainer())
	{
		if (tradeContainer->getItemHoldingCount() + 1 > static_cast<uint32_t>(g_config.getNumber(ConfigManager::TRADE_LIMIT)))
		{
			player->sendCancelMessage(RET_YOUCANONLYTRADEUPTOX);
			return false;
		}
	}

	bool deny{false};
	CreatureEventList tradeEvents = player->getCreatureEvents(CREATURE_EVENT_TRADE_REQUEST);
	for (auto& event : tradeEvents)
	{
		if (!event->executeTradeRequest(player, tradePartner, tradeItem))
			deny = true;
	}

	if (deny)
		return false;

	return internalStartTrade(player, tradePartner, tradeItem);
}

bool Game::internalStartTrade(Player* player, Player* tradePartner, Item* tradeItem)
{
	if (player->tradeState != TRADE_NONE && !(player->tradeState == TRADE_ACKNOWLEDGE && player->tradePartner == tradePartner))
	{
		player->sendCancelMessage(RET_YOUAREALREADYTRADING);
		return false;
	}
	else if (tradePartner->tradeState != TRADE_NONE && tradePartner->tradePartner != player)
	{
		player->sendCancelMessage(RET_THISPLAYERISALREADYTRADING);
		return false;
	}

	player->tradePartner = tradePartner;
	player->tradeItem = tradeItem;
	player->tradeState = TRADE_INITIATED;

	tradeItem->addRef();
	tradeItems[tradeItem] = player->getID();

	player->sendTradeItemRequest(player, tradeItem, true);
	if (tradePartner->tradeState == TRADE_NONE)
	{
		char buffer[90];
		std::snprintf(buffer, sizeof(buffer), "%s wants to trade with you", player->getName().c_str());
		tradePartner->sendTextMessage(MSG_EVENT_ADVANCE, buffer);

		tradePartner->tradeState = TRADE_ACKNOWLEDGE;
		tradePartner->tradePartner = player;
	}
	else
	{
		Item* counterItem = tradePartner->tradeItem;
		player->sendTradeItemRequest(tradePartner, counterItem, false);
		tradePartner->sendTradeItemRequest(player, tradeItem, false);
	}

	return true;
}

void Game::playerAcceptTrade(uint32_t playerId)
{
	Player* player = getPlayerByID(playerId);
	if (!player)
		return;

	if (!(player->getTradeState() == TRADE_ACKNOWLEDGE || player->getTradeState() == TRADE_INITIATED))
		return;

	Player* tradePartner = player->tradePartner;
	if (!tradePartner)
		return;

	if (!canThrowObjectTo(tradePartner->getPosition(), player->getPosition()))
	{
		player->sendCancelMessage(RET_CREATUREISNOTREACHABLE);
		return;
	}

	player->setTradeState(TRADE_ACCEPT);

	if (tradePartner->getTradeState() == TRADE_ACCEPT)
	{
		Item* tradeItem1 = player->tradeItem;
		Item* tradeItem2 = tradePartner->tradeItem;

		bool deny{false};
		CreatureEventList tradeEvents = player->getCreatureEvents(CREATURE_EVENT_TRADE_ACCEPT);
		for (auto& event : tradeEvents)
		{
			if (!event->executeTradeAccept(player, tradePartner, tradeItem1, tradeItem2))
				deny = true;
		}

		if (deny)
			return;

		player->setTradeState(TRADE_TRANSFER);
		tradePartner->setTradeState(TRADE_TRANSFER);

		auto it = tradeItems.find(tradeItem1);
		if (it != tradeItems.end())
		{
			freeThing(it->first);
			tradeItems.erase(it);
		}

		it = tradeItems.find(tradeItem2);
		if (it != tradeItems.end())
		{
			freeThing(it->first);
			tradeItems.erase(it);
		}

		bool isSuccess{false};

		ReturnValue ret1 = internalAddItem(player, tradePartner, tradeItem1, INDEX_WHEREEVER, FLAG_IGNOREAUTOSTACK, true);
		ReturnValue ret2 = internalAddItem(tradePartner, player, tradeItem2, INDEX_WHEREEVER, FLAG_IGNOREAUTOSTACK, true);
		if (ret1 == RET_NOERROR && ret2 == RET_NOERROR)
		{
			ret1 = internalRemoveItem(player, tradeItem1, tradeItem1->getItemCount(), true);
			ret2 = internalRemoveItem(tradePartner, tradeItem2, tradeItem2->getItemCount(), true);
			if (ret1 == RET_NOERROR && ret2 == RET_NOERROR)
			{
				Cylinder* cylinder1 = tradeItem1->getParent();
				Cylinder* cylinder2 = tradeItem2->getParent();

				uint32_t count1 = tradeItem1->getItemCount();
				uint32_t count2 = tradeItem2->getItemCount();

				ret1 =
					internalMoveItem(nullptr, cylinder1, tradePartner, INDEX_WHEREEVER, tradeItem1, count1, nullptr, FLAG_IGNOREAUTOSTACK);
				if (ret1 == RET_NOERROR)
				{
					internalMoveItem(nullptr, cylinder2, player, INDEX_WHEREEVER, tradeItem2, count2, nullptr, FLAG_IGNOREAUTOSTACK);

					tradeItem1->onTradeEvent(ON_TRADE_TRANSFER, tradePartner, player);
					tradeItem2->onTradeEvent(ON_TRADE_TRANSFER, player, tradePartner);

					isSuccess = true;
				}
			}
		}

		if (!isSuccess)
		{
			std::string errorDescription;

			if (tradePartner->tradeItem)
			{
				errorDescription = getTradeErrorDescription(ret1, tradeItem1);
				tradePartner->sendTextMessage(MSG_EVENT_ADVANCE, errorDescription);
				tradeItem2->onTradeEvent(ON_TRADE_CANCEL, tradePartner, player);
			}

			if (player->tradeItem)
			{
				errorDescription = getTradeErrorDescription(ret2, tradeItem2);
				player->sendTextMessage(MSG_EVENT_ADVANCE, errorDescription);
				tradeItem1->onTradeEvent(ON_TRADE_CANCEL, player, tradePartner);
			}
		}

		player->setTradeState(TRADE_NONE);
		player->tradeItem = nullptr;
		player->tradePartner = nullptr;
		player->sendTradeClose();

		tradePartner->setTradeState(TRADE_NONE);
		tradePartner->tradeItem = nullptr;
		tradePartner->tradePartner = nullptr;
		tradePartner->sendTradeClose();
	}
}

std::string Game::getTradeErrorDescription(ReturnValue ret, Item* item)
{
	if (!item)
		return std::string();

	std::ostringstream ss;
	if (ret == RET_NOTENOUGHCAPACITY)
	{
		ss << "You do not have enough capacity to carry";
		if (item->isStackable() && item->getItemCount() > 1)
			ss << " these objects.";
		else
			ss << " this object.";

		ss << std::endl << " " << item->getWeightDescription();
	}
	else if (ret == RET_NOTENOUGHROOM || ret == RET_CONTAINERNOTENOUGHROOM)
	{
		ss << "You do not have enough room to carry";
		if (item->isStackable() && item->getItemCount() > 1)
			ss << " these objects.";
		else
			ss << " this object.";
	}
	else
	{
		ss << "Trade could not be completed.";
	}

	return ss.str();
}

bool Game::playerLookInTrade(uint32_t playerId, bool lookAtCounterOffer, int32_t index)
{
	Player* player = getPlayerByID(playerId);
	if (!player || player->isRemoved())
		return false;

	Player* tradePartner = player->tradePartner;
	if (!tradePartner)
		return false;

	if (player->hasCondition(CONDITION_EXHAUST, EXHAUST_PLAYERLOOKTRADE))
	{
		player->sendTextMessage(MSG_STATUS_SMALL, "You have to wait a bit before looking in the trade window again.");
		return false;
	}

	if (Condition* conditionlook =
		Condition::createCondition(CONDITIONID_DEFAULT, CONDITION_EXHAUST, 100, 0, false, EXHAUST_PLAYERLOOKTRADE))
	{
		player->addCondition(conditionlook);
	}

	Item* tradeItem{nullptr};
	tradeItem = lookAtCounterOffer ? tradePartner->getTradeItem() : player->getTradeItem();

	if (!tradeItem)
		return false;

	std::ostringstream ss;
	ss << "You see ";

	int32_t lookDistance = std::max(
		std::abs(player->getPosition().x - tradeItem->getPosition().x), std::abs(player->getPosition().y - tradeItem->getPosition().y));
	if (!index)
	{
		ss << tradeItem->getDescription(lookDistance);
		if (player->hasCustomFlag(PlayerCustomFlag_CanSeeItemDetails))
		{
			ss << std::endl << "ItemID: [" << tradeItem->getID() << "]";

			if (tradeItem->getActionId() > 0)
				ss << ", ActionID: [" << tradeItem->getActionId() << "]";

			if (tradeItem->getUniqueId() > 0)
				ss << ", UniqueID: [" << tradeItem->getUniqueId() << "]";

			ss << ".";

			const ItemType& it = Item::items[tradeItem->getID()];
			if (it.transformEquipTo)
				ss << std::endl << "TransformTo: [" << it.transformEquipTo << "] (onEquip).";
			else if (it.transformDeEquipTo)
				ss << std::endl << "TransformTo: [" << it.transformDeEquipTo << "] (onDeEquip).";
			else if (it.decayTo != -1)
				ss << std::endl << "DecayTo: [" << it.decayTo << "].";
		}

		player->sendTextMessage(MSG_INFO_DESCR, ss.str());
		return false;
	}

	Container* tradeContainer = tradeItem->getContainer();
	if (!tradeContainer || index > static_cast<int32_t>(tradeContainer->getItemHoldingCount()))
		return false;

	std::list<const Container*> listContainer;
	listContainer.push_back(tradeContainer);

	while (!listContainer.empty())
	{
		const Container* container = listContainer.front();
		listContainer.pop_front();
		for (auto it = container->getItems(); it != container->getEnd(); ++it)
		{
			if (Container* tmpContainer = (*it)->getContainer())
				listContainer.push_back(tmpContainer);

			--index;
			if (index)
				continue;

			ss << (*it)->getDescription(lookDistance);
			if (player->hasCustomFlag(PlayerCustomFlag_CanSeeItemDetails))
			{
				ss << std::endl << "ItemID: [" << (*it)->getID() << "]";

				if ((*it)->getActionId() > 0)
					ss << ", ActionID: [" << (*it)->getActionId() << "]";

				if ((*it)->getUniqueId() > 0)
					ss << ", UniqueID: [" << (*it)->getUniqueId() << "]";

				ss << ".";

				const ItemType& iit = Item::items[(*it)->getID()];
				if (iit.transformEquipTo)
					ss << std::endl << "TransformTo: [" << iit.transformEquipTo << "] (onEquip).";
				else if (iit.transformDeEquipTo)
					ss << std::endl << "TransformTo: [" << iit.transformDeEquipTo << "] (onDeEquip).";
				else if (iit.decayTo != -1)
					ss << std::endl << "DecayTo: [" << iit.decayTo << "].";
			}

			player->sendTextMessage(MSG_INFO_DESCR, ss.str());
			return true;
		}
	}

	return false;
}

bool Game::playerCloseTrade(uint32_t playerId)
{
	Player* player = getPlayerByID(playerId);
	if (!player || player->isRemoved())
		return false;

	return internalCloseTrade(player);
}

bool Game::internalCloseTrade(Player* player)
{
	Player* tradePartner = player->tradePartner;
	if ((tradePartner && tradePartner->getTradeState() == TRADE_TRANSFER) || player->getTradeState() == TRADE_TRANSFER)
	{
		std::clog << "[Warning - Game::internalCloseTrade] TradeState == TRADE_TRANSFER, " << player->getName() << " "
			<< player->getTradeState() << ", " << tradePartner->getName() << " " << tradePartner->getTradeState() << std::endl;
		return true;
	}

	if (player->getTradeItem())
	{
		auto it = tradeItems.find(player->getTradeItem());
		if (it != tradeItems.end())
		{
			freeThing(it->first);
			tradeItems.erase(it);
		}

		player->tradeItem->onTradeEvent(ON_TRADE_CANCEL, player, tradePartner);
		player->tradeItem = nullptr;
	}

	player->setTradeState(TRADE_NONE);
	player->tradePartner = nullptr;

	player->sendTextMessage(MSG_STATUS_SMALL, "Trade cancelled.");
	player->sendTradeClose();

	if (tradePartner)
	{
		if (tradePartner->getTradeItem())
		{
			auto it = tradeItems.find(tradePartner->getTradeItem());
			if (it != tradeItems.end())
			{
				freeThing(it->first);
				tradeItems.erase(it);
			}

			tradePartner->tradeItem->onTradeEvent(ON_TRADE_CANCEL, tradePartner, player);
			tradePartner->tradeItem = nullptr;
		}

		tradePartner->setTradeState(TRADE_NONE);
		tradePartner->tradePartner = nullptr;

		tradePartner->sendTextMessage(MSG_STATUS_SMALL, "Trade cancelled.");
		tradePartner->sendTradeClose();
	}

	return true;
}

bool Game::playerPurchaseItem(uint32_t playerId, uint16_t spriteId, uint8_t count, uint8_t amount, bool ignoreCap, bool inBackpacks)
{
	Player* player = getPlayerByID(playerId);
	if (!player || player->isRemoved())
	{
		return false;
	}

	if (player->hasCondition(CONDITION_EXHAUST, EXHAUST_PLAYERPURCHASEITEM))
	{
		player->sendTextMessage(MSG_STATUS_SMALL, "You have to wait a bit before buying again.");
		return false;
	}

	int32_t onBuy, onSell;
	Npc* merchant = player->getShopOwner(onBuy, onSell);
	if (!merchant)
	{
		return false;
	}

	if (Condition* conditionlook =
		Condition::createCondition(CONDITIONID_DEFAULT, CONDITION_EXHAUST, 200, 0, false, EXHAUST_PLAYERPURCHASEITEM))
	{
		player->addCondition(conditionlook);
	}

	const ItemType& it = Item::items.getItemIdByClientId(spriteId);
	if (!it.id)
	{
		return false;
	}

	uint8_t subType = (it.isSplash() || it.isFluidContainer()) ? clientFluidToServer(count) : count;

	if (!player->canShopItem(it.id, subType, SHOPEVENT_BUY))
	{
		return false;
	}

	merchant->onPlayerTrade(player, SHOPEVENT_BUY, onBuy, it.id, subType, amount, ignoreCap, inBackpacks);
	return true;
}

bool Game::playerSellItem(uint32_t playerId, uint16_t spriteId, uint8_t count, uint8_t amount, bool ignoreEquipped)
{
	Player* player = getPlayerByID(playerId);
	if (!player || player->isRemoved())
		return false;

	if (player->hasCondition(CONDITION_EXHAUST, EXHAUST_PLAYERSELLITEM))
	{
		player->sendTextMessage(MSG_STATUS_SMALL, "You have to wait a bit before selling again.");
		return false;
	}

	int32_t onBuy, onSell;
	Npc* merchant = player->getShopOwner(onBuy, onSell);
	if (!merchant)
		return false;

	if (Condition* conditionlook =
		Condition::createCondition(CONDITIONID_DEFAULT, CONDITION_EXHAUST, 200, 0, false, EXHAUST_PLAYERSELLITEM))
	{
		player->addCondition(conditionlook);
	}

	const ItemType& it = Item::items.getItemIdByClientId(spriteId);
	if (!it.id)
		return false;

	uint8_t subType = (it.isSplash() || it.isFluidContainer()) ? clientFluidToServer(count) : count;

	if (!player->canShopItem(it.id, subType, SHOPEVENT_SELL))
		return false;

	merchant->onPlayerTrade(player, SHOPEVENT_SELL, onSell, it.id, subType, amount, ignoreEquipped);
	return true;
}

bool Game::playerCloseShop(uint32_t playerId)
{
	Player* player = getPlayerByID(playerId);
	if (!player || player->isRemoved())
		return false;

	player->closeShopWindow();
	return true;
}

bool Game::playerLookInShop(uint32_t playerId, uint16_t spriteId, uint8_t count)
{
	Player* player = getPlayerByID(playerId);
	if (!player || player->isRemoved())
		return false;

	if (player->hasCondition(CONDITION_EXHAUST, EXHAUST_PLAYERLOOKSHOP))
	{
		player->sendTextMessage(MSG_STATUS_SMALL, "You have to wait a bit before doing this again.");
		return false;
	}

	if (Condition* conditionlook =
		Condition::createCondition(CONDITIONID_DEFAULT, CONDITION_EXHAUST, 300, 0, false, EXHAUST_PLAYERLOOKSHOP))
	{
		player->addCondition(conditionlook);
	}

	const ItemType& it = Item::items.getItemIdByClientId(spriteId);
	if (!it.id)
		return false;

	int32_t subType = (it.isFluidContainer() || it.isSplash()) ? clientFluidToServer(count) : count;

	std::ostringstream ss;
	ss << "You see " << Item::getDescription(it, 1, nullptr, subType);
	if (player->hasCustomFlag(PlayerCustomFlag_CanSeeItemDetails))
		ss << std::endl << "ItemID: [" << it.id << "].";

	player->sendTextMessage(MSG_INFO_DESCR, ss.str());
	return true;
}

bool Game::playerLookAt(uint32_t playerId, const Position& pos, uint16_t spriteId, int16_t stackpos)
{
	Player* player = getPlayerByID(playerId);
	if (!player || player->isRemoved())
		return false;

	if (player->hasCondition(CONDITION_EXHAUST, EXHAUST_PLAYERLOOK))
	{
		player->sendTextMessage(MSG_STATUS_SMALL, "You have to wait a few seconds before doing this again.");
		return false;
	}

	if (Condition* conditionlook = Condition::createCondition(CONDITIONID_DEFAULT, CONDITION_EXHAUST, 300, 0, false, EXHAUST_PLAYERLOOK))
	{
		player->addCondition(conditionlook);
	}

	Thing* thing = internalGetThing(player, pos, stackpos, spriteId, STACKPOS_LOOK);
	if (!thing)
	{
		player->sendCancelMessage(RET_NOTPOSSIBLE);
		return false;
	}

	Position thingPos = (pos.x == 0xFFFF) ? thing->getPosition() : pos;

	const bool virtualContainerLook = pos.x == 0xFFFF && (pos.y & 0x40);
	if (!virtualContainerLook && !player->canSee(thingPos))
	{
		player->sendCancelMessage(RET_NOTPOSSIBLE);
		return false;
	}

	const Position playerPos = player->getPosition();
	int32_t lookDistance = -1;
	if (thing != player)
	{
		lookDistance = std::max(std::abs(playerPos.x - thingPos.x), std::abs(playerPos.y - thingPos.y));
		if (playerPos.z != thingPos.z)
			lookDistance += 15;
	}

	bool deny{false};
	CreatureEventList lookEvents = player->getCreatureEvents(CREATURE_EVENT_LOOK);
	for (auto& event : lookEvents)
	{
		if (!event->executeLook(player, thing, thingPos, stackpos, lookDistance))
			deny = true;
	}

	if (deny)
		return false;

	std::ostringstream ss;
	ss << "You see " << thing->getDescription(lookDistance);

	if (player->hasCustomFlag(PlayerCustomFlag_CanSeeItemDetails))
	{
		if (Item* item = thing->getItem())
		{
			ss << std::endl << "ItemID: [" << item->getID() << "]";

			if (item->getActionId() > 0)
				ss << ", ActionID: [" << item->getActionId() << "]";

			if (item->getUniqueId() > 0)
				ss << ", UniqueID: [" << item->getUniqueId() << "]";

			ss << ".";

			const ItemType& it = Item::items[item->getID()];
			if (it.transformEquipTo)
				ss << std::endl << "TransformTo: [" << it.transformEquipTo << "] (onEquip).";
			else if (it.transformDeEquipTo)
				ss << std::endl << "TransformTo: [" << it.transformDeEquipTo << "] (onDeEquip).";
			else if (it.decayTo != -1)
				ss << std::endl << "DecayTo: [" << it.decayTo << "].";
		}
	}

	if (player->hasCustomFlag(PlayerCustomFlag_CanSeeCreatureDetails))
	{
		if (const Creature* creature = thing->getCreature())
		{
			if (!player->hasFlag(PlayerFlag_HideHealth))
			{
				ss << std::endl << "Health: [" << creature->getHealth() << " / " << creature->getMaxHealth() << "]";
				if (creature->getMaxMana() > 0)
					ss << ", Mana: [" << creature->getMana() << " / " << creature->getMaxMana() << "]";

				ss << ".";
			}

			if (const Player* target = creature->getPlayer())
			{
				ss << std::endl << "IP: " << convertIPAddress(target->getIP());
#if CLIENT_VERSION_MIN != CLIENT_VERSION_MAX
				ss << ", Client: " << target->getClientVersion();
#endif
				ss << ".";
			}

			if (creature->isGhost())
				ss << std::endl << "* Ghost mode *";
		}
	}

	if (player->hasCustomFlag(PlayerCustomFlag_CanSeePosition))
	{
		ss << std::endl << "Position: {x=" << thingPos.x << ", y=" << thingPos.y << ", z=" << thingPos.z << "}.";
		if (Tile* tile = getTile(thingPos))
		{
			if (House* house = tile->getHouse())
				ss << "[House: " << house->getId() << "].";
		}
	}

	player->sendTextMessage(MSG_INFO_DESCR, ss.str());
	return true;
}

bool Game::playerLookInBattleList(uint32_t playerId, uint32_t creatureId)
{
	Player* player = getPlayerByID(playerId);
	if (!player || player->isRemoved())
		return false;

	Creature* creature = getCreatureByID(creatureId);
	if (!creature || creature->isRemoved())
		return false;

	if (!player->canSeeCreature(creature))
		return false;

	const Position& creaturePos = creature->getPosition();
	if (!player->canSee(creaturePos))
		return false;

	int32_t lookDistance;
	if (creature != player)
	{
		const Position& playerPos = player->getPosition();
		lookDistance = std::max(std::abs(playerPos.x - creaturePos.x), std::abs(playerPos.y - creaturePos.y));
		if (playerPos.z != creaturePos.z)
			lookDistance += 15;
	}
	else
	{
		lookDistance = -1;
	}

	std::ostringstream ss;
	ss << "You see " << creature->getDescription(lookDistance);

	if (player->hasCustomFlag(PlayerCustomFlag_CanSeeCreatureDetails))
	{
		if (!player->hasFlag(PlayerFlag_HideHealth))
		{
			ss << std::endl << "Health: [" << creature->getHealth() << " / " << creature->getMaxHealth() << "]";
			if (creature->getMaxMana() > 0)
				ss << ", Mana: [" << creature->getMana() << " / " << creature->getMaxMana() << "]";

			ss << ".";
		}

		if (const Player* target = creature->getPlayer())
		{
			ss << std::endl << "IP: " << convertIPAddress(target->getIP());
#if CLIENT_VERSION_MIN != CLIENT_VERSION_MAX
			ss << ", Client: " << target->getClientVersion();
#endif
			ss << ".";
		}

		if (creature->isGhost())
			ss << std::endl << "* Ghost mode *";
	}

	if (player->hasCustomFlag(PlayerCustomFlag_CanSeePosition))
	{
		ss << std::endl << "Position: [X: " << creaturePos.x << "] [Y: " << creaturePos.y << "] [Z: " << creaturePos.z << "].";
	}

	player->sendTextMessage(MSG_INFO_DESCR, ss.str());
	return true;
}

bool Game::playerQuests(uint32_t playerId)
{
	Player* player = getPlayerByID(playerId);
	if (!player || player->isRemoved())
		return false;

	player->sendQuests();
	return true;
}

bool Game::playerQuestInfo(uint32_t playerId, uint16_t questId)
{
	Player* player = getPlayerByID(playerId);
	if (!player || player->isRemoved())
		return false;

	Quest* quest = Quests::getInstance()->getQuestById(questId);
	if (!quest)
		return false;

	player->sendQuestInfo(quest);
	return true;
}

bool Game::playerCancelAttackAndFollow(uint32_t playerId)
{
	Player* player = getPlayerByID(playerId);
	if (!player || player->isRemoved())
		return false;

	playerSetAttackedCreature(playerId, 0);
	playerFollowCreature(playerId, 0);

	player->stopWalk();
	return true;
}

bool Game::playerSetAttackedCreature(uint32_t playerId, uint32_t creatureId)
{
	Player* player = getPlayerByID(playerId);
	if (!player || player->isRemoved())
		return false;

	if (player->getAttackedCreature() && !creatureId)
	{
		player->setAttackedCreature(nullptr);
		player->sendCancelTarget();
		return true;
	}

	if (player->getAttackedCreature())
	{
		if (player->getAttackedCreature()->getID() == creatureId)
			return true;
	}

	Creature* attackCreature = getCreatureByID(creatureId);
	if (!attackCreature)
	{
		player->setAttackedCreature(nullptr);
		player->sendCancelTarget();
		return false;
	}

	ReturnValue ret = Combat::canTargetCreature(player, attackCreature);
	if (ret != RET_NOERROR)
	{
		if (ret != RET_NEEDEXCHANGE)
			player->sendCancelMessage(ret);

		player->sendCancelTarget();
		player->setAttackedCreature(nullptr);
		return false;
	}

	player->setAttackedCreature(attackCreature);
	auto updateWalk = [this, playerId = player->getID()]()
	{
		updateCreatureWalk(playerId);
	};
	g_dispatcher.addTask(createTask(std::move(updateWalk)));
	return true;
}

bool Game::playerFollowCreature(uint32_t playerId, uint32_t creatureId)
{
	Player* player = getPlayerByID(playerId);
	if (!player || player->isRemoved())
		return false;

	Creature* followCreature{nullptr};
	if (creatureId)
	{
		if (player->getNoMove())
		{
			playerCancelAttackAndFollow(playerId);
			player->sendCancelMessage(RET_NOTPOSSIBLE);
			return false;
		}

		followCreature = getCreatureByID(creatureId);
	}

	player->setAttackedCreature(nullptr);
	auto updateWalk = [this, playerId = player->getID()]()
	{
		updateCreatureWalk(playerId);
	};
	g_dispatcher.addTask(createTask(std::move(updateWalk)));
	return player->setFollowCreature(followCreature);
}

bool Game::playerSetFightModes(uint32_t playerId, fightMode_t fightMode, chaseMode_t chaseMode, secureMode_t secureMode)
{
	Player* player = getPlayerByID(playerId);
	if (!player || player->isRemoved())
		return false;

	player->setFightMode(fightMode);
	player->setChaseMode(chaseMode);
	player->setSecureMode(secureMode);

	player->setLastAttack(OTSYS_TIME());
	return true;
}

bool Game::playerRequestAddVip(uint32_t playerId, const std::string& vipName)
{
	Player* player = getPlayerByID(playerId);
	if (!player || player->isRemoved() || !player->canDoExAction())
		return false;

	uint32_t guid;
	bool specialVip;
	std::string name = vipName;

	player->setNextExAction(OTSYS_TIME() + g_config.getNumber(ConfigManager::CUSTOM_ACTIONS_DELAY_INTERVAL) - 10);
	if (!IOLoginData::getInstance()->getGuidByNameEx(guid, specialVip, name))
	{
		player->sendTextMessage(MSG_STATUS_SMALL, "A player with that name does not exist.");
		return false;
	}

	if (specialVip && !player->hasFlag(PlayerFlag_SpecialVIP))
	{
		player->sendTextMessage(MSG_STATUS_SMALL, "You cannot add this player.");
		return false;
	}

	if (player->hasCondition(CONDITION_EXHAUST, EXHAUST_PLAYERVIP))
	{
		player->sendTextMessage(MSG_STATUS_SMALL, "Please wait few seconds before adding a new player to your vip list.");
		return false;
	}

	bool online{false};
	if (Player* target = getPlayerByName(name))
		online = player->canSeeCreature(target);

	if (Condition* condition = Condition::createCondition(CONDITIONID_DEFAULT, CONDITION_EXHAUST, 500, 0, false, EXHAUST_PLAYERVIP))
	{
		player->addCondition(condition);
	}

	return player->addVIP(guid, name, online);
}

bool Game::playerRequestRemoveVip(uint32_t playerId, uint32_t guid)
{
	Player* player = getPlayerByID(playerId);
	if (!player || player->isRemoved())
		return false;

	if (player->hasCondition(CONDITION_EXHAUST, EXHAUST_PLAYERVIP))
	{
		player->sendTextMessage(MSG_STATUS_SMALL, "Please wait few seconds before deleting a player from your vip list.");
		return false;
	}

	if (Condition* condition = Condition::createCondition(CONDITIONID_DEFAULT, CONDITION_EXHAUST, 500, 0, false, EXHAUST_PLAYERVIP))
	{
		player->addCondition(condition);
	}

	player->removeVIP(guid);
	return true;
}

bool Game::playerTurn(uint32_t playerId, Direction dir)
{
	Player* player = getPlayerByID(playerId);
	if (!player || player->isRemoved())
		return false;

	player->cancelLoginProtection();

	if (internalCreatureTurn(player, dir))
	{
		player->setIdleTime(0);
		return true;
	}

	if (player->getDirection() != dir || !player->hasCustomFlag(PlayerCustomFlag_CanTurnhop))
		return false;

	Position pos = getNextPosition(dir, player->getPosition());
	Tile* tile = map->getTile(pos);
	if (!tile || !tile->ground)
		return false;

	player->setIdleTime(0);
	ReturnValue ret = tile->__queryAdd(0, player, 1, FLAG_IGNOREBLOCKITEM);
	if (ret != RET_NOTENOUGHROOM && (ret != RET_NOTPOSSIBLE || player->hasCustomFlag(PlayerCustomFlag_CanMoveAnywhere)))
	{
		return (internalTeleport(player, pos, false, FLAG_NOLIMIT, false) != RET_NOERROR);
	}

	player->sendCancelMessage(ret);
	return false;
}

bool Game::playerRequestOutfit(uint32_t playerId)
{
	Player* player = getPlayerByID(playerId);
	if (!player || player->isRemoved())
		return false;

	if (player->hasCondition(CONDITION_EXHAUST, EXHAUST_OUTFITREQUEST))
	{
		player->sendTextMessage(MSG_STATUS_SMALL, "Please wait a moment before opening the outfit window again.");
		return false;
	}

	if (Condition* conditionoutfit =
		Condition::createCondition(CONDITIONID_DEFAULT, CONDITION_EXHAUST, 300, 0, false, EXHAUST_OUTFITREQUEST))
	{
		player->addCondition(conditionoutfit);
	}

	player->sendOutfitWindow();
	return true;
}

bool Game::playerChangeOutfit(uint32_t playerId, const Outfit_t& outfit)
{
	Player* player = getPlayerByID(playerId);
	if (!player || player->isRemoved())
		return false;

	if (player->hasCondition(CONDITION_EXHAUST, EXHAUST_OUTFIT))
	{
		player->sendTextMessage(MSG_STATUS_SMALL, "Please wait a moment before changing your outfit again.");
		return false;
	}

	if (Condition* conditionoutfit = Condition::createCondition(CONDITIONID_DEFAULT, CONDITION_EXHAUST, 300, 0, false, EXHAUST_OUTFIT))
	{
		player->addCondition(conditionoutfit);
	}

	if (!player->changeOutfit(outfit, true))
		return false;

	player->setIdleTime(0);
	if (!player->hasCondition(CONDITION_OUTFIT, -1))
		internalCreatureChangeOutfit(player, outfit);

	return true;
}

std::string Game::removeNonAlphabetic(const std::string& s)
{
	std::string result;
	for (char c : s)
	{
		if (std::isalnum(static_cast<unsigned char>(c)))
			result += c;
	}

	return result;
}

bool Game::playerSay(
	uint32_t playerId, uint16_t channelId, MessageClasses type, const std::string& receiver, const std::string& text, bool notify)
{
	Player* player = getPlayerByID(playerId);
	if (!player || player->isRemoved())
		return false;

	player->setIdleTime(0);

	if (channelId == CHANNEL_HELP)
	{
		std::string helpmute = "0";
		player->getStorage(STORAGE_HELP_MUTE, helpmute);

		time_t now = std::time(nullptr);
		time_t seconds = std::atoi(helpmute.c_str()) - now;

		if (seconds > 0)
		{
			std::stringstream sec;
			sec << "You are muted for " << seconds << " seconds on this channel.";
			player->sendTextMessage(MSG_STATUS_SMALL, sec.str());
			return false;
		}
	}

	int32_t muted{0};
	bool mute = player->isMuted(channelId, type, muted);
	if (muted && mute)
	{
		if (muted > 0)
		{
			char buffer[75];
			std::snprintf(buffer, sizeof(buffer), "You are still muted for %d seconds.", muted);
			player->sendTextMessage(MSG_STATUS_SMALL, buffer);
		}
		else
		{
			player->sendTextMessage(MSG_STATUS_SMALL, "You are muted permanently.");
		}

		return false;
	}

	std::string _text = asLowerCaseString(text);
	StringVec prohibitedWords = explodeString(g_config.getString(ConfigManager::ADVERTISING_BLOCK), ";");
	bool fakeChat{false};
	std::string concatenatedText = removeNonAlphabetic(_text);
	if (!prohibitedWords.empty() && !_text.empty())
	{
		for (const auto& prohibitedWord : prohibitedWords)
		{
			if (!prohibitedWord.empty() && concatenatedText.find(prohibitedWord) != std::string::npos &&
				!player->hasCustomFlag(PlayerCustomFlag_GamemasterPrivileges))
			{
				fakeChat = true;
				break;
			}
		}
	}

	if (player->isAccountManager())
	{
		if (mute)
			player->removeMessageBuffer();

		return internalCreatureSay(player, MSG_SPEAK_SAY, text, false);
	}

	if (g_talkActions->onPlayerSay(player, type == MSG_SPEAK_SAY ? (unsigned)CHANNEL_DEFAULT : channelId, text, false))
		return true;

	ReturnValue ret = RET_NOERROR;
	if (!muted)
	{
		ret = g_spells->onPlayerSay(player, text);
		if (ret == RET_NOERROR || (ret == RET_NEEDEXCHANGE && !g_config.getBool(ConfigManager::BUFFER_SPELL_FAILURE)))
			return true;
	}

	if (mute && type != MSG_NPC_TO)
		player->removeMessageBuffer();

	if (ret == RET_NEEDEXCHANGE)
		return true;

	uint32_t statementId{0};
	if (g_config.getBool(ConfigManager::SAVE_STATEMENT))
		IOLoginData::getInstance()->playerStatement(player, channelId, text, statementId);

	switch (type)
	{
		case MSG_SPEAK_SAY:
			return internalCreatureSay(player, MSG_SPEAK_SAY, text, false, nullptr, nullptr, statementId, false, fakeChat);
		case MSG_SPEAK_WHISPER:
			return playerWhisper(player, text, statementId, fakeChat);
		case MSG_SPEAK_YELL:
			return playerYell(player, text, statementId, fakeChat);
		case MSG_PRIVATE:
		case MSG_GAMEMASTER_PRIVATE:
		case MSG_RVR_ANSWER:
			return playerSpeakTo(player, type, receiver, text, statementId, notify, fakeChat);
		case MSG_CHANNEL:
		case MSG_CHANNEL_HIGHLIGHT:
		case MSG_GAMEMASTER_CHANNEL:
		case MSG_GAMEMASTER_ANONYMOUS:
			if (playerSpeakToChannel(player, type, text, channelId, statementId, fakeChat))
				return true;

			return internalCreatureSay(player, MSG_SPEAK_SAY, text, false, nullptr, nullptr, statementId, false, fakeChat);
		case MSG_NPC_TO:
			return playerSpeakToNpc(player, text);
		case MSG_GAMEMASTER_BROADCAST:
			return playerBroadcastMessage(player, MSG_GAMEMASTER_BROADCAST, text, statementId);
		case MSG_RVR_CHANNEL:
			return playerReportRuleViolation(player, text);
		case MSG_RVR_CONTINUE:
			return playerContinueReport(player, text);
		default:
			break;
	}

	return false;
}

bool Game::playerWhisper(Player* player, const std::string& text, uint32_t statementId, bool fakeChat)
{
	SpectatorVec list;
	getSpectators(list, player->getPosition(), false, false, 1, 1);
	internalCreatureSay(player, MSG_SPEAK_WHISPER, text, false, &list, nullptr, statementId, false, fakeChat);
	return true;
}

bool Game::playerYell(Player* player, const std::string& text, uint32_t statementId, bool fakeChat)
{
	if (player->getLevel() < 20 && !player->hasFlag(PlayerFlag_CannotBeMuted) && player->getPremiumDays() < 1)
	{
		player->sendTextMessage(MSG_STATUS_SMALL, "You may not yell unless you have reached level 20 or your account has premium status.");
		return true;
	}

	if (player->hasCondition(CONDITION_MUTED, 1))
	{
		player->sendCancelMessage(RET_YOUAREEXHAUSTED);
		return true;
	}

	if (!player->hasFlag(PlayerFlag_CannotBeMuted))
	{
		if (Condition* condition = Condition::createCondition(CONDITIONID_DEFAULT, CONDITION_MUTED, 30000, 0, false, 1))
			player->addCondition(condition);
	}

	internalCreatureSay(player, MSG_SPEAK_YELL, asUpperCaseString(text), false, nullptr, nullptr, statementId, false, fakeChat);
	return true;
}

bool Game::playerSpeakTo(Player* player, MessageClasses type, const std::string& receiver, const std::string& text, uint32_t statementId,
	bool notify, bool fakeChat)
{
	Player* toPlayer = getPlayerByName(receiver);
	if (!toPlayer || toPlayer->isRemoved())
	{
		if (notify)
			player->sendTextMessage(MSG_STATUS_SMALL, "A player with this name is not online.");

		return false;
	}

	if (type == MSG_GAMEMASTER_PRIVATE && (player->hasFlag(PlayerFlag_CanTalkRedPrivate) || player->hasFlag(PlayerFlag_CannotBeMuted)))
	{
		type = MSG_PRIVATE;
	}

	bool canSee = player->canSeeCreature(toPlayer);
	if (toPlayer->hasCondition(CONDITION_GAMEMASTER, GAMEMASTER_IGNORE) && !player->hasFlag(PlayerFlag_CannotBeMuted) && notify)
	{
		char buffer[70];
		if (!canSee)
			std::snprintf(buffer, sizeof(buffer), "A player with this name is not online.");
		else
			std::snprintf(buffer, sizeof(buffer), "Sorry, %s is currently ignoring private messages.", toPlayer->getName().c_str());

		player->sendTextMessage(MSG_STATUS_SMALL, buffer);
		return false;
	}

	const int64_t minimumLevel = g_config.getNumber(ConfigManager::LEVEL_TO_SEND_PRIVATE_MESSAGE);
	if (player->getLevel() < minimumLevel && notify)
	{
		std::ostringstream message;
		message << "You need level " << minimumLevel << " to send private messages.";
		player->sendTextMessage(MSG_STATUS_DEFAULT, message.str());
		return false;
	}

	char buffer[80];
	if (fakeChat)
	{
		if (toPlayer->getIP() == player->getIP())
		{
			toPlayer->sendCreatureSay(player, type, text, nullptr, statementId);
			toPlayer->onCreatureSay(player, type, text);
		}
	}
	else
	{
		toPlayer->sendCreatureSay(player, type, text, nullptr, statementId);
		toPlayer->onCreatureSay(player, type, text);
	}

	if (!canSee && notify)
	{
		player->sendTextMessage(MSG_STATUS_SMALL, "A player with this name is not online.");
	}
	else
	{
		if (notify)
		{
			std::snprintf(buffer, sizeof(buffer), "Message sent to %s.", toPlayer->getName().c_str());
			player->sendTextMessage(MSG_STATUS_SMALL, buffer);
		}
	}

	return true;
}

bool Game::playerSpeakToChannel(
	Player* player, MessageClasses type, const std::string& text, uint16_t channelId, uint32_t statementId, bool fakeChat)
{
	if (player->hasCondition(CONDITION_EXHAUST, EXHAUST_PLAYERSPEAK))
	{
		player->sendTextMessage(MSG_STATUS_SMALL, "You have to wait a while to keep talking here.");
		return true;
	}

	if (Condition* conditionchannel =
		Condition::createCondition(CONDITIONID_DEFAULT, CONDITION_EXHAUST, 400, 0, false, EXHAUST_PLAYERSPEAK))
	{
		player->addCondition(conditionchannel);
	}

	switch (type)
	{
		case MSG_CHANNEL:
			if (channelId == CHANNEL_HELP && player->hasFlag(PlayerFlag_TalkOrangeHelpChannel))
				type = MSG_CHANNEL_HIGHLIGHT;
			break;

		case MSG_GAMEMASTER_CHANNEL:
			if (!player->hasFlag(PlayerFlag_CanTalkRedChannel))
				type = MSG_CHANNEL;
			break;

		case MSG_GAMEMASTER_ANONYMOUS:
			if (!player->hasFlag(PlayerFlag_CanTalkRedChannelAnonymous))
				type = MSG_CHANNEL;
			break;

		case MSG_GAMEMASTER_BROADCAST:
			if (!player->hasFlag(PlayerFlag_CanBroadcast))
				type = MSG_CHANNEL;
			break;

		default:
			break;
	}

	if (text.length() < 251)
		return g_chat.talk(player, type, text, channelId, statementId, false, fakeChat);

	player->sendCancelMessage(RET_NOTPOSSIBLE);
	return false;
}

bool Game::playerSpeakToNpc(Player* player, const std::string& text)
{
	bool exhaust{false};
	if (player->hasCondition(CONDITION_EXHAUST, EXHAUST_TALKNPC))
	{
		player->sendTextMessage(MSG_STATUS_SMALL, "You have to wait a while to keep talking here.");
		exhaust = true;
	}

	if (Condition* conditionnpc =
		Condition::createCondition(CONDITIONID_DEFAULT, CONDITION_EXHAUST, (exhaust ? 1000 : 250), 0, false, EXHAUST_TALKNPC))
	{
		player->addCondition(conditionnpc);
	}

	if (exhaust)
		return false;

	SpectatorVec list;
	getSpectators(list, player->getPosition());

	for (auto spectator : list)
	{
		if (Npc* npc = spectator->getNpc())
			npc->onCreatureSay(player, MSG_NPC_TO, text);
	}

	return true;
}

bool Game::canThrowObjectTo(
	const Position& fromPos, const Position& toPos, bool checkLineOfSight, int32_t rangex, int32_t rangey, const Creature* creature)
{
	return map->canThrowObjectTo(fromPos, toPos, checkLineOfSight, rangex, rangey, creature);
}

bool Game::playerReportRuleViolation(Player* player, const std::string& text)
{
	if (g_config.getNumber(ConfigManager::ALLOW_CLONES))
	{
		player->sendTextMessage(MSG_INFO_DESCR, "Rule violation reports are disabled.");
		return false;
	}

	cancelRuleViolation(player);

	std::shared_ptr<RuleViolation> rvr = std::make_shared<RuleViolation>(player, text, std::time(nullptr));
	ruleViolations[player->getID()] = rvr;

	ChatChannel* channel = g_chat.getChannelById(CHANNEL_RVR);
	if (!channel)
		return false;

	for (UsersMap::const_iterator it = channel->getUsers().begin(); it != channel->getUsers().end(); ++it)
	{
		it->second->sendCreatureChannelSay(player, MSG_RVR_CHANNEL, text, CHANNEL_RVR, rvr->time);
	}

	return true;
}

bool Game::playerContinueReport(Player* player, const std::string& text)
{
	auto it = ruleViolations.find(player->getID());
	if (it == ruleViolations.end())
		return false;

	RuleViolation& rvr = *it->second;
	Player* toPlayer = rvr.gamemaster;
	if (!toPlayer)
		return false;

	toPlayer->sendCreatureSay(player, MSG_RVR_CONTINUE, text);
	player->sendTextMessage(MSG_STATUS_SMALL, "Message sent to Gamemaster.");
	return true;
}

bool Game::isSightClear(const Position& fromPos, const Position& toPos, bool floorCheck, const Creature* creature)
{
	return map->isSightClear(fromPos, toPos, floorCheck, creature);
}

bool Game::internalCreatureTurn(Creature* creature, Direction dir)
{
	if (creature->getDirection() == dir)
		return false;

	bool deny{false};
	CreatureEventList directionEvents = creature->getCreatureEvents(CREATURE_EVENT_DIRECTION);
	for (auto& event : directionEvents)
	{
		if (!event->executeDirection(creature, creature->getDirection(), dir) && !deny)
			deny = true;
	}

	if (deny)
		return false;

	creature->setDirection(dir);

	SpectatorVec list;
	getSpectators(list, creature->getPosition(), true, true);
	for (Creature* spectator : list)
	{
		if (Player* sp = spectator->getPlayer())
			sp->sendCreatureTurn(creature);
	}

	return true;
}

bool Game::internalCreatureSay(Creature* creature, MessageClasses type, const std::string& text, bool ghostMode, SpectatorVec* spectators,
	Position* pos, uint32_t statementId, bool isSpell, bool fakeChat)
{
	Player* player = creature->getPlayer();
	if (player && player->isAccountManager() && !ghostMode)
	{
		if (!g_creatureEvents->accountManager(player, &text))
		{
			player->sendCreatureSay(player, MSG_NPC_FROM, "The Account Manager is unavailable. Please contact staff.");
		}
		return true;
	}

	Position destPos = creature->getPosition();
	if (pos)
		destPos = *pos;

	SpectatorVec list;
	if (!spectators || spectators->empty())
	{
		if (type != MSG_SPEAK_YELL && type != MSG_SPEAK_MONSTER_YELL)
		{
			getSpectators(list, destPos, false, false, Map::maxClientViewportX, Map::maxClientViewportX, Map::maxClientViewportY,
				Map::maxClientViewportY);
		}
		else
		{
			getSpectators(list, destPos, true, false, 18, 18, 14, 14);
		}
	}
	else
	{
		list = *spectators;
	}

	for (auto spectator : list)
	{
		Player* tmpPlayer = spectator->getPlayer();
		if (!tmpPlayer)
			continue;

		if ((!ghostMode || tmpPlayer->canSeeCreature(creature)))
		{
			if (fakeChat && tmpPlayer->getIP() != player->getIP())
				continue;

			if (isSpell && g_config.getBool(ConfigManager::EMOTE_SPELLS))
			{
				std::string value;
				if (tmpPlayer->getStorage(STORAGE_SPELL_DISPLAY, value))
				{
					int pref = std::stoi(value);
					if (pref == 1)
						tmpPlayer->sendCreatureSay(creature, MSG_SPEAK_YELL, text, &destPos, statementId, fakeChat);
					else if (pref == 2)
					{
					}
					else
					{
						tmpPlayer->sendCreatureSay(creature, type, text, &destPos, statementId, fakeChat);
					}
				}
				else
				{
					tmpPlayer->sendCreatureSay(creature, type, text, &destPos, statementId, fakeChat);
				}
			}
			else
			{
				tmpPlayer->sendCreatureSay(creature, type, text, &destPos, statementId, fakeChat);
			}
		}
	}

	for (auto spectator : list)
		spectator->onCreatureSay(creature, type, text, &destPos);

	return true;
}

bool Game::getPathTo(const Creature* creature, const Position& destPos, std::list<Direction>& listDir, int32_t maxSearchDist)
{
	return map->getPathTo(creature, destPos, listDir, maxSearchDist);
}

bool Game::getPathToEx(const Creature* creature, const Position& targetPos, std::list<Direction>& dirList, const FindPathParams& fpp)
{
	return map->getPathMatching(creature, dirList, FrozenPathingConditionCall(targetPos, creature), fpp);
}

bool Game::getPathToEx(const Creature* creature, const Position& targetPos, std::list<Direction>& dirList, uint32_t minTargetDist,
	uint32_t maxTargetDist, bool fullPathSearch, bool clearSight, int32_t maxSearchDist)
{
	FindPathParams fpp;
	fpp.fullPathSearch = fullPathSearch;
	fpp.maxSearchDist = maxSearchDist;
	fpp.clearSight = clearSight;
	fpp.minTargetDist = minTargetDist;
	fpp.maxTargetDist = maxTargetDist;
	return getPathToEx(creature, targetPos, dirList, fpp);
}

bool Game::steerCreature(Creature* creature, const Position& position, uint16_t maxNodes)
{
	FindPathParams fpp;
	fpp.maxClosedNodes = maxNodes;
	fpp.fullPathSearch = true;
	fpp.maxSearchDist = -1;
	fpp.minTargetDist = 0;
	fpp.maxTargetDist = 1;

	std::list<Direction> dirList;
	if (!getPathToEx(creature, position, dirList, fpp))
		return false;

	if (Player* player = creature->getPlayer())
		player->setNextWalkTask(nullptr);

	creature->startAutoWalk(dirList);
	return true;
}

void Game::checkCreatureWalk(uint32_t creatureId)
{
	Creature* creature = getCreatureByID(creatureId);
	if (!creature || creature->getHealth() < 1)
		return;

	creature->onWalk();
	cleanup();
}

void Game::updateCreatureWalk(uint32_t creatureId)
{
	Creature* creature = getCreatureByID(creatureId);
	if (creature && creature->getHealth() > 0)
		creature->goToFollowCreature();
}

void Game::checkCreatureAttack(uint32_t creatureId)
{
	Creature* creature = getCreatureByID(creatureId);
	if (creature && creature->getHealth() > 0)
		creature->onAttacking(0);
}

void Game::addCreatureCheck(Creature* creature)
{
	if (creature->isRemoved())
		return;

	creature->checked = true;
	if (creature->checkVector >= 0)
		return;

	toAddCheckCreatureVector.push_back(creature);
	creature->checkVector = random_range(0, EVENT_CREATURECOUNT - 1);
	creature->addRef();
}

void Game::removeCreatureCheck(Creature* creature)
{
	if (creature->checkVector == -1)
		return;

	creature->checked = false;
}

void Game::checkCreatures()
{
	auto check = [this]()
	{
		checkCreatures();
	};
	checkCreatureEvent = g_scheduler.addEvent(createSchedulerTask(EVENT_CHECK_CREATURE_INTERVAL, std::move(check)));

	if (++checkCreatureLastIndex == EVENT_CREATURECOUNT)
		checkCreatureLastIndex = 0;

	std::vector<Creature*>::iterator it;
#ifndef __GROUPED_ATTACKS__
	std::vector<Creature*> creatureVector;
	for (uint16_t i = 0; i < EVENT_CREATURECOUNT; ++i)
	{
		if (i == checkCreatureLastIndex)
			continue;

		creatureVector = checkCreatureVectors[i];
		for (it = creatureVector.begin(); it != creatureVector.end(); ++it)
		{
			if ((*it)->checked && (*it)->getHealth() > 0)
				(*it)->onAttacking(EVENT_CHECK_CREATURE_INTERVAL);
		}
	}
#endif

	for (it = toAddCheckCreatureVector.begin(); it != toAddCheckCreatureVector.end(); ++it)
		checkCreatureVectors[(*it)->checkVector].push_back(*it);

	toAddCheckCreatureVector.clear();
	std::vector<Creature*>& checkCreatureVector = checkCreatureVectors[checkCreatureLastIndex];
	for (it = checkCreatureVector.begin(); it != checkCreatureVector.end();)
	{
		if ((*it)->checked)
		{
			if ((*it)->getHealth() > 0 || !(*it)->onDeath())
				(*it)->onThink(EVENT_CREATURE_THINK_INTERVAL);

			++it;
		}
		else
		{
			(*it)->checkVector = -1;
			freeThing(*it);
			it = checkCreatureVector.erase(it);
		}
	}

	cleanup();
}

void Game::changeSpeed(Creature* creature, int32_t varSpeed)
{
	if (!creature)
		return;

	creature->addRef();
	creature->setSpeed(creature->getSpeed() - creature->getBaseSpeed() + varSpeed);
	if (creature->isRemoved())
	{
		creature->unRef();
		return;
	}

	SpectatorVec list;
	getSpectators(list, creature->getPosition(), true, true);
	for (Creature* spectator : list)
	{
		if (Player* sp = spectator->getPlayer())
			sp->sendChangeSpeed(creature, static_cast<uint32_t>(std::max<int32_t>(0, creature->getStepSpeed())));
	}
	creature->unRef();
}

void Game::internalCreatureChangeOutfit(Creature* creature, const Outfit_t& outfit, bool forced)
{
	if (!forced)
	{
		bool deny{false};
		CreatureEventList outfitEvents = creature->getCreatureEvents(CREATURE_EVENT_OUTFIT);
		for (auto& event : outfitEvents)
		{
			if (!event->executeOutfit(creature, creature->getCurrentOutfit(), outfit) && !deny)
				deny = true;
		}

		if (deny || creature->getCurrentOutfit() == outfit)
			return;
	}

	creature->setCurrentOutfit(outfit);

	SpectatorVec list;
	getSpectators(list, creature->getPosition(), true, true);
	for (Creature* spectator : list)
	{
		if (Player* sp = spectator->getPlayer())
			sp->sendCreatureChangeOutfit(creature, outfit);
	}
}

void Game::internalCreatureChangeVisible(Creature* creature, const Visible_t& visible)
{
	SpectatorVec list;
	const bool notifyMonsters = visible == VISIBLE_APPEAR || visible == VISIBLE_DISAPPEAR;
	getSpectators(list, creature->getPosition(), true, !notifyMonsters);
	for (Creature* spectator : list)
	{
		if (Player* sp = spectator->getPlayer())
			sp->sendCreatureChangeVisible(creature, visible);
		else if (notifyMonsters)
		{
			if (Monster* monster = spectator->getMonster())
			{
				if (visible == VISIBLE_APPEAR)
					monster->onCreatureVisible(creature);
				else
					monster->onCreatureInvisible(creature);
			}
		}
	}
}

bool Game::setPlayerGhostMode(Player* player, bool enabled)
{
	if (!player || player->isRemoved() || player->hasFlag(PlayerFlag_CannotBeSeen))
		return false;

	Condition* condition = player->getCondition(CONDITION_GAMEMASTER, CONDITIONID_DEFAULT, GAMEMASTER_INVISIBLE);
	if ((condition != nullptr) == enabled)
		return true;

	SpectatorVec spectators = getSpectators(player->getPosition());
	if (!enabled)
	{
		if (!IOLoginData::getInstance()->updateOnlineStatus(player->getGUID(), true))
		{
			std::clog << "[Error - Game::setPlayerGhostMode] Cannot update online status for " << player->getName() << std::endl;
			player->sendTextMessage(MSG_STATUS_CONSOLE_RED, "Ghost mode changed, but online status could not be updated.");
		}

		for (auto& entry : Player::autoList)
		{
			Player* observer = entry.second;
			if (observer && !observer->canSeeCreature(player))
				observer->notifyLogIn(player);
		}

		for (Creature* spectator : spectators)
		{
			Player* observer = spectator->getPlayer();
			if (observer && !observer->canSeeCreature(player))
				observer->sendMagicEffect(player->getPosition(), MAGIC_EFFECT_TELEPORT);
		}

		player->removeCondition(condition);
		internalCreatureChangeVisible(player, VISIBLE_GHOST_APPEAR);
		return true;
	}

	condition = Condition::createCondition(CONDITIONID_DEFAULT, CONDITION_GAMEMASTER, -1, 0, false, GAMEMASTER_INVISIBLE);
	if (!condition || !player->addCondition(condition))
		return false;

	internalCreatureChangeVisible(player, VISIBLE_GHOST_DISAPPEAR);
	for (Creature* spectator : spectators)
	{
		Player* observer = spectator->getPlayer();
		if (observer && !observer->canSeeCreature(player))
			observer->sendMagicEffect(player->getPosition(), MAGIC_EFFECT_POFF);
	}

	for (auto& entry : Player::autoList)
	{
		Player* observer = entry.second;
		if (observer && !observer->canSeeCreature(player))
			observer->notifyLogOut(player);
	}

	if (!IOLoginData::getInstance()->updateOnlineStatus(player->getGUID(), false))
	{
		std::clog << "[Error - Game::setPlayerGhostMode] Cannot update online status for " << player->getName() << std::endl;
		player->sendTextMessage(MSG_STATUS_CONSOLE_RED, "Ghost mode changed, but online status could not be updated.");
	}

	if (player->isTrading())
		internalCloseTrade(player);

	player->clearPartyInvitations();

	if (player->getParty())
		player->getParty()->leave(player);

	return true;
}

void Game::changeLight(const Creature* creature)
{
	SpectatorVec list;
	getSpectators(list, creature->getPosition(), true, true);
	for (Creature* spectator : list)
	{
		Player* tmpPlayer = spectator->getPlayer();
		if (tmpPlayer && !tmpPlayer->hasCustomFlag(PlayerCustomFlag_HasFullLight))
			tmpPlayer->sendCreatureLight(creature);
	}
}

bool Game::combatBlockHit(CombatType_t combatType, Creature* attacker, Creature* target, int32_t& healthChange, bool checkDefense,
	bool checkArmor, bool field, bool element)
{
	if (healthChange > 0)
		return false;

	const Position& targetPos = target->getPosition();
	SpectatorVec list;
	getSpectators(list, targetPos, true, true);
	if (Combat::canDoCombat(attacker, target, true) != RET_NOERROR)
	{
		if (!element)
			addMagicEffect(list, targetPos, MAGIC_EFFECT_POFF, target->isGhost());

		return true;
	}

	int32_t damage = -healthChange;
	BlockType_t blockType = target->blockHit(attacker, combatType, damage, checkDefense, checkArmor, !field, field, element);

	healthChange = -damage;
	if (blockType == BLOCK_DEFENSE)
	{
		if (!element)
			addMagicEffect(list, targetPos, MAGIC_EFFECT_POFF);

		return true;
	}

	if (blockType == BLOCK_ARMOR)
	{
		if (!element)
			addMagicEffect(list, targetPos, MAGIC_EFFECT_BLOCKHIT);

		return true;
	}

	if (blockType != BLOCK_IMMUNITY)
		return false;

	if (element)
		return true;

	MagicEffect_t effect = MAGIC_EFFECT_NONE;
	switch (combatType)
	{
		case COMBAT_UNDEFINEDDAMAGE:
			break;
		case COMBAT_ENERGYDAMAGE:
		case COMBAT_FIREDAMAGE:
		case COMBAT_PHYSICALDAMAGE:
		case COMBAT_ICEDAMAGE:
		case COMBAT_DEATHDAMAGE:
		case COMBAT_EARTHDAMAGE:
		case COMBAT_HOLYDAMAGE:
			effect = MAGIC_EFFECT_BLOCKHIT;
			break;
		default:
			effect = MAGIC_EFFECT_POFF;
			break;
	}

	addMagicEffect(list, targetPos, effect);
	return true;
}

bool Game::combatChangeHealth(CombatType_t combatType, Creature* attacker, Creature* target, int32_t healthChange, MagicEffect_t hitEffect,
	Color_t hitColor, bool force)
{
	CombatParams params;
	params.effects.hit = hitEffect;
	params.effects.color = hitColor;
	params.combatType = combatType;
	return combatChangeHealth(params, attacker, target, healthChange, force);
}

bool Game::combatChangeHealth(const CombatParams& params, Creature* attacker, Creature* target, int32_t healthChange, bool force)
{
	if (!target)
		return false;

	const Position& targetPos = target->getPosition();

	if (healthChange > 0)
	{
		if (!force && target->getHealth() <= 0)
			return false;

		bool deny = false;

		CreatureEventList statsChangeEvents = target->getCreatureEvents(CREATURE_EVENT_STATSCHANGE);

		for (CreatureEvent* event : statsChangeEvents)
		{
			if (!event->executeStatsChange(target, attacker, STATSCHANGE_HEALTHGAIN, params.combatType, healthChange))
			{
				deny = true;
			}

			if (target->isRemoved())
				return false;
		}

		if (deny)
			return false;

		const int32_t oldHealth = target->getHealth();

		target->gainHealth(attacker, healthChange);

		if (oldHealth != target->getHealth() && g_config.getBool(ConfigManager::SHOW_HEALTH_CHANGE) && !target->isGhost() &&
			(g_config.getBool(ConfigManager::SHOW_HEALTH_CHANGE_MONSTER) || !target->getMonster()))
		{
			SpectatorVec list;
			getSpectators(list, targetPos, true, true);

			if (params.combatType != COMBAT_HEALING)
			{
				addMagicEffect(list, targetPos, MAGIC_EFFECT_WRAPS_BLUE);
			}

			SpectatorVec textList;

			for (Creature* spectator : list)
			{
				if (!spectator->getPlayer())
					continue;

				if (spectator != attacker && spectator != target && spectator->getPosition().z == target->getPosition().z)
				{
					textList.insert(spectator);
				}
			}

			healthChange = target->getHealth() - oldHealth;
			const std::string plural = healthChange != 1 ? "s." : ".";

			std::ostringstream message;

			char buffer[20];
			std::snprintf(buffer, sizeof(buffer), "+%d", healthChange);

			addAnimatedText(list, targetPos, COLOR_MAYABLUE, buffer);

			if (!textList.empty())
			{
				if (!attacker)
				{
					message << ucfirst(target->getNameDescription()) << " is healed for " << healthChange << " hitpoint" << plural;
				}
				else if (attacker != target)
				{
					message << ucfirst(attacker->getNameDescription()) << " heals " << target->getNameDescription() << " for "
						<< healthChange << " hitpoint" << plural;
				}
				else
				{
					message << ucfirst(attacker->getNameDescription()) << " heals ";

					if (Player* attackerPlayer = attacker->getPlayer())
					{
						message << (attackerPlayer->getSex(false) == PLAYERSEX_FEMALE ? "herself" : "himself") << " for " << healthChange
							<< " hitpoint" << plural;
					}
					else
					{
						message << "itself for " << healthChange << " hitpoint" << plural;
					}
				}

				addStatsMessage(textList, MSG_HEALED_OTHERS, message.str(), targetPos);

				message.str("");
				message.clear();
			}

			Player* player = nullptr;

			if (attacker && (player = attacker->getPlayer()))
			{
				if (attacker != target)
				{
					message << "You healed " << target->getNameDescription() << " for " << healthChange << " hitpoint" << plural;
				}
				else
				{
					message << "You healed yourself for " << healthChange << " hitpoint" << plural;
				}

				player->sendStatsMessage(MSG_HEALED, message.str(), targetPos);

				message.str("");
				message.clear();
			}

			if ((player = target->getPlayer()) && attacker != target)
			{
				if (attacker)
				{
					message << ucfirst(attacker->getNameDescription()) << " heals you for " << healthChange << " hitpoint" << plural;
				}
				else
				{
					message << "You are healed for " << healthChange << " hitpoint" << plural;
				}

				player->sendStatsMessage(MSG_HEALED, message.str(), targetPos);
			}
		}

		return true;
	}

	SpectatorVec list;
	getSpectators(list, targetPos, true, true);

	if (target->getHealth() < 1 || Combat::canDoCombat(attacker, target, true) != RET_NOERROR)
	{
		addMagicEffect(list, targetPos, MAGIC_EFFECT_POFF);

		return true;
	}

	int32_t damage = std::max<int32_t>(0, -healthChange);

	int32_t elementDamage = 0;

	if (params.element.damage && params.element.type != COMBAT_NONE)
	{
		elementDamage = std::max<int32_t>(0, -params.element.damage);
	}

	Player* attackerPlayer = attacker ? attacker->getPlayer() : nullptr;

	if (attackerPlayer && g_config.getBool(ConfigManager::RESET_SYSTEM_ENABLE))
	{
		const double damageMultiplier = attackerPlayer->getDamageMultiplier();

		damage = std::max<int32_t>(0, static_cast<int32_t>(damage * damageMultiplier));

		elementDamage = std::max<int32_t>(0, static_cast<int32_t>(elementDamage * damageMultiplier));
	}

	if (damage <= 0 && elementDamage <= 0)
		return true;

	if (target->hasCondition(CONDITION_MANASHIELD) && params.combatType != COMBAT_UNDEFINEDDAMAGE)
	{
		const int32_t combinedDamage = damage + elementDamage;

		const int32_t manaDamage = std::min(target->getMana(), combinedDamage);

		int32_t remainingDamage = combinedDamage - manaDamage;

		damage = std::min(damage, remainingDamage);

		remainingDamage -= damage;

		elementDamage = std::min(elementDamage, remainingDamage);

		if (manaDamage > 0 && combatChangeMana(attacker, target, -manaDamage, params.combatType, true))
		{
			addMagicEffect(list, targetPos, MAGIC_EFFECT_LOSE_ENERGY);
		}
	}

	if (g_config.getBool(ConfigManager::CRITICALANDDODGE))
	{
		if (Player* targetPlayer = target->getPlayer())
		{
			std::string dodgeValue = "-1";

			if (targetPlayer->getStorage(STORAGE_DODGE, dodgeValue) && !dodgeValue.empty())
			{
				const int32_t dodgeChance = std::max<int32_t>(0, std::stoi(dodgeValue));

				if (dodgeChance > random_range(0, 1000))
				{
					damage = 0;
					elementDamage = 0;

					addAnimatedText(targetPos, COLOR_LIGHTGREEN, "Dodge!");
				}
			}
		}
	}

	int32_t totalDamage = damage + elementDamage;

	if (totalDamage <= 0)
		return true;

	totalDamage = std::min(target->getHealth(), totalDamage);

	damage = std::min(damage, totalDamage);

	elementDamage = std::min(elementDamage, totalDamage - damage);

	bool deny = false;

	CreatureEventList statsChangeEvents = target->getCreatureEvents(CREATURE_EVENT_STATSCHANGE);

	for (CreatureEvent* event : statsChangeEvents)
	{
		if (!event->executeStatsChange(target, attacker, STATSCHANGE_HEALTHLOSS, params.combatType, totalDamage))
		{
			deny = true;
		}

		if (target->isRemoved())
			return false;
	}

	if (deny)
		return false;

	const Position creaturePos = target->getPosition();

	if (damage > 0)
	{
		target->drainHealth(attacker, params.combatType, damage);
	}

	if (elementDamage > 0)
	{
		target->drainHealth(attacker, params.element.type, elementDamage);
	}

	if (target->getPosition() != creaturePos)
	{
		SpectatorVec newList;

		getSpectators(newList, targetPos, true, true);

		addCreatureHealth(newList, target);
	}
	else
	{
		addCreatureHealth(list, target);
	}

	Color_t textColor = COLOR_NONE;
	MagicEffect_t magicEffect = MAGIC_EFFECT_NONE;

	if (params.combatType == COMBAT_PHYSICALDAMAGE)
	{
		Item* splash = nullptr;

		switch (target->getRace())
		{
			case RACE_VENOM:
			{
				textColor = COLOR_LIGHTGREEN;
				magicEffect = MAGIC_EFFECT_POISON;

				splash = Item::CreateItem(ITEM_SMALLSPLASH, FLUID_GREEN);

				break;
			}

			case RACE_BLOOD:
			{
				textColor = COLOR_RED;
				magicEffect = MAGIC_EFFECT_DRAW_BLOOD;

				splash = Item::CreateItem(ITEM_SMALLSPLASH, FLUID_BLOOD);

				break;
			}

			case RACE_UNDEAD:
			{
				textColor = COLOR_GREY;
				magicEffect = MAGIC_EFFECT_HIT_AREA;
				break;
			}

			case RACE_FIRE:
			{
				textColor = COLOR_ORANGE;
				magicEffect = MAGIC_EFFECT_DRAW_BLOOD;
				break;
			}

			case RACE_ENERGY:
			{
				textColor = COLOR_PURPLE;
				magicEffect = MAGIC_EFFECT_PURPLEENERGY;
				break;
			}

			default:
				break;
		}

		if (splash)
		{
			if (internalAddItem(nullptr, target->getTile(), splash, INDEX_WHEREEVER, FLAG_NOLIMIT) == RET_NOERROR)
			{
				startDecay(splash);
			}
			else
			{
				delete splash;
			}
		}
	}
	else
	{
		getCombatDetails(params.combatType, magicEffect, textColor);
	}

	if (magicEffect != MAGIC_EFFECT_UNKNOWN)
		addMagicEffect(list, targetPos, magicEffect);

	if (textColor < COLOR_NONE && magicEffect < MAGIC_EFFECT_NONE)
	{
		SpectatorVec textList;

		if (target->getPosition() != creaturePos)
		{
			SpectatorVec newList;

			getSpectators(newList, targetPos, true, true);

			addMagicEffect(newList, targetPos, magicEffect);

			for (Creature* spectator : newList)
			{
				if (!spectator->getPlayer())
					continue;

				if (spectator != attacker && spectator != target && spectator->getPosition().z == target->getPosition().z)
				{
					textList.insert(spectator);
				}
			}
		}
		else
		{
			addMagicEffect(list, targetPos, magicEffect);

			for (Creature* spectator : list)
			{
				if (!spectator->getPlayer())
					continue;

				if (spectator != attacker && spectator != target && spectator->getPosition().z == target->getPosition().z)
				{
					textList.insert(spectator);
				}
			}
		}

		MessageDetails* details = new MessageDetails(damage, textColor);

		if (elementDamage > 0)
		{
			Color_t elementColor = COLOR_NONE;
			MagicEffect_t elementEffect = MAGIC_EFFECT_NONE;

			getCombatDetails(params.element.type, elementEffect, elementColor);

			details->sub = new MessageDetails(elementDamage, elementColor);

			if (target->getPosition() != creaturePos)
			{
				SpectatorVec newList;

				getSpectators(newList, targetPos, true, true);

				addMagicEffect(newList, targetPos, elementEffect);
			}
			else
			{
				addMagicEffect(list, targetPos, elementEffect);
			}
		}

		std::ostringstream message;

		const std::string plural = totalDamage != 1 ? "s" : "";

		if (!textList.empty())
		{
			if (!attacker)
			{
				message << ucfirst(target->getNameDescription()) << " loses " << totalDamage << " hitpoint" << plural << ".";
			}
			else if (attacker != target)
			{
				message << ucfirst(target->getNameDescription()) << " loses " << totalDamage << " hitpoint" << plural
					<< " due to an attack by " << attacker->getNameDescription() << ".";
			}
			else
			{
				message << ucfirst(target->getNameDescription()) << " loses " << totalDamage << " hitpoint" << plural
					<< " due to a self attack.";
			}

			addStatsMessage(textList, MSG_DAMAGE_OTHERS, message.str(), targetPos, details);

			message.str("");
			message.clear();
		}

		Player* player = nullptr;

		if (attacker && (player = attacker->getPlayer()))
		{
			if (attacker != target)
			{
				message << ucfirst(target->getNameDescription()) << " loses " << totalDamage << " hitpoint" << plural
					<< " due to your attack.";
			}
			else
			{
				message << "You lose " << totalDamage << " hitpoint" << plural << " due to your attack.";
			}

			player->sendStatsMessage(MSG_DAMAGE_DEALT, message.str(), targetPos, details);

			message.str("");
			message.clear();
		}

		if ((player = target->getPlayer()) && attacker != target)
		{
			if (attacker)
			{
				message << "You lose " << totalDamage << " hitpoint" << plural << " due to an attack by " << attacker->getNameDescription()
					<< ".";
			}
			else
			{
				message << "You lose " << totalDamage << " hitpoint" << plural << ".";
			}

			player->sendStatsMessage(MSG_DAMAGE_RECEIVED, message.str(), targetPos, details);
		}

		delete details->sub;
		delete details;
	}

	return true;
}

bool Game::combatChangeMana(Creature* attacker, Creature* target, int32_t manaChange, CombatType_t combatType, bool inherited)
{
	if (!target)
		return false;

	const Position& targetPos = target->getPosition();

	if (manaChange > 0)
	{
		if (target->getHealth() <= 0)
			return false;

		bool deny = false;

		CreatureEventList statsChangeEvents = target->getCreatureEvents(CREATURE_EVENT_STATSCHANGE);

		for (CreatureEvent* event : statsChangeEvents)
		{
			if (!event->executeStatsChange(target, attacker, STATSCHANGE_MANAGAIN, COMBAT_HEALING, manaChange))
			{
				deny = true;
			}

			if (target->isRemoved())
				return false;
		}

		if (deny)
			return false;

		const int32_t oldMana = target->getMana();

		target->changeMana(manaChange);

		manaChange = target->getMana() - oldMana;

		if (manaChange <= 0)
			return true;

		if (g_config.getBool(ConfigManager::SHOW_MANA_CHANGE) && !target->isGhost() &&
			(g_config.getBool(ConfigManager::SHOW_MANA_CHANGE_MONSTER) || !target->getMonster()))
		{
			SpectatorVec list;

			getSpectators(list, targetPos, true, true);

			SpectatorVec textList;

			for (Creature* spectator : list)
			{
				if (!spectator->getPlayer())
					continue;

				if (spectator != attacker && spectator != target && spectator->getPosition().z == target->getPosition().z)
				{
					textList.insert(spectator);
				}
			}

			char buffer[20];

			std::snprintf(buffer, sizeof(buffer), "+%d", manaChange);

			addAnimatedText(list, targetPos, COLOR_DARKPURPLE, buffer);

			const std::string plural = manaChange != 1 ? "s." : ".";

			std::ostringstream message;

			if (!textList.empty())
			{
				if (!attacker)
				{
					message << ucfirst(target->getNameDescription()) << " is regenerated with " << manaChange << " mana" << plural;
				}
				else if (attacker != target)
				{
					message << ucfirst(attacker->getNameDescription()) << " regenerates " << target->getNameDescription() << " with "
						<< manaChange << " mana" << plural;
				}
				else
				{
					message << ucfirst(attacker->getNameDescription()) << " regenerates ";

					if (Player* attackerPlayer = attacker->getPlayer())
					{
						message << (attackerPlayer->getSex(false) == PLAYERSEX_FEMALE ? "herself" : "himself") << " with " << manaChange
							<< " mana" << plural;
					}
					else
					{
						message << "itself with " << manaChange << " mana" << plural;
					}
				}

				addStatsMessage(textList, MSG_HEALED_OTHERS, message.str(), targetPos);

				message.str("");
				message.clear();
			}

			Player* player = nullptr;

			if (attacker && (player = attacker->getPlayer()))
			{
				if (attacker != target)
				{
					message << "You regenerate " << target->getNameDescription() << " with " << manaChange << " mana" << plural;
				}
				else
				{
					message << "You regenerate yourself with " << manaChange << " mana" << plural;
				}

				player->sendStatsMessage(MSG_HEALED, message.str(), targetPos, nullptr);

				message.str("");
				message.clear();
			}

			if ((player = target->getPlayer()) && attacker != target)
			{
				if (attacker)
				{
					message << ucfirst(attacker->getNameDescription()) << " regenerates you with " << manaChange << " mana" << plural;
				}
				else
				{
					message << "You are regenerated with " << manaChange << " mana" << plural;
				}

				player->sendStatsMessage(MSG_HEALED, message.str(), targetPos, nullptr);
			}
		}

		return true;
	}

	if (!inherited && Combat::canDoCombat(attacker, target, true) != RET_NOERROR)
	{
		SpectatorVec list;

		getSpectators(list, targetPos, true, true);

		addMagicEffect(list, targetPos, MAGIC_EFFECT_POFF);

		return false;
	}

	const int32_t healedMana = manaChange;
	const std::string plural = healedMana != 1 ? "s" : "";

	const int64_t requestedLoss = -static_cast<int64_t>(manaChange);

	const int32_t manaLoss = static_cast<int32_t>(std::min<int64_t>(target->getMana(), std::max<int64_t>(0, requestedLoss)));

	if (manaLoss <= 0)
		return true;

	bool deny = false;

	CreatureEventList statsChangeEvents = target->getCreatureEvents(CREATURE_EVENT_STATSCHANGE);

	for (CreatureEvent* event : statsChangeEvents)
	{
		if (!event->executeStatsChange(target, attacker, STATSCHANGE_MANALOSS, combatType, manaLoss))
		{
			deny = true;
		}

		if (target->isRemoved())
			return false;
	}

	if (deny)
		return false;

	target->drainMana(attacker, combatType, manaLoss);

	SpectatorVec list;

	getSpectators(list, targetPos, true, true);

	SpectatorVec textList;

	for (Creature* spectator : list)
	{
		if (!spectator->getPlayer())
			continue;

		if (spectator != attacker && spectator != target && spectator->getPosition().z == target->getPosition().z)
		{
			textList.insert(spectator);
		}
	}

	std::ostringstream message;

	MessageDetails details(manaLoss, COLOR_BLUE);

	if (!textList.empty())
	{
		if (!attacker)
		{
			message << ucfirst(target->getNameDescription()) << " loses " << manaLoss << " mana.";
		}
		else if (attacker != target)
		{
			message << ucfirst(target->getNameDescription()) << " loses " << manaLoss << " mana due to an attack by "
				<< attacker->getNameDescription() << ".";
		}
		else
		{
			message << ucfirst(target->getNameDescription()) << " loses " << manaLoss << " mana due to a self attack.";
		}

		addStatsMessage(textList, MSG_DAMAGE_OTHERS, message.str(), targetPos, &details);

		message.str("");
		message.clear();
	}

	Player* player = nullptr;

	if (attacker && (player = attacker->getPlayer()))
	{
		if (attacker != target)
		{
			message << ucfirst(target->getNameDescription()) << " loses " << manaLoss << " mana due to your attack.";
		}
		else
		{
			message << "You lose " << manaLoss << " mana due to your attack.";
		}

		player->sendStatsMessage(MSG_DAMAGE_DEALT, message.str(), targetPos, &details);

		message.str("");
		message.clear();
	}

	if ((player = target->getPlayer()) && attacker != target)
	{
		if (attacker)
		{
			message << "You lose " << manaLoss << " mana due to an attack by " << attacker->getNameDescription() << ".";
		}
		else
		{
			message << "You lose " << manaLoss << " mana.";
		}

		player->sendStatsMessage(MSG_DAMAGE_RECEIVED, message.str(), targetPos, &details);
	}

	return true;
}

void Game::addCreatureHealth(const Creature* target)
{
	SpectatorVec list;
	getSpectators(list, target->getPosition(), true, true);
	for (Creature* spectator : list)
	{
		if (Player* sp = spectator->getPlayer())
			sp->sendCreatureHealth(target);
	}
}

void Game::addCreatureHealth(const SpectatorVec& list, const Creature* target)
{
	Player* player = nullptr;
	for (auto it = list.begin(); it != list.end(); ++it)
	{
		if ((player = (*it)->getPlayer()))
			player->sendCreatureHealth(target);
	}
}

void Game::addCreatureSquare(const Creature* target, uint8_t squareColor)
{
	SpectatorVec list;
	getSpectators(list, target->getPosition(), true, true);
	addCreatureSquare(list, target, squareColor);
}

void Game::addCreatureSquare(const SpectatorVec& list, const Creature* target, uint8_t squareColor)
{
	Player* player = nullptr;
	for (auto it = list.begin(); it != list.end(); ++it)
	{
		if ((player = (*it)->getPlayer()))
			player->sendCreatureSquare(target, squareColor);
	}
}

void Game::addAnimatedText(const Position& pos, uint8_t textColor, const std::string& text)
{
	SpectatorVec list;
	getSpectators(list, pos, true, true);
	addAnimatedText(list, pos, textColor, text);
}

void Game::addAnimatedText(const SpectatorVec& list, const Position& pos, uint8_t textColor, const std::string& text)
{
	Player* player = nullptr;
	for (auto it = list.begin(); it != list.end(); ++it)
	{
		if ((player = (*it)->getPlayer()))
			player->sendAnimatedText(pos, textColor, text);
	}
}

#ifdef __EXTENDED_MAGIC_EFFECTS__
void Game::addMagicEffect(const Position& pos, uint16_t effect, bool ghostMode)
{
	if (ghostMode)
		return;

	SpectatorVec list;
	map->getSpectators(list, pos, true, true);
	addMagicEffect(list, pos, effect);
}

void Game::addMagicEffect(const SpectatorVec& list, const Position& pos, uint16_t effect, bool ghostMode)
{
	if (ghostMode)
		return;

	Player* player = nullptr;
	for (auto it = list.begin(); it != list.end(); ++it)
	{
		if ((player = (*it)->getPlayer()))
			player->sendMagicEffect(pos, effect);
	}
}
#else
void Game::addMagicEffect(const Position& pos, uint8_t effect, bool ghostMode)
{
	if (ghostMode)
		return;

	SpectatorVec list;
	map->getSpectators(list, pos, true, true);
	addMagicEffect(list, pos, effect);
}

void Game::addMagicEffect(const SpectatorVec& list, const Position& pos, uint8_t effect, bool ghostMode)
{
	if (ghostMode)
		return;

	Player* player = nullptr;
	for (auto it = list.begin(); it != list.end(); ++it)
	{
		if ((player = (*it)->getPlayer()))
			player->sendMagicEffect(pos, effect);
	}
}
#endif

#ifdef __EXTENDED_DISTANCE_SHOOT__
void Game::addDistanceEffect(const Position& fromPos, const Position& toPos, uint16_t effect)
{
	SpectatorVec list;
	getSpectators(list, fromPos, false, true);
	getSpectators(list, toPos, false, true);
	addDistanceEffect(list, fromPos, toPos, effect);
}

void Game::addDistanceEffect(const SpectatorVec& list, const Position& fromPos, const Position& toPos, uint16_t effect)
{
	Player* player = nullptr;
	for (auto it = list.begin(); it != list.end(); ++it)
	{
		if ((player = (*it)->getPlayer()))
			player->sendDistanceShoot(fromPos, toPos, effect);
	}
}
#else
void Game::addDistanceEffect(const Position& fromPos, const Position& toPos, uint8_t effect)
{
	SpectatorVec list;
	getSpectators(list, fromPos, false, true);
	getSpectators(list, toPos, false, true);
	addDistanceEffect(list, fromPos, toPos, effect);
}

void Game::addDistanceEffect(const SpectatorVec& list, const Position& fromPos, const Position& toPos, uint8_t effect)
{
	Player* player = nullptr;
	for (auto it = list.begin(); it != list.end(); ++it)
	{
		if ((player = (*it)->getPlayer()))
			player->sendDistanceShoot(fromPos, toPos, effect);
	}
}
#endif

void Game::addStatsMessage(
	const SpectatorVec& list, MessageClasses mClass, const std::string& message, const Position& pos, MessageDetails* details)
{
	Player* player = nullptr;
	for (auto it = list.begin(); it != list.end(); ++it)
	{
		if ((player = (*it)->getPlayer()))
			player->sendStatsMessage(mClass, message, pos, details);
	}
}

Game::DecayList* Game::findDecayList(const Item* item)
{
	if (std::find(toDecayItems.begin(), toDecayItems.end(), item) != toDecayItems.end())
		return &toDecayItems;
	for (DecayList& list : decayItems)
	{
		if (std::find(list.begin(), list.end(), item) != list.end())
			return &list;
	}
	return nullptr;
}

void Game::startDecay(Item* item)
{
	if (!item || !item->canDecay() || item->getDecaying() == DECAYING_TRUE)
		return;

	if (item->getDuration() > 0)
	{
		item->addRef();
		item->setDecaying(DECAYING_TRUE);
		toDecayItems.push_back(item);
	}
	else
	{
		internalDecayItem(item);
	}
}

void Game::internalDecayItem(Item* item)
{
	const ItemType& it = Item::items.getItemType(item->getID());
	if (it.decayTo)
	{
		Item* newItem = transformItem(item, it.decayTo);
		startDecay(newItem);
	}
	else
	{
		ReturnValue ret = internalRemoveItem(nullptr, item);
		if (ret != RET_NOERROR)
			std::clog << "> DEBUG: internalDecayItem failed, error code: " << static_cast<int32_t>(ret) << ", item id: " << item->getID()
				<< std::endl;
	}
}

void Game::checkDecay()
{
	auto check = [this]()
	{
		checkDecay();
	};
	checkDecayEvent = g_scheduler.addEvent(createSchedulerTask(EVENT_DECAYINTERVAL, std::move(check)));

	size_t bucket = (lastBucket + 1) % EVENT_DECAYBUCKETS;
	for (auto it = decayItems[bucket].begin(); it != decayItems[bucket].end();)
	{
		Item* item = *it;

		if (!item)
		{
			it = decayItems[bucket].erase(it);
			continue;
		}

		if (!item->canDecay())
		{
			item->setDecaying(DECAYING_FALSE);
			freeThing(item);
			it = decayItems[bucket].erase(it);
			continue;
		}

		int32_t duration = item->getDuration();
		int32_t decreaseTime = std::min<int32_t>(EVENT_DECAYINTERVAL * EVENT_DECAYBUCKETS, duration);
		duration -= decreaseTime;
		item->decreaseDuration(decreaseTime);

		if (duration <= 0)
		{
			it = decayItems[bucket].erase(it);
			internalDecayItem(item);
			freeThing(item);
		}
		else if (duration < EVENT_DECAYINTERVAL * EVENT_DECAYBUCKETS)
		{
			it = decayItems[bucket].erase(it);
			size_t newBucket = (bucket + ((duration + EVENT_DECAYINTERVAL / 2) / 1000)) % EVENT_DECAYBUCKETS;
			if (newBucket == bucket)
			{
				internalDecayItem(item);
				freeThing(item);
			}
			else
			{
				decayItems[newBucket].push_back(item);
			}
		}
		else
		{
			++it;
		}
	}

	lastBucket = bucket;
	cleanup();
}

void Game::checkLight()
{
	auto check = [this]()
	{
		checkLight();
	};
	checkLightEvent = g_scheduler.addEvent(createSchedulerTask(EVENT_LIGHTINTERVAL, std::move(check)));

	lightHour = lightHour + lightHourDelta;
	if (lightHour > 1440)
		lightHour -= 1440;

	if (std::abs(lightHour - SUNRISE) < 2 * lightHourDelta)
		lightState = LIGHT_STATE_SUNRISE;
	else if (std::abs(lightHour - SUNSET) < 2 * lightHourDelta)
		lightState = LIGHT_STATE_SUNSET;

	int32_t newLightLevel = lightLevel;
	bool lightChange = false;
	switch (lightState)
	{
		case LIGHT_STATE_SUNRISE:
		{
			newLightLevel += (LIGHT_LEVEL_DAY - LIGHT_LEVEL_NIGHT) / 30;
			lightChange = true;
			break;
		}
		case LIGHT_STATE_SUNSET:
		{
			newLightLevel -= (LIGHT_LEVEL_DAY - LIGHT_LEVEL_NIGHT) / 30;
			lightChange = true;
			break;
		}
		default:
			break;
	}

	if (newLightLevel <= LIGHT_LEVEL_NIGHT)
	{
		lightLevel = LIGHT_LEVEL_NIGHT;
		lightState = LIGHT_STATE_NIGHT;
	}
	else if (newLightLevel >= LIGHT_LEVEL_DAY)
	{
		lightLevel = LIGHT_LEVEL_DAY;
		lightState = LIGHT_STATE_DAY;
	}
	else
		lightLevel = newLightLevel;

	if (lightChange)
	{
		LightInfo lightInfo;
		getWorldLightInfo(lightInfo);
		for (auto it = Player::autoList.begin(); it != Player::autoList.end(); ++it)
		{
			if (!it->second->hasCustomFlag(PlayerCustomFlag_HasFullLight))
				it->second->sendWorldLight(lightInfo);
		}
	}
}

void Game::checkWars()
{
	IOGuild::getInstance()->checkWars();
	if (checkEndingWars)
	{
		checkEndingWars = false;
		IOGuild::getInstance()->checkEndingWars();
	}
	else
		checkEndingWars = true;

	auto check = [this]()
	{
		checkWars();
	};
	checkWarsEvent = g_scheduler.addEvent(createSchedulerTask(EVENT_WARSINTERVAL, std::move(check)));
}

void Game::getWorldLightInfo(LightInfo& lightInfo)
{
	lightInfo.level = lightLevel;
	lightInfo.color = 0xD7;
}

bool Game::cancelRuleViolation(Player* player)
{
	auto it = ruleViolations.find(player->getID());
	if (it == ruleViolations.end())
		return false;

	std::shared_ptr<RuleViolation> rvr = it->second;

	Player* gamemaster = rvr->gamemaster;
	if (!rvr->isOpen && gamemaster)
	{
		gamemaster->sendRuleViolationCancel(player->getName());
	}
	else if (ChatChannel* channel = g_chat.getChannelById(CHANNEL_RVR))
	{
		UsersMap tmpMap = channel->getUsers();
		for (auto tit = tmpMap.begin(); tit != tmpMap.end(); ++tit)
		{
			tit->second->sendRemoveReport(player->getName());
		}
	}

	ruleViolations.erase(it);
	return true;
}

bool Game::closeRuleViolation(Player* player)
{
	auto it = ruleViolations.find(player->getID());
	if (it == ruleViolations.end())
		return false;

	ruleViolations.erase(it);
	player->sendLockRuleViolation();
	if (ChatChannel* channel = g_chat.getChannelById(CHANNEL_RVR))
	{
		UsersMap tmpMap = channel->getUsers();
		for (auto tit = tmpMap.begin(); tit != tmpMap.end(); ++tit)
			tit->second->sendRemoveReport(player->getName());
	}

	return true;
}

void Game::updateCreatureSkull(Creature* creature)
{
	SpectatorVec list;
	getSpectators(list, creature->getPosition(), true, true);
	for (Creature* spectator : list)
	{
		if (Player* sp = spectator->getPlayer())
			sp->sendCreatureSkull(creature);
	}
}

void Game::updateCreatureShield(Creature* creature)
{
	SpectatorVec list;
	getSpectators(list, creature->getPosition(), true, true);
	for (Creature* spectator : list)
	{
		if (Player* sp = spectator->getPlayer())
			sp->sendCreatureShield(creature);
	}
}

void Game::updateCreatureEmblem(Creature* creature)
{
	SpectatorVec list;
	getSpectators(list, creature->getPosition(), true, true);
	for (Creature* spectator : list)
	{
		if (Player* sp = spectator->getPlayer())
			sp->sendCreatureEmblem(creature);
	}
}

void Game::updateCreatureWalkthrough(Creature* creature)
{
	SpectatorVec list;
	getSpectators(list, creature->getPosition(), true, true);
	for (Creature* spectator : list)
	{
		if (Player* sp = spectator->getPlayer())
			sp->sendCreatureWalkthrough(creature, sp->canWalkthroughEx(creature));
	}
}

bool Game::playerInviteToParty(uint32_t playerId, uint32_t invitedId)
{
	Player* player = getPlayerByID(playerId);
	if (!player || player->isRemoved())
		return false;

	if (playerId == invitedId)
		return false;

	if (player->hasCondition(CONDITION_EXHAUST, EXHAUST_PARTY))
	{
		player->sendTextMessage(MSG_STATUS_SMALL, "You have a few seconds to invite a player to the party.");
		return false;
	}

	if (Condition* conditionparty = Condition::createCondition(CONDITIONID_DEFAULT, CONDITION_EXHAUST, 1000, 0, false, EXHAUST_PARTY))
		player->addCondition(conditionparty);

	Player* invitedPlayer = getPlayerByID(invitedId);
	if (!invitedPlayer || invitedPlayer->isRemoved() || invitedPlayer->isInviting(player))
		return false;

	if (invitedPlayer->getParty())
	{
		char buffer[90];
		std::snprintf(buffer, sizeof(buffer), "%s is already in a party.", invitedPlayer->getName().c_str());
		player->sendTextMessage(MSG_PARTY, buffer);
		return false;
	}

	Party* party = player->getParty();
	if (!party)
		party = new Party(player);

	return party->getLeader() == player && party->invitePlayer(invitedPlayer);
}

bool Game::playerJoinParty(uint32_t playerId, uint32_t leaderId)
{
	Player* player = getPlayerByID(playerId);
	if (!player || player->isRemoved())
		return false;

	if (player->hasCondition(CONDITION_EXHAUST, EXHAUST_PARTY))
	{
		player->sendTextMessage(MSG_STATUS_SMALL, "You have a few seconds before joining a party again.");
		return false;
	}

	if (Condition* conditionparty = Condition::createCondition(CONDITIONID_DEFAULT, CONDITION_EXHAUST, 1000, 0, false, EXHAUST_PARTY))
		player->addCondition(conditionparty);

	Player* leader = getPlayerByID(leaderId);
	if (!leader || leader->isRemoved() || !leader->isInviting(player))
		return false;

	if (!player->getParty())
		return leader->getParty()->join(player);

	player->sendTextMessage(MSG_PARTY, "You are already in a party.");
	return false;
}

bool Game::playerRevokePartyInvitation(uint32_t playerId, uint32_t invitedId)
{
	Player* player = getPlayerByID(playerId);
	if (!player || player->isRemoved() || !player->getParty() || player->getParty()->getLeader() != player)
		return false;

	Player* invitedPlayer = getPlayerByID(invitedId);
	if (!invitedPlayer || invitedPlayer->isRemoved() || !player->isInviting(invitedPlayer))
		return false;

	player->getParty()->revokeInvitation(invitedPlayer);
	return true;
}

bool Game::playerPassPartyLeadership(uint32_t playerId, uint32_t newLeaderId)
{
	Player* player = getPlayerByID(playerId);
	if (!player || player->isRemoved() || !player->getParty() || player->getParty()->getLeader() != player)
		return false;

	if (player->hasCondition(CONDITION_EXHAUST, EXHAUST_PARTY))
	{
		player->sendTextMessage(MSG_STATUS_SMALL, "You have a few seconds to pass the party's leadership again.");
		return false;
	}

	if (Condition* conditionparty = Condition::createCondition(CONDITIONID_DEFAULT, CONDITION_EXHAUST, 1000, 0, false, EXHAUST_PARTY))
		player->addCondition(conditionparty);

	Player* newLeader = getPlayerByID(newLeaderId);
	if (!newLeader || newLeader->isRemoved() || !newLeader->getParty() || newLeader->getParty() != player->getParty())
		return false;

	return player->getParty()->passLeadership(newLeader);
}

bool Game::playerLeaveParty(uint32_t playerId, bool forced)
{
	Player* player = getPlayerByID(playerId);
	if (!player || player->isRemoved() || !player->getParty() || (player->hasCondition(CONDITION_INFIGHT) && !forced))
		return false;

	return player->getParty()->leave(player);
}

bool Game::playerSharePartyExperience(uint32_t playerId, bool activate)
{
	Player* player = getPlayerByID(playerId);
	if (!player || player->isRemoved())
		return false;

	if (!player->getParty() || (!player->hasFlag(PlayerFlag_NotGainInFight) && player->hasCondition(CONDITION_INFIGHT)))
		return false;

	return player->getParty()->setSharedExperience(player, activate);
}

bool Game::playerReportBug(uint32_t playerId, const std::string& comment)
{
	Player* player = getPlayerByID(playerId);
	if (!player || player->isRemoved())
		return false;

	if (!player->hasFlag(PlayerFlag_CanReportBugs))
		return false;

	CreatureEventList reportBugEvents = player->getCreatureEvents(CREATURE_EVENT_REPORTBUG);
	for (auto& event : reportBugEvents)
		event->executeReportBug(player, comment);

	return true;
}

bool Game::playerReportViolation(uint32_t playerId, ReportType_t type, uint8_t reason, const std::string& name, const std::string& comment,
	const std::string& translation, uint32_t statementId)
{
	Player* player = getPlayerByID(playerId);
	if (!player || player->isRemoved())
		return false;

	CreatureEventList reportViolationEvents = player->getCreatureEvents(CREATURE_EVENT_REPORTVIOLATION);
	for (auto& event : reportViolationEvents)
		event->executeReportViolation(player, type, reason, name, comment, translation, statementId);

	return true;
}

bool Game::playerViolationWindow(uint32_t playerId, const std::string& name, uint8_t reason, ViolationAction_t action,
	const std::string& comment, const std::string& statement, uint32_t statementId, bool ipBanishment)
{
	Player* player = getPlayerByID(playerId);
	if (!player || player->isRemoved())
		return false;

	Group* group = player->getGroup();
	if (!group)
		return false;

	time_t length[3] = {0, 0, 0};
	int32_t pos = 0;
	std::string commentCopy = comment;
	std::string::size_type start = commentCopy.find('{');
	while (start != std::string::npos && pos < 4)
	{
		std::string::size_type end = commentCopy.find('}', start);
		if (end == std::string::npos)
			break;

		std::string data = commentCopy.substr(start + 1, end - start - 1);
		commentCopy = commentCopy.substr(end + 1);

		++pos;
		if (data.empty())
		{
			start = commentCopy.find('{');
			continue;
		}

		if (data == "delete")
		{
			action = ACTION_DELETION;
			start = comment.find('{');
			continue;
		}

		time_t banTime = std::time(nullptr);
		StringVec vec = explodeString(data, ";");
		for (auto& entry : vec)
		{
			StringVec tmp = explodeString(entry, ",");
			uint32_t count = 1;
			if (tmp.size() > 1)
			{
				count = std::atoi(tmp[1].c_str());
				if (!count)
					count = 1;
			}

			if (tmp[0][0] == 's')
				banTime += count;

			if (tmp[0][0] == 'm')
				banTime += count * 60;

			if (tmp[0][0] == 'h')
				banTime += count * 3600;

			if (tmp[0][0] == 'd')
				banTime += count * 86400;

			if (tmp[0][0] == 'w')
				banTime += count * 604800;

			if (tmp[0][0] == 'M')
				banTime += count * 2592000;

			if (tmp[0][0] == 'y')
				banTime += count * 31536000;
		}

		if (action == ACTION_DELETION)
			length[pos - 2] = banTime;
		else
			length[pos - 1] = banTime;

		start = comment.find('{');
	}

	int16_t nameFlags = group->getNameViolationFlags(), statementFlags = group->getStatementViolationFlags();
	if ((ipBanishment && ((nameFlags & IPBAN_FLAG) != IPBAN_FLAG || (statementFlags & IPBAN_FLAG) != IPBAN_FLAG)) ||
		!(nameFlags & (1 << action) || statementFlags & (1 << action)) || reason > group->getViolationReasons())
	{
		player->sendCancel("You do not have authorization for this action.");
		return false;
	}

	uint32_t commentSize = g_config.getNumber(ConfigManager::MAX_VIOLATIONCOMMENT_SIZE);
	if (comment.size() > commentSize)
	{
		char buffer[90];
		std::snprintf(buffer, sizeof(buffer), "The comment may not exceed limit of %d characters.", commentSize);
		player->sendCancel(buffer);
		return false;
	}

	std::string loweredName = name;
	toLowerCaseString(loweredName);
	Player* target = getPlayerByNameEx(loweredName);
	if (!target || loweredName == "account manager")
	{
		player->sendCancel("A player with this name does not exist.");
		return false;
	}

	if (target->hasFlag(PlayerFlag_CannotBeBanned))
	{
		player->sendCancel("You do not have authorization for this action.");
		return false;
	}

	Account account = IOLoginData::getInstance()->loadAccount(target->getAccount(), true);
	enum KickAction
	{
		NONE = 1,
		KICK = 2,
		FULL_KICK = 3,
	} kickAction = FULL_KICK;

	pos = 1;
	switch (action)
	{
		case ACTION_STATEMENT:
		{
			auto it = g_chat.statementMap.find(statementId);
			if (it == g_chat.statementMap.end())
			{
				player->sendCancel("Statement has been already reported.");
				return false;
			}

			IOBan::getInstance()->addStatement(target->getGUID(), reason, comment, player->getGUID(), -1, statement);
			g_chat.statementMap.erase(it);

			kickAction = NONE;
			break;
		}

		case ACTION_NAMEREPORT:
		{
			int64_t banTime = -1;
			PlayerBan_t tmp = (PlayerBan_t)g_config.getNumber(ConfigManager::NAME_REPORT_TYPE);
			if (tmp == PLAYERBAN_BANISHMENT)
			{
				if (!length[0])
					banTime = std::time(nullptr) + g_config.getNumber(ConfigManager::BAN_LENGTH);
				else
					banTime = length[0];
			}

			if (!IOBan::getInstance()->addPlayerBanishment(target->getGUID(), banTime, reason, action, comment, player->getGUID(), tmp))
			{
				player->sendCancel("Player has been already reported.");
				return false;
			}
			else if (tmp == PLAYERBAN_BANISHMENT)
				account.warnings++;

			kickAction = (KickAction)tmp;
			break;
		}

		case ACTION_NOTATION:
		{
			if (!IOBan::getInstance()->addNotation(account.number, reason, comment, player->getGUID(), target->getGUID()))
			{
				player->sendCancel("Unable to perform action.");
				return false;
			}

			if (IOBan::getInstance()->getNotationsCount(account.number) <
				static_cast<uint32_t>(g_config.getNumber(ConfigManager::NOTATIONS_TO_BAN)))
			{
				kickAction = NONE;
				break;
			}

			action = ACTION_BANISHMENT;
		}
		/* fall through */

		case ACTION_BANISHMENT:
		case ACTION_BANREPORT:
		{
			bool deny = action != ACTION_BANREPORT;
			int64_t banTime = -1;
			pos = 2;

			account.warnings++;

			if (account.warnings >= g_config.getNumber(ConfigManager::WARNINGS_TO_DELETION))
				action = ACTION_DELETION;
			else if (length[0])
				banTime = length[0];
			else if (account.warnings >= g_config.getNumber(ConfigManager::WARNINGS_TO_FINALBAN))
				banTime = std::time(nullptr) + g_config.getNumber(ConfigManager::FINALBAN_LENGTH);
			else
				banTime = std::time(nullptr) + g_config.getNumber(ConfigManager::BAN_LENGTH);

			if (!IOBan::getInstance()->addAccountBanishment(
				account.number, banTime, reason, action, comment, player->getGUID(), target->getGUID()))
			{
				account.warnings--;
				player->sendCancel("Account is already banned.");
				return false;
			}

			if (deny)
				break;

			banTime = -1;
			PlayerBan_t tmp = (PlayerBan_t)g_config.getNumber(ConfigManager::NAME_REPORT_TYPE);
			if (tmp == PLAYERBAN_BANISHMENT)
			{
				if (!length[1])
					banTime = std::time(nullptr) + g_config.getNumber(ConfigManager::FINALBAN_LENGTH);
				else
					banTime = length[1];
			}

			IOBan::getInstance()->addPlayerBanishment(target->getGUID(), banTime, reason, action, comment, player->getGUID(), tmp);
			break;
		}

		case ACTION_BANFINAL:
		case ACTION_BANREPORTFINAL:
		{
			bool allow = action == ACTION_BANREPORTFINAL;
			int64_t banTime = -1;

			account.warnings++;

			if (account.warnings >= g_config.getNumber(ConfigManager::WARNINGS_TO_DELETION))
				action = ACTION_DELETION;
			else if (length[0])
				banTime = length[0];
			else
				banTime = std::time(nullptr) + g_config.getNumber(ConfigManager::FINALBAN_LENGTH);

			if (!IOBan::getInstance()->addAccountBanishment(
				account.number, banTime, reason, action, comment, player->getGUID(), target->getGUID()))
			{
				account.warnings--;
				player->sendCancel("Account is already banned.");
				return false;
			}

			if (action != ACTION_DELETION)
				account.warnings += (g_config.getNumber(ConfigManager::WARNINGS_TO_FINALBAN) - 1);

			if (allow)
				IOBan::getInstance()->addPlayerBanishment(target->getGUID(), -1, reason, action, comment, player->getGUID(),
					static_cast<PlayerBan_t>(g_config.getNumber(ConfigManager::NAME_REPORT_TYPE)));

			break;
		}

		case ACTION_DELETION:
		{
			account.warnings++;

			if (!IOBan::getInstance()->addAccountBanishment(
				account.number, -1, reason, ACTION_DELETION, comment, player->getGUID(), target->getGUID()))
			{
				account.warnings--;
				player->sendCancel("Account is currently banned or already deleted.");
				return false;
			}

			break;
		}

		default:
			return false;
	}

	if (ipBanishment && target->getIP())
	{
		if (!length[pos])
			length[pos] = std::time(nullptr) + g_config.getNumber(ConfigManager::IPBAN_LENGTH);

		IOBan::getInstance()->addIpBanishment(target->getIP(), length[pos], reason, comment, player->getGUID(), 0xFFFFFFFF);
	}

	if (kickAction == FULL_KICK)
		IOBan::getInstance()->removeNotations(account.number);

	std::ostringstream ss;
	if (g_config.getBool(ConfigManager::BROADCAST_BANISHMENTS))
		ss << player->getName() << " has";
	else
		ss << "You have";

	ss << " taken the action \"" << getAction(action, ipBanishment) << "\"";
	switch (action)
	{
		case ACTION_NOTATION:
		{
			ss << " (" << (g_config.getNumber(ConfigManager::NOTATIONS_TO_BAN) - IOBan::getInstance()->getNotationsCount(account.number))
				<< " left to banishment)";
			break;
		}
		case ACTION_STATEMENT:
		{
			ss << " for the statement: \"" << statement << "\"";
			break;
		}
		default:
			break;
	}

	ss << " against: " << name << " (Warnings: " << account.warnings << "), with reason: \"" << getReason(reason) << "\", and comment: \""
		<< comment << "\".";

	if (g_config.getBool(ConfigManager::BROADCAST_BANISHMENTS))
		broadcastMessage(ss.str(), MSG_STATUS_WARNING);
	else
		player->sendTextMessage(MSG_STATUS_CONSOLE_RED, ss.str());

	if (target->isVirtual())
	{
		delete target;
		target = nullptr;
	}
	else if (kickAction > NONE)
	{
		char buffer[30];
		std::snprintf(buffer, sizeof(buffer), "You have been %s.", (kickAction > KICK ? "banished" : "namelocked"));
		target->sendTextMessage(MSG_INFO_DESCR, buffer);

		addMagicEffect(target->getPosition(), MAGIC_EFFECT_WRAPS_GREEN);
		auto kickTarget = [this, targetId = target->getID()]()
		{
			kickPlayer(targetId, false);
		};
		g_scheduler.addEvent(createSchedulerTask(1000, std::move(kickTarget)));
	}

	IOLoginData::getInstance()->saveAccount(account);
	return true;
}

void Game::kickPlayer(uint32_t playerId, bool displayEffect)
{
	Player* player = getPlayerByID(playerId);
	if (!player || player->isRemoved())
		return;

	player->kick(displayEffect, true);
}

bool Game::broadcastMessage(const std::string& text, MessageClasses type)
{
	if (g_config.getBool(ConfigManager::DISPLAY_BROADCAST))
		std::clog << "> Broadcasted message: \"" << text << "\"." << std::endl;

	for (auto it = Player::autoList.begin(); it != Player::autoList.end(); ++it)
		it->second->sendTextMessage(type, text);

	return true;
}

Position Game::getClosestFreeTile(Creature* creature, Position pos, bool extended, bool ignoreHouse, bool ignoreBlockItem)
{
	PairVector relList;
	relList.push_back(PositionPair(0, 0));
	relList.push_back(PositionPair(-1, -1));
	relList.push_back(PositionPair(-1, 0));
	relList.push_back(PositionPair(-1, 1));
	relList.push_back(PositionPair(0, -1));
	relList.push_back(PositionPair(0, 1));
	relList.push_back(PositionPair(1, -1));
	relList.push_back(PositionPair(1, 0));
	relList.push_back(PositionPair(1, 1));

	if (extended)
	{
		relList.push_back(PositionPair(-2, 0));
		relList.push_back(PositionPair(0, -2));
		relList.push_back(PositionPair(0, 2));
		relList.push_back(PositionPair(2, 0));
	}

	static std::mt19937 randomGenerator(std::random_device{}());
	std::shuffle(relList.begin() + 1, relList.end(), randomGenerator);

	if (Player* player = creature->getPlayer())
	{
		for (auto it = relList.begin(); it != relList.end(); ++it)
		{
			Tile* tile = map->getTile(Position((pos.x + it->first), (pos.y + it->second), pos.z));
			if (!tile || !tile->ground)
				continue;

			const uint32_t flags = ignoreBlockItem ? FLAG_IGNOREBLOCKITEM : 0;
			ReturnValue ret = tile->__queryAdd(0, player, 1, flags);
			if (ret == RET_NOTENOUGHCAPACITY || (ret == RET_NOTPOSSIBLE && !player->hasCustomFlag(PlayerCustomFlag_CanMoveAnywhere)) ||
				(ret == RET_PLAYERISNOTINVITED && !ignoreHouse))
				continue;

			return tile->getPosition();
		}
	}
	else
	{
		for (auto it = relList.begin(); it != relList.end(); ++it)
		{
			if (Tile* tile = map->getTile(Position((pos.x + it->first), (pos.y + it->second), pos.z)))
			{
				const uint32_t flags = ignoreBlockItem ? FLAG_IGNOREBLOCKITEM : 0;
				if (tile->__queryAdd(0, creature, 1, flags) == RET_NOERROR)
					return tile->getPosition();
			}
		}
	}

	return Position(0, 0, 0);
}

std::string Game::getSearchString(const Position& fromPos, const Position& toPos, bool fromIsCreature, bool toIsCreature)
{
	enum direction_t
	{
		DIR_N,
		DIR_S,
		DIR_E,
		DIR_W,
		DIR_NE,
		DIR_NW,
		DIR_SE,
		DIR_SW
	};

	enum distance_t
	{
		DISTANCE_BESIDE,
		DISTANCE_CLOSE,
		DISTANCE_FAR,
		DISTANCE_VERYFAR
	};

	enum level_t
	{
		LEVEL_HIGHER,
		LEVEL_LOWER,
		LEVEL_SAME
	};

	direction_t direction;
	distance_t distance;
	level_t level;

	int32_t dx = fromPos.x - toPos.x, dy = fromPos.y - toPos.y, dz = fromPos.z - toPos.z;
	if (dz > 0)
		level = LEVEL_HIGHER;
	else if (dz < 0)
		level = LEVEL_LOWER;
	else
		level = LEVEL_SAME;

	if (std::abs(dx) < 5 && std::abs(dy) < 5)
		distance = DISTANCE_BESIDE;
	else
	{
		int32_t tmp = dx * dx + dy * dy;
		if (tmp < 10000)
			distance = DISTANCE_CLOSE;
		else if (tmp < 75625)
			distance = DISTANCE_FAR;
		else
			distance = DISTANCE_VERYFAR;
	}

	float tan;
	if (dx)
		tan = static_cast<float>(dy) / static_cast<float>(dx);
	else
		tan = 10.f;

	if (std::abs(tan) < 0.4142f)
	{
		if (dx > 0)
			direction = DIR_W;
		else
			direction = DIR_E;
	}
	else if (std::abs(tan) < 2.4142f)
	{
		if (tan > 0)
		{
			if (dy > 0)
				direction = DIR_NW;
			else
				direction = DIR_SE;
		}
		else
		{
			if (dx > 0)
				direction = DIR_SW;
			else
				direction = DIR_NE;
		}
	}
	else
	{
		if (dy > 0)
			direction = DIR_N;
		else
			direction = DIR_S;
	}

	std::ostringstream ss;
	switch (distance)
	{
		case DISTANCE_BESIDE:
		{
			switch (level)
			{
				case LEVEL_SAME:
				{
					ss << "is ";
					if (toIsCreature)
						ss << "standing ";

					ss << "next to you";
					break;
				}
				case LEVEL_HIGHER:
				{
					ss << "is above ";
					if (fromIsCreature)
						ss << "you";
					break;
				}
				case LEVEL_LOWER:
				{
					ss << "is below ";
					if (fromIsCreature)
						ss << "you";
					break;
				}
				default:
					break;
			}
			break;
		}
		case DISTANCE_CLOSE:
		{
			switch (level)
			{
				case LEVEL_SAME:
					ss << "is to the";
					break;
				case LEVEL_HIGHER:
					ss << "is on a higher level to the";
					break;
				case LEVEL_LOWER:
					ss << "is on a lower level to the";
					break;
				default:
					break;
			}
			break;
		}
		case DISTANCE_FAR:
			ss << "is far to the";
			break;
		case DISTANCE_VERYFAR:
			ss << "is very far to the";
			break;
		default:
			break;
	}

	if (distance != DISTANCE_BESIDE)
	{
		ss << " ";
		switch (direction)
		{
			case DIR_N:
				ss << "north";
				break;
			case DIR_S:
				ss << "south";
				break;
			case DIR_E:
				ss << "east";
				break;
			case DIR_W:
				ss << "west";
				break;
			case DIR_NE:
				ss << "north-east";
				break;
			case DIR_NW:
				ss << "north-west";
				break;
			case DIR_SE:
				ss << "south-east";
				break;
			case DIR_SW:
				ss << "south-west";
				break;
			default:
				break;
		}
	}

	return ss.str();
}

double Game::getExperienceStage(uint32_t level, double divider)
{
	if (!g_config.getBool(ConfigManager::EXPERIENCE_STAGES))
		return g_config.getDouble(ConfigManager::RATE_EXPERIENCE) * divider;

	if (lastStageLevel && level >= lastStageLevel)
		return stages[lastStageLevel] * divider;

	return stages[level] * divider;
}

bool Game::loadExperienceStages()
{
	if (!g_config.getBool(ConfigManager::EXPERIENCE_STAGES))
	{
		if (!stages.empty())
			stages.clear();

		return true;
	}

	pugi::xml_document doc;
	if (!doc.load_file(getFilePath(FILE_TYPE_XML, "stages.xml").c_str()))
	{
		std::clog << "[Warning - Game::loadExperienceStages] Cannot load stages file." << std::endl << getLastXMLError() << std::endl;
		return false;
	}

	pugi::xml_node q, p, root = doc.child("stages");
	if (!root)
	{
		std::clog << "[Error - Game::loadExperienceStages] Malformed stages file" << std::endl;
		return false;
	}

	int32_t intValue, low = 0, high = 0;
	float floatValue, mul = 1.0f, defStageMultiplier;
	std::string strValue;

	lastStageLevel = 0;
	stages.clear();

	for (q = root.first_child(); q; q = q.next_sibling())
	{
		if (q.child("world"))
		{
			if (readXMLString(q, "id", strValue))
			{
				IntegerVec intVector;
				if (!parseIntegerVec(strValue, intVector) ||
					std::find(intVector.begin(), intVector.end(), g_config.getNumber(ConfigManager::WORLD_ID)) == intVector.end())
				{
					continue;
				}
			}

			defStageMultiplier = 1.0f;
			if (readXMLFloat(q, "multiplier", floatValue))
				defStageMultiplier = floatValue;

			for (p = q.first_child(); p; p = p.next_sibling())
			{
				if (std::strcmp(p.name(), "stage") == 0)
				{
					low = 1;
					if (readXMLInteger(p, "minlevel", intValue) || readXMLInteger(p, "minLevel", intValue))
						low = intValue;

					high = 0;
					if (readXMLInteger(p, "maxlevel", intValue) || readXMLInteger(p, "maxLevel", intValue))
						high = intValue;
					else
						lastStageLevel = low;

					mul = 1.0f;
					if (readXMLFloat(p, "multiplier", floatValue))
						mul = floatValue;

					mul *= defStageMultiplier;
					if (lastStageLevel && lastStageLevel == static_cast<uint32_t>(low))
						stages[lastStageLevel] = mul;
					else
					{
						for (int32_t i = low; i <= high; ++i)
							stages[i] = mul;
					}
				}

				p = p.next_sibling();
			}
		}

		if (std::strcmp(q.name(), "stage") == 0)
		{
			low = 1;
			if (readXMLInteger(q, "minlevel", intValue))
				low = intValue;

			high = 0;
			if (readXMLInteger(q, "maxlevel", intValue))
				high = intValue;
			else
				lastStageLevel = low;

			mul = 1.0f;
			if (readXMLFloat(q, "multiplier", floatValue))
				mul = floatValue;

			if (lastStageLevel && lastStageLevel == static_cast<uint32_t>(low))
				stages[lastStageLevel] = mul;
			else
			{
				for (int32_t i = low; i <= high; ++i)
					stages[i] = mul;
			}
		}

		q = q.next_sibling();
	}

	return true;
}

bool Game::reloadHighscores()
{
	lastHighscoreCheck = std::time(nullptr);
	for (int16_t i = 0; i < 8; ++i)
		highscoreStorage[i] = getHighscore(i);

	return true;
}

void Game::checkHighscores()
{
	reloadHighscores();
	uint32_t tmp = g_config.getNumber(ConfigManager::HIGHSCORES_UPDATETIME) * 60 * 1000;
	if (tmp <= 0)
	{
		return;
	}

	auto check = [this]()
	{
		checkHighscores();
	};
	g_scheduler.addEvent(createSchedulerTask(tmp, std::move(check)));
}

std::string Game::getHighscoreString(uint16_t skill)
{
	Highscore hs = highscoreStorage[skill];
	std::ostringstream ss;
	ss << "Highscore for " << getSkillName(skill) << "\n\nRank Level - Player Name";
	for (uint32_t i = 0; i < hs.size(); ++i)
		ss << "\n" << (i + 1) << ". " << hs[i].second << " - " << hs[i].first;

	ss << "\n\nLast updated on:\n" << std::ctime(&lastHighscoreCheck);
	return ss.str();
}

Highscore Game::getHighscore(uint16_t skill)
{
	Database* db = Database::getInstance();
	DBResult* result;
	std::ostringstream query;

	Highscore hs;
	if (skill >= SKILL__MAGLEVEL)
	{
		if (skill == SKILL__MAGLEVEL)
			query << "SELECT `maglevel`, `name` FROM `players` WHERE `world_id` = " << g_config.getNumber(ConfigManager::WORLD_ID)
				<< " ORDER BY `maglevel` DESC, `manaspent` DESC LIMIT " << g_config.getNumber(ConfigManager::HIGHSCORES_TOP);
		else
			query << "SELECT `level`, `name` FROM `players` WHERE `world_id` = " << g_config.getNumber(ConfigManager::WORLD_ID)
				<< " ORDER BY `level` DESC, `experience` DESC LIMIT " << g_config.getNumber(ConfigManager::HIGHSCORES_TOP);

		if (!(result = db->storeQuery(query.str())))
			return hs;

		do
		{
			uint32_t level;
			if (skill == SKILL__MAGLEVEL)
				level = result->getDataInt("maglevel");
			else
				level = result->getDataInt("level");

			std::string name = result->getDataString("name");
			if (!name.empty())
				hs.emplace_back(name, level);
		} while (result->next());

		result->free();
	}
	else
	{
		query << "SELECT `player_skills`.`value`, `players`.`name` FROM `player_skills`,`players` WHERE `player_skills`.`skillid`=" << skill
			<< " AND `player_skills`.`player_id`=`players`.`id` AND `players`.`world_id` = "
			<< g_config.getNumber(ConfigManager::WORLD_ID)
			<< " ORDER BY `player_skills`.`value` DESC, `player_skills`.`count` DESC LIMIT "
			<< g_config.getNumber(ConfigManager::HIGHSCORES_TOP);

		if (!(result = db->storeQuery(query.str())))
			return hs;

		do
		{
			std::string name = result->getDataString("name");
			if (!name.empty())
				hs.emplace_back(name, result->getDataInt("value"));
		} while (result->next());

		result->free();
	}

	return hs;
}

int32_t Game::getMotdId()
{
	if (lastMotd.length() == g_config.getString(ConfigManager::MOTD).length())
	{
		if (lastMotd == g_config.getString(ConfigManager::MOTD))
			return lastMotdId;
	}

	lastMotd = g_config.getString(ConfigManager::MOTD);
	Database* db = Database::getInstance();
	const uint32_t worldId = g_config.getNumber(ConfigManager::WORLD_ID);
	std::ostringstream lastIdQuery;
	lastIdQuery << "SELECT MAX(`id`) AS `id` FROM `server_motd` WHERE `world_id` = " << worldId;
	if (DBResult* result = db->storeQuery(lastIdQuery.str()))
	{
		lastMotdId = result->getDataInt("id");
		result->free();
	}

	std::ostringstream query;
	query << "INSERT INTO `server_motd` (`id`, `world_id`, `text`) VALUES (" << lastMotdId + 1 << ", " << worldId << ", "
		<< db->escapeString(lastMotd) << ")";

	if (db->query(query.str()))
		++lastMotdId;

	return lastMotdId;
}

void Game::loadMotd()
{
	Database* db = Database::getInstance();
	const uint32_t worldId = g_config.getNumber(ConfigManager::WORLD_ID);
	std::ostringstream query;
	query << "SELECT `id`, `text` FROM `server_motd` WHERE `world_id` = " << worldId << " ORDER BY `id` DESC LIMIT 1";

	DBResult* result;
	if (!(result = db->storeQuery(query.str())))
	{
		lastMotdId = 1;
		lastMotd = g_config.getString(ConfigManager::MOTD);

		std::ostringstream insertQuery;
		insertQuery << "INSERT INTO `server_motd` (`id`, `world_id`, `text`) VALUES (1, " << worldId << ", " << db->escapeString(lastMotd)
			<< ")";

		if (!db->query(insertQuery.str()))
			std::clog << "> ERROR: Failed to initialize motd for world " << worldId << "!" << std::endl;

		return;
	}

	lastMotdId = result->getDataInt("id");
	lastMotd = result->getDataString("text");
	result->free();
}

void Game::checkPlayersRecord(Player* player)
{
	uint32_t count = getPlayersOnline();
	if (count <= playersRecord)
		return;

	GlobalEventMap recordEvents = g_globalEvents->getEventMap(GLOBALEVENT_RECORD);
	for (auto it = recordEvents.begin(); it != recordEvents.end(); ++it)
		it->second->executeRecord(count, playersRecord, player);

	playersRecord = count;
}

void Game::loadPlayersRecord()
{
	Database* db = Database::getInstance();
	const uint32_t worldId = g_config.getNumber(ConfigManager::WORLD_ID);
	std::ostringstream query;
	query << "SELECT `record` FROM `server_record` WHERE `world_id` = " << worldId << " ORDER BY `timestamp` DESC LIMIT 1";

	DBResult* result;
	if (!(result = db->storeQuery(query.str())))
	{
		playersRecord = 0;

		std::ostringstream insertQuery;
		insertQuery << "INSERT INTO `server_record` (`record`, `world_id`, `timestamp`) VALUES (0, " << worldId << ", 0)";
		if (!db->query(insertQuery.str()))
			std::clog << "> ERROR: Failed to initialize players record for world " << worldId << "!" << std::endl;

		return;
	}

	playersRecord = result->getDataInt("record");
	result->free();
}

bool Game::reloadInfo(ReloadInfo_t reload, uint32_t playerId, bool completeReload)
{
	if (LuaInterface::hasActiveEnv())
	{
		std::clog << "[Error - Game::reloadInfo] Cannot reload synchronously while a Lua callback is active." << std::endl;
		if (Player* player = getPlayerByID(playerId))
		{
			if (!player->isRemoved())
				player->sendTextMessage(MSG_STATUS_CONSOLE_BLUE, "Reload rejected while a script is running; retry after it finishes.");
		}
		return false;
	}

	bool done = false;
	std::string type;
	auto reloadModsWithSystem = [&](bool systemReloaded)
	{
		return systemReloaded && (completeReload || ScriptManager::getInstance()->reloadMods());
	};

	auto reloadItemsAndEquipment = [&]()
	{
		bool reloadSuccessful = Item::items.reload(!completeReload);
		if (reloadSuccessful)
			reloadSuccessful = g_equipment->reload() && g_equipment->loadDefaults();

		return reloadSuccessful;
	};

	switch (reload)
	{
		case RELOAD_ACTIONS:
		{
			type = "actions";
			if (reloadModsWithSystem(g_actions->reload()))
				done = true;
			else
				std::clog << "[Error - Game::reloadInfo] Failed to reload actions." << std::endl;

			break;
		}

		case RELOAD_CHAT:
		{
			type = "chat";
			if (g_chat.reload())
				done = true;
			else
				std::clog << "[Error - Game::reloadInfo] Failed to reload chat." << std::endl;

			break;
		}

		case RELOAD_CONFIG:
		{
			type = "config";
			const bool previousClassic = g_config.getBool(ConfigManager::CLASSIC_EQUIPMENT_SLOTS);
			if (g_config.reload())
			{
				if (previousClassic != g_config.getBool(ConfigManager::CLASSIC_EQUIPMENT_SLOTS))
				{
					for (auto& entry : Player::autoList)
					{
						if (!entry.second->isRemoved())
							entry.second->refreshEquipmentSlots(previousClassic);
					}
				}

				done = true;
			}
			else
				std::clog << "[Error - Game::reloadInfo] Failed to reload config." << std::endl;

			break;
		}

		case RELOAD_CREATUREEVENTS:
		{
			type = "creatureevents";
			if (reloadModsWithSystem(g_creatureEvents->reload()))
				done = true;
			else
				std::clog << "[Error - Game::reloadInfo] Failed to reload creature events." << std::endl;

			break;
		}

		case RELOAD_GAMESERVERS:
		{
			type = "gameservers";
			if (GameServers::getInstance()->reload())
				done = true;
			else
				std::clog << "[Error - Game::reloadInfo] Failed to reload game servers." << std::endl;

			break;
		}

		case RELOAD_GLOBALEVENTS:
		{
			type = "globalevents";
			if (reloadModsWithSystem(g_globalEvents->reload()))
				done = true;
			else
				std::clog << "[Error - Game::reloadInfo] Failed to reload global events." << std::endl;

			break;
		}

		case RELOAD_HIGHSCORES:
		{
			type = "highscores";
			if (reloadHighscores())
				done = true;
			else
				std::clog << "[Error - Game::reloadInfo] Failed to reload highscores." << std::endl;

			break;
		}

		case RELOAD_GROUPS:
		{
			type = "groups";
			if (Groups::getInstance()->reload())
			{
				for (auto& entry : Player::autoList)
					entry.second->setGroupId(entry.second->getGroupId());

				done = true;
			}
			else
			{
				std::clog << "[Error - Game::reloadInfo] Failed to reload groups." << std::endl;
			}

			break;
		}

		case RELOAD_ITEMS:
		{
			type = "items";
			done = reloadModsWithSystem(reloadItemsAndEquipment());
			if (!done)
				std::clog << "[Error - Game::reloadInfo] Failed to reload items." << std::endl;

			break;
		}

		case RELOAD_MODS:
		{
			type = "mods";
			bool reloadSuccessful = g_creatureEvents->reload();
			reloadSuccessful = g_actions->reload() && reloadSuccessful;
			reloadSuccessful = g_globalEvents->reload() && reloadSuccessful;
			reloadSuccessful = g_moveEvents->reload() && reloadSuccessful;
			const bool spellsReloaded = Spells::reloadGlobal();
			reloadSuccessful = spellsReloaded && reloadSuccessful;
			if (spellsReloaded && g_monsters.reload())
				loadNamesFromXml();
			else
				reloadSuccessful = false;

			reloadSuccessful = g_npcs.reload() && reloadSuccessful;
			reloadSuccessful = g_talkActions->reload() && reloadSuccessful;
			reloadSuccessful = Item::items.reload(!completeReload) && reloadSuccessful;
			reloadSuccessful = g_equipment->reload() && reloadSuccessful;
			reloadSuccessful = g_equipment->loadDefaults() && reloadSuccessful;

			if (reloadSuccessful && ScriptManager::getInstance()->reloadMods())
				done = true;
			else
				std::clog << "[Error - Game::reloadInfo] Failed to reload mods." << std::endl;

			break;
		}

		case RELOAD_LIBS:
		{
			type = "libraries";
			if (ScriptManager::getInstance()->reloadLibs())
				done = true;
			else
				std::clog << "[Error - Game::reloadInfo] Failed to reload libraries." << std::endl;

			break;
		}

		case RELOAD_MONSTERS:
		{
			type = "monsters";
			if (g_monsters.reload())
			{
				loadNamesFromXml();
				done = true;
			}
			else
				std::clog << "[Error - Game::reloadInfo] Failed to reload monsters." << std::endl;

			break;
		}

		case RELOAD_MOVEEVENTS:
		{
			type = "moveevents";
			if (reloadModsWithSystem(g_moveEvents->reload()))
				done = true;
			else
				std::clog << "[Error - Game::reloadInfo] Failed to reload move events." << std::endl;

			break;
		}

		case RELOAD_NPCS:
		{
			type = "npcs";
			done = reloadModsWithSystem(g_npcs.reload());
			break;
		}

		case RELOAD_OUTFITS:
		{
			type = "outfits";
			if (Outfits::getInstance()->reload())
				done = true;
			else
				std::clog << "[Error - Game::reloadInfo] Failed to reload outfits." << std::endl;

			break;
		}

		case RELOAD_QUESTS:
		{
			type = "quests";
			if (Quests::getInstance()->reload())
				done = true;
			else
				std::clog << "[Error - Game::reloadInfo] Failed to reload quests." << std::endl;

			break;
		}

		case RELOAD_RAIDS:
		{
			type = "raids";
			if (!Raids::getInstance()->reload())
				std::clog << "[Error - Game::reloadInfo] Failed to reload raids." << std::endl;
			else if (!Raids::getInstance()->startup())
				std::clog << "[Error - Game::reloadInfo] Failed to startup raids when reloading." << std::endl;
			else
				done = true;

			break;
		}

		case RELOAD_SPELLS:
		{
			type = "spells";
			const bool spellsReloaded = Spells::reloadGlobal();
			const bool modsReloaded = spellsReloaded && reloadModsWithSystem(true);
			if (!modsReloaded)
				std::clog << "[Error - Game::reloadInfo] Failed to reload spells." << std::endl;
			const bool monstersReloaded = !spellsReloaded || g_monsters.reload();
			if (!monstersReloaded)
				std::clog << "[Error - Game::reloadInfo] Failed to reload monsters when reloading spells." << std::endl;
			else if (spellsReloaded && modsReloaded)
			{
				loadNamesFromXml();
				done = true;
			}

			break;
		}

		case RELOAD_STAGES:
		{
			type = "stages";
			if (loadExperienceStages())
				done = true;
			else
				std::clog << "[Error - Game::reloadInfo] Failed to reload stages." << std::endl;

			break;
		}

		case RELOAD_TALKACTIONS:
		{
			type = "talkactions";
			if (reloadModsWithSystem(g_talkActions->reload()))
				done = true;
			else
				std::clog << "[Error - Game::reloadInfo] Failed to reload talk actions." << std::endl;

			break;
		}

		case RELOAD_VOCATIONS:
		{
			type = "vocations";
			if (Vocations::getInstance()->reload())
			{
				for (auto& entry : Player::autoList)
					entry.second->setVocation(entry.second->getVocationId());

				done = true;
			}
			else
			{
				std::clog << "[Error - Game::reloadInfo] Failed to reload vocations." << std::endl;
			}

			break;
		}

		case RELOAD_EQUIPMENT:
		{
			type = "equipment";
			if (g_equipment && reloadModsWithSystem(reloadItemsAndEquipment()))
				done = true;
			else
				std::clog << "[Error - Game::reloadInfo] Failed to reload equipment." << std::endl;

			break;
		}

		case RELOAD_ALL:
		{
			type = "all";
			done = true;
			if (!reloadInfo(RELOAD_LIBS, 0, true))
				done = false;

			for (int32_t i = RELOAD_FIRST; i <= RELOAD_LAST; ++i)
			{
				if (i == RELOAD_LIBS || i == RELOAD_MODS || i == RELOAD_EQUIPMENT || i == RELOAD_MONSTERS)
					continue;

				if (i == RELOAD_GAMESERVERS)
					continue;

				if (!reloadInfo(static_cast<ReloadInfo_t>(i), 0, true))
					done = false;
			}

			// Mods are reloaded explicitly after all core systems so their
			// overrides and event registrations see the final system state.
			if (!ScriptManager::getInstance()->reloadMods())
				done = false;

			break;
		}

		default:
		{
			type = "unknown";
			std::clog << "[Warning - Game::reloadInfo] Reload type not found." << std::endl;
			break;
		}
	}

	if (!playerId)
		return done;

	Player* player = getPlayerByID(playerId);
	if (!player || player->isRemoved())
		return done;

	if (done)
	{
		player->sendTextMessage(MSG_STATUS_CONSOLE_BLUE, "Reloaded successfully: " + type);
		if ((reload == RELOAD_CONFIG || reload == RELOAD_ALL) && g_config.outfitAttributesModeRequiresRestart())
			player->sendTextMessage(MSG_STATUS_CONSOLE_BLUE, "Changing outfitAttributesMode requires a server restart; the previous mode remains active.");
		return true;
	}

	if (reload == RELOAD_ALL)
		player->sendTextMessage(MSG_STATUS_CONSOLE_BLUE, "Failed to reload some parts.");
	else
		player->sendTextMessage(MSG_STATUS_CONSOLE_BLUE, "Failed to reload: " + type);

	return false;
}

void Game::prepareGlobalSave(uint8_t minutes)
{
	std::clog << "Game::prepareGlobalSave in " << static_cast<uint32_t>(minutes) << " minutes" << std::endl;
	if (minutes <= 5)
		globalSaveCountdownActive = true;

	switch (minutes)
	{
		case 5:
		{
			setGameState(GAMESTATE_CLOSING);
			broadcastMessage("Server is going down for a global save within 5 minutes. Please logout.", MSG_STATUS_WARNING);
			auto prepareSave = [this]()
			{
				prepareGlobalSave(3);
			};
			g_scheduler.addEvent(createSchedulerTask(2 * 60000, std::move(prepareSave)));
			break;
		}

		case 3:
		{
			broadcastMessage("Server is going down for a global save within 3 minutes. Please logout.", MSG_STATUS_WARNING);
			auto prepareSave = [this]()
			{
				prepareGlobalSave(1);
			};
			g_scheduler.addEvent(createSchedulerTask(2 * 60000, std::move(prepareSave)));
			break;
		}

		case 1:
		{
			broadcastMessage("Server is going down for a global save in one minute, please logout!", MSG_STATUS_WARNING);
			auto prepareSave = [this]()
			{
				prepareGlobalSave(0);
			};
			g_scheduler.addEvent(createSchedulerTask(60000, std::move(prepareSave)));
			break;
		}

		case 0:
			globalSave();
			break;

		default:
			if (minutes > 5)
			{
				auto prepareSave = [this]()
				{
					prepareGlobalSave(5);
				};
				g_scheduler.addEvent(createSchedulerTask((minutes - 5) * 60000, std::move(prepareSave)));
			}
			break;
	}
}

bool Game::requestGlobalSave()
{
	if (gameState != GAMESTATE_NORMAL || globalSaveCountdownActive ||
		(nextGlobalSaveCountdown && static_cast<uint64_t>(OTSYS_TIME()) + 1000 >= nextGlobalSaveCountdown))
		return false;

	globalSaveCountdownActive = true;
	globalSaveAccessBlocked = true;
	setGameState(GAMESTATE_CLOSING);
	broadcastMessage("An administrator has started a global save. Please logout.", MSG_STATUS_WARNING);
	auto save = [this]()
	{
		globalSave(false);
	};
	g_dispatcher.addTask(createTask(std::move(save)));
	return true;
}

void Game::globalSave(bool scheduled)
{
	if (processingGlobalPurchases || gameState == GAMESTATE_SHUTDOWN || gameState == GAMESTATE_SHUTDOWN_NOW)
		return;

	processingGlobalPurchases = true;
	globalSaveAccessBlocked = true;
	globalSaveLogoutFailed = false;
	globalSaveFinalizing = false;
	globalSaveCountdownActive = true;

	if (gameState != GAMESTATE_CLOSED)
		setGameState(GAMESTATE_CLOSING);

	if (!disconnectPlayers(true) || globalSaveLogoutFailed)
	{
		std::clog << "[Error - Game::globalSave] Players could not be disconnected and saved safely." << std::endl;
		setGameState(GAMESTATE_SHUTDOWN_NOW);
		return;
	}

	const bool close = g_config.getBool(ConfigManager::SHUTDOWN_AT_GLOBALSAVE);
	auto finishSave = [this, scheduled, close]()
	{
		if (gameState == GAMESTATE_SHUTDOWN || gameState == GAMESTATE_SHUTDOWN_NOW)
			return;

		if (!Player::autoList.empty() || globalSaveLogoutFailed)
		{
			std::clog << "[Error - Game::globalSave] Players are still online or could not be saved." << std::endl;
			setGameState(GAMESTATE_SHUTDOWN_NOW);
			return;
		}

		if (!g_globalEvents->execute(GLOBALEVENT_GLOBALSAVE))
		{
			std::clog << "[Error - Game::globalSave] Global save event failed; stopping the world." << std::endl;
			setGameState(GAMESTATE_SHUTDOWN_NOW);
			return;
		}

		if (gameState == GAMESTATE_SHUTDOWN || gameState == GAMESTATE_SHUTDOWN_NOW)
			return;

		globalSaveFinalizing = true;

		if (close)
		{
			setGameState(GAMESTATE_SHUTDOWN);
			processingGlobalPurchases = false;
			return;
		}

		Houses::getInstance()->check();

		if (g_config.getBool(ConfigManager::CLEAN_MAP_AT_GLOBALSAVE))
			cleanMap();

		if (g_config.getBool(ConfigManager::INIT_PREMIUM_UPDATE))
			IOLoginData::getInstance()->updatePremiumDays();

		reloadInfo(RELOAD_ALL);

		if (gameState == GAMESTATE_CLOSED)
		{
			const bool saved = saveGameState(uint8_t(SAVE_PLAYERS | SAVE_MAP | SAVE_STATE));

			if (!finishGlobalPurchaseSave(saved))
				setGameState(GAMESTATE_SHUTDOWN_NOW);
		}
		else
		{
			setGameState(GAMESTATE_CLOSED);
		}

		if (gameState != GAMESTATE_CLOSED)
			return;

		if (scheduled)
		{
			const uint32_t delay = ((24 * 60 * 60) - (5 * 60)) * 1000;
			nextGlobalSaveCountdown = static_cast<uint64_t>(OTSYS_TIME()) + delay;

			auto prepareSave = [this]()
			{
				prepareGlobalSave(5);
			};
			if (!g_scheduler.addEvent(createSchedulerTask(delay, std::move(prepareSave))))
			{
				std::clog << "[Error - Game::globalSave] Cannot schedule the next global save; stopping the world." << std::endl;
				setGameState(GAMESTATE_SHUTDOWN_NOW);
				return;
			}
		}

		processingGlobalPurchases = false;
		globalSaveFinalizing = false;
		globalSaveAccessBlocked = false;
		setGameState(GAMESTATE_NORMAL);
		globalSaveCountdownActive = false;
	};
	const uint32_t eventId = g_scheduler.addEvent(createSchedulerTask(3000, std::move(finishSave)));

	if (!eventId)
	{
		std::clog << "[Error - Game::globalSave] Cannot schedule global save; stopping the world." << std::endl;
		setGameState(GAMESTATE_SHUTDOWN_NOW);
	}
}

void Game::shutdown()
{
	std::clog << "Preparing";
	g_scheduler.shutdown();
	std::clog << " to";
	g_dispatcher.shutdown();
	g_stats.shutdown();
	std::clog << " shutdown";
	Spawns::getInstance()->clear();
	std::clog << " the";
	Raids::getInstance()->clear();
	std::clog << " server... ";
	cleanup();
	std::clog << "(done)." << std::endl;

	if (services)
	{
		services->stop();
	}
}

void Game::cleanup()
{
	for (auto it = releaseThings.begin(); it != releaseThings.end(); ++it)
		(*it)->unRef();

	releaseThings.clear();
	for (auto it = toDecayItems.begin(); it != toDecayItems.end(); ++it)
	{
		int32_t dur = (*it)->getDuration();
		if (dur >= EVENT_DECAYINTERVAL * EVENT_DECAYBUCKETS)
			decayItems[lastBucket].push_back(*it);
		else
			decayItems[(lastBucket + 1 + (*it)->getDuration() / 1000) % EVENT_DECAYBUCKETS].push_back(*it);
	}

	toDecayItems.clear();
}

void Game::freeThing(Thing* thing)
{
	releaseThings.push_back(thing);
}

void Game::showHotkeyUseMessage(Player* player, Item* item)
{
	const ItemType& it = Item::items[item->getID()];
	uint32_t count = player->__getItemTypeCount(item->getID(), item->isFluidContainer() ? item->getFluidType() : -1);

	std::ostringstream stream;
	if (!it.showCount)
		stream << "Using one of " << it.name << "...";
	else if (count == 1)
		stream << "Using the last " << it.name << "...";
	else
		stream << "Using one of " << count << " " << it.pluralName << "...";

	player->sendTextMessage(MSG_HOTKEY_USE, stream.str().c_str());
}

void Game::parsePlayerExtendedOpcode(uint32_t playerId, uint8_t opcode, const std::string& buffer)
{
	Player* player = getPlayerByID(playerId);
	if (!player || player->isRemoved())
		return;

	CreatureEventList extendedOpcodeEvents = player->getCreatureEvents(CREATURE_EVENT_EXTENDED_OPCODE);
	for (auto& event : extendedOpcodeEvents)
		event->executeExtendedOpcode(player, opcode, buffer);
}

void Game::setCreatureSpeed(Creature* creature, int32_t speed)
{
	if (!creature)
		return;
	creature->addRef();
	creature->setBaseSpeed(speed);
	if (creature->isRemoved())
	{
		creature->unRef();
		return;
	}

	SpectatorVec list;
	getSpectators(list, creature->getPosition(), true, true);
	for (Creature* spectator : list)
	{
		if (Player* sp = spectator->getPlayer())
			sp->sendChangeSpeed(creature, static_cast<uint32_t>(std::max<int32_t>(0, creature->getStepSpeed())));
	}
	creature->unRef();
}

void Game::startProgressbar(Creature* creature, uint32_t duration, bool ltr)
{
	SpectatorVec list;
	getSpectators(list, creature->getPosition(), false, true);
	for (Creature* spectator : list)
	{
		if (Player* sp = spectator->getPlayer())
			sp->sendProgressbar(creature, duration, ltr);
	}
}

uint32_t Game::spawnDivider(MonsterType* mType)
{
	uint32_t multiplier = 1;
	if (mType && !mType->ignoreSpawnBoost)
	{
		uint32_t size = getPlayersOnline();
		if (size >= 100 && size < 199)
			multiplier = 2;
		else if (size >= 200 && size < 299)
			multiplier = 3;
		else if (size >= 300)
			multiplier = 4;
	}

	return multiplier;
}

uint32_t Game::npcSellItemDrop(Player* player, uint16_t itemId, uint8_t subType, uint32_t amount)
{
	uint32_t delivered = 0;
	const ItemType& it = Item::items[itemId];
	if (!it.id)
	{
		return 0;
	}

	for (uint32_t i = 0; i < amount; ++i)
	{
		Item* item = Item::CreateItem(itemId, subType);
		if (!item)
			break;

		// Parcel label handling must remain in Lua shop logic.
		ReturnValue ret = internalPlayerAddItem(player, player, item, false, SLOT_WHEREEVER);

		if (ret == RET_NOERROR)
		{
			delivered++;
			continue;
		}

		if (ret == RET_NOTENOUGHCAPACITY)
		{
			Tile* tile = player->getTile();
			if (tile)
			{
				const ReturnValue tileRet = internalAddItem(player, tile, item, INDEX_WHEREEVER, FLAG_NOLIMIT, false);
				if (tileRet == RET_NOERROR)
				{
					delivered++;
					continue;
				}
			}
		}

		delete item;
		break;
	}

	return delivered;
}

void Game::forceRemoveCondition(uint32_t creatureId, ConditionType_t type, ConditionId_t conditionId)
{
	Creature* creature = getCreatureByID(creatureId);
	if (!creature)
		return;

	creature->removeCondition(type, conditionId);
}
