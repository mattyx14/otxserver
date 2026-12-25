local NUMBER_OF_BOOSTED_MONSTERS = getConfigValue("monsterBoostDailyCount")
local MAX_BOOSTED_MONSTERS = getConfigValue("monsterBoostMaxBoosted")

local BOOST_MONSTER_STORAGE_BASE = GLOBAL_SYSTEM_STORAGE.BOOST_MONSTERS_BASE
local BOOST_LOOT_BONUS_STORAGE = GLOBAL_SYSTEM_STORAGE.BOOST_LOOT
local BOOST_EXP_BONUS_STORAGE = GLOBAL_SYSTEM_STORAGE.BOOST_EXPERIENCE
local BOOST_COUNT_STORAGE = GLOBAL_SYSTEM_STORAGE.BOOST_COUNT

local function loadMonsterList()
	local monsters = getMonsterList() or {}
	for index, name in ipairs(monsters) do
		monsters[index] = name:lower()
	end
	return monsters
end

local function clearBoostSlots()
	for i = 0, MAX_BOOSTED_MONSTERS - 1 do
		doSetStorage(BOOST_MONSTER_STORAGE_BASE + i, "")
	end
end

local function setDailyBoost()
	local capacity = GLOBAL_SYSTEM_STORAGE.BOOST_MONSTERS_LAST - BOOST_MONSTER_STORAGE_BASE + 1
	if MAX_BOOSTED_MONSTERS < 1 or MAX_BOOSTED_MONSTERS > capacity or
		NUMBER_OF_BOOSTED_MONSTERS < 1 or NUMBER_OF_BOOSTED_MONSTERS > MAX_BOOSTED_MONSTERS then
		print("[MonsterBoost] ERROR: Invalid boosted monster count or storage range")
		return false
	end
	math.randomseed(os.time() + math.floor(os.clock() * 100000))

	local monsterList = loadMonsterList()
	if #monsterList < NUMBER_OF_BOOSTED_MONSTERS then
		print("[MonsterBoost] ERROR: Not enough loaded monsters")
		return false
	end

	clearBoostSlots()

	local selected = {}

	while #selected < NUMBER_OF_BOOSTED_MONSTERS do
		local m = monsterList[math.random(1, #monsterList)]
		local exists = false

		for _, v in ipairs(selected) do
			if v == m then
				exists = true
				break
			end
		end

		if not exists then
			table.insert(selected, m)
		end
	end

	local lootBonus = math.random(10, 50)
	local expBonus  = math.random(20, 48)

	for i, monsterName in ipairs(selected) do
		doSetStorage(BOOST_MONSTER_STORAGE_BASE + i - 1, monsterName)
	end

	doSetStorage(BOOST_LOOT_BONUS_STORAGE, lootBonus)
	doSetStorage(BOOST_EXP_BONUS_STORAGE, expBonus)
	doSetStorage(BOOST_COUNT_STORAGE, #selected)

	print("[Monster Boost]: Today's boosted monsters are: >> "
		.. table.concat(selected, ", ") .. " <<")

	return true
end

function onStartup()
	addEvent(function()
		setDailyBoost()
	end, 2000)

	return true
end

function onThink(interval)
	return true
end
