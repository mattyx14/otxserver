-- /masskick COMMAND
-- Kicks multiple players based on radius or all online
-- Usage:
-- /masskick X,Y - kick players in radius X,Y
-- /masskick X,Y,true - kick players in radius X,Y (multi-floor)
-- /masskick * - kick all online players

function onSay(cid, words, param, channel)
	-- Basic param check
	if param == "" then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
			"Command param required.")
		return true
	end

	local players = {}

	-- Kick ALL players
	if param:sub(1, 1) == "*" then
		players = getPlayersOnline()

	-- Kick players in radius
	else
		local t = string.explode(param, ",")

		-- Validate numeric ranges
		local rangeX = tonumber(t[1])
		local rangeY = tonumber(t[2]) or tonumber(t[1])

		if not rangeX or rangeX < 0 or rangeX > 50 then
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
				"Invalid range. Must be between 0 and 50.")
			return true
		end

		if not rangeY or rangeY < 0 or rangeY > 50 then
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
				"Invalid range. Must be between 0 and 50.")
			return true
		end

		-- Multifloor flag
		local multifloor = false
		if t[3] then
			multifloor = getBooleanFromString(t[3])
		end

		players = getSpectators(getCreaturePosition(cid), rangeX, rangeY, multifloor)
	end

	-- Kick loop
	local kicked = 0

	for _, tid in ipairs(players) do
		if isPlayer(tid) and tid ~= cid then

			-- Access protection
			if getPlayerAccess(tid) < getPlayerAccess(cid) then

				-- Ghost protection
				if not (isPlayerGhost(tid) and getPlayerGhostAccess(tid) > getPlayerGhostAccess(cid)) then
					doRemoveCreature(tid)
					kicked = kicked + 1
				end
			end
		end
	end

	-- Feedback
	if kicked > 0 then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
			"Kicked " .. kicked .. " players.")
	else
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
			"Could not kick any player.")
	end

	return true
end
