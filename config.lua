-- The OTX Server Config
-- Change the value after '=' to customize a setting. Keep quotes around text,
-- use true or false for switches, and leave lines beginning with '--' as comments.
-- Time settings use different units; check each option before changing it.

-- Server Identity and Ownership
serverName = "OTXSERVER"
ownerName = "Mattyx14"
ownerEmail = "darkylive@live.com.mx"
url = "https://github.com/mattyx14/otxserver/tree/otxserv2"
location = "USA"

-- Messages and Server Display
motd = "Welcome to the OTX Server!"
loginMessage = "Welcome to The OTX Server!"
displayGamemastersWithOnlineCommand = false

-- Combat and Experience Display
showHealthChange = true
showManaChange = true
showHealthChangeForMonsters = true
showManaChangeForMonsters = true
gainExperienceColor = 215
squareColor = 0
modifyDamageInK = false
modifyExperienceInK = false
lifeAndManaInPercentual = false

-- Network, World Selection and Multiworld
-- With loginOnlyWithLoginServer enabled, servers.xml supplies the selected
-- world's name, address, game ports, status port, login port, and world type.
-- When it is disabled, the values below are authoritative for the standalone
-- world. In that mode, worldType below is not replaced by servers.xml.
-- worldId identifies the standalone world instance and is also used by the
-- Login Server when loginOnlyWithLoginServer is enabled. Start the central
-- login registry with --login-server.
bindOnlyGlobalAddress = false
loginOnlyWithLoginServer = false
worldId = 0
worldType = "open"
loginPort = 7171
gamePort = "7172"
statusPort = 7175
ip = "127.0.0.1"

-- Network and Connection Filtering
-- Network provider filtering. Use semicolon-separated provider names or tokens.
-- This list is used only by isInVPS(); it is unrelated to names and chat advertising.
blockedVps = "google;amazon;amazon.com;oracle;azure;vultr;google.com"
MaxIpConnections = 4
UseMaxIpConnect = false

-- Database
-- MySQL server connection settings.
sqlHost = "127.0.0.1"
sqlPort = 3306
sqlUser = "root"
sqlPass = "master123"
sqlDatabase = "otxserver2"
encryptionType = "sha1"
startupDatabaseOptimization = true
-- Maintenance only: stop all servers and external database writers, and back up
-- the database before reviewing duplicate serials. No world is started.
serialReviewMode = false
-- Keep-alive interval in seconds. 0 disables periodic ping requests.
sqlKeepAlive = 0
-- MySQL read and write timeouts in seconds.
mysqlReadTimeout = 10
mysqlWriteTimeout = 10
-- Additional connection retries used during server startup.
mysqlReconnectionAttempts = 5
-- Maximum rows written per map save batch.
batchInsertLimit = 1000

-- Startup and Process
-- Keep the server attached to the console. Use false on Windows;
-- true runs it in the background on Linux/WSL.
daemonize = false
-- Process priority on Windows. "higher" gives the server a moderate priority;
-- "high" and "realtime" are also available, but realtime is not recommended.
defaultPriority = "higher"
-- Nice value on Linux/WSL. Positive values lower process priority;
-- ignored on Windows.
niceLevel = 5
-- CPU affinity. "-1" lets the operating system schedule the server automatically;
-- a manual list such as "0,1,2,3" can also be used.
coresUsed = "-1"

-- Safe Auto-Restart
autoRestart = true
autoRestartMaxAttempts = 3
autoRestartCooldown = 30

-- Client Version
manualVersionConfig = false
versionMin = 860
versionMax = 860
versionMsg = "Only clients with protocol 8.60 allowed!"
skipItemsVersionCheck = false

-- Directories, Logs and Diagnostics
dataDirectory = "data/"
-- Channels marked logged="yes" create their files in the chat subdirectory.
logsDirectory = "server-runtime/logs/"
useServerLogs = false
disableLuaErrors = false
displayPlayersLogging = true
prefixChannelLogs = ""
runFile = "server-runtime/run.log"
outputLog = "out.log"
truncateLogOnStartup = false
logPlayersStatements = false
displayBroadcastLog = true
promptExceptionTracerErrorBox = false

-- Client Connections and Login
loginTries = 20
retryTimeout = 5 * 1000
loginTimeout = 60 * 1000
maxPlayers = 200
displayOnOrOffAtCharlist = false
onePlayerOnlinePerAccount = true
allowClones = 0
statusTimeout = 1000
replaceKickOnLogin = true
forceSlowConnectionsToDisconnect = false
premiumPlayerSkipWaitList = true
packetsPerSecond = 50
-- Login protection duration in seconds; 0 disables it.
loginProtectionTime = 5
-- Legacy setting retained for compatibility; the active protection uses loginProtectionTime.
loginProtectionPeriod = 5 * 1000
-- X-Log intervals in milliseconds.
xlogDisconnectProtection = 30 * 1000
xlogLogoutDefault = 40 * 1000
xlogLogoutPaladin = 50 * 1000
xlogLogoutKnight = 60 * 1000

-- Account Manager and Character Creation
accountManager = true
namelockManager = true
newPlayerChooseVoc = true
newPlayerSpawnPosX = 159
newPlayerSpawnPosY = 387
newPlayerSpawnPosZ = 6
newPlayerTownId = 2
newPlayerLevel = 8
newPlayerMagicLevel = 0
generateAccountNumber = false
generateAccountSalt = true
multipleNames = false
-- Character-name rules: reserved words use exact or word-prefix matching;
-- entries beginning with "." match domain suffixes.
forbiddenNames = "gm;adm;cm;support;god;tutor;.com;.net;.org;.tk;.xyz"
deletePlayersWithMonsterName = false

-- Chat, Messages and Command Cooldowns
-- Chat advertising tokens are also checked for Account Manager names when they
-- have at least four normalized characters. URLs and domain markers are detected structurally.
advertisingBlock = "ba1ak;ip;b4iak;b4i4k;abertura;h0st;crle;c0nta;br;otserv;20.;21;sv;ddns;dyndns;no-ip;noip;duckdns;inaugur;.com;online;war;baiak;192;m4caco;m4c4co;m4c4c0;pr3to;pr3t0;191;sv;balan;macaco;preto;b@i@k;net;servegame;org;pl;biz;tk;mapa;iiak;web;www;35;34;21"
-- Minimum level for sending private messages; set to 20 to restore the previous limit.
levelToSendPrivateMessage = 1
maxMessageBuffer = 4
bufferMutedOnSpellFailure = false
-- Each general command has its own cooldown in seconds; 0 disables it.
commandCooldownSeconds = 2

-- Cast Spectator Chat
-- Minimum interval between spectator messages in seconds; values below 2 use 2.
exhaust_spectatorSay = 3

-- Combat: Frag and Skull System
useFragHandler = true
whiteSkullTime = 15 * 60 * 1000
fragsLimit = 24 * 60 * 60
fragsSecondLimit = 7 * 24 * 60 * 60
fragsThirdLimit = 30 * 24 * 60 * 60
fragsToRedSkull = 3
fragsSecondToRedSkull = 5
fragsThirdToRedSkull = 10
redSkullLength = 3 * 24 * 60 * 60
fragsToBlackSkull = 6
fragsSecondToBlackSkull = 10
fragsThirdToBlackSkull = 20
blackSkulledDeathHealth = 40
blackSkulledDeathMana = 0
blackSkullLength = 6 * 24 * 60 * 60
useBlackSkull = true
addFragToSameIp = false
advancedFragList = true

-- Banishments and Rule Violations
notationsToBan = 3
warningsToFinalBan = 4
warningsToDeletion = 5
banLength = 7 * 24 * 60 * 60
killsBanLength = 7 * 24 * 60 * 60
finalBanLength = 30 * 24 * 60 * 60
ipBanLength = 1 * 24 * 60 * 60
fragsToBanishment = 7
fragsSecondToBanishment = 21
fragsThirdToBanishment = 41
broadcastBanishments = false
maxViolationCommentSize = 60
violationNameReportActionType = 2

-- Combat and PvP Protection
protectionLevel = 1
pvpTileIgnoreLevelAndVocationProtection = true
pzLocked = 60 * 1000
pzlockOnAttackSkulledPlayers = true
huntingDuration = 60 * 1000
optionalProtection = false
optionalWarAttackableAlly = true
noDamageToSameLookfeet = false
noDamageToGuildMates = false
noDamageToPartyMembers = false
stopAttackingAtExit = true
addManaSpentInPvPZone = true
recoverManaAfterDeathInPvPZone = true

-- Combat Formulas, Critical Hits and Absorption
fistBaseAttack = 7
criticalHitChance = 7
criticalHitMultiplier = 1
displayCriticalHitNotify = true
enableCriticalAndDodgeSource = false
useMaxAbsorbAll = false
maxAbsorbPercent = 80.0
formulaLevel = 5.0
formulaMagic = 1.0

-- Magic Fields and Magic Wall Appearance
fieldOwnershipDuration = 5 * 1000
newSpriteIdMW = 0
mwSpriteId = 10180
useMwReplaceSystem = false

-- Player Progression: Reset System
-- resetMaxResets:
-- How many total resets players can have
-- Example: 10 = players can reset up to 10 times
-- resetFirstLevel:
-- Required level for the FIRST reset.
-- Example: 1500 = first reset requires level 1500
-- resetIncrement:
-- Level increase required for each next reset
-- Example: 250 = each reset requires +250 more level
-- Example result:
-- Reset 1: level 1500
-- Reset 2: level 1750
-- Reset 3: level 2000
-- Reset 4: level 2250
-- ...
-- SIMPLE DYNAMIC TABLE GENERATOR
-- 050-function.lua // local function generateResetTable()
-- Reset N requires firstLevel + (N-1)*increment.
-- Bonus values are automatic:
-- exp_percent = resetIndex * 2
-- damage_percent = resetIndex * 2
-- hpmp_percent = resetIndex * 10
resetSystemEnable = false
resetBackLevel = 8
resetUseBackLevel = true
resetMaxResets = 10
resetFirstLevel = 1500
resetIncrement = 250
resetUseDynamicTable = false

-- Player Progression: Rook System
rookLevelToGetRooked = 5
rookLevelToLeaveRook = 8
rookTownId = 1
useRookSystem = true

-- Inventory, Equipment and Depot
useCapacity = true
defaultDepotSize = 400
defaultDepotSizePremium = 400
-- true: classic hands and flexible ammo slot; false: weapons on the left,
-- shields on the right, no dual wielding, and only ammo-slot items in ammo.
classicEquipmentSlots = true
removeWeaponAmmunition = true
removeItemCharges = true

-- Item Use and Actions
timeBetweenActions = 200
timeBetweenExActions = 1000
timeBetweenCustomActions = 500
exhaustItemAtUse = false

-- Spells and Runes
useRunesRequirements = true
removeRunesOnUse = true
hotkeyAimbotEnabled = true
unifiedSpells = true
spellNameInsteadOfWords = false
emoteSpells = true

-- Quests and Doors
enableProtectionQuestForGM = false
-- Maximum recognized requirement for level doors and tiles, from 1 to 9999.
-- This does not set every door's level: set each door or tile's action ID in the map.
-- Action ID = 1000 + required level, provided the level does not exceed this limit:
--   1001 = level 1       1100 = level 100
--   2000 = level 1000    2500 = level 1500    10999 = level 9999
-- Doors above the configured limit stay locked; tiles above it use storage rules.
-- Tile action IDs in the configured level range cannot also be used for quest storage.
maximumDoorLevel = 9999

-- Movement, Following and Pushing
playerFollowExhaust = 500
diagonalPush = true
stairhopDelay = 1 * 1000
pushCreatureDelay = 1 * 1000
pushInProtectZone = true
allowIndependentCreaturePush = true
storePlayerDirection = false
playerQueryDeepness = -1
canOnlyRopePlayers = true

-- Idle Players
idleWarningTime = 14 * 60 * 1000
idleKickTime = 15 * 60 * 1000

-- Summons
maxPlayerSummons = 2
teleportAllSummons = false
teleportPlayerSummons = true

-- Monster Behavior and Combat
godInvisibleToMonsters = true
monsterAttacksOnlyDamagePlayers = true
monstersCanWalkInFields = true
monsterIdleSpells = true
rateMonsterHealth = 1.0
rateMonsterMana = 1.0
rateMonsterAttack = 0.8
rateMonsterDefense = 1.5

-- Monster Spawns and Despawn
monsterSpawnWalkback = true
allowBlockSpawn = false
deSpawnRange = 2
deSpawnRadius = 50
rateSpawn = 2
rateSpawnMin = 1
rateSpawnMax = 2

-- Monster Boost System
monsterBoostDailyCount = 2
monsterBoostMaxBoosted = 10

-- Monster Loot Messages
monsterLootMessage = 3
monsterLootMessageType = 19

-- AutoLoot System
AutolootEnabled = true
AutoLootBlockIDs = ""
AutoLootMoneyIDs = "2148;2152;2160"
AutoLootMaxItem = 5
AutoLootMaxItemPremium = 5
AutoLootMaxItemFree = 3

-- Map and World
mapAuthor = "Komic"
randomizeTiles = true
storeTrash = true
cleanProtectedZones = true
mapName = "forgotten.otbm"

-- Map Tile Limits
protectionTileLimit = 10
houseTileLimit = 10
tileLimit = 10

-- Trading, NPC Shops and Banking
tradeLimit = 100
shopDropOnNoCapacity = true
alwaysIgnoreEquippedWhenSelling = false
bankSystem = true

-- Mailbox
mailMaxAttempts = 5
mailBlockPeriod = 30 * 60 * 1000
mailAttemptsFadeTime = 5 * 60 * 1000
mailboxDisabledTowns = ""
mailbox_max_label_text = 1024
mailbox_max_items_in_parcel = 128
mailboxInboxLimit = 30

-- Outfits and Appearance
-- Attribute source: "lua" uses data/lib/108-outfit_attributes.lua;
-- "xml" uses the classic attributes in data/XML/outfits.xml; "none" disables both.
-- Outfit definitions and appearance remain available in all modes.
-- Restart the server after changing this setting; /reload config cannot switch it.
-- After restarting, outfit bonuses are rebuilt on login without resetting base skills or equipment bonuses.
outfitAttributesMode = "lua"
allowChangeOutfit = true

-- NOTE: allowLuaShellAccess = false removes os.execute, os.exit, io.popen, package.loadlib,
-- native modules (package.cpath, e.g. luasocket used by isInVPS) and the LuaJIT ffi library
-- from the scripts, so they can no longer start other programs or load native code; they can
-- still read and write files with io.open. A config without this key keeps them.
-- Restart the server after changing this setting.
allowLuaShellAccess = false
allowChangeColors = true
allowChangeAddons = true
addonsOnlyPremium = true
disableOutfitsForPrivilegedPlayers = false

-- Ghost Mode
ghostModeInvisibleEffect = false
ghostModeSpellEffects = true

-- Premium
freePremium = false
premiumForPromotion = true
updatePremiumStateAtStartup = true
-- This legacy value is not used by the GUI; its Premium Account button adds one day.
premiumDaysToAddByGui = 30

-- Death and Corpse Rules
-- Base death experience loss percentage. The native loss value is this value multiplied by 10.
deathLostPercent = 10
deathContainerId = 1987
allowCorpseBlock = false
checkCorpseOwner = true
maxDeathRecords = 5
deathListEnabled = true
deathListRequiredTime = 1 * 60 * 1000
deathAssistCount = 20
displayDeathChannelMessages = true

-- Blessings
blessings = true -- Enables the blessing system. Disabling it prevents blessing effects and purchases.
blessingsOnlyPremium = false -- Restricts blessing purchases and active blessing effects to Premium players.
enableModernBlessings = false -- Enables blessings 6 and 7 (Heart/Blood of the Mountain) in the NPC and !bless command.

-- Classic and modern blessing prices
blessingPriceMode = "modern" -- Blessing price mode: "classic" uses fixed prices; "modern" uses the shared level-based formula.

-- Classic mode: blessings 1-5 use a fixed retroactive cost.
blessingClassicCost = 10000 -- Cost of each classic blessing; the five-blessing total is 50,000.

-- Modern mode formula for all enabled blessings 1-7 and Twist of Fate/PvP blessing.
blessingModernStartLevel = 30 -- Low-level range ends at this level (levels 1-30 use blessingModernBaseCost).
blessingModernHighLevelStart = 120 -- Level at which the regular high-level formula starts; levels below it use the regular level formula.
blessingModernBaseCost = 2000 -- Regular blessing base cost for levels 1-30.
blessingModernLevelCost = 200 -- Regular increase used by 200 * (level - blessingModernLevelOffset) from level 31 through 119.
blessingModernLevelOffset = 20 -- Level offset used by the regular intermediate formula.
blessingModernHighLevelBase = 20000 -- Regular blessing base cost from level 120 onward.
blessingModernHighLevelCost = 75 -- Regular increase per level above blessingModernHighLevelStart.
blessingModernEnhancedMultiplier = 1.30 -- Multiplier applied to enhanced blessings in every pricing range.
blessingModernEnableLevelMultiplier = false -- Enables the optional additional multiplier by player level.
blessingModernConsiderLevelMultiplier = 500 -- Level from which the optional additional multiplier is applied when enabled.
blessingModernLevelMultiplier = 1.30 -- Additional multiplier applied to the calculated price from blessingModernConsiderLevelMultiplier onward.

-- PvP blessing: Twist of Fate is part of the modern blessing pricing system.
-- In classic mode it uses blessingClassicCost; in modern mode it uses the same blessingModern* formula as blessings 6-7.
blessingPvpEnabled = true -- Enables the NPC option to purchase Twist of Fate.
blessingPvpPremium = false -- Requires Premium to purchase Twist of Fate when enabled.

-- Death loss reduction
blessingReductionBase = 30 -- Initial item-loss reduction applied by the first blessing after death.
blessingReductionDecrement = 5 -- Amount by which the item-loss reduction decreases for each additional blessing.
eachBlessReduction = 8 -- Experience-loss percentage reduced by each blessing, with the configured minimum still applied.

-- PvP blessing and fair fight
useFairfightReduction = true -- Applies extra experience-loss reduction when opponents had a higher combined level.
pvpBlessingThreshold = 20 -- PvP damage percentage required for a death to qualify for Twist of Fate handling.
fairFightTimeRange = 60 -- Seconds for which recent damage is included in PvP and fair-fight calculations.

-- Rates and Formulas
experienceStages = false
rateExperience = 5
rateExperienceFromPlayers = 0
rateSkill = 1.0
rateSkillOffline = 0.5
rateMagic = 1.0
rateMagicOffline = 0.5
rateLoot = 2.0
minLevelThresholdForKilledPlayer = 0.9
maxLevelThresholdForKilledPlayer = 1.1

-- Stamina
rateStaminaLoss = 1
rateStaminaGain = 3
rateStaminaThresholdGain = 18
staminaRatingLimitTop = 39 * 60
staminaRatingLimitBottom = 14 * 60
staminaLootLimit = 14 * 60
rateStaminaAboveNormal = 1.5
rateStaminaUnderNormal = 0.5
staminaThresholdOnlyPremium = true

-- Party and Experience Sharing
experienceShareRadiusX = 30
experienceShareRadiusY = 30
experienceShareRadiusZ = 1
partyShareRangeX = 30
partyShareRangeY = 30
partyShareRangeZ = 1
experienceShareLevelDifference = 2 / 3
extraPartyExperienceLimit = 20
extraPartyExperiencePercent = 5
experienceShareActivity = 2 * 60 * 1000
enablePartyVocationBonus = true
twoVocationExpMultiplier = 1.4
threeVocationExpMultiplier = 1.6
fourVocationExpMultiplier = 2.0
noDamagePartyOnlyIfSharedExp = false
noDamagePartyOnlyIfInRange = false
noDamagePartyOnlyIfActive = false
noDamagePartyOnlyIfPvPOff = false

-- Guilds
externalGuildWarsManagement = false
ingameGuildManagement = true
levelToFormGuild = 20
premiumDaysToFormGuild = 0
guildNameMinLength = 4
guildNameMaxLength = 20

-- Houses and Guild Halls
buyableAndSellableHouses = true
houseNeedPremium = true
bedsRequirePremium = true
levelToBuyHouse = 20
housesPerAccount = 1
houseRentAsPrice = false
housePriceAsRent = false
housePriceEachSquare = 1000
-- Server sale commission percentage (integer from 0 to 100).
houseSaleCommissionPercent = 10
houseRentPeriod = "weekly"
houseCleanOld = 8 * 24 * 60 * 60
guildHalls = true
houseSkipInitialRent = true
houseProtection = true
houseOwnedByAccount = false

-- Global Save
-- The scheduled global save runs daily at the configured time.
-- All players are disconnected and world access is blocked until the save finishes.
-- The server waits 3 seconds after disconnecting players before processing the save.
-- When shutdownAtGlobalSave is true, the server saves and shuts down afterward.
-- When false, it reopens the world only after the save and house transactions succeed.
globalSaveEnabled = true
globalSaveHour = 22
globalSaveMinute = 45
shutdownAtGlobalSave = false
cleanMapAtGlobalSave = false

-- Player and World Persistence
savePlayerData = true
saveGlobalStorage = true

-- Highscores
highscoreDisplayPlayers = 10
updateHighscoresAfterMinutes = 60

-- VIP Limits
vipListDefaultLimit = 20
vipListDefaultPremiumLimit = 100
separateVipListPerCharacter = false
