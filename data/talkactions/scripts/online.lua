function onSay(cid, words, param, channel)
	if not checkExhausted(cid, SYSTEM_STORAGE.ONLINE_COOLDOWN) then
		return true
	end

	local showGMs = getBooleanFromString(getConfigValue("displayGamemastersWithOnlineCommand"))
	local canSeeGMs = getPlayerCustomFlagValue(cid, PLAYERCUSTOMFLAG_GAMEMASTERPRIVILEGES)

	local players = getPlayersOnline()
	local visible = {}

	-- Filter visible players
	for _, pid in ipairs(players) do
		local isGM = getPlayerCustomFlagValue(pid, PLAYERCUSTOMFLAG_GAMEMASTERPRIVILEGES)
		local isGhost = isPlayerGhost(pid)

		-- GM visibility rules
		if (showGMs or canSeeGMs or not isGM) then
			-- Ghost visibility rules
			if (not isGhost or getPlayerGhostAccess(cid) >= getPlayerGhostAccess(pid)) then
				table.insert(visible, pid)
			end
		end
	end

	-- Sort by level (descending)
	table.sort(visible, function(a, b)
		return getPlayerLevel(a) > getPlayerLevel(b)
	end)

	local total = #visible
	local limit = 15
	local shown = math.min(total, limit)

	-- Build fly window text
	local text = "Online Players (Top " .. shown .. "):\n\n"

	for i = 1, shown do
		local pid = visible[i]
		local name = getCreatureName(pid)
		local level = getPlayerLevel(pid)

		text = text .. i .. ". " .. name .. " [" .. level .. "]\n"
	end

	-- Extra players indicator
	if total > limit then
		text = text .. "\nThere are +" .. (total - limit) .. " more players online."
	else
		text = text .. "\nNo additional players online."
	end

	-- Show fly window
	doPlayerPopupFYI(cid, text)
	return true
end
