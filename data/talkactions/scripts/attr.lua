local function failure(cid)
	print("[Error - attr] Could not update target for player " .. cid .. ".")
	doPlayerSendCancel(cid, "Could not update the target. Please check the server log.")
end

local skulls = {yellow = SKULL_YELLOW, green = SKULL_GREEN, white = SKULL_WHITE, red = SKULL_RED, black = SKULL_BLACK,
	["1"] = SKULL_YELLOW, ["2"] = SKULL_GREEN, ["3"] = SKULL_WHITE, ["4"] = SKULL_RED, ["5"] = SKULL_BLACK}
local shields = {
	whiteblue = SHIELD_WHITEBLUE, whiteyellow = SHIELD_WHITEYELLOW, blue = SHIELD_BLUE, yellow = SHIELD_YELLOW,
	blueshareon = SHIELD_BLUE_SHAREDEXP, yellowshareon = SHIELD_YELLOW_SHAREDEXP,
	blueshareblink = SHIELD_BLUE_NOSHAREDEXP_BLINK, yellowshareblink = SHIELD_YELLOW_NOSHAREDEXP_BLINK,
	blueshareoff = SHIELD_BLUE_NOSHAREDEXP, whitenoshareoff = SHIELD_YELLOW_NOSHAREDEXP,
	["1"] = SHIELD_WHITEBLUE, ["2"] = SHIELD_WHITEYELLOW, ["3"] = SHIELD_BLUE, ["4"] = SHIELD_YELLOW,
	["5"] = SHIELD_BLUE_SHAREDEXP, ["6"] = SHIELD_YELLOW_SHAREDEXP, ["7"] = SHIELD_BLUE_NOSHAREDEXP_BLINK,
	["8"] = SHIELD_YELLOW_NOSHAREDEXP_BLINK, ["9"] = SHIELD_BLUE_NOSHAREDEXP, ["10"] = SHIELD_YELLOW_NOSHAREDEXP
}
local emblems = {green = EMBLEM_GREEN, ally = EMBLEM_GREEN, red = EMBLEM_RED, enemy = EMBLEM_RED,
	blue = EMBLEM_BLUE, neutral = EMBLEM_BLUE, ["1"] = EMBLEM_GREEN, ["2"] = EMBLEM_RED, ["3"] = EMBLEM_BLUE}

local function execute(cid, target, args)
	local action = args[1]:lower()
	local success
	if action == "unique" or action == "uniqueid" or action == "uid" then
		local amount = tonumber(args[2])
		if amount < 1000 or amount > 65535 then
			return true, "uniqueid (out of range)"
		end
		success = doItemSetAttribute(target.uid, "uid", amount)
	elseif action == "action" or action == "actionid" or action == "aid" then
		local amount = tonumber(args[2])
		if amount > 0 then
			success = doItemSetAttribute(target.uid, "aid", amount)
		else
			success = doItemEraseAttribute(target.uid, "aid")
		end
	elseif action == "destination" or action == "position" or action == "pos" or
		action == "dest" or action == "location" or action == "loc" then
		success = doItemSetDestination(target.uid, {x = tonumber(args[2]), y = tonumber(args[3]), z = tonumber(args[4])})
	elseif action == "erase" or action == "remove" or action == "delete" then
		success = doItemEraseRawAttribute(target.uid, args[2])
	elseif action == "set" or action == "add" or action == "new" then
		local kind, value = args[2]:lower(), args[4]
		if kind == "int" or kind == "integer" or kind == "num" or kind == "number" then
			kind, value = "int", tonumber(value)
		elseif kind == "float" or kind == "double" then
			kind, value = "float", tonumber(value)
		elseif kind == "bool" or kind == "boolean" then
			local text = value:lower()
			kind, value = "bool", text == "yes" or text == "true" or (tonumber(text:match("^[+-]?%d+")) or 0) > 0
		else
			kind = "string"
		end
		if value == nil then failure(cid); return false end
		success = doItemSetTypedAttribute(target.uid, args[3], value, kind)
	elseif action == "skull" then
		success = doCreatureSetSkullType(target.uid, skulls[args[2]:lower()] or SKULL_NONE)
	elseif action == "shield" then
		success = doCreatureSetPartyShield(target.uid, shields[args[2]:lower()] or SHIELD_NONE)
	elseif action == "emblem" then
		success = doCreatureSetGuildEmblem(target.uid, emblems[args[2]:lower()] or EMBLEM_NONE)
	elseif action == "fyi" then
		success = doPlayerPopupFYI(target.uid, args[2])
	elseif action == "guildnick" then
		success = doPlayerSetGuildNick(target.uid, args[2])
	elseif action == "tutorial" then
		success = doPlayerSendTutorial(target.uid, tonumber(args[2]))
	elseif action == "capacity" or action == "cap" then
		success = doPlayerSetMaxCapacity(target.uid, tonumber(args[2]))
	elseif action == "mana" then
		success = doCreatureAddMana(target.uid, tonumber(args[2]), false)
	elseif action == "health" then
		success = doCreatureChangeHealth(target.uid, tonumber(args[2]))
	elseif action == "basespeed" then
		success = doCreatureSetBaseSpeed(target.uid, tonumber(args[2]))
	elseif action == "droploot" then
		success = doCreatureSetLootMode(target.uid, tonumber(args[2]))
	elseif action == "maxhealth" then
		success = setCreatureMaxHealth(target.uid, tonumber(args[2]))
	elseif action == "maxmana" then
		success = setCreatureMaxMana(target.uid, tonumber(args[2]))
	elseif action == "vocation" then
		success = doPlayerSetVocation(target.uid, tonumber(args[2]))
	elseif action == "sex" or action == "gender" then
		success = doPlayerSetSex(target.uid, tonumber(args[2]))
	elseif action == "idle" then
		success = doPlayerSetIdleTime(target.uid, tonumber(args[2]))
	elseif action == "balance" then
		success = doPlayerSetBalance(target.uid, tonumber(args[2]))
	elseif action == "marriage" or action == "partner" then
		success = doPlayerSetPartner(target.uid, tonumber(args[2]))
	elseif action == "saving" or action == "save" then
		success = doPlayerSwitchSaving(target.uid)
	elseif action == "storage" then
		success = doCreatureSetStorageText(target.uid, args[2], args[3])
	elseif action == "speaktype" then
		success = doCreatureSetSpeakTypeRaw(target.uid, tonumber(args[2]))
	elseif action == "guildlevel" then
		success = doPlayerSetGuildLevel(target.uid, tonumber(args[2]))
	elseif action == "guildrank" then
		success = doPlayerSetGuildRankId(target.uid, tonumber(args[2]))
	elseif action == "group" then
		local group = tonumber(args[2]) % 65536
		if group >= getPlayerGroupId(cid) then
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Following action was invalid: security failure - you can set only lower group than your own!")
			doSendMagicEffect(target.position, CONST_ME_MAGIC_GREEN)
			return false
		end
		success = doPlayerSetGroupIdRaw(target.uid, group)
	elseif action == "town" or action == "temple" then
		local town = getTownId(args[2])
		if not town then failure(cid); return false end
		success = doPlayerSetTown(target.uid, town)
	elseif action == "rates" then
		success = doPlayerSetRate(target.uid, tonumber(args[2]), tonumber(args[3]))
	elseif action == "stamina" then
		success = doPlayerSetStamina(target.uid, tonumber(args[2]))
	elseif action == "execute" then
		local text = args[4]:lower()
		doCreatureExecuteTalkAction(target.uid, args[3], text == "yes" or text == "true" or (tonumber(text:match("^[+-]?%d+")) or 0) > 0, tonumber(args[2]))
		success = true
	elseif action == "cannotmove" or action == "lossskill" then
		local text = args[2]:lower()
		local enabled = text == "yes" or text == "true" or (tonumber(text:match("^[+-]?%d+")) or 0) > 0
		if action == "cannotmove" then
			success = doCreatureSetNoMove(target.uid, enabled)
		else
			success = doCreatureSetLossSkill(target.uid, enabled)
		end
	else
		failure(cid)
		return false
	end
	if not success then failure(cid); return false end
	return true
end

local itemActions = {
	set = 3, add = 3, new = 3, erase = 1, remove = 1, delete = 1,
	action = 1, actionid = 1, aid = 1, unique = 1, uniqueid = 1, uid = 1,
	destination = 3, position = 3, pos = 3, dest = 3, location = 3, loc = 3
}
local creatureActions = {
	health = 1, maxhealth = 1, mana = 1, maxmana = 1, basespeed = 1, droploot = 1,
	lossskill = 1, storage = 2, cannotmove = 1, skull = 1, shield = 1, emblem = 1, speaktype = 1
}
local playerActions = {
	fyi = 1, tutorial = 1, guildlevel = 1, guildrank = 1, guildnick = 1, group = 1, vocation = 1,
	sex = 1, gender = 1, town = 1, temple = 1, marriage = 1, partner = 1, balance = 1, rates = 2,
	idle = 1, stamina = 1, capacity = 1, cap = 1, execute = 3, saving = 0, save = 0
}
local numericActions = {
	action = true, actionid = true, aid = true, unique = true, uniqueid = true, uid = true,
	health = true, maxhealth = true, mana = true, maxmana = true, basespeed = true, droploot = true,
	speaktype = true, tutorial = true, guildlevel = true, guildrank = true, group = true, vocation = true,
	sex = true, gender = true, marriage = true, partner = true, balance = true, idle = true,
	stamina = true, capacity = true, cap = true
}
local itemLimits = {
	attack = {0, 65535}, defense = {0, 65535}, armor = {0, 65535},
	extraattack = {-65535, 65535}, extradefense = {-65535, 65535},
	criticalhitchance = {0, 100}, hitchance = {-100, 100}
}
local creatureLimits = {
	maxhealth = {1, 65535}, maxmana = {0, 65535}, basespeed = {0, 65535},
	capacity = {0, 21474836}, cap = {0, 21474836}
}

local function number(text, minimum, maximum, whole)
	local value = tonumber(text)
	return value and value == value and value >= minimum and value <= maximum and (not whole or value % 1 == 0)
end

function onSay(cid, words, param, channel)
	local tokens, args = {}, {}
	for token in param:gmatch("[^ ]+") do tokens[#tokens + 1] = token end
	local index = 1
	while index <= #tokens do
		local value = tokens[index]
		index = index + 1
		if value:sub(1, 1) == '"' then
			value = value:sub(2)
			while index <= #tokens and (value == "" or value:sub(-1) ~= '"') do
				value = value .. " " .. tokens[index]
				index = index + 1
			end
			if value:sub(-1) == '"' then value = value:sub(1, -2) end
		end
		args[#args + 1] = value
	end
	local target, reason = getFacingVisibleThing(cid)
	if not target then
		if reason == "tile" or reason == "thing" then
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_SMALL, reason == "tile" and "No tile found." or "No object found.")
			doSendMagicEffect(getCreaturePosition(cid), CONST_ME_POFF)
		else
			failure(cid)
		end
		return true
	end
	local operations = {}
	index = 1
	while index <= #args do
		local action = args[index]:lower()
		local count
		if target.item then count = itemActions[action]
		else count = creatureActions[action] or (target.player and playerActions[action]) end
		if count == nil or count == false then
			operations[#operations + 1] = {invalid = action .. " (" .. (args[index + 1] or "") .. ")"}
			break
		end
		local op = {action}
		for i = 1, count do op[i + 1] = args[index + i] end
		if #op ~= count + 1 then failure(cid); return true end
		local valid = true
		if numericActions[action] then valid = number(op[2], -2147483648, 2147483647, true)
		elseif action == "execute" then valid = number(op[2], 0, 65535, true)
		elseif action == "rates" then valid = number(op[2], 0, 2147483647, true) and number(op[3], -3.402823466e38, 3.402823466e38, false)
		elseif target.item and count == 3 and action ~= "set" and action ~= "add" and action ~= "new" then
			valid = number(op[2], 0, 65535, true) and number(op[3], 0, 65535, true) and number(op[4], 0, 255, true)
		end
		local limits = not target.item and creatureLimits[action] or nil
		local text, integerType = op[2], true
		if target.item and (action == "set" or action == "add" or action == "new") then
			limits, text = itemLimits[op[3]], op[4]
			local kind = op[2]:lower()
			integerType = kind == "integer" or kind == "number" or kind == "int" or kind == "num"
		end
		if limits and (not integerType or not text:match("^[+-]?%d+$") or not number(text, limits[1], limits[2], true)) then
			local name = target.item and op[3] or action
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Following action was invalid: " .. name .. " must be an integer between " .. limits[1] .. " and " .. limits[2] .. ".")
			return true
		end
		if not valid then
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Following action was invalid: " .. action .. " (invalid value)")
			doSendMagicEffect(target.position, CONST_ME_MAGIC_GREEN)
			return true
		end
		operations[#operations + 1] = op
		index = index + count + 1
	end
	local invalidAction
	for _, op in ipairs(operations) do
		if op.invalid then
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Following action was invalid: " .. op.invalid)
			doSendMagicEffect(target.position, CONST_ME_MAGIC_GREEN)
			return true
		end
		local success, invalid = execute(cid, target, op)
		if not success then return true end
		if invalid then invalidAction = invalid end
	end
	if invalidAction then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Following action was invalid: " .. invalidAction)
		doSendMagicEffect(target.position, CONST_ME_MAGIC_GREEN)
		return true
	end
	if not refreshTile(target.position) then failure(cid); return true end
	doSendMagicEffect(target.position, CONST_ME_MAGIC_GREEN)
	return true
end
