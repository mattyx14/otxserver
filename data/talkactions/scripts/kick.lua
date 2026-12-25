function onSay(cid, words, param, channel)
	local pid
	-- Determine target
	if param == "" then
		-- Kick current target
		pid = getCreatureTarget(cid)

		if pid == 0 then
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
				"You must specify a player or target someone.")
			return true
		end
	else
		-- Kick by name
		pid = getPlayerByNameWildcard(param)
	end

	-- Validate target
	if not pid or not isPlayer(pid) then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
			"Player " .. param .. " is not currently online.")
		return true
	end

	-- Ghost mode protection
	if isPlayerGhost(pid) and getPlayerGhostAccess(pid) > getPlayerGhostAccess(cid) then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
			"You cannot kick this player (higher ghost access).")
		return true
	end

	-- Access level protection
	if getPlayerAccess(pid) >= getPlayerAccess(cid) then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
			"You cannot kick this player (higher or equal access).")
		return true
	end

	-- Execute kick
	local name = getCreatureName(pid)
	doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
		name .. " has been kicked.")

	doRemoveCreature(pid)
	return true
end
