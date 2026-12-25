-- Player system keys are separate from quest item and action IDs (0-65535).
-- Keys shared with the server are supplied by sources/const.h.
-- Old keys are not migrated or deleted; first-item rewards and offer counters
-- start again when the new keys have no existing values.
local sharedKeys = assert(SERVER_SYSTEM_STORAGE_KEYS, "Server system storage keys are unavailable")
local function sharedKey(name)
	return assert(tonumber(sharedKeys[name]), "Invalid server system storage key: " .. name)
end

SYSTEM_STORAGE = {
	SPELL_DISPLAY = sharedKey("SPELL_DISPLAY"),
	HELP_MUTE = sharedKey("HELP_MUTE"),
	MAGIC_WALL_DISPLAY = sharedKey("MAGIC_WALL_DISPLAY"),
	DODGE = sharedKey("DODGE"),
	HEALTH_DISPLAY = sharedKey("HEALTH_DISPLAY"),
	BANK_PIN = 100005,
	FIRST_ITEMS = 100006,
	ADVANCE_SPELLS = 100007,
	RENAME = 100008,
	TRADE_OFFERS = 100009,
	AFK = 100010,
	GUILD_COLOR = 100011,
	MARRIAGE_PROPOSAL = 100012,
	POLL_VOTE = 100013,
	MONSTER_KILLS_FIRST = 100014,
	MONSTER_KILLS_SECOND = 100015,
	SPELLS_COOLDOWN = 100020,
	TRADE_COOLDOWN = 100021,
	BALANCE_COOLDOWN = 100030,
	COMMANDS_COOLDOWN = 100031,
	DEATHLIST_COOLDOWN = 100032,
	FRAGS_COOLDOWN = 100033,
	LEAVEHOUSE_COOLDOWN = 100034,
	ONLINE_COOLDOWN = 100035,
	PVP_COOLDOWN = 100036,
	SERVERINFO_COOLDOWN = 100037,
	SOFTWARE_COOLDOWN = 100038,
	SPY_COOLDOWN = 100039,
	UPTIME_COOLDOWN = 100040,
	WAR_COOLDOWN = 100041,
	NEWS_COOLDOWN = 100042,
	GENDER_COOLDOWN = 100050,
	PREMIUM_COOLDOWN = 100051,
	SAVE_COOLDOWN = 100052,
	PLAYER_INFO_COOLDOWN = 100053,
	CAST_COOLDOWN = 100054,
	RESET_CHECK_COOLDOWN = 100055,
	BLESS_COOLDOWN = 100056,
	BLESS_INFO_COOLDOWN = 100057,
	REFILL_BOOTS_COOLDOWN = 100058,
	PROMOTION_COOLDOWN = 100059,
	GUILD_MEMBERS_COOLDOWN = 100060,
	GUILD_CAST_COOLDOWN = 100061,
	GUILD_OUTFIT_COOLDOWN = 100062,
	SHOP_COOLDOWN = 100063,
	SMILES_COOLDOWN = 100064,
	CREATURE_TEXT_COOLDOWN = 100065,
	CREATURE_SAY_COOLDOWN = 100066,
	POINTS_RENAME_COOLDOWN = 100067,
	STAMINA_COOLDOWN = 100068,
	GIVE_ITEM_COOLDOWN = 100069,
	HOUSEBUY_COOLDOWN = 100070,
	HOUSESELL_COOLDOWN = 100071,
	MIRROR_COOLDOWN = 100072,
	SEASHELL_COOLDOWN = 100073,
}

-- Global storage is world-scoped and separate from player storage.
GLOBAL_SYSTEM_STORAGE = {
	POLL_ACTIVE = 120000,
	POLL_YES = 120001,
	POLL_NO = 120002,
	POLL_SEQUENCE = 120003,
	POLL_END = 120004,
	BOOST_LOOT = 120010,
	BOOST_EXPERIENCE = 120011,
	BOOST_COUNT = 120012,
	BOOST_MONSTERS_BASE = 120100,
	BOOST_MONSTERS_LAST = 129999,
}

local function validateKeys(keys)
	local used = {}
	for name, key in pairs(keys) do
		assert(type(key) == "number" and key % 1 == 0 and key > 65535 and key < 10000000,
			"Invalid system storage key: " .. name)
		assert(not used[key], "Duplicate system storage key: " .. name .. " and " .. tostring(used[key]))
		used[key] = name
	end
end

validateKeys(SYSTEM_STORAGE)
validateKeys(GLOBAL_SYSTEM_STORAGE)
assert(GLOBAL_SYSTEM_STORAGE.BOOST_MONSTERS_BASE <= GLOBAL_SYSTEM_STORAGE.BOOST_MONSTERS_LAST,
	"Invalid monster boost storage range")
for name, key in pairs(GLOBAL_SYSTEM_STORAGE) do
	if name ~= "BOOST_MONSTERS_BASE" and name ~= "BOOST_MONSTERS_LAST" then
		assert(key < GLOBAL_SYSTEM_STORAGE.BOOST_MONSTERS_BASE or key > GLOBAL_SYSTEM_STORAGE.BOOST_MONSTERS_LAST,
			"System storage key overlaps the monster boost range: " .. name)
	end
end
