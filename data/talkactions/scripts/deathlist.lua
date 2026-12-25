local config = {
	deathAssistCount = getConfigValue("deathAssistCount") + 1,
	maxDeathRecords = getConfigValue("maxDeathRecords"),
	limit = ""
}

-- Assist limit
if config.deathAssistCount > 0 then
	config.limit = " LIMIT 0, " .. config.deathAssistCount
end

function onSay(cid, words, param, channel)
	if not checkExhausted(cid, SYSTEM_STORAGE.DEATHLIST_COOLDOWN) then
		return true
	end

	-- Basic param validation
	if param == "" then
		doPlayerSendCancel(cid, "You must enter a player name.")
		return true
	end

	-- Fetch target player
	local q = db.getResult(
		"SELECT `name`, `id` FROM `players` WHERE `name` = "
			.. db.escapeString(param)
			.. " AND `world_id` = "
			.. getWorldId()
			.. " LIMIT 1;"
	)
	if q:getID() == -1 then
		doPlayerSendCancel(cid, "A player with that name does not exist.")
		return true
	end

	local targetName = q:getDataString("name")
	local targetId = q:getDataInt("id")
	q:free()

	-- Fetch death records
	local str = ""
	local deaths = db.getResult(
		"SELECT `id`, `date`, `level` FROM `player_deaths` WHERE `player_id` = " ..
		targetId .. " ORDER BY `date` DESC LIMIT 0, " .. config.maxDeathRecords
	)

	if deaths:getID() ~= -1 then
		repeat
			local deathId = deaths:getDataInt("id")
			local deathDate = deaths:getDataLong("date")
			local deathLevel = deaths:getDataInt("level")

			-- Fetch killers for this death
			local killers = db.getResult(
				"SELECT environment_killers.name AS monster_name, players.name AS player_name " ..
				"FROM killers " ..
				"LEFT JOIN environment_killers ON killers.id = environment_killers.kill_id " ..
				"LEFT JOIN player_killers ON killers.id = player_killers.kill_id " ..
				"LEFT JOIN players ON players.id = player_killers.player_id AND players.world_id = " .. getWorldId() .. " " ..
				"WHERE killers.death_id = " .. deathId ..
				" ORDER BY killers.final_hit DESC, killers.id ASC" ..
				config.limit
			)

			if killers:getID() ~= -1 then
				-- Add date header
				if str ~= "" then
					str = str .. "\n" .. os.date("%d %B %Y %X ", deathDate)
				else
					str = os.date("%d %B %Y %X ", deathDate)
				end

				local count = killers:getRows(false)
				local i = 0

				repeat
					local monster = killers:getDataString("monster_name")
					local killerPlayer = killers:getDataString("player_name")

					-- Clean monster name (remove "a " / "an ")
					if i == 0 or i == (count - 1) then
						monster = monster:gsub("an ", ""):gsub("a ", "")
					end

					-- Build text
					if killerPlayer ~= "" then
						-- Player killer
						if i == 0 then
							str = str .. "Killed at level " .. deathLevel .. " by:\n  "
						elseif i == count then
							str = str .. " and by "
						elseif i % 4 == 0 then
							str = str .. ",\n  "
						else
							str = str .. ", "
						end

						if monster ~= "" then
							str = str .. monster .. " summoned by "
						end

						str = str .. killerPlayer
					else
						-- Monster killer
						if i == 0 then
							str = str .. "Died at level " .. deathLevel .. " by:\n  "
						elseif i == count then
							str = str .. " and by "
						elseif i % 4 == 0 then
							str = str .. ",\n  "
						else
							str = str .. ", "
						end

						str = str .. monster
					end

					i = i + 1
					if i == count then
						str = str .. "."
					end
				until not killers:next()

				killers:free()
			end
		until not deaths:next()

		deaths:free()
	else
		str = "No deaths recorded."
	end

	-- Show popup
	doPlayerPopupFYI(cid, "Deathlist for player: " .. targetName .. ".\n\n" .. str)
	return true
end
