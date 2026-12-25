local function isValidLookType(id)
	if id <= 1 then return false end
	if id == 135 then return false end
	if id >= 161 and id <= 191 then return false end
	if id == 411 then return false end
	if id == 415 then return false end
	if id == 424 then return false end
	if id == 440 then return false end
	if id >= 467 and id <= 473 then return false end
	if id >= 474 then return false end
	return true
end

function onSay(cid, words, param, channel)
	if param == "" then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
			"Usage: /newtype <lookType or monster or item>, <player>, <mount>")
		return true
	end

	local t = string.explode(param, ",")
	local target = cid

	-- Optional target
	if t[2] then
		target = getPlayerByNameWildcard(t[2])
		if not target or (isPlayerGhost(target) and getPlayerGhostAccess(target) > getPlayerGhostAccess(cid)) then
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
				"Player " .. t[2] .. " not found.")
			return true
		end
	end

	-- Optional duration
	local duration = tonumber(t[3]) or -1

	-- Monster outfit by name
	if not isNumeric(t[1]) then
		if getMonsterInfo(t[1]) then
			doSetMonsterOutfit(target, t[1], duration)
		else
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
				"Such monster outfit does not exist.")
		end
		return true
	end

	-- Numeric lookType
	local lookType = tonumber(t[1])

	-- Item outfit (item sprite used as outfit)
	if not isValidLookType(lookType) then
		local item = getItemInfo(lookType)
		if item then
			doSetItemOutfit(target, lookType, duration)
			return true
		end

		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
			"Such outfit does not exist.")
		return true
	end

	-- Creature outfit
	local outfit = getCreatureOutfit(target)
	outfit.lookType = lookType

	-- Optional mount
	if t[3] then
		local mount = tonumber(t[3])
		if mount and isValidLookType(mount) then
			outfit.lookMount = mount
		end
	end

	doCreatureChangeOutfit(target, outfit)
	return true
end
