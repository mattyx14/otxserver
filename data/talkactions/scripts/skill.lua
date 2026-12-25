function onSay(cid, words, param, channel)
	if param == "" then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Command param required.")
		return true
	end

	local t = string.explode(param, ",")
	if not t[2] then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Not enough params.")
		return true
	end

	-- Trim
	local name = t[1]:trim()
	local skillName = t[2]:trim():lower()
	local amount = 1
	if t[3] then
		local value = tonumber((t[3]:trim()))
		amount = value and math.tointeger(value)
	end
	if not amount or amount == 0 then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Amount must be a non-zero integer.")
		return true
	end

	-- Player
	local pid = getPlayerByNameWildcard(name)
	if not pid or (isPlayerGhost(pid) and getPlayerGhostAccess(pid) > getPlayerGhostAccess(cid)) then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Player " .. name .. " not found.")
		return true
	end

	-- Skill
	local skill = SKILL_IDS[skillName]
	if not skill then
		local tmp = skillName:sub(1, 1)
		if tmp == "l" or tmp == "e" then
			skill = SKILL__LEVEL
		elseif tmp == "m" then
			skill = SKILL__MAGLEVEL
		else
			local value = tonumber(skillName)
			skill = value and math.tointeger(value)
			if not skill or skill < SKILL_FIRST or skill > SKILL__PRE_LAST then
				doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Such skill does not exist.")
				return true
			end
		end
	end
	if skill < SKILL_FIRST or skill > SKILL__PRE_LAST then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Such skill does not exist.")
		return true
	end

	if amount < 0 and skill ~= SKILL__LEVEL then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Only level can be reduced with this command.")
		return true
	end

	local function currentValue()
		if skill == SKILL__LEVEL then
			return getPlayerLevel(pid)
		elseif skill == SKILL__MAGLEVEL then
			return getPlayerMagLevel(pid, true)
		end
		return getPlayerSkillLevel(pid, skill, true)
	end

	local current = currentValue()
	if type(current) ~= "number" or not math.tointeger(current) then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Invalid player level or skill value.")
		return true
	end

	local success, reason = doPlayerAddSkill(pid, skill, amount, true)
	local result = currentValue()
	if not success then
		local state = type(result) == "number" and (" Current value: " .. result .. ".") or " Current value unavailable."
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
			"Could not apply the requested change completely: " .. (reason or "unknown error") .. "." .. state
				.. " Earlier changes, including partial progress, were not rolled back.")
		return true
	end
	doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Updated " .. name .. "'s " .. SKILL_NAMES[skill] .. " to " .. result .. ".")
	return true
end
