/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Game: core server logic for creatures, players, combat, movement, events and persistence.
 */

#ifndef OTX_GAME_H
#define OTX_GAME_H

#include "otsystem.h"
#include "enums.h"
#include "templates.h"
#include "server.h"
#include "scheduler.h"
#include "map.h"
#include "spawn.h"
#include "item.h"
#include "player.h"
#include "npc.h"
#include "monster.h"

class Creature;
class Player;
class Monster;
class Npc;
class CombatInfo;
struct CombatParams;

enum stackposType_t
{
	STACKPOS_NORMAL,
	STACKPOS_MOVE,
	STACKPOS_LOOK,
	STACKPOS_USE,
	STACKPOS_USEITEM
};

enum WorldType_t
{
	WORLDTYPE_FIRST = 1,
	WORLDTYPE_OPTIONAL = WORLDTYPE_FIRST,
	WORLDTYPE_OPEN = 2,
	WORLDTYPE_HARDCORE = 3,
	WORLDTYPE_LAST = WORLDTYPE_HARDCORE
};

enum GameState_t
{
	GAMESTATE_FIRST = 1,
	GAMESTATE_STARTUP = GAMESTATE_FIRST,
	GAMESTATE_INIT = 2,
	GAMESTATE_NORMAL = 3,
	GAMESTATE_MAINTAIN = 4,
	GAMESTATE_CLOSED = 5,
	GAMESTATE_CLOSING = 6,
	GAMESTATE_SHUTDOWN = 7,
	GAMESTATE_SHUTDOWN_NOW = 8,
	GAMESTATE_LAST = GAMESTATE_SHUTDOWN_NOW
};

enum LightState_t
{
	LIGHT_STATE_DAY,
	LIGHT_STATE_NIGHT,
	LIGHT_STATE_SUNSET,
	LIGHT_STATE_SUNRISE
};

enum ReloadInfo_t
{
	RELOAD_FIRST = 1,
	RELOAD_LIBS = RELOAD_FIRST,
	RELOAD_ACTIONS,
	RELOAD_CHAT,
	RELOAD_CONFIG,
	RELOAD_CREATUREEVENTS,
	RELOAD_GAMESERVERS,
	RELOAD_GLOBALEVENTS,
	RELOAD_GROUPS,
	RELOAD_HIGHSCORES,
	RELOAD_ITEMS,
	RELOAD_MONSTERS,
	RELOAD_MOVEEVENTS,
	RELOAD_NPCS,
	RELOAD_OUTFITS,
	RELOAD_QUESTS,
	RELOAD_RAIDS,
	RELOAD_SPELLS,
	RELOAD_STAGES,
	RELOAD_TALKACTIONS,
	RELOAD_VOCATIONS,
	RELOAD_EQUIPMENT,
	RELOAD_MODS,
	RELOAD_ALL,
	RELOAD_LAST = RELOAD_MODS
};

struct RuleViolation
{
	RuleViolation(Player* _reporter, const std::string& _text, uint32_t _time)
		: reporter(_reporter), gamemaster(nullptr), text(_text), time(_time), isOpen(true)
	{
	}

	Player* reporter;
	Player* gamemaster;
	std::string text;
	uint32_t time;
	bool isOpen;

	private:
		RuleViolation(const RuleViolation&) = delete;
};

enum SaveFlag_t
{
	SAVE_PLAYERS = 1 << 0,
	SAVE_PLAYERS_SHALLOW = 1 << 1,
	SAVE_MAP = 1 << 2,
	SAVE_STATE = 1 << 3
};

struct RefreshBlock_t
{
	TileItemVector list;
	uint64_t lastRefresh;
};

using RuleViolationsMap = std::map<uint32_t, std::shared_ptr<RuleViolation>>;
using RefreshTiles = std::map<Tile*, RefreshBlock_t>;
using Highscore = std::vector<std::pair<std::string, uint32_t>>;
using Trash = std::list<Position>;
using StageList = std::map<int32_t, float>;

#define EVENT_LIGHTINTERVAL 10000
#define EVENT_DECAYINTERVAL 250
#define EVENT_DECAYBUCKETS 4
#define STATE_DELAY 1000
#define EVENT_WARSINTERVAL 450000

class Game
{
	public:
		Game();
		virtual ~Game();

		void start(ServiceManager* servicer);

		Highscore getHighscore(uint16_t skill);
		std::string getHighscoreString(uint16_t skill);
		void checkHighscores();
		bool reloadHighscores();

		bool isSwimmingPool(Item* item, const Tile* tile, bool checkProtection) const;

		void prepareGlobalSave(uint8_t minutes);
		bool requestGlobalSave();
		void globalSave(bool scheduled = true);
		bool isGlobalSaveInProgress() const { return globalSaveAccessBlocked; }

		int32_t loadMap(const std::string& filename);

		inline void getMapDimensions(uint32_t& width, uint32_t& height) const
		{
			width = map->mapWidth;
			height = map->mapHeight;
		}

		void setWorldType(WorldType_t type) { worldType = type; }
		WorldType_t getWorldType(const Player* player, const Player* target = nullptr) const;

		Cylinder* internalGetCylinder(Player* player, const Position& pos);
		Thing* internalGetThing(Player* player, const Position& pos, int32_t index, uint32_t spriteId = 0,
			stackposType_t type = STACKPOS_NORMAL);
		void internalGetPosition(Item* item, Position& pos, int16_t& stackpos);

		std::string getTradeErrorDescription(ReturnValue ret, Item* item);

		Tile* getTile(int32_t x, int32_t y, int32_t z) { return map->getTile(x, y, z); }
		Tile* getTile(const Position& pos) { return map->getTile(pos); }

		void setTile(Tile* newTile)
		{
			if (map)
				map->setTile(newTile->getPosition(), newTile);
		}

		QTreeLeafNode* getLeaf(uint32_t x, uint32_t y) { return map->getLeaf(x, y); }

		Creature* getCreatureByID(uint32_t id);
		Player* getPlayerByID(uint32_t id);
		Player* getPlayerByGUID(uint32_t guid);
		Creature* getCreatureByName(const std::string& s);
		Player* getPlayerByName(const std::string& s);
		Player* getPlayerByNameEx(const std::string& s);
		Player* getPlayerByGuid(uint32_t guid);
		Player* getPlayerByGuidEx(uint32_t guid);
		ReturnValue getPlayerByNameWildcard(const std::string& s, Player*& player);

		Player* getPlayerByAccount(uint32_t acc);
		PlayerVector getPlayersByName(const std::string& s);
		PlayerVector getPlayersByAccount(uint32_t acc);
		PlayerVector getPlayersByIP(uint32_t ip, uint32_t mask = 0xFFFFFFFF);

		bool internalPlaceCreature(Creature* creature, const Position& pos, bool extendedPos = false, bool forced = false);
		bool placeCreature(Creature* creature, const Position& pos, bool extendedPos = false, bool forced = false);
		ReturnValue placeSummon(Creature* creature, const std::string& name);
		bool removeCreature(Creature* creature, bool isLogout = true);

		void addCreatureCheck(Creature* creature);
		void removeCreatureCheck(Creature* creature);

		uint32_t getPlayersOnline() { return static_cast<uint32_t>(Player::autoList.size()); }
		uint32_t getMonstersOnline() { return static_cast<uint32_t>(Monster::autoList.size()); }
		uint32_t getNpcsOnline() { return static_cast<uint32_t>(Npc::autoList.size()); }
		uint32_t getCreaturesOnline() { return static_cast<uint32_t>(autoList.size()); }

		bool existMonsterByName(const std::string& name);

		uint32_t getPlayersRecord() const { return playersRecord; }
		void getWorldLightInfo(LightInfo& lightInfo);

		void getSpectators(SpectatorVec& list, const Position& centerPos, bool multifloor = false, bool onlyPlayers = false,
			int32_t minRangeX = 0, int32_t maxRangeX = 0, int32_t minRangeY = 0, int32_t maxRangeY = 0)
		{
			if (!map)
				return;

			map->getSpectators(list, centerPos, multifloor, onlyPlayers, minRangeX, maxRangeX, minRangeY, maxRangeY);
		}

		SpectatorVec getSpectators(const Position& centerPos)
		{
			SpectatorVec list;
			if (!map)
				return list;

			map->getSpectators(list, centerPos, true, false);
			return list;
		}

		void clearSpectatorCache()
		{
			if (map)
				map->clearSpectatorCache();
		}

		ReturnValue internalMoveCreature(Creature* creature, Direction direction, uint32_t flags = 0);
		ReturnValue internalMoveCreature(Creature* actor, Creature* creature, Cylinder* fromCylinder, Cylinder* toCylinder,
			uint32_t flags = 0, bool forceTeleport = false);

		ReturnValue internalMoveItem(Creature* actor, Cylinder* fromCylinder, Cylinder* toCylinder, int32_t index, Item* item,
			uint32_t count, Item** _moveItem, uint32_t flags = 0, Item* tradeItem = nullptr);
		ReturnValue internalMoveTradeItem(Creature* actor, Cylinder* fromCylinder, Cylinder* toCylinder, int32_t index, Item* item,
			Item* tradeItem, uint32_t count, Item** _moveItem, uint32_t flags = 0);

		ReturnValue internalAddItem(Creature* actor, Cylinder* toCylinder, Item* item, int32_t index = INDEX_WHEREEVER, uint32_t flags = 0,
			bool test = false);
		ReturnValue internalAddItem(Creature* actor, Cylinder* toCylinder, Item* item, int32_t index, uint32_t flags, bool test,
			uint32_t& remainderCount);
		ReturnValue internalAddItem(Creature* actor, Cylinder* toCylinder, Item* item, int32_t index, uint32_t flags, bool test,
			uint32_t& remainderCount, Item** stackItem);
		ReturnValue internalRemoveItem(Creature* actor, Item* item, int32_t count = -1, bool test = false, uint32_t flags = 0);

		ReturnValue internalPlayerAddItem(Creature* actor, Player* player, Item* item, bool dropOnMap = true,
			slots_t slot = SLOT_WHEREEVER);
		ReturnValue internalPlayerAddItem(Creature* actor, Player* player, Item* item, bool dropOnMap, slots_t slot, Item** toItem);

		Item* findItemOfType(Cylinder* cylinder, uint16_t itemId, bool depthSearch = true, int32_t subType = -1);
		bool removeItemOfType(Cylinder* cylinder, uint16_t itemId, int32_t count, int32_t subType = -1, bool onlyContainers = false);

		uint64_t getMoney(const Cylinder* cylinder);
		bool removeMoney(Cylinder* cylinder, int64_t money, uint32_t flags = 0, bool canDrop = true, bool balanceFirst = false);
		bool addMoney(Cylinder* cylinder, int64_t money, uint32_t flags = 0, bool canDrop = true);

		Item* transformItem(Item* item, uint16_t newId, int32_t newCount = -1);
		Item* transformStackCount(Item* item, uint32_t count);

		ReturnValue internalTeleport(Thing* thing, const Position& newPos, bool forceTeleport, uint32_t flags = FLAG_NOLIMIT,
			bool fullTeleport = true);
		bool internalCreatureTurn(Creature* creature, Direction dir);

		bool internalCreatureSay(Creature* creature, MessageClasses type, const std::string& text, bool ghostMode,
			SpectatorVec* spectators = nullptr, Position* pos = nullptr, uint32_t statementId = 0,
			bool isSpell = false, bool fakeChat = false);

		bool internalStartTrade(Player* player, Player* partner, Item* tradeItem);
		bool internalCloseTrade(Player* player);

		bool playerBroadcastMessage(Player* player, MessageClasses type, const std::string& text, uint32_t statementId);
		bool playerReportBug(uint32_t playerId, const std::string& comment);
		bool playerReportViolation(uint32_t playerId, ReportType_t type, uint8_t reason, const std::string& name,
			const std::string& comment, const std::string& translation, uint32_t statementId);
		bool playerViolationWindow(uint32_t playerId, const std::string& name, uint8_t reason, ViolationAction_t action,
			const std::string& comment, const std::string& statement, uint32_t statementId, bool ipBanishment);
		bool playerMoveThing(uint32_t playerId, const Position& fromPos, uint16_t spriteId, int16_t fromStackpos, const Position& toPos,
			uint8_t count);
		bool playerMoveCreature(uint32_t playerId, uint32_t movingCreatureId, const Position& movingCreaturePos, const Position& toPos,
			bool delay);
		bool playerMoveItem(uint32_t playerId, const Position& fromPos, uint16_t spriteId, int16_t fromStackpos, const Position& toPos,
			uint8_t count);
		bool playerMove(uint32_t playerId, Direction dir);
		bool playerCreatePrivateChannel(uint32_t playerId);
		bool playerChannelInvite(uint32_t playerId, const std::string& name);
		bool playerChannelExclude(uint32_t playerId, const std::string& name);
		bool playerRequestChannels(uint32_t playerId);
		bool playerOpenChannel(uint32_t playerId, uint16_t channelId, bool notify = false);
		bool playerCloseChannel(uint32_t playerId, uint16_t channelId);
		bool playerOpenPrivateChannel(uint32_t playerId, std::string& receiver);
		bool playerCloseNpcChannel(uint32_t playerId);
		bool playerProcessRuleViolation(uint32_t playerId, const std::string& name);
		bool playerCloseRuleViolation(uint32_t playerId, const std::string& name);
		bool playerCancelRuleViolation(uint32_t playerId);
		bool playerReceivePing(uint32_t playerId);
		bool playerAutoWalk(uint32_t playerId, const std::list<Direction>& listDir);
		bool playerStopAutoWalk(uint32_t playerId);
		bool playerUseItemEx(uint32_t playerId, const Position& fromPos, int16_t fromStackpos, uint16_t fromSpriteId, const Position& toPos,
			int16_t toStackpos, uint16_t toSpriteId, bool isHotkey);
		bool playerUseItem(uint32_t playerId, const Position& pos, int16_t stackpos, uint8_t index, uint16_t spriteId, bool isHotkey);
		bool playerUseBattleWindow(uint32_t playerId, const Position& fromPos, int16_t fromStackpos, uint32_t creatureId, uint16_t spriteId,
			bool isHotkey);
		bool playerCloseContainer(uint32_t playerId, uint8_t cid);
		bool playerMoveUpContainer(uint32_t playerId, uint8_t cid);
		bool playerUpdateContainer(uint32_t playerId, uint8_t cid);
		bool playerUpdateTile(uint32_t playerId, const Position& pos);
		bool playerRotateItem(uint32_t playerId, const Position& pos, int16_t stackpos, uint16_t spriteId);
		bool playerWriteItem(uint32_t playerId, uint32_t windowTextId, const std::string& text);
		bool playerUpdateHouseWindow(const uint32_t& playerId, const uint8_t& listId, const uint32_t& windowTextId,
			const std::string& text);
		bool playerRequestTrade(uint32_t playerId, const Position& pos, int16_t stackpos, uint32_t tradePlayerId, uint16_t spriteId);
		void playerAcceptTrade(uint32_t playerId);
		bool playerLookInTrade(uint32_t playerId, bool lookAtCounterOffer, int32_t index);
		bool playerPurchaseItem(uint32_t playerId, uint16_t spriteId, uint8_t count, uint8_t amount, bool ignoreCap = false,
			bool inBackpacks = false);
		bool playerSellItem(uint32_t playerId, uint16_t spriteId, uint8_t count, uint8_t amount, bool ignoreEquipped = false);
		bool playerCloseShop(uint32_t playerId);
		bool playerLookInShop(uint32_t playerId, uint16_t spriteId, uint8_t count);
		bool playerCloseTrade(uint32_t playerId);
		bool playerSetAttackedCreature(uint32_t playerId, uint32_t creatureId);
		bool playerFollowCreature(uint32_t playerId, uint32_t creatureId);
		bool playerCancelAttackAndFollow(uint32_t playerId);
		bool playerSetFightModes(uint32_t playerId, fightMode_t fightMode, chaseMode_t chaseMode, secureMode_t secureMode);
		bool playerLookAt(uint32_t playerId, const Position& pos, uint16_t spriteId, int16_t stackpos);
		bool playerLookInBattleList(uint32_t playerId, uint32_t creatureId);
		bool playerQuests(uint32_t playerId);
		bool playerQuestInfo(uint32_t playerId, uint16_t questId);
		bool playerRequestAddVip(uint32_t playerId, const std::string& name);
		bool playerRequestRemoveVip(uint32_t playerId, uint32_t guid);
		bool playerTurn(uint32_t playerId, Direction dir);
		bool playerRequestOutfit(uint32_t playerId);

		std::string removeNonAlphabetic(const std::string& s);

		bool playerSay(uint32_t playerId, uint16_t channelId, MessageClasses type, const std::string& receiver, const std::string& text,
			bool notify = true);
		bool playerChangeOutfit(uint32_t playerId, const Outfit_t& outfit);
		bool playerInviteToParty(uint32_t playerId, uint32_t invitedId);
		bool playerJoinParty(uint32_t playerId, uint32_t leaderId);
		bool playerRevokePartyInvitation(uint32_t playerId, uint32_t invitedId);
		bool playerPassPartyLeadership(uint32_t playerId, uint32_t newLeaderId);
		bool playerLeaveParty(uint32_t playerId, bool forced = false);
		bool playerSharePartyExperience(uint32_t playerId, bool activate);
		void parsePlayerExtendedOpcode(uint32_t playerId, uint8_t opcode, const std::string& buffer);

		void kickPlayer(uint32_t playerId, bool displayEffect);
		bool broadcastMessage(const std::string& text, MessageClasses type);
		void showHotkeyUseMessage(Player* player, Item* item);

		int32_t getMotdId();
		void loadMotd();
		void loadPlayersRecord();
		void checkPlayersRecord(Player* player);

		bool reloadInfo(ReloadInfo_t reload, uint32_t playerId = 0, bool completeReload = false);
		void cleanup();
		void shutdown();
		void freeThing(Thing* thing);

		bool canThrowObjectTo(const Position& fromPos, const Position& toPos, bool checkLineOfSight = true,
			int32_t rangex = Map::maxClientViewportX, int32_t rangey = Map::maxClientViewportY,
			const Creature* creature = nullptr);
		bool isSightClear(const Position& fromPos, const Position& toPos, bool sameFloor, const Creature* creature = nullptr);

		bool getPathTo(const Creature* creature, const Position& destPos, std::list<Direction>& listDir, int32_t maxSearchDist = -1);

		bool getPathToEx(const Creature* creature, const Position& targetPos, std::list<Direction>& dirList, const FindPathParams& fpp);

		bool getPathToEx(const Creature* creature, const Position& targetPos, std::list<Direction>& dirList, uint32_t minTargetDist,
			uint32_t maxTargetDist, bool fullPathSearch = true, bool clearSight = true, int32_t maxSearchDist = -1);

		bool steerCreature(Creature* creature, const Position& position, uint16_t maxNodes = 100);

		Position getClosestFreeTile(Creature* creature, Position pos, bool extended = false, bool ignoreHouse = true,
			bool ignoreBlockItem = true);
		std::string getSearchString(const Position& fromPos, const Position& toPos, bool fromIsCreature = false, bool toIsCreature = false);

		void changeLight(const Creature* creature);
		void changeSpeed(Creature* creature, int32_t varSpeedDelta);

		void internalCreatureChangeOutfit(Creature* creature, const Outfit_t& oufit, bool forced = false);
		void internalCreatureChangeVisible(Creature* creature, const Visible_t& visible);
		bool setPlayerGhostMode(Player* player, bool enabled);

		void updateCreatureSkull(Creature* creature);
		void updateCreatureShield(Creature* creature);
		void updateCreatureEmblem(Creature* creature);
		void updateCreatureWalkthrough(Creature* creature);

		GameState_t getGameState() const { return gameState; }
		void setGameState(GameState_t newState);

		bool saveGameState(uint8_t flags);
		void loadGameState();
		void recordGlobalSaveLogoutFailure();
		bool disconnectPlayers(bool includePrivileged);

		void cleanMapEx(uint32_t& count);
		void cleanMap();

		void refreshMap(RefreshTiles::iterator* it = nullptr, uint32_t limit = 0);
		void proceduralRefresh(RefreshTiles::iterator* it = nullptr);

		void addTrash(Position pos) { trash.push_back(pos); }
		void addRefreshTile(Tile* tile, RefreshBlock_t rb) { refreshTiles[tile] = rb; }

		void checkCreatureWalk(uint32_t creatureId);
		void updateCreatureWalk(uint32_t creatureId);
		void checkCreatureAttack(uint32_t creatureId);
		void checkCreatures();
		void checkLight();
		void checkWars();

		bool combatBlockHit(CombatType_t combatType, Creature* attacker, Creature* target, int32_t& healthChange, bool checkDefense,
			bool checkArmor, bool field = false, bool element = false);

		bool combatChangeHealth(CombatType_t combatType, Creature* attacker, Creature* target, int32_t healthChange,
			MagicEffect_t hitEffect = MAGIC_EFFECT_UNKNOWN, Color_t hitColor = COLOR_UNKNOWN, bool force = false);
		bool combatChangeHealth(const CombatParams& params, Creature* attacker, Creature* target, int32_t healthChange, bool force);
		bool combatChangeMana(Creature* attacker, Creature* target, int32_t manaChange, CombatType_t combatType = COMBAT_MANADRAIN,
			bool inherited = false);

		void addCreatureHealth(const Creature* target);
		void addCreatureHealth(const SpectatorVec& list, const Creature* target);
		void addCreatureSquare(const Creature* target, uint8_t squareColor);
		void addCreatureSquare(const SpectatorVec& list, const Creature* target, uint8_t squareColor);

		void addAnimatedText(const Position& pos, uint8_t textColor, const std::string& text);
		void addAnimatedText(const SpectatorVec& list, const Position& pos, uint8_t textColor, const std::string& text);

#ifdef __EXTENDED_MAGIC_EFFECTS__
		void addMagicEffect(const Position& pos, uint16_t effect, bool ghostMode = false);
		void addMagicEffect(const SpectatorVec& list, const Position& pos, uint16_t effect, bool ghostMode = false);
#else
		void addMagicEffect(const Position& pos, uint8_t effect, bool ghostMode = false);
		void addMagicEffect(const SpectatorVec& list, const Position& pos, uint8_t effect, bool ghostMode = false);
#endif

#ifdef __EXTENDED_DISTANCE_SHOOT__
		void addDistanceEffect(const SpectatorVec& list, const Position& fromPos, const Position& toPos, uint16_t effect);
		void addDistanceEffect(const Position& fromPos, const Position& toPos, uint16_t effect);
#else
		void addDistanceEffect(const SpectatorVec& list, const Position& fromPos, const Position& toPos, uint8_t effect);
		void addDistanceEffect(const Position& fromPos, const Position& toPos, uint8_t effect);
#endif

		void addStatsMessage(const SpectatorVec& list, MessageClasses mClass, const std::string& message, const Position& pos,
			MessageDetails* details = nullptr);

		const RuleViolationsMap& getRuleViolations() const { return ruleViolations; }
		bool cancelRuleViolation(Player* player);
		bool closeRuleViolation(Player* player);

		bool loadExperienceStages();
		double getExperienceStage(uint32_t level, double divider = 1.);

		inline StageList::const_iterator getFirstStage() const { return stages.begin(); }
		inline StageList::const_iterator getLastStage() const { return stages.end(); }
		size_t getStagesCount() const { return stages.size(); }

		Map* getMap() { return map; }
		const Map* getMap() const { return map; }

		bool isRunning() const { return services && services->is_running(); }
		int32_t getLightHour() const { return lightHour; }
		void startDecay(Item* item);

		void loadNamesFromXml();
		uint32_t spawnDivider(MonsterType* mType = nullptr);

		void setCreatureSpeed(Creature* creature, int32_t speed);

		void startProgressbar(Creature* creature, uint32_t duration, bool ltr = true);
		uint32_t npcSellItemDrop(Player* player, uint16_t itemId, uint8_t subType, uint32_t amount);

		void forceRemoveCondition(uint32_t creatureId, ConditionType_t type, ConditionId_t conditionId);

	protected:
		bool playerWhisper(Player* player, const std::string& text, uint32_t statementId, bool fakeChat = false);
		bool playerYell(Player* player, const std::string& text, uint32_t statementId, bool fakeChat = false);
		bool playerSpeakTo(Player* player, MessageClasses type, const std::string& receiver, const std::string& text, uint32_t statementId,
			bool notify = true, bool fakeChat = false);
		bool playerSpeakToChannel(Player* player, MessageClasses type, const std::string& text, uint16_t channelId, uint32_t statementId,
			bool fakeChat = false);
		bool playerSpeakToNpc(Player* player, const std::string& text);
		bool playerReportRuleViolation(Player* player, const std::string& text);
		bool playerContinueReport(Player* player, const std::string& text);

		struct GameEvent
		{
			int64_t tick;
			int32_t type;
			void* data;
		};

		std::vector<Thing*> releaseThings;
		std::map<Item*, uint32_t> tradeItems;
		AutoList<Creature> autoList;
		RuleViolationsMap ruleViolations;

		std::map<std::string, bool> monsterNamesMap_;

		size_t checkCreatureLastIndex;
		std::vector<Creature*> checkCreatureVectors[EVENT_CREATURECOUNT];
		std::vector<Creature*> toAddCheckCreatureVector;

		void checkDecay();
		void internalDecayItem(Item* item);
		bool finishGlobalPurchaseSave(bool saved);

		using DecayList = std::list<Item*>;
		DecayList* findDecayList(const Item* item);
		DecayList decayItems[EVENT_DECAYBUCKETS];
		DecayList toDecayItems;
		size_t lastBucket;

		static const int32_t LIGHT_LEVEL_DAY = 250;
		static const int32_t LIGHT_LEVEL_NIGHT = 40;
		static const int32_t SUNSET = 1305;
		static const int32_t SUNRISE = 430;

		int32_t lightLevel, lightHour, lightHourDelta;
		LightState_t lightState;

		GameState_t gameState;
		WorldType_t worldType;

		ServiceManager* services;
		Map* map;

		std::string lastMotd;
		int32_t lastMotdId;
		uint32_t playersRecord;
		uint32_t checkLightEvent, checkCreatureEvent, checkDecayEvent, saveEvent;
		uint32_t checkWarsEvent;
		bool checkEndingWars;
		bool processingGlobalPurchases = false;
		bool globalSaveLogoutFailed = false;
		bool globalSaveFinalizing = false;
		bool globalSaveAccessBlocked = false;
		bool globalSaveCountdownActive = false;
		uint64_t nextGlobalSaveCountdown = 0;

		RefreshTiles refreshTiles;
		Trash trash;

		StageList stages;
		uint32_t lastStageLevel;

		Highscore highscoreStorage[9];
		time_t lastHighscoreCheck;
};
#endif // OTX_GAME_H
