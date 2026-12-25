function isInArray(array, value, caseSensitive)
	if (caseSensitive == nil or caseSensitive == false) and type(value) == "string" then
		local lowerValue = value:lower()
		for _, _value in ipairs(array) do
			if type(_value) == "string" and lowerValue == _value:lower() then
				return true
			end
		end
	else
		for _, _value in ipairs(array) do
			if value == _value then
				return true
			end
		end
	end

	return false
end

function getReturnValueDescription(ret)
	local messages = {
		[RETURNVALUE_NOTPOSSIBLE] = "Sorry, not possible.",
		[RETURNVALUE_NOTENOUGHROOM] = "There is not enough room.",
		[RETURNVALUE_PLAYERISPZLOCKED] = "You cannot enter a protection zone after attacking another player.",
		[RETURNVALUE_PLAYERISNOTINVITED] = "You are not invited.",
		[RETURNVALUE_CANNOTTHROW] = "You cannot throw there.",
		[RETURNVALUE_THEREISNOWAY] = "There is no way.",
		[RETURNVALUE_DESTINATIONOUTOFREACH] = "Destination is out of reach.",
		[RETURNVALUE_NOTMOVABLE] = "You cannot move this object.",
		[RETURNVALUE_DROPTWOHANDEDITEM] = "Drop the double-handed object first.",
		[RETURNVALUE_BOTHHANDSNEEDTOBEFREE] = "Both hands need to be free.",
		[RETURNVALUE_CANONLYUSEONEWEAPON] = "You may use only one weapon.",
		[RETURNVALUE_CANNOTBEDRESSED] = "You cannot dress this object there.",
		[RETURNVALUE_PUTTHISOBJECTINYOURHAND] = "Put this object in your hand.",
		[RETURNVALUE_PUTTHISOBJECTINBOTHHANDS] = "Put this object in both hands.",
		[RETURNVALUE_TOOFARAWAY] = "Too far away.",
		[RETURNVALUE_FIRSTGODOWNSTAIRS] = "First go downstairs.",
		[RETURNVALUE_FIRSTGOUPSTAIRS] = "First go upstairs.",
		[RETURNVALUE_CONTAINERNOTENOUGHROOM] = "You cannot put more objects in this container.",
		[RETURNVALUE_NOTENOUGHCAPACITY] = "This object is too heavy for you to carry.",
		[RETURNVALUE_CANNOTPICKUP] = "You cannot take this object.",
		[RETURNVALUE_THISISIMPOSSIBLE] = "This is impossible.",
		[RETURNVALUE_DEPOTISFULL] = "Your depot is full.",
		[RETURNVALUE_CANNOTUSETHISOBJECT] = "You cannot use this object.",
		[RETURNVALUE_NOTREQUIREDLEVELTOUSERUNE] = "You do not have the required magic level to use this rune.",
		[RETURNVALUE_NOTENOUGHLEVEL] = "You do not have enough level.",
		[RETURNVALUE_NOTENOUGHMAGICLEVEL] = "You do not have enough magic level.",
		[RETURNVALUE_NOTENOUGHMANA] = "You do not have enough mana.",
		[RETURNVALUE_NOTENOUGHSOUL] = "You do not have enough soul.",
		[RETURNVALUE_YOUAREEXHAUSTED] = "You are exhausted.",
		[RETURNVALUE_PLAYERISNOTREACHABLE] = "Player is not reachable.",
		[RETURNVALUE_CREATUREISNOTREACHABLE] = "Creature is not reachable.",
		[RETURNVALUE_ACTIONNOTPERMITTEDINPROTECTIONZONE] = "This action is not permitted in a protection zone.",
		[RETURNVALUE_YOUNEEDPREMIUMACCOUNT] = "You need a premium account.",
		[RETURNVALUE_YOUNEEDTOLEARNTHISSPELL] = "You need to learn this spell first.",
		[RETURNVALUE_YOURVOCATIONCANNOTUSETHISSPELL] = "Your vocation cannot use this spell.",
		[RETURNVALUE_TILEISFULL] = "You cannot add more items on this tile."
	}

	if ret == nil then
		return "The server rejected the operation."
	end
	return messages[tonumber(ret)] or "The server rejected the operation."
end

function processQuestReward(cid, item, storage, experience)
	if not storage or storage > 65535 then
		return false
	end

	if getCreatureStorage(cid, storage) > 0 then
		local description = getItemDescriptions(item.uid)
		doPlayerSendTextMessage(cid, MESSAGE_EVENT_ADVANCE, "The " .. description.name .. " is empty.")
		return true
	end

	local rewards = {}
	local reward = nil
	if isContainer(item.uid) then
		for index = 0, getContainerSize(item.uid) - 1 do
			local contained = getContainerItem(item.uid, index)
			if contained.uid > 0 then
				table.insert(rewards, contained)
			end
		end
		if #rewards == 0 then
			reward = doCopyItem(item, false)
		end
	else
		reward = doCopyItem(item, false)
	end

	if #rewards == 1 then
		reward = doCopyItem(rewards[1], true)
	elseif #rewards > 20 then
		reward = doCopyItem(item, false)
	elseif #rewards > 1 then
		local containerId = #rewards > 8 and 1988 or 1987
		reward = getThing(doCreateItemEx(containerId, 1))
		if not reward or reward.uid <= 0 then
			doPlayerSendTextMessage(cid, MESSAGE_EVENT_ADVANCE,
				"The quest reward could not be prepared.")
			return true
		end
		for index, contained in ipairs(rewards) do
			local copy = doCopyItem(contained, true)
			if not copy or copy.uid <= 0 or doAddContainerItemEx(reward.uid, copy.uid) ~= RETURNVALUE_NOERROR then
				if copy and copy.uid > 0 then
					doRemoveItem(copy.uid)
				end
				doRemoveItem(reward.uid)
				doPlayerSendTextMessage(cid, MESSAGE_EVENT_ADVANCE,
					"The quest reward could not be prepared.")
				return true
			end
		end
	end

	if not reward or reward.uid <= 0 then
		doPlayerSendTextMessage(cid, MESSAGE_EVENT_ADVANCE,
			"The quest reward could not be prepared.")
		return true
	end

	local description = getItemDescriptions(reward.uid)
	local result = "You have found " .. description.article .. " " .. description.name
	local ret = doPlayerAddItemEx(cid, reward.uid, false)
	if ret ~= RETURNVALUE_NOERROR then
		doRemoveItem(reward.uid)
		local reason
		if ret == RETURNVALUE_NOTENOUGHCAPACITY then
			reason = "you do not have enough capacity"
		elseif ret == RETURNVALUE_NOTENOUGHROOM or ret == RETURNVALUE_CONTAINERNOTENOUGHROOM then
			reason = "you do not have enough room"
		else
			reason = getReturnValueDescription(ret):lower()
		end
		result = result .. ", but you cannot take it: " .. reason .. ". The quest was not completed; free space or capacity and try again"
		doPlayerSendTextMessage(cid, MESSAGE_EVENT_ADVANCE, result .. ".")
		return true
	end

	doCreatureSetStorage(cid, storage, 1)
	if experience and experience > 0 then
		doPlayerAddExpEx(cid, experience)
	end
	doPlayerSendTextMessage(cid, MESSAGE_EVENT_ADVANCE, result .. ".")
	return true
end

function doPlayerGiveItem(cid, itemid, amount, subType)
	local item = 0
	if isItemStackable(itemid) then
		local remaining = amount
		repeat
			local stack = math.min(remaining, 100)
			item = doCreateItemEx(itemid, stack)
			if not item or item <= 0 then
				return false
			end
			if doPlayerAddItemEx(cid, item, true) ~= RETURNVALUE_NOERROR then
				doRemoveItem(item)
				return false
			end
			remaining = remaining - stack
		until remaining <= 0
	else
		for i = 1, amount do
			item = doCreateItemEx(itemid, subType)
			if not item or item <= 0 then
				return false
			end
			if itemid == ITEM_PARCEL then
				local label = doCreateItemEx(ITEM_LABEL, 1)
				if not label or label <= 0 or doAddContainerItemEx(item, label) ~= RETURNVALUE_NOERROR then
					if label and label > 0 then
						doRemoveItem(label)
					end
					doRemoveItem(item)
					return false
				end
			end
			if doPlayerAddItemEx(cid, item, true) ~= RETURNVALUE_NOERROR then
				doRemoveItem(item)
				return false
			end
		end
	end

	return true
end

function doAddContainerItemVirtual(container, itemid, count)
	local info = getItemInfo(itemid)
	if not info then
		return false
	end

	count = count or 1
	local hasSubType = info.stackable or info.charges > 0 or
		info.group == ITEM_GROUP_FLUID or info.group == ITEM_GROUP_SPLASH
	local remaining = info.stackable and math.max(1, count) or (hasSubType and 1 or math.max(1, count))
	local firstItem
	while remaining > 0 do
		local value = info.stackable and math.min(100, remaining) or (hasSubType and count or 1)
		local item = doCreateItemEx(itemid, value)
		if not item or item <= 0 then
			return false
		end
		if itemid == ITEM_PARCEL and not doAddContainerItemVirtual(item, ITEM_LABEL, 1) then
			doRemoveItem(item)
			return false
		end
		if doAddContainerItemEx(container, item) ~= RETURNVALUE_NOERROR then
			doRemoveItem(item)
			return false
		end
		-- A merged stack may consume the temporary item and invalidate its UID.
		firstItem = firstItem or (info.stackable and true or item)
		remaining = remaining - (info.stackable and value or 1)
	end
	return firstItem or false
end

function doPlayerGiveItemContainer(cid, containerid, itemid, amount, subType)
	for i = 1, amount do
		local container = doCreateItemEx(containerid, 1)
		if not container or container <= 0 then
			return false
		end
		for x = 1, getContainerCapById(containerid) do
			if not doAddContainerItemVirtual(container, itemid, subType) then
				doRemoveItem(container)
				return false
			end
		end

		if doPlayerAddItemEx(cid, container, true) ~= RETURNVALUE_NOERROR then
			doRemoveItem(container)
			return false
		end
	end

	return true
end

function doPlayerTakeItem(cid, itemid, amount)
	return getPlayerItemCount(cid, itemid) >= amount and doPlayerRemoveItem(cid, itemid, amount)
end

function isNpcTradeContainer(itemid)
	local info = getItemInfo(itemid)
	return info and (info.group == ITEM_GROUP_CONTAINER or info.type == ITEM_TYPE_DEPOT) or false
end

function doPlayerRemoveEmptyContainers(cid, itemid, amount, subType, ignoreEquipped, allowPartial)
	local candidates, containers = {}, {}
	local function inspect(item, equipped)
		if item.uid == 0 or item.items == nil then
			return
		end
		if item.itemid == itemid and (not equipped or not ignoreEquipped) and
			(subType == nil or subType == -1 or item.type == subType) and #item.items == 0 then
			table.insert(candidates, item.uid)
		else
			table.insert(containers, item.uid)
		end
	end

	for slot = CONST_SLOT_FIRST, CONST_SLOT_LAST do
		inspect(getPlayerSlotItem(cid, slot), true)
	end
	local index = 1
	while index <= #containers and #candidates < amount do
		local container = containers[index]
		for slot = 0, getContainerSize(container) - 1 do
			inspect(getContainerItem(container, slot), false)
		end
		index = index + 1
	end

	if not allowPartial and #candidates < amount then
		return 0
	end
	local removed = 0
	for i = 1, math.min(amount, #candidates) do
		if not doRemoveItem(candidates[i]) then
			print("[Error - doPlayerRemoveEmptyContainers] Could not remove container " .. itemid .. " from " .. getPlayerName(cid) .. ".")
			break
		end
		removed = removed + 1
	end
	return removed
end

function doPlayerSellItem(cid, itemid, count, cost)
	if isNpcTradeContainer(itemid) then
		local removed = doPlayerRemoveEmptyContainers(cid, itemid, count, -1, false, false)
		if removed == 0 then
			return false
		end
		if removed < count then
			cost = cost * removed / count
			doPlayerSendCancel(cid, "Only " .. removed .. " empty container(s) could be sold.")
		end
		if not doPlayerAddMoney(cid, cost) then
			error("[doPlayerSellItem] Could not add money to: " .. getPlayerName(cid) .. " (" .. cost .. "gp).")
		end
		return removed == count
	end

	if not doPlayerTakeItem(cid, itemid, count) then
		return false
	end
	if not doPlayerAddMoney(cid, cost) then
		error("[doPlayerSellItem] Could not add money to: " .. getPlayerName(cid) .. " (" .. cost .. "gp).")
	end

	return true
end

local function withdrawPlayerMoney(cid, amount)
	if type(amount) ~= "number" or amount ~= amount or amount < 0 or amount >= 9223372036854775808.0 or amount ~= math.floor(amount) then
		return false, "Invalid amount."
	end

	local balance = getPlayerBalance(cid)
	if type(balance) ~= "number" or amount > balance then
		return false, "Not enough balance."
	end
	if not doPlayerSetBalance(cid, balance - amount) then
		return false, "Withdrawal failed. Your balance was not changed."
	end
	if not doPlayerAddMoney(cid, amount) then
		print("[Error - withdrawPlayerMoney] Delivery is uncertain for player " .. tostring(cid) .. ", amount " .. tostring(amount) .. ".")
		return false, "Your account was debited, but delivery is uncertain. Check your inventory and the ground, and contact an administrator.", true
	end
	return true
end

function doPlayerWithdrawMoney(cid, amount)
	if not getBooleanFromString(getConfigInfo("bankSystem")) then
		return false
	end

	local ok, message, uncertain = withdrawPlayerMoney(cid, amount)
	if uncertain then
		doPlayerSendCancel(cid, message)
	end
	return ok
end

function doPlayerDepositMoney(cid, amount)
	if not getBooleanFromString(getConfigInfo("bankSystem")) then
		return false
	end

	if not doPlayerRemoveMoney(cid, amount) then
		return false
	end

	doPlayerSetBalance(cid, getPlayerBalance(cid) + amount)
	return true
end

function doPlayerAddStamina(cid, minutes)
	return doPlayerSetStamina(cid, getPlayerStamina(cid) + minutes)
end

function isPremium(cid)
	return (isPlayer(cid) and (getPlayerPremiumDays(cid) > 0 or getBooleanFromString(getConfigValue("freePremium"))))
end

function getMonthDayEnding(day)
	if day == "01" or day == "21" or day == "31" then
		return "st"
	elseif day == "02" or day == "22" then
		return "nd"
	elseif day == "03" or day == "23" then
		return "rd"
	end

	return "th"
end

function getMonthString(m)
	return os.date("%B", os.time({ year = 1970, month = m, day = 1 }))
end

function getArticle(str)
	return str:find("[AaEeIiOoUuYy]") == 1 and "an" or "a"
end

function doNumberFormat(i)
	local str, found = string.gsub(i, "(%d)(%d%d%d)$", "%1,%2", 1), 0
	repeat
		str, found = string.gsub(str, "(%d)(%d%d%d),", "%1,%2,", 1)
	until found == 0
	return str
end

function doPlayerAddAddons(cid, addon)
	for i = 1, #maleOutfits do
		doPlayerAddOutfit(cid, maleOutfits[i], addon)
	end

	for i = 1, #femaleOutfits do
		doPlayerAddOutfit(cid, femaleOutfits[i], addon)
	end
end

function getTibiaTime(num)
	local minutes, hours = getWorldTime(), 0
	while minutes > 60 do
		hours = hours + 1
		minutes = minutes - 60
	end

	if num then
		return { hours = hours, minutes = minutes }
	end

	return {
		hours = hours < 10 and "0" .. hours or "" .. hours,
		minutes = minutes < 10 and "0" .. minutes or "" .. minutes,
	}
end

function doWriteLogFile(file, text)
	local f = io.open(file, "a+")
	if not f then
		return false
	end

	f:write("[" .. os.date("%d/%m/%Y %H:%M:%S") .. "] " .. text .. "\n")
	f:close()
	return true
end

function getExperienceForLevel(lv)
	lv = lv - 1
	return ((50 * lv * lv * lv) - (150 * lv * lv) + (400 * lv)) / 3
end

function doMutePlayer(cid, time, sub)
	local condition = createConditionObject(CONDITION_MUTED, (time == -1 and time or time * 1000))
	if type(sub) == "number" then
		setConditionParam(condition, CONDITION_PARAM_SUBID, sub, false)
	end

	return doAddCondition(cid, condition, false)
end

function doSummonCreature(name, pos)
	local cid = doCreateMonster(name, pos, false, false)
	if not cid then
		cid = doCreateNpc(name, pos)
	end

	return cid
end

function getPlayersOnlineEx()
	local players = {}
	for i, cid in ipairs(getPlayersOnline()) do
		table.insert(players, getCreatureName(cid))
	end

	return players
end

function isPlayer(cid)
	return isCreature(cid) and cid >= AUTOID_PLAYERS and cid < AUTOID_MONSTERS
end

function isPlayerGhost(cid)
	return isPlayer(cid)
		and (
			getCreatureCondition(cid, CONDITION_GAMEMASTER, GAMEMASTER_INVISIBLE, CONDITIONID_DEFAULT)
			or getPlayerFlagValue(cid, PLAYERFLAG_CANNOTBESEEN)
		)
end

function isMonster(cid)
	return isCreature(cid) and cid >= AUTOID_MONSTERS and cid < AUTOID_NPCS
end

function isNpc(cid)
	-- Npc IDs are over int32_t range (which is default for lua_pushnumber),
	-- therefore number is always a negative value.
	return isCreature(cid) and (cid < 0 or cid >= AUTOID_NPCS)
end

function isUnderWater(cid)
	return isInArray(underWater, getTileInfo(getCreaturePosition(cid)).itemid)
end

local function skillInteger(value)
	if type(value) ~= "number" then
		return nil
	end
	return math.tointeger(value)
end

local function validSkillPlayer(cid)
	local uid = skillInteger(cid)
	return uid and uid >= 0 and uid <= 4294967295
end

local function checkedLevelExperience(level)
	local n = level - 1
	-- The server's level formula multiplies by 50 before dividing by 3.
	if n < 0 or 50.0 * n * n * n >= 18446744073709551616.0 then
		return nil
	end
	local factor = n * n - 3 * n + 8
	if n % 3 == 0 then
		n = n // 3
	else
		factor = factor // 3
	end
	if n ~= 0 and factor > math.maxinteger // 50 // n then
		return nil
	end
	return 50 * n * factor
end

function doPlayerAddLevel(cid, amount, round)
	amount = amount == nil and 1 or skillInteger(amount)
	if not validSkillPlayer(cid) or not amount or amount == 0 then
		return false, "invalid player or amount"
	end
	local level = skillInteger(getPlayerLevel(cid))
	if not level or level < 1 or level > 4294967294 or amount < 1 - level or amount > 4294967294 - level then
		return false, "invalid target level"
	end
	local target = level + amount
	local targetExperience = checkedLevelExperience(target)
	local targetNextExperience = checkedLevelExperience(target + 1)
	local levelExperience = checkedLevelExperience(level)
	local levelNextExperience = checkedLevelExperience(level + 1)
	local currentExperience = skillInteger(getPlayerExperience(cid))
	if not targetExperience or not targetNextExperience or not levelExperience or not levelNextExperience
		or not currentExperience or currentExperience < levelExperience or currentExperience >= levelNextExperience then
		return false, "experience is not representable"
	end
	local baseExperience = round and currentExperience or levelExperience
	local difference = targetExperience - baseExperience
	if (difference > 0 and currentExperience > math.maxinteger - difference)
		or (difference < 0 and currentExperience < -difference) then
		return false, "experience change is not representable"
	end
	local expectedExperience = currentExperience + difference
	local low, high = 1, math.max(level, target) + 1
	while low + 1 < high do
		local middle = (low + high) // 2
		if checkedLevelExperience(middle) <= expectedExperience then
			low = middle
		else
			high = middle
		end
	end
	if not doPlayerValidateLevelChange(cid, low) then
		return false, "player unavailable or level change would produce unrepresentable attributes"
	end
	if difference == 0 or not doPlayerAddExperience(cid, difference) then
		return false, "experience change failed; effects may have been applied"
	end
	if getPlayerExperience(cid) ~= expectedExperience or getPlayerLevel(cid) ~= low then
		return false, "experience change did not complete as expected; effects were not rolled back"
	end
	return true
end

function doPlayerAddMagLevel(cid, amount)
	amount = amount == nil and 1 or skillInteger(amount)
	if not validSkillPlayer(cid) or not amount or amount <= 0 then
		return false, "invalid player or amount"
	end
	for i = 1, amount do
		local success, reason = doPlayerAdvanceOneSkill(cid, SKILL__MAGLEVEL)
		if not success then
			return false, (reason or "magic level change failed") .. "; " .. (i - 1)
				.. " steps completed; the failed step may also have changed state", i - 1
		end
	end
	return true
end

function doPlayerAddSkill(cid, skill, amount, round)
	amount = amount == nil and 1 or skillInteger(amount)
	skill = skillInteger(skill)
	if not validSkillPlayer(cid) or not skill or not amount or amount == 0 then
		return false, "invalid player, skill or amount"
	end
	if skill == SKILL__LEVEL then
		return doPlayerAddLevel(cid, amount, round)
	elseif skill == SKILL__MAGLEVEL then
		return doPlayerAddMagLevel(cid, amount)
	elseif skill < SKILL_FIRST or skill > SKILL_LAST or amount < 0 then
		return false, "invalid skill or amount"
	end

	for i = 1, amount do
		local success, reason = doPlayerAdvanceOneSkill(cid, skill)
		if not success then
			return false, (reason or "skill change failed") .. "; " .. (i - 1)
				.. " steps completed; the failed step may also have changed state", i - 1
		end
	end
	return true
end

function isPrivateChannel(channelId)
	return channelId >= CHANNEL_PRIVATE
end

function doBroadcastMessage(text, class)
	local class = class or MESSAGE_STATUS_WARNING
	if type(class) == "string" then
		local className = MESSAGE_TYPES[class]
		if className == nil then
			return false
		end

		class = className
	elseif class < MESSAGE_FIRST or class > MESSAGE_LAST then
		return false
	end

	for _, pid in ipairs(getPlayersOnline()) do
		doPlayerSendTextMessage(pid, class, text)
	end

	if getConfigValue("displayBroadcastLog") then
		print("> Broadcasted message: " .. text .. ".")
	end

	return true
end

function doPlayerBroadcastMessage(cid, text, class, checkFlag, ghost)
	local checkFlag, ghost, class = checkFlag or true, ghost or false, class or TALKTYPE_BROADCAST
	if checkFlag and not getPlayerFlagValue(cid, PLAYERFLAG_CANBROADCAST) then
		return false
	end

	if type(class) == "string" then
		local className = TALKTYPE_TYPES[class]
		if className == nil then
			return false
		end

		class = className
	elseif class < TALKTYPE_FIRST or class > TALKTYPE_LAST then
		return false
	end

	for _, pid in ipairs(getPlayersOnline()) do
		doCreatureSay(cid, text, class, ghost, pid)
	end

	print("> " .. getCreatureName(cid) .. ' broadcasted message: "' .. text .. '".')
	return true
end

function doCopyItem(item, attributes)
	local attributes = ((type(attributes) == "table") and attributes or { "aid" })

	local ret = doCreateItemEx(item.itemid, item.type)
	if not ret or ret <= 0 then
		return false
	end
	for _, key in ipairs(attributes) do
		local value = getItemAttribute(item.uid, key)
		if value ~= nil then
			doItemSetAttribute(ret, key, value)
		end
	end

	if isContainer(item.uid) then
		for i = (getContainerSize(item.uid) - 1), 0, -1 do
			local tmp = getContainerItem(item.uid, i)
			if tmp.itemid > 0 then
				local copy = doCopyItem(tmp, attributes)
				if not copy or copy.uid <= 0 or doAddContainerItemEx(ret, copy.uid) ~= RETURNVALUE_NOERROR then
					if copy and copy.uid > 0 then
						doRemoveItem(copy.uid)
					end
					doRemoveItem(ret)
					return false
				end
			end
		end
	end

	return getThing(ret)
end

function doSetItemText(uid, text, writer, date)
	local thing = getThing(uid)
	if thing.itemid < 100 then
		return false
	end

	doItemSetAttribute(uid, "text", text)
	if writer ~= nil then
		doItemSetAttribute(uid, "writer", tostring(writer))
		if date ~= nil then
			doItemSetAttribute(uid, "date", tonumber(date))
		end
	end

	return true
end

function getItemWeightById(itemid, count, precision)
	local item, count, precision = getItemInfo(itemid), count or 1, precision or false
	if not item then
		return false
	end

	if count > 100 then
		-- print a warning, as its impossible to have more than 100 stackable items without "cheating" the count
		print("[Warning] getItemWeightById", "Calculating weight for more than 100 items!")
	end

	local weight = item.weight * count
	return precision and weight or math.round(weight, 2)
end

function choose(...)
	local arg = { ... }
	return arg[math.random(1, table.maxn(arg))]
end

function doPlayerAddExpEx(cid, amount)
	if not doPlayerAddExp(cid, amount) then
		return false
	end

	local position = getThingPosition(cid)
	doPlayerSendTextMessage(
		cid,
		MESSAGE_EXPERIENCE,
		"You gained " .. amount .. " experience.",
		amount,
		COLOR_WHITE,
		position
	)

	local spectators, name = getSpectators(position, 7, 7), getCreatureName(cid)
	for _, pid in ipairs(spectators) do
		if isPlayer(pid) and cid ~= pid then
			doPlayerSendTextMessage(
				pid,
				MESSAGE_EXPERIENCE_OTHERS,
				name .. " gained " .. amount .. " experience.",
				amount,
				COLOR_WHITE,
				position
			)
		end
	end

	return true
end

function getItemTopParent(uid)
	local parent = getItemParent(uid)
	if not parent or parent.uid == 0 then
		return nil
	end

	for i = 1, 1000 do
		local tmp = getItemParent(parent.uid)
		if tmp and tmp.uid ~= 0 and (not parent or parent.uid == 0 or tmp.uid ~= parent.uid) then
			parent = tmp
		else
			break
		end
	end

	return parent
end

function getItemHolder(uid)
	local parent = getItemParent(uid)
	if not parent or parent.uid == 0 then
		return nil
	end

	local holder = nil
	for i = 1, 1000 do
		local tmp = getItemParent(parent.uid)
		if tmp and tmp.uid ~= 0 and (not parent or parent.uid == 0 or tmp.uid ~= parent.uid) then
			if tmp.itemid == 1 then -- a creature
				holder = tmp
				break
			end

			parent = tmp
		else
			break
		end
	end

	return holder
end

function valid(f)
	return function(p, ...)
		if isCreature(p) then
			return f(p, ...)
		end
	end
end

function addContainerItems(container, items)
	local items_mod = {}
	for _, it in ipairs(items) do
		if isItemStackable(it.id) and it.count > 100 then
			local c = it.count
			while c > 100 do
				table.insert(items_mod, { id = it.id, count = 100 })
				c = c - 100
			end
			if c > 0 then
				table.insert(items_mod, { id = it.id, count = c })
			end
		else
			table.insert(items_mod, { id = it.id, count = isItemStackable(it.id) and it.count or 1 })
		end
	end

	local free = getContainerCap(container.uid) - (getContainerSize(container.uid))
	if free <= 0 then
		return false
	end

	local count = math.ceil(#items_mod / free)
	local main_bp = container.uid
	local insert_bp = main_bp
	local counter = 1
	for c, it in ipairs(items_mod) do
		local _c = isItemStackable(it.id) and (it.count > 100 and 100 or it.count) or 1
		if count > 1 then
			if counter < free then
				if not doAddContainerItemVirtual(insert_bp, it.id, _c) then
					return false
				end
			else
				insert_bp = doAddContainerItemVirtual(insert_bp, container.itemid, 1)
				if not insert_bp then
					return false
				end
				count = #items_mod - (free - 1)
				free = getContainerCap(insert_bp)
				if free <= 0 then
					return false
				end
				count = math.ceil(count / free)
				if not doAddContainerItemVirtual(insert_bp, it.id, _c) then
					return false
				end
				counter = 1
			end
			counter = counter + 1
		else
			if not doAddContainerItemVirtual(insert_bp, it.id, _c) then
				return false
			end
		end
	end

	return main_bp
end

function getContainerItemCount(uid, itemid, recursive)
	local c, s = 0, getContainerSize(uid)
	for i = 1, s do
		local thing = getContainerItem(uid, (i - 1))
		if thing.uid ~= 0 then
			if recursive and isContainer(thing.uid) then
				c = c + getContainerItemCount(thing.uid, itemid, recursive)
			end

			if thing.itemid == itemid then
				c = c + thing.type
			end
		end
	end

	return c
end

function getContainerItems(uid, itemid, recursive)
	local a, s = {}, getContainerSize(uid)
	for i = 1, s do
		local thing = getContainerItem(uid, (i - 1))
		if thing.uid ~= 0 then
			if recursive and isContainer(thing.uid) then
				a = table.merge(a, getContainerItems(thing.uid, itemid, true))
			end

			if thing.itemid == itemid then
				table.insert(a, thing)
			end
		end
	end

	return a
end

-- Focus Save
function doPlayerSaveEx(cid)
	doCreatureSetStorage(cid, "save")
	local result = doPlayerSave(cid)
	doCreatureSetStorage(cid, "save", (os.time() + math.random(30, 90)))
	return result
end
-- Focus Save

local function takePurchasePayment(cid, cost)
	local total, balance = getPlayerMoney(cid), getPlayerBalance(cid)
	local costNumber
	if type(cost) == "boolean" then
		costNumber = cost and 1 or 0
	elseif type(cost) == "number" or type(cost) == "string" then
		costNumber = tonumber(cost)
	end
	if type(total) ~= "number" or type(balance) ~= "number" or not costNumber or
		costNumber ~= costNumber or costNumber < 0 or costNumber >= 2 ^ 63 then
		print("[Error - Purchase] Could not verify payment for player " .. tostring(cid) .. ".")
		return false, "payment"
	end
	costNumber = math.floor(costNumber)
	if balance >= 0 and total >= balance and total - balance < costNumber then
		return false, "funds"
	end
	if not doPlayerRemoveMoney(cid, cost) then
		print("[Error - Purchase] Payment could not be confirmed for player " .. tostring(cid) .. ".")
		return false, "payment"
	end
	return true
end

function doPlayerBuyItem(cid, itemid, count, cost, charges)
	local paid, reason = takePurchasePayment(cid, cost)
	if not paid then
		return false, reason
	end
	if not doPlayerGiveItem(cid, itemid, count, charges) then
		print("[Error - Purchase] Item delivery could not be confirmed after payment for player " .. tostring(cid) .. ".")
		return false, "delivery"
	end
	return true
end

function doPlayerBuyItemContainer(cid, containerid, itemid, count, cost, charges)
	local paid, reason = takePurchasePayment(cid, cost)
	if not paid then
		return false, reason
	end
	if not doPlayerGiveItemContainer(cid, containerid, itemid, count, charges) then
		print("[Error - Purchase] Container delivery could not be confirmed after payment for player " .. tostring(cid) .. ".")
		return false, "delivery"
	end
	return true
end

function isRookie(cid, promoted)
	local arr = { 0 }
	if promoted then
		table.remove(arr, 1)
	end

	return isInArray(arr, getPlayerVocation(cid))
end

function doGenerateCode()
	local chars = {}
	for i = 1, 8 do
		local tmp = math.rand(1, (i == 1 and 2 or 3))
		if tmp == 1 then
			table.insert(chars, math.rand(65, 90))
		elseif tmp == 2 then
			table.insert(chars, math.rand(97, 122))
		else
			table.insert(chars, math.rand(48, 57))
		end
	end

	return string.format(
		"%c%c%c%c%c%c%c%c",
		chars[1],
		chars[2],
		chars[3],
		chars[4],
		chars[5],
		chars[6],
		chars[7],
		chars[8]
	)
end

-- Custom libs
function getRespawnDivider()
	local multiplier = 1
	local size = #getPlayersOnline()
	if size >= 100 and size < 199 then
		multiplier = 2
	elseif size >= 200 and size < 299 then
		multiplier = 3
	elseif size >= 300 then
		multiplier = 4
	end
	return multiplier
end

function setItemOwner(cid, item)
	doItemSetAttribute(item, "owner", getPlayerGUID(cid))
	doItemSetAttribute(item, "ownername", getPlayerName(cid))
end

function isItemFluidContainer(itemid)
	local item = getItemInfo(itemid)
	return item and item.group == ITEM_GROUP_FLUID or false
end

function getAccountStorageValue(accid, key)
	local value = db.getResult(
		"SELECT `value` FROM `account_storage` WHERE `account_id` = " .. accid .. " and `key` = " .. key .. " LIMIT 1;"
	)
	if value:getID() ~= -1 then
		return value:getDataInt("value")
	else
		return -1
	end
	value:free()
end

function setAccountStorageValue(accid, key, value)
	local getvalue = db.getResult(
		"SELECT `value` FROM `account_storage` WHERE `account_id` = " .. accid .. " and `key` = " .. key .. " LIMIT 1;"
	)
	if getvalue:getID() ~= -1 then
		db.executeQuery("UPDATE `account_storage` SET `value` = " .. accid .. " WHERE `key`=" .. key .. " LIMIT 1');")
		getvalue:free()
		return 1
	else
		db.executeQuery(
			"INSERT INTO `account_storage` (`account_id`, `key`, `value`) VALUES ("
				.. accid
				.. ", "
				.. key
				.. ", '"
				.. value
				.. "');"
		)
		return 1
	end
end

function doSpawnInArea(monsters, fromPos, toPos, count)
	if not type(monsters) == "table" then
		return false
	end

	local countFreeTiles = 0
	for i = fromPos.x, toPos.x do
		for j = fromPos.y, toPos.y do
			if isWalkable({ x = i, y = j, z = fromPos.z }, true, true, true, false) then
				countFreeTiles = countFreeTiles + 1
				if countFreeTiles >= count then
					break
				end
			end
		end
		if countFreeTiles >= count then
			break
		end
	end

	for i = 1, countFreeTiles do
		local pos = { x = math.random(fromPos.x, toPos.x), y = math.random(fromPos.y, toPos.y), z = fromPos.z }
		while not isWalkable(pos, true, true, true, false) do
			pos = { x = math.random(fromPos.x, toPos.x), y = math.random(fromPos.y, toPos.y), z = fromPos.z }
		end
		local monster = monsters[math.random(1, #monsters)]
		doCreateMonster(monster, pos, false, true)
	end

	return true
end

function doCleanArena()
	local monsters = getMonstersInArea(posplayers.pos1, posplayers.pos2)
	for _, cid in pairs(monsters) do
		doRemoveCreature(cid)
	end
end

function doStartWave(waveID)
	if waves[waveID] then
		doSpawnInArea(waves[waveID].monsters, posplayers.pos1, posplayers.pos2, waves[waveID].count)
	end
end

function verificaPlayers(frompos, topos)
	for x = frompos.x, topos.x do
		for y = frompos.y, topos.y do
			if isPlayer(getThingFromPos({ x = x, y = y, z = frompos.z, stackpos = 253 }).uid) then
				return true
			end
		end
	end
end

function verificaBoss(frompos, topos)
	for x = frompos.x, topos.x do
		for y = frompos.y, topos.y do
			if isMonster(getThingFromPos({ x = x, y = y, z = frompos.z, stackpos = 253 }).uid) then
				doRemoveCreature(getThingFromPos({ x = x, y = y, z = frompos.z, stackpos = 253 }).uid)
			end
		end
	end
end

function removePlayersTime(frompos, topos)
	for x = frompos.x, topos.x do
		for y = frompos.y, topos.y do
			local remove, clean = true, true
			local pos = { x = x, y = y, z = frompos.z }
			local m = getTopCreature(pos).uid
			if m ~= 0 and isPlayer(m) then
				doTeleportThing(m, getTownTemplePosition(1))
			end
		end
	end
	return true
end

function getTimeString(self)
	local format = {
		{ "day", self / 60 / 60 / 24 },
		{ "hour", self / 60 / 60 % 24 },
		{ "minute", self / 60 % 60 },
		{ "second", self % 60 },
	}

	local out = {}
	for k, t in ipairs(format) do
		local v = math.floor(t[2])
		if v > 0 then
			table.insert(
				out,
				(k < #format and (#out > 0 and ", " or "") or " e ") .. v .. " " .. t[1] .. (v ~= 1 and "s" or "")
			)
		end
	end
	local ret = table.concat(out)
	if ret:len() < 16 and ret:find("second") then
		local a, b = ret:find(" e ")
		ret = ret:sub(b + 1)
	end

	return ret
end

function formatTime(t, short)
	local str = ""
	local hour = math.floor(t / 3600)
	local min = math.floor(t / 60) % 60
	local sec = math.floor(t % 60)
	if hour ~= 0 then
		str = hour
			.. (short and "h" or " h")
			.. (short and "" or "ora")
			.. (short and "" or (hour > 1 and "s" or ""))
			.. ", "
	end

	if min ~= 0 then
		str = str
			.. min
			.. (short and "m" or " m")
			.. (short and "" or "inuto")
			.. (short and "" or (min > 1 and "s" or ""))
			.. ", "
	end

	if sec ~= 0 then
		str = str
			.. sec
			.. (short and "s" or " s")
			.. (short and "" or "egundo")
			.. (short and "" or (sec > 1 and "s" or ""))
			.. ", "
	end
	return str ~= "" and str:sub(1, #str - 2):gsub("(.+), (.+)", "%1 e %2", 1) or ""
end

function isPlayerOnline(name)
	local queryResult = db.storeQuery(
		"SELECT `online` FROM `players` WHERE `name` = "
			.. db.escapeString(name)
			.. " AND `world_id` = "
			.. getWorldId()
		)
	local result = result.getDataInt(queryResult, "online") > 0 and true or false
	return result
end

function getOfflinePlayerStorage(guid, storage)
	if not isPlayerOnline(getPlayerNameByGUID(guid)) then
		local queryResult = db.storeQuery(
			"SELECT `value` FROM `player_storage` WHERE `key` = '" .. storage .. "' and `player_id` = " .. guid .. ""
		)
		if not queryResult then return -1 end
		local value = result.getDataInt(queryResult, "value")
		result.free(queryResult)
		return value
	end
end

function setOfflinePlayerStorage(guid, storage, value)
	if not isPlayerOnline(getPlayerNameByGUID(guid)) then
		local query = "INSERT INTO `player_storage` (`player_id`, `key`, `value`) VALUES (" .. guid .. ", " ..
			db.escapeString(tostring(storage)) .. ", " .. db.escapeString(tostring(value)) ..
			") ON DUPLICATE KEY UPDATE `value` = VALUES(`value`)"
		if not db.query(query) then
			print("[Error - setOfflinePlayerStorage] Could not update storage for player " .. guid .. ".")
			return false
		end
		return true
	end
	return false
end

function getItemNameByCount(itemID, count)
	if tonumber(count) and count > 1 and isItemStackable(itemID) then
		return getItemInfo(itemID).plural
	end
	return getItemNameById(itemID)
end

function printTable(_table)
	local function getTable(_table, expand, tabs)
		local aux = ""
		if not type(_table) == "table" then
			return _table
		else
			for key, value in pairs(_table) do
				if type(value) == "table" then
					for i = 1, tabs - 1 do
						aux = aux .. "\t"
					end

					if type(key) == "string" then
						aux = aux .. '["' .. key .. '"] =\t{ \n' .. getTable(value, true, tabs + 1)
					else
						aux = aux .. "[" .. key .. "] =\t{ \n" .. getTable(value, true, tabs + 1)
					end

					for i = 1, tabs do
						aux = aux .. "\t"
					end

					aux = aux .. "},\n"
				else
					if expand then
						for i = 1, tabs - 1 do
							aux = aux .. "\t"
						end
					end
					if type(key) == "string" then
						aux = aux
							.. '["'
							.. key
							.. '"] = '
							.. (type(value) == "string" and '"' .. value .. '"' or tostring(value))
							.. ",\n"
					else
						aux = aux
							.. "["
							.. key
							.. "] = "
							.. (type(value) == "string" and '"' .. value .. '"' or tostring(value))
							.. ",\n"
					end
				end
			end
		end

		return aux
	end
	if type(_table) == "table" then
		print(getTable(_table, false, 1))
		return true
	else
		error("Parameter is not a table!")
		return false
	end
end

function canPlayerReceiveItem(cid, itemId, ammount)
	local weight = getItemWeightById(itemId, ammount, true)
	if isItemStackable(itemId) then
		ammount = math.ceil(ammount / 100)
	end

	local freeCap = getPlayerFreeCap(cid)
	local freeSlots = 0
	if weight <= freeCap then
		local backpack = getPlayerSlotItem(cid, CONST_SLOT_BACKPACK)
		if backpack.uid > 0 and isContainer(backpack.uid) then
			return getContainerFreeSlots(backpack.uid) >= ammount
		end
	end

	return false
end

function getContainerFreeSlots(container)
	local size = getContainerSize(container)
	local slots = getContainerCap(container) - size
	for i = 0, size - 1 do
		local item = getContainerItem(container, i)
		if isContainer(item.uid) then
			slots = slots + getContainerFreeSlots(item.uid)
		end
	end

	return slots
end

function convertTimeString(a)
	if type(tonumber(a)) == "number" and a > 0 then
		if a <= 3599 then
			local minute = math.floor(a / 60)
			local second = a - (60 * minute)
			if second == 0 then
				return (minute .. ((minute > 1) and " minutes" or " minute"))
			else
				return (
					(minute ~= 0)
						and ((minute > 1) and minute .. " minutes and " or minute .. " minute and ") .. ((second > 1) and second .. " seconds" or second .. " second")
					or ((second > 1) and second .. " seconds" or second .. " second")
				)
			end
		else
			local hour = math.floor(a / 3600)
			local minute = math.floor((a - (hour * 3600)) / 60)
			local second = (a - (3600 * hour) - (minute * 60))
			if minute == 0 and second > 0 then
				return (hour .. ((hour > 1) and " hours and " or " hour and "))
					.. (second .. ((second > 1) and " seconds" or " second"))
			elseif second == 0 and minute > 0 then
				return (hour .. ((hour > 1) and " hours and " or " hour and "))
					.. (minute .. ((minute > 1) and " minutes" or " minute"))
			elseif second == 0 and minute == 0 then
				return (hour .. ((hour > 1) and " hours" or " hour"))
			end

			return (hour .. ((hour > 1) and " hours, " or " hour, "))
				.. (minute .. ((minute > 1) and " minutes and " or " minute and "))
				.. (second .. ((second > 1) and " seconds" or " second"))
		end
	end
end

function convertTimeNumber(a)
	if type(tonumber(a)) == "number" and a > 0 then
		if a <= 3599 then
			local minute = math.floor(a / 60)
			local second = a - (60 * minute)
			if second == 0 then
				return ((minute < 10) and "0" .. minute .. ":00" or minute .. ":00")
			else
				return (
					(minute ~= 0)
						and ((minute < 10) and "0" .. minute .. ":" or minute .. ":") .. ((second < 10) and "0" .. second or second)
					or ((second < 10) and "0" .. second or second)
				)
			end
		else
			local hour = math.floor(a / 3600)
			local minute = math.floor((a - (hour * 3600)) / 60)
			local second = (a - (3600 * hour) - (minute * 60))
			if minute == 0 and second > 0 then
				return ((hour < 10) and "0" .. hour .. ":" or hour .. ":")
					.. "00:"
					.. ((second < 10) and "0" .. second or second)
			elseif second == 0 and minute > 0 then
				return ((hour < 10) and "0" .. hour .. ":" or hour .. ":")
					.. ((minute < 10) and "0" .. minute .. ":" or minute .. ":")
					.. "00"
			elseif second == 0 and minute == 0 then
				return ((hour < 10) and "0" .. hour .. ":" or hour .. ":") .. "00:00"
			end

			return ((hour < 10) and "0" .. hour .. ":" or hour .. ":")
				.. ((minute < 10) and "0" .. minute .. ":" or minute .. ":")
				.. ((second < 10) and "0" .. second or second)
		end
	end
end

function mathtime(table)
	local unit = { "sec", "min", "hour", "day" }
	for i, v in pairs(unit) do
		if v == table[2] then
			return table[1] * (60 ^ (v == unit[4] and 2 or i - 1)) * (v == unit[4] and 24 or 1)
		end
	end

	return error("Bad declaration in mathtime function.")
end

function countDownTeleport(position, duration)
	if duration == 0 then
		return true
	end

	local minute = duration >= 60
	local dateParameter = minute and "%M:%S" or "%S"
	local color = minute and COLOR_WHITE or COLOR_RED
	doSendAnimatedText(position, os.date(dateParameter, duration), color)
	doSendMagicEffect(position, minute and CONST_ME_MAGIC_BLUE or CONST_ME_MAGIC_RED)

	addEvent(countDownTeleport, 1000, position, duration - 1)
end

function getCreaturesFromArea(fromPos, toPos, onlyPlayers)
	local creatureInArea = {}
	for posx = fromPos.x, toPos.x do
		for posy = fromPos.y, toPos.y do
			for posz = fromPos.z, toPos.z do
				local tmp = getTopCreature({ x = posx, y = posy, z = posz }).uid
				if tmp > 0 then
					for s = 0, 255 do
						search_pos = { x = posx, y = posy, z = posz, stackpos = s }
						tmpCreature = getThingfromPos(search_pos).uid
						if tmpCreature > 0 and isCreature(tmpCreature) then
							if
								(onlyPlayers and isPlayer(tmpCreature) and not isSummon(tmpCreature))
								or (not onlyPlayers and not isSummon(tmpCreature))
							then
								if not isInArray(creatureInArea, tmpCreature) then
									table.insert(creatureInArea, tmpCreature)
								end
							end
						end
					end
				end
			end
		end
	end

	return creatureInArea
end

function getMonstersFromArea(fromPos, toPos)
	local monsterInArea = {}
	for posx = fromPos.x, toPos.x do
		for posy = fromPos.y, toPos.y do
			for posz = fromPos.z, toPos.z do
				local tmp = getTopCreature({ x = posx, y = posy, z = posz }).uid
				if tmp > 0 then
					for s = 0, 255 do
						_search_pos = { x = posx, y = posy, z = posz, stackpos = s }
						tmpMonster = getThingfromPos(_search_pos).uid
						if
							tmpMonster > 0
							and isMonster(tmpMonster)
							and not isSummon(tmpMonster)
							and not isInArray(monsterInArea, tmpMonster)
						then
							table.insert(monsterInArea, tmpMonster)
						end
					end
				end
			end
		end
	end

	return monsterInArea
end

function doPlayerReceiveParcel(name, items, extraTextLabel, id)
	local guid = getPlayerGUIDByName(name)
	if not guid or guid == 0 then
		debugPrint("doPlayerSendParcel: Player " .. name .. " not found.")
		return false
	end

	local parcel = doCreateItemEx(ITEM_PARCEL)
	if not parcel or parcel <= 0 then
		return false
	end
	local label = doAddContainerItemVirtual(parcel, ITEM_LABEL, 1)
	if not label then
		doRemoveItem(parcel)
		return false
	end
	doSetItemText(label, name)
	if extraTextLabel ~= "" then
		local letter = doCreateItemEx(id, 1)
		if not letter or letter <= 0 or
			(id == ITEM_PARCEL and not doAddContainerItemVirtual(letter, ITEM_LABEL, 1)) or
			not doSetItemText(letter, extraTextLabel) or
			doAddContainerItemEx(parcel, letter) ~= RETURNVALUE_NOERROR then
			if letter and letter > 0 then
				doRemoveItem(letter)
			end
			doRemoveItem(parcel)
			return false
		end
	end

	for _, entry in ipairs(items) do
		local itemid = type(entry) == "table" and tonumber(entry.id) or entry
		local count = type(entry) == "table" and (tonumber(entry.count) or 1) or 1
		if not itemid or not doAddContainerItemVirtual(parcel, itemid, count) then
			doRemoveItem(parcel)
			return false
		end
	end

	return doPlayerSendMailByName(name, parcel)
end

function isWalkable(pos, checkCreatures, checkStairs, checkPZ, checkFields)
	if getTileThingByPos({ x = pos.x, y = pos.y, z = pos.z, stackpos = 0 }).itemid == 0 then
		return false
	end
	if checkCreatures and getTopCreature(pos).uid > 0 then
		return false
	end
	if checkPZ and getTilePzInfo(pos) then
		return false
	end
	for i = 0, 255 do
		pos.stackpos = i
		local tile = getTileThingByPos(pos)
		if tile.itemid ~= 0 and not isCreature(tile.uid) then
			if
				hasProperty(tile.uid, CONST_PROP_BLOCKPROJECTILE)
				or hasProperty(tile.uid, CONST_PROP_IMMOVABLEBLOCKSOLID)
				or (
					hasProperty(tile.uid, CONST_PROP_BLOCKPATHFIND)
					and not (
						(not checkFields and getItemInfo(tile.itemid).type == ITEM_TYPE_MAGICFIELD)
						or hasProperty(tile.uid, CONST_PROP_HASHEIGHT)
						or hasProperty(tile.uid, CONST_PROP_FLOORCHANGEDOWN)
						or hasProperty(tile.uid, CONST_PROP_FLOORCHANGEUP)
					)
				)
			then
				return false
			elseif checkStairs then
				if
					hasProperty(tile.uid, CONST_PROP_FLOORCHANGEDOWN) or hasProperty(tile.uid, CONST_PROP_FLOORCHANGEUP)
				then
					return false
				end
			end
		else
			break
		end
	end
	return true
end

function Split(s, delimiter)
	result = {}
	for match in (s .. delimiter):gmatch("(.-)" .. delimiter) do
		table.insert(result, match)
	end
	return result
end

function getPlayerNameById(id)
	local resultName = db.storeQuery(
		"SELECT `name` FROM `players` WHERE `id` = "
			.. db.escapeString(id)
			.. " AND `world_id` = "
			.. getWorldId()
	)
	if resultName ~= false then
		local name = result.getDataString(resultName, "name")
		result.free(resultName)
		return name
	end
	return 0
end

function getPlayerIdByName(name)
	local resultID = db.storeQuery(
		"SELECT `id` FROM `players` WHERE `name` = "
			.. db.escapeString(name)
			.. " AND `world_id` = "
			.. getWorldId()
	)
	if resultID ~= false then
		local id = result.getDataString(resultID, "id")
		result.free(resultID)
		return id
	end
	return 0
end

function getPlayerID(cid)
	return getPlayerIdByName(getPlayerName(cid))
end

function getAccountPoints(cid)
	local ret = 0
	local res = db.getResult("select `premium_points` from accounts where name = '" .. getPlayerAccount(cid) .. "'")
	if res:getID() == -1 then
		return false
	else
		ret = res:getDataInt("premium_points")
		res:free()
	end
	return tonumber(ret)
end

function doAccountAddPoints(cid, count)
	return db.query(
		"UPDATE `accounts` SET `premium_points` = '"
			.. getAccountPoints(cid) + count
			.. "' WHERE `name` ='"
			.. getPlayerAccount(cid)
			.. "'"
	)
end

function doAccountRemovePoints(cid, count)
	local points = getAccountPoints(cid)
	if type(points) ~= "number" or type(count) ~= "number" or count <= 0 or count > points then
		return false
	end
	return db.query(
		"UPDATE `accounts` SET `premium_points` = '"
			.. points - count
			.. "' WHERE `name` ='"
			.. getPlayerAccount(cid)
			.. "'"
	)
end

function getItemPeriod(uid)
	local period = doItemGetPeriod(uid)
	if period > 0 then
		period = doItemGetPeriod(uid) - os.time()
	end
	return period
end

function getItemsInContainerById(container, itemid) -- Function By Kydrai
	local items = {}
	if isContainer(container) and getContainerSize(container) > 0 then
		for slot = 0, (getContainerSize(container) - 1) do
			local item = getContainerItem(container, slot)
			if isContainer(item.uid) then
				local itemsbag = getItemsInContainerById(item.uid, itemid)
				for i = 0, #itemsbag do
					table.insert(items, itemsbag[i])
				end
			else
				if itemid == item.itemid then
					table.insert(items, item.uid)
				end
			end
		end
	end

	return items
end

-- Do not use this function synchronously from gameplay-critical code.
local blockedVps = {}
for configuredProvider in (getConfigValue("blockedVps") or ""):gmatch("([^;]+)") do
	local normalizedProvider = configuredProvider:lower():gsub("^%s+", ""):gsub("%s+$", "")
	if normalizedProvider ~= "" then
		table.insert(blockedVps, normalizedProvider)
	end
end
function isInVPS(cid)
	local http = require("socket.http")
	local json = require("json")
	local ipAddress = doConvertIntegerToIp(getPlayerIp(cid))
	local requestUrl = "http://ipinfo.io/" .. ipAddress .. "/json"
	local response = http.request(requestUrl)
	if not response then
		return false
	end

	local jsonResponse = json.decode(response)
	if not jsonResponse then
		return false
	end

	local org = (jsonResponse.org or "unknown"):lower()
	--print("Internet provider: " .. org)
	--print("ip: ".. ipAddress)
	for i = 1, #blockedVps do
		if org:find(blockedVps[i], 1, true) then
			return true
		end
	end

	return false
end

function upgradeGuildLevel(cid, guildId)
	local func = db.query or db.executeQuery
	if guildId and guildId ~= 0 then
		local level = 0
		local result = db.getResult("SELECT `guild_level` FROM `guilds` WHERE `id` = " .. guildId)
		if result:getID() ~= -1 then
			level = tonumber(result:getDataInt("guild_level"))
			result:free()
		end
		if level < 10 then
			func("UPDATE `guilds` set `guild_level` = guild_level + 1 WHERE `id` = " .. guildId)
			doPlayerSendTextMessage(
				cid,
				MESSAGE_EVENT_ADVANCE,
				"Congratulations!! Your guild leveled up\n[Level current]: " .. (level + 1)
			)
			return true
		else
			doPlayerSendTextMessage(cid, MESSAGE_EVENT_ADVANCE, "Your Guild is already at maximum level.")
			return false
		end
	else
		doPlayerSendTextMessage(cid, MESSAGE_EVENT_ADVANCE, "You don't have a guild!")
		return false
	end

	return false
end

function getExclusiveCoins(cid)
	local ret = 0
	local res = db.getResult("select `exclusive_coin` from accounts where name = '" .. getPlayerAccount(cid) .. "'")
	if res:getID() == -1 then
		return false
	else
		ret = res:getDataInt("exclusive_coin")
		res:free()
	end
	return tonumber(ret)
end

function setExclusiveCoins(cid, count)
	return db.query(
		"UPDATE `accounts` SET `exclusive_coin` = '"
			.. getExclusiveCoins(cid) + count
			.. "' WHERE `name` ='"
			.. getPlayerAccount(cid)
			.. "'"
	)
end

function removeExclusivePoints(cid, count)
	return db.query(
		"UPDATE `accounts` SET `exclusive_coin` = '"
			.. getExclusiveCoins(cid) - count
			.. "' WHERE `name` ='"
			.. getPlayerAccount(cid)
			.. "'"
	)
end

function giveRewardTable(cid, tableReward, parcelitem)
	if type(tableReward) ~= "table" then
		doPlayerSendTextMessage(
			cid,
			MESSAGE_FIRST,
			"Please contact administrador with message '/check giveRewardTable(cid, tableReward) reward not is a table/' "
		)
		return "notTable"
	end
	if #tableReward < 1 then
		return true
	end
	if not parcelitem then
		parcelitem = ITEM_PARCEL
	end
	local parcel = doCreateItemEx(parcelitem)
	for i = 1, #tableReward do
		if not isItemStackable(tableReward[i][1]) then
			if tableReward[i][2] > 1 then
				for j = 1, tableReward[i][2] do
					local itemCreated = doCreateItemEx(tableReward[i][1], 1)
					doAddContainerItemEx(parcel, itemCreated)
				end
			else
				local itemCreated = doCreateItemEx(tableReward[i][1], 1)
				doAddContainerItemEx(parcel, itemCreated)
			end
		else
			local itemCreated = 0
			if tableReward[i][2] > 100 then
				local flagCem = tableReward[i][2]
				while flagCem > 0 do
					itemCreated = doCreateItemEx(tableReward[i][1], flagCem >= 100 and 100 or flagCem)
					doAddContainerItemEx(parcel, itemCreated)
					flagCem = flagCem - 100
				end
			else
				itemCreated = doCreateItemEx(tableReward[i][1], tableReward[i][2])
				doAddContainerItemEx(parcel, itemCreated)
			end
		end
	end

	return doPlayerAddItemEx(cid, parcel, true) == RETURNVALUE_NOERROR
end

function getPlayerWeaponHand(cid)
	if isCreature(cid) and isPlayer(cid) then
		local left = getPlayerSlotItem(cid, CONST_SLOT_LEFT)
		if left and left.uid ~= 0 and isWeapon(left.uid) and not isShield(left.uid) then
			return left
		else
			local right = getPlayerSlotItem(cid, CONST_SLOT_RIGHT)
			if right and right.uid ~= 0 and isWeapon(right.uid) and not isShield(right.uid) then
				return right
			end
		end
	end
	return nil
end

function warnPlayersWithStorage(storage, value, class, message)
	if not value then
		value = 1
	end

	if not class then
		class = MESSAGE_SATUS_CONSOLE_WARNING
	end

	if not storage or not message then
		return
	end

	if #getPlayersOnline() == 0 then
		return
	end

	for _, pid in pairs(getPlayersOnline()) do
		if getPlayerStorageValue(pid, storage) == value then
			doPlayerSendTextMessage(pid, class, message)
		end

		if getPlayerAccess(pid) >= 4 then
			doPlayerSendTextMessage(pid, class, "Message to those with storage " .. storage .. message) -- Gms will always receive the messages
		end
	end
end

function getPlayerStorageZero(cid, storage)
	local sto = getPlayerStorageValue(cid, storage)
	return sto > 0 and sto or 0
end

function getPlayerIdByName(name)
	local resultID = db.storeQuery(
		"SELECT `id` FROM `players` WHERE `name` = "
			.. db.escapeString(name)
			.. " AND `world_id` = "
			.. getWorldId()
	)
	if resultID ~= false then
		local id = result.getDataString(resultID, "id")
		result.free(resultID)
		return id
	end
	return 0
end

function getStorageZero(storage)
	local sto = getGlobalStorageValue(storage)
	return sto > 0 and sto or 0
end

function countTable(table)
	local y = 0
	if type(table) == "table" then
		for _ in pairs(table) do
			y = y + 1
		end
		return y
	end

	return false
end

function getPlayersInArea(frompos, topos)
	local players_ = {}
	local count = 1
	for _, pid in pairs(getPlayersOnline()) do
		if isInArea(getCreaturePosition(pid), frompos, topos) then
			players_[count] = pid
			count = count + 1
		end
	end

	return countTable(players_) > 0 and players_ or false
end

function getMonstersInArea(pos1, pos2)
	local monsters = {}
	if pos1.x and pos1.y and pos2.x and pos2.y and pos1.z == pos2.z then
		for a = pos1.x, pos2.x do
			for b = pos1.y, pos2.y do
				local pos = { x = a, y = b, z = pos1.z }
				if isMonster(getTopCreature(pos).uid) and not isSummon(getTopCreature(pos).uid) then
					table.insert(monsters, getTopCreature(pos).uid)
				end
			end
		end
		return monsters
	else
		return false
	end
end

function getContainerItemsInfo(containerUid)
	local table = {}
	if containerUid and containerUid > 0 then
		local a = 0
		for i = 0, getContainerSize(containerUid) - 1 do
			local item = getContainerItem(containerUid, i)
			a = a + 1
			table[a] = { uid = item.uid, itemid = item.itemid, quant = item.type }
		end
		return table
	end

	return false
end

function getTableEqualValues(table)
	local ck = {}
	local eq = {}
	if type(table) == "table" then
		if countTable(table) and countTable(table) > 0 then
			for i = 1, countTable(table) do
				if not isInArray(ck, table[i]) then
					ck[i] = table[i]
				else
					eq[i] = table[i]
				end
			end
			return countTable(eq) > 0 and eq or 0
		end
	end

	return false
end

function killuaGetItemLevel(uid)
	local name = getItemName(uid)
	local pos = 0
	for i = 1, #name do
		if string.byte(name:sub(i, i)) == string.byte("+") then
			pos = i + 1
			break
		end
	end

	return tonumber(name:sub(pos, pos))
end

k_table_storage_lib = {
	filtrateString = function(str)
		local tb, x, old, last = {}, 0, 0, 0
		local first, second, final = 0, 0, 0
		if type(str) ~= "string" then
			return tb
		end
		for i = 2, #str - 1 do
			if string.byte(str:sub(i, i)) == string.byte(":") then
				x, second, last = x + 1, i - 1, i + 2
				for t = last, #str - 1 do
					if string.byte(str:sub(t, t)) == string.byte(",") then
						first = x == 1 and 2 or old
						old, final = t + 2, t - 1
						local index, var = str:sub(first, second), str:sub(last, final)
						tb[tonumber(index) or tostring(index)] = tonumber(var) or tostring(var)
						break
					end
				end
			end
		end
		return tb
	end,

	translateIntoString = function(tb)
		local str = ""
		if type(tb) ~= "table" then
			return str
		end
		for i, t in pairs(tb) do
			str = str .. i .. ": " .. t .. ", "
		end
		str = "a" .. str .. "a"
		return tostring(str)
	end,
}

function setPlayerTableStorage(cid, key, value)
	return doPlayerSetStorageValue(cid, key, k_table_storage_lib.translateIntoString(value))
end

function getPlayerTableStorage(cid, key)
	return k_table_storage_lib.filtrateString(getPlayerStorageValue(cid, key))
end

function setGlobalTableStorage(key, value)
	return setGlobalStorageValue(key, k_table_storage_lib.translateIntoString(value))
end

function getGlobalTableStorage(key)
	return k_table_storage_lib.filtrateString(getGlobalStorageValue(key))
end

function printTableKillua(table, includeIndices, prnt)
	if includeIndices == nil then
		includeIndices = true
	end

	if prnt == nil then
		prnt = true
	end

	if type(table) ~= "table" then
		error("Argument must be a table")
		return
	end

	local str, c = "{", ""
	for v, b in pairs(table) do
		if type(b) == "table" then
			str = includeIndices and str .. c .. "[" .. v .. "]" .. " = " .. printTable(b, true, false)
				or str .. c .. printTable(b, false, false)
		else
			str = includeIndices and str .. c .. "[" .. v .. "]" .. " = " .. b or str .. c .. b
		end
		c = ", "
	end
	str = str .. "}"

	if prnt then
		print(str)
	end

	return str
end

function checkString(str)
	local check = true
	for i = 1, #str do
		local letra = string.byte(str:sub(i, i))
		if
			letra >= string.byte("a") and letra <= string.byte("z")
			or letra >= string.byte("A") and letra <= string.byte("Z")
			or letra >= string.byte("0") and letra <= string.byte("9")
		then
			check = true
		else
			check = false
			break
		end
	end
	return check
end

function isArmor(itemid)
	return getItemInfo(itemid).armor > 0
end

function isWeapon(uid)
	return getItemWeaponType(uid) ~= 0
end

function isShield(uid)
	return getItemWeaponType(uid) == 5
end

function isSword(uid)
	return getItemWeaponType(uid) == 1
end

function isClub(uid)
	return getItemWeaponType(uid) == 2
end

function isAxe(uid)
	return getItemWeaponType(uid) == 3
end

function isBow(uid)
	return getItemWeaponType(uid) == 4
end

function isWand(uid)
	return getItemWeaponType(uid) == 7
end

-- Reset System
ResetSystem = {
	back_to_level = getConfigValue("resetBackLevel"),
	use_back_level = getConfigValue("resetUseBackLevel"),
	max_resets = getConfigValue("resetMaxResets"),
	resets = {}
}

-- SIMPLE DYNAMIC TABLE GENERATOR
local function generateResetTable()
	local first = getConfigValue("resetFirstLevel")
	local inc = getConfigValue("resetIncrement")

	local t = {}

	for i = 1, ResetSystem.max_resets do
		local needed = first + (i - 1) * inc

		t[i] = {
			needed_level = needed,
			exp_percent = i * 2,
			damage_percent = i * 2,
			hpmp_percent = i * 10
		}
	end

	return t
end

-- Build table automatically
ResetSystem.resets = generateResetTable()

function ResetSystem:getCount(pid)
	return getPlayerResets(pid)
end

function ResetSystem:setCount(pid, value)
	setPlayerResets(pid, value)
end

function ResetSystem:addCount(pid)
	self:setCount(pid, self:getCount(pid) + 1)
end

function ResetSystem:getInfo(pid)
	return self.resets[math.min(self:getCount(pid), self.max_resets)]
end

function ResetSystem:applyBonuses(pid)
	local bonus = self:getInfo(pid)
	if bonus and bonus.damage_percent then
		setPlayerDamageMultiplier(pid, 1.0 + (bonus.damage_percent / 100.0))
	else
		setPlayerDamageMultiplier(pid, 1.0)
	end
end

function ResetSystem:updateHealthAndMana(pid)
	local bonus = self:getInfo(pid)
	if bonus and bonus.hpmp_percent then
		local vocationInfo = getVocationInfo(getPlayerVocation(pid))
		if vocationInfo then
			local oldMaxHealth = getCreatureMaxHealth(pid)
			local oldMaxMana = getCreatureMaxMana(pid)
			local level = getPlayerLevel(pid)

			local totalHealth = (185 - vocationInfo.healthGain * 8) + (vocationInfo.healthGain * level)
			local totalMana = (185 - vocationInfo.manaGain * 8) + (vocationInfo.manaGain * level)

			local newMaxHealth = math.floor(totalHealth + (totalHealth * (bonus.hpmp_percent / 100)))
			local newMaxMana = math.floor(totalMana + (totalMana * (bonus.hpmp_percent / 100)))

			setCreatureMaxHealth(pid, newMaxHealth)
			setCreatureMaxMana(pid, newMaxMana)

			if newMaxHealth > oldMaxHealth then
				doCreatureAddHealth(pid, newMaxHealth - oldMaxHealth)
			elseif newMaxHealth < oldMaxHealth then
				doCreatureAddHealth(pid, 1)
			end

			if newMaxMana > oldMaxMana then
				doCreatureAddMana(pid, newMaxMana - oldMaxMana)
			elseif newMaxMana < oldMaxMana then
				doCreatureAddMana(pid, 1)
			end
		end
	end
end

function ResetSystem:execute(pid)
	local playerLevel = getPlayerLevel(pid)
	if playerLevel > self.back_to_level and self.use_back_level then
		doPlayerAddExperience(pid, getExperienceForLevel(self.back_to_level) - getPlayerExperience(pid))
	end

	self:addCount(pid)
	self:applyBonuses(pid)
	self:updateHealthAndMana(pid)

	local bonus = self:getInfo(pid)
	if bonus then
		local message = "You made your " .. self:getCount(pid) .. "° reset."
		message = message .. "\n+" .. bonus.damage_percent .. "% damage"
		message = message .. "\n+" .. bonus.hpmp_percent .. "% health and mana"
		message = message .. "\n+" .. bonus.exp_percent .. "% EXP"
		doPlayerSendTextMessage(pid, MESSAGE_EVENT_ADVANCE, message)
	end
end

function isSharedExperienceActive(cid)
	local party = getPlayerParty(cid)
	if party <= 0 then return false end
	return getPartySharedExperience(party)
end

function isInSharedExpRange(cid, target)
	local pos1 = getThingPos(cid)
	local pos2 = getThingPos(target)

	local rangeX = getConfigValue("partyShareRangeX")
	local rangeY = getConfigValue("partyShareRangeY")
	local rangeZ = getConfigValue("partyShareRangeZ")

	return math.abs(pos1.x - pos2.x) <= rangeX
	   and math.abs(pos1.y - pos2.y) <= rangeY
	   and math.abs(pos1.z - pos2.z) <= rangeZ
end

function isPlayerAFK(cid)
	return getPlayerStorageValue(cid, SYSTEM_STORAGE.AFK) == 1
end

-- BANK CORE MODULE (GLOBAL FUNCTIONS)
bank = {}

bank.config = {
	transferDisabledVocations = {0},
	pinEnabled = false,
	pinMin = 4,
	pinMax = 4,
	pinStorage = SYSTEM_STORAGE.BANK_PIN,
	logEnabled = true
}

-- SCAN REAL MONEY
function bank.getRealMoney(cid)
	local total = 0

	local function scan(uid)
		if not uid or uid <= 0 then return end
		local size = getContainerSize(uid)
		for i = 0, size - 1 do
			local item = getContainerItem(uid, i)
			if item then
				if item.itemid == 2148 then
					total = total + item.type
				elseif item.itemid == 2152 then
					total = total + item.type * 100
				elseif item.itemid == 2160 then
					total = total + item.type * 10000
				elseif isContainer(item.uid) then
					scan(item.uid)
				end
			end
		end
	end

	local bp = getPlayerSlotItem(cid, CONST_SLOT_BACKPACK)
	if bp and bp.uid > 0 then scan(bp.uid) end

	return total
end

-- LOGS
function bank.log(cid, action, amount, target)
	if not bank.config.logEnabled then return end

	db.executeQuery(string.format(
		"INSERT INTO bank_logs (player_id, player_name, action, amount, target, balance, time) VALUES (%d, %s, %s, %d, %s, %d, %d)",
		getPlayerGUID(cid),
		db.escapeString(getPlayerName(cid)),
		db.escapeString(action),
		amount,
		db.escapeString(target or ""),
		getPlayerBalance(cid),
		os.time()
	))
end

-- VALID AMOUNT
function bank.validAmount(amount)
	return amount and amount > 0 and amount < 4294967296
end

-- GET AMOUNT (supports "all")
function bank.getAmount(amount, cid, fn)
	if amount == "all" then return fn(cid) end
	return tonumber(amount)
end

-- GET VOCATION BY NAME
function bank.getVocationByName(name)
	local q = db.getResult(
		"SELECT vocation FROM players WHERE name="
			.. db.escapeString(name)
			.. " AND world_id = "
			.. getWorldId()
	)
	if q:getID() == -1 then return false end
	local voc = q:getDataInt("vocation")
	q:free()
	return voc
end

-- DEPOSIT
function bank.deposit(cid, amount)
	if not bank.validAmount(amount) then return false, "Invalid amount." end

	local money = bank.getRealMoney(cid)
	if money < amount then return false, "Not enough gold." end

	if doPlayerRemoveMoney(cid, amount) then
		if not doPlayerSetBalance(cid, getPlayerBalance(cid) + amount) then
			print("[Error - bank.deposit] Could not credit " .. amount .. " gold for " .. getPlayerName(cid) .. ".")
			return false, "Your gold was removed, but the deposit failed. Contact an administrator."
		end
		bank.log(cid, "deposit", amount)
		return true, amount .. " gold deposited. Your account balance is now " .. getPlayerBalance(cid) .. " gold."
	end

	return false, "Not enough gold."
end

-- WITHDRAW
function bank.withdraw(cid, amount)
	if not bank.validAmount(amount) then return false, "Invalid amount." end

	local ok, message = withdrawPlayerMoney(cid, amount)
	if not ok then return false, message end

	bank.log(cid, "withdraw", amount)
	return true, amount .. " gold withdrawn."
end

-- TRANSFER
function bank.transfer(cid, amount, target)
	if not bank.validAmount(amount) then return false, "Invalid amount." end

	if getPlayerBalance(cid) < amount then return false, "Not enough balance." end

	if getPlayerGUID(cid) == getPlayerGUIDByName(target) then
		return false, "You cannot transfer to yourself."
	end

	if isInArray(bank.config.transferDisabledVocations, getPlayerVocation(cid)) then
		return false, "Your vocation cannot transfer money."
	end

	local voc = bank.getVocationByName(target)
	if not voc then return false, "Player does not exist." end

	if isInArray(bank.config.transferDisabledVocations, voc) then
		return false, "Target cannot receive transfers."
	end

	local online = getPlayerByName(target)
	local balance = getPlayerBalance(cid)
	if not doPlayerSetBalance(cid, balance - amount) then
		return false, "Transfer failed. Your balance was not changed."
	end
	local credited
	if online then
		credited = doPlayerSetBalance(online, getPlayerBalance(online) + amount)
	else
		credited = db.executeQuery(
			"UPDATE players SET balance = balance + "
				.. amount
				.. " WHERE name="
				.. db.escapeString(target)
				.. " AND world_id = "
				.. getWorldId()
		)
	end
	if not credited then
		if not doPlayerSetBalance(cid, balance) then
			print("[Error - bank.transfer] Could not restore the balance of " .. getPlayerName(cid) .. ".")
			return false, "Transfer failed and your balance could not be restored. Contact an administrator."
		end
		return false, "Transfer failed. Your balance was restored."
	end

	bank.log(cid, "transfer", amount, target)
	return true, "Transferred " .. amount .. " gold to " .. target .. "."
end
