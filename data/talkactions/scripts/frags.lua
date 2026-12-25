function onSay(cid, words, param, channel)
	if not checkExhausted(cid, SYSTEM_STORAGE.FRAGS_COOLDOWN) then
		return true
	end

	-- Frag handler must be enabled
	if not getBooleanFromString(getConfigValue("useFragHandler")) then
		return false
	end

	-- Time ranges
	local now = os.time()
	local ranges = {
		today = now - 86400,
		week  = now - (7 * 86400),
		month = now - (30 * 86400)
	}

	-- Storage for categorized frags
	local contents = {
		day   = {},
		week  = {},
		month = {}
	}

	-- Fetch unjustified kills for last 30 days
	local query = db.getResult(
		"SELECT pd.date, pd.level, p.name FROM player_killers pk " ..
		"LEFT JOIN killers k ON pk.kill_id = k.id " ..
		"LEFT JOIN player_deaths pd ON k.death_id = pd.id " ..
		"LEFT JOIN players p ON pd.player_id = p.id " ..
		"WHERE pk.player_id = " .. getPlayerGUID(cid) ..
		" AND k.unjustified = 1 AND k.war = 0 AND pd.date >= " .. ranges.month ..
		" ORDER BY pd.date DESC"
	)

	if query:getID() ~= -1 then
		repeat
			local frag = {
				name  = query:getDataString("name"),
				level = query:getDataInt("level"),
				date  = query:getDataInt("date")
			}

			if frag.date > ranges.today then
				table.insert(contents.day, frag)
			elseif frag.date > ranges.week then
				table.insert(contents.week, frag)
			else
				table.insert(contents.month, frag)
			end

		until not query:next()

		query:free()
	end

	-- Count frags
	local size = {
		day   = #contents.day,
		week  = #contents.week,
		month = #contents.month
	}

	-- ADVANCED FRAG LIST (popup)
	if getBooleanFromString(getConfigValue("advancedFragList")) then
		local result = ""

		-- Today
		result = result .. "Frags gained today: " .. size.day .. "."
		if size.day > 0 then
			for i, frag in ipairs(contents.day) do
				if i > 5 then break end
				result = result ..
					"\n* " .. os.date("%d %B %Y %X at ", frag.date) ..
					frag.name .. " on level " .. frag.level
			end
			result = result .. "\n"
		end

		-- Week
		result = result .. "\nFrags gained this week: " .. (size.day + size.week) .. "."
		if size.week > 0 then
			for i, frag in ipairs(contents.week) do
				if i > 5 then break end
				result = result ..
					"\n* " .. os.date("%d %B %Y %X at ", frag.date) ..
					frag.name .. " on level " .. frag.level
			end
			result = result .. "\n"
		end

		-- Month
		result = result .. "\nFrags gained this month: " .. (size.day + size.week + size.month) .. "."
		if size.month > 0 then
			for i, frag in ipairs(contents.month) do
				if i > 5 then break end
				result = result ..
					"\n* " .. os.date("%d %B %Y %X at ", frag.date) ..
					frag.name .. " on level " .. frag.level
			end
			result = result .. "\n"
		end

		-- Skull expiration
		local skullEnd = getPlayerSkullEnd(cid)
		if skullEnd > 0 then
			result = result ..
				"\nYour " ..
				(getCreatureSkullType(cid) == SKULL_RED and "red" or "black") ..
				" skull will expire at " .. os.date("%d %B %Y %X", skullEnd)
		end

		doPlayerPopupFYI(cid, result)

	-- SIMPLE FRAG LIST (console)
	else
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
			"You currently have " ..
			size.day .. " frags today, " ..
			(size.day + size.week) .. " this week and " ..
			(size.day + size.week + size.month) .. " this month."
		)

		if size.day > 0 then
			local frag = contents.day[1]
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
				"Last frag at " ..
				os.date("%d %B %Y %X", frag.date) ..
				" on level " .. frag.level ..
				" (" .. frag.name .. ")."
			)
		end

		local skullEnd = getPlayerSkullEnd(cid)
		if skullEnd > 0 then
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
				"Your " ..
				(getCreatureSkullType(cid) == SKULL_RED and "red" or "black") ..
				" skull will expire at " .. os.date("%d %B %Y %X", skullEnd)
			)
		end
	end

	return true
end
