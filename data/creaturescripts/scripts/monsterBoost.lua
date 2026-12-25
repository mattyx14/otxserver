local MAX_BOOSTED_MONSTERS = getConfigValue("monsterBoostMaxBoosted")
local BOOST_MONSTER_STORAGE_BASE = GLOBAL_SYSTEM_STORAGE.BOOST_MONSTERS_BASE
local BOOST_LOOT_BONUS_STORAGE = GLOBAL_SYSTEM_STORAGE.BOOST_LOOT
local BOOST_EXP_BONUS_STORAGE = GLOBAL_SYSTEM_STORAGE.BOOST_EXPERIENCE
local BOOST_COUNT_STORAGE = GLOBAL_SYSTEM_STORAGE.BOOST_COUNT

local ignoredItems = { 1987 }

local function getBoostedMonsters()
	local boosted = {}

	local count = getStorage(BOOST_COUNT_STORAGE)
	if not count or count <= 0 then
		return boosted
	end

	local capacity = GLOBAL_SYSTEM_STORAGE.BOOST_MONSTERS_LAST - BOOST_MONSTER_STORAGE_BASE + 1
	if MAX_BOOSTED_MONSTERS < 1 or MAX_BOOSTED_MONSTERS > capacity then
		print("[MonsterBoost] ERROR: Invalid boosted monster storage range")
		return boosted
	end
	if count > MAX_BOOSTED_MONSTERS then
		count = MAX_BOOSTED_MONSTERS
	end

	for i = 0, count - 1 do
		local name = getStorage(BOOST_MONSTER_STORAGE_BASE + i)
		if name and name ~= "" then
			name = name:lower()
			table.insert(boosted, name)
		end
	end

	return boosted
end

function onLogin(cid)
	registerCreatureEvent(cid, "MBKill")

	local boosted = getBoostedMonsters()
	if #boosted > 0 then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_ORANGE,
			"[Monster Boost]: Today's boosted monsters are: >> "
			.. table.concat(boosted, ", ") .. " <<")
	end
	return true
end

local function addBonusLoot(cid, corpsePos, monsterName)
	local corpse = getTileItemByType(corpsePos, ITEM_TYPE_CONTAINER)
	if corpse.uid <= 0 or not isCorpse(corpse.uid) then
		return true
	end

	local lootBonus = getStorage(BOOST_LOOT_BONUS_STORAGE)
	local lootList = getMonsterLootList(monsterName)
	if not lootList then
		return true
	end

	local randomFactor = math.random(100, 200) / 100
	local finalBonus = (lootBonus / 100) * randomFactor

	local bonusBag = doCreateItemEx(1987, 1)
	if not bonusBag or bonusBag <= 0 then
		return true
	end

	for _, loot in ipairs(lootList) do
		if not isInArray(ignoredItems, loot.id) then
			local chance = loot.chance * (1 + finalBonus)

			if math.random(1, 100000) <= chance then
				local count = loot.countmax and math.random(1, loot.countmax) or 1
				if not doAddContainerItemVirtual(bonusBag, loot.id, count) then
					print("[Warning - Monster Boost] Unable to add bonus loot " .. loot.id .. ".")
				end
			end
		end
	end

	if doAddContainerItemEx(corpse.uid, bonusBag) ~= RETURNVALUE_NOERROR then
		doRemoveItem(bonusBag)
	end
	return true
end

function onKill(cid, target)
	if not isMonster(target) then
		return true
	end

	local boosted = getBoostedMonsters()
	if #boosted == 0 then
		return true
	end

	local name = string.lower(getCreatureName(target))

	local isBoosted = false
	for _, m in ipairs(boosted) do
		if name == m then
			isBoosted = true
			break
		end
	end

	if not isBoosted then
		return true
	end

	local info = getMonsterInfo(name)
	local baseExp = info.experience or 0
	local rate = getExperienceStage(getPlayerLevel(cid))
	local expBonus = getStorage(BOOST_EXP_BONUS_STORAGE)

	local exp = math.ceil(baseExp * rate * (expBonus / 100))
	doPlayerAddExperience(cid, exp)

	local pos = getThingPos(target)
	addEvent(addBonusLoot, 10, cid, pos, name)
	addEvent(doSendAnimatedText, 50, getThingPos(cid), "+" .. exp .. " EXP", 19)

	return true
end
