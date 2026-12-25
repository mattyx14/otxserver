-- /m /monster /n /npc COMMAND
-- Examples:
-- /m Dragon - creates a Dragon at your position
-- /m Dragon, Mattyx - creates a Dragon at Mattyx's position
-- /n Banker - creates an NPC at your position
-- /n Banker, Mattyx - creates an NPC at Mattyx's position

function onSay(cid, words, param, channel)
	-- Basic param check
	if param == "" then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
			"Usage: /m MonsterName[, PlayerName] or /n NpcName[, PlayerName]")
		return true
	end

	local t = string.explode(param, ",")
	local name = t[1] and t[1]:trim() or ""
	local targetName = t[2] and t[2]:trim() or ""

	-- Determine function: monster or npc
	local func = doCreateMonster
	if words:sub(2, 2) == "n" then
		func = doCreateNpc
	end

	-- Determine spawn position
	local pid = cid
	if targetName ~= "" then
		pid = getPlayerByNameWildcard(targetName)
		if not pid then
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
				"Player \"" .. targetName .. "\" not found.")
			return true
		end
	end

	local position = getCreaturePosition(pid)

	-- Validate creature name
	if name == "" then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
			"Invalid creature name.")
		return true
	end

	-- Create creature
	local ret = func(name, position)

	-- Creation returns the creature UID on success or false on failure.
	local effect = CONST_ME_MAGIC_RED

	if not ret then
		effect = CONST_ME_POFF
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
			"Could not create \"" .. name .. "\" at the target position.")
	else
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
			"\"" .. name .. "\" created successfully.")
	end

	-- Visual effect
	doSendMagicEffect(position, effect)
	return true
end
