function onSay(cid, words, param, channel)
	if not checkExhausted(cid, SYSTEM_STORAGE.WAR_COOLDOWN) then
		return true
	end

	-- Must be guild leader
	local guild = getPlayerGuildId(cid)
	if guild == 0 or getPlayerGuildLevel(cid) < GUILDLEVEL_LEADER then
		doPlayerSendChannelMessage(cid, "", "You cannot execute this talkaction.", TALKTYPE_CHANNEL_HIGHLIGHT, CHANNEL_GUILD)
		return true
	end

	-- Parse parameters
	local t = string.explode(param, ",")
	if not t[1] or not t[2] then
		doPlayerSendChannelMessage(cid, "", "Not enough param(s).", TALKTYPE_CHANNEL_HIGHLIGHT, CHANNEL_GUILD)
		return true
	end

	local action = t[1]:lower()
	local enemyNameInput = t[2]:trim()

	-- Validate enemy guild
	local enemy = getGuildId(enemyNameInput)
	if enemy == 0 then
		doPlayerSendChannelMessage(cid, "", 'Guild "' .. enemyNameInput .. '" does not exist.', TALKTYPE_CHANNEL_HIGHLIGHT, CHANNEL_GUILD)
		return true
	end

	if enemy == guild then
		doPlayerSendChannelMessage(cid, "", "You cannot perform war action on your own guild.", TALKTYPE_CHANNEL_HIGHLIGHT, CHANNEL_GUILD)
		return true
	end

	-- Fetch enemy guild name
	local q = db.getResult("SELECT `name` FROM `guilds` WHERE `id` = " .. enemy)
	local enemyName = q:getID() ~= -1 and q:getDataString("name") or enemyNameInput
	q:free()

	-- ACCEPT / REJECT / CANCEL
	if isInArray({"accept", "reject", "cancel"}, action) then
		local query = "`guild_id` = " .. enemy .. " AND `enemy_id` = " .. guild
		if action == "cancel" then
			query = "`guild_id` = " .. guild .. " AND `enemy_id` = " .. enemy
		end

		local war = db.getResult("SELECT `id`, `begin`, `end`, `payment` FROM `guild_wars` WHERE " .. query .. " AND `status` = 0")
		if war:getID() == -1 then
			doPlayerSendChannelMessage(cid, "", "Currently there's no pending invitation for a war with " .. enemyName .. ".", TALKTYPE_CHANNEL_HIGHLIGHT, CHANNEL_GUILD)
			return true
		end

		-- Accept: check guild balance
		if action == "accept" then
			local bal = db.getResult("SELECT `balance` FROM `guilds` WHERE `id` = " .. guild)
			local insufficient = bal:getID() == -1 or bal:getDataInt("balance") < war:getDataInt("payment")
			bal:free()

			if insufficient then
				war:free()
				doPlayerSendChannelMessage(cid, "", "Your guild balance is too low to accept this invitation.", TALKTYPE_CHANNEL_HIGHLIGHT, CHANNEL_GUILD)
				return true
			end

			db.executeQuery("UPDATE `guilds` SET `balance` = `balance` - " .. war:getDataInt("payment") .. " WHERE `id` = " .. guild)
		end

		-- Build update query
		local update = "UPDATE `guild_wars` SET "
		local msg = ""

		if action == "reject" then
			update = update .. "`end` = " .. os.time() .. ", `status` = 2"
			msg = "rejected " .. enemyName .. " invitation to war."
		elseif action == "cancel" then
			update = update .. "`end` = " .. os.time() .. ", `status` = 3"
			msg = "canceled invitation to a war with " .. enemyName .. "."
		else
			-- Accept war
			local begin = os.time()
			local endTime = war:getDataInt("end")
			local newEnd = (endTime > 0) and (begin + ((war:getDataInt("begin") - endTime) / 86400)) or 0

			update = update .. "`begin` = " .. begin .. ", `end` = " .. newEnd .. ", `status` = 1"
			msg = "accepted " .. enemyName .. " invitation to war."

			-- Add enemies
			doGuildAddEnemy(guild, enemy, war:getDataInt("id"), WAR_ENEMY)
			doGuildAddEnemy(enemy, guild, war:getDataInt("id"), WAR_GUILD)
		end

		update = update .. " WHERE `id` = " .. war:getDataInt("id")
		war:free()

		db.executeQuery(update)
		doBroadcastMessage(getPlayerGuildName(cid) .. " has " .. msg, MESSAGE_EVENT_ADVANCE)
		return true
	end

	-- INVITE
	if action == "invite" then
		local check = db.getResult(
			"SELECT `guild_id`, `status` FROM `guild_wars` WHERE `guild_id` IN (" .. guild .. "," .. enemy .. ") AND `enemy_id` IN (" .. enemy .. "," .. guild .. ") AND `status` IN (0,1)"
		)

		if check:getID() ~= -1 then
			local status = check:getDataInt("status")
			local g = check:getDataInt("guild_id")
			check:free()

			if status == 0 then
				if g == guild then
					doPlayerSendChannelMessage(cid, "", "You have already invited " .. enemyName .. " to war.", TALKTYPE_CHANNEL_HIGHLIGHT, CHANNEL_GUILD)
				else
					doPlayerSendChannelMessage(cid, "", enemyName .. " have already invited you to war.", TALKTYPE_CHANNEL_HIGHLIGHT, CHANNEL_GUILD)
				end
			else
				doPlayerSendChannelMessage(cid, "", "You are already on a war with " .. enemyName .. ".", TALKTYPE_CHANNEL_HIGHLIGHT, CHANNEL_GUILD)
			end
			return true
		end

		-- Frags
		local frags = tonumber(t[3]) or 100
		frags = math.max(10, math.min(1000, frags))

		-- Payment
		local payment = tonumber(t[4]) or 0
		if payment > 0 then
			payment = math.max(100000, math.min(1000000000, payment))

			local bal = db.getResult("SELECT `balance` FROM `guilds` WHERE `id` = " .. guild)
			local insufficient = bal:getID() == -1 or bal:getDataInt("balance") < payment
			bal:free()

			if insufficient then
				doPlayerSendChannelMessage(cid, "", "Your guild balance is too low for such payment.", TALKTYPE_CHANNEL_HIGHLIGHT, CHANNEL_GUILD)
				return true
			end

			db.executeQuery("UPDATE `guilds` SET `balance` = `balance` - " .. payment .. " WHERE `id` = " .. guild)
		end

		-- Duration
		local begin = os.time()
		local days = tonumber(t[5]) or 0
		local ending = (days > 0) and (begin + days * 86400) or 0

		db.executeQuery(
			"INSERT INTO `guild_wars` (`guild_id`, `enemy_id`, `begin`, `end`, `frags`, `payment`) VALUES (" ..
			guild .. ", " .. enemy .. ", " .. begin .. ", " .. ending .. ", " .. frags .. ", " .. payment .. ");"
		)

		doBroadcastMessage(getPlayerGuildName(cid) .. " has invited " .. enemyName .. " to war till " .. frags .. " frags.", MESSAGE_EVENT_ADVANCE)
		return true
	end

	-- END / FINISH
	if not isInArray({"end", "finish"}, action) then
		return false
	end

	local status = (action == "end") and 1 or 4

	local war = db.getResult(
		"SELECT `id` FROM `guild_wars` WHERE `guild_id` = " .. guild .. " AND `enemy_id` = " .. enemy .. " AND `status` = " .. status
	)

	if war:getID() ~= -1 then
		local id = war:getDataInt("id")
		war:free()

		local finalStatus = (status == 4) and 7 or 8
		db.executeQuery("UPDATE `guild_wars` SET `end` = " .. os.time() .. ", `status` = " .. finalStatus .. " WHERE `id` = " .. id)

		doBroadcastMessage(
			getPlayerGuildName(cid) .. " has " .. (status == 4 and "mend fences" or "ended up a war") .. " with " .. enemyName .. ".",
			MESSAGE_EVENT_ADVANCE
		)
		return true
	end

	-- Truce request
	if status == 4 then
		doPlayerSendChannelMessage(cid, "", "Currently there's no pending war truce from " .. enemyName .. ".", TALKTYPE_CHANNEL_HIGHLIGHT, CHANNEL_GUILD)
		return true
	end

	-- Enemy side request
	local enemyWar = db.getResult(
		"SELECT `id`, `end` FROM `guild_wars` WHERE `guild_id` = " .. enemy .. " AND `enemy_id` = " .. guild .. " AND `status` = 1"
	)

	if enemyWar:getID() ~= -1 then
		if enemyWar:getDataInt("end") > 0 then
			enemyWar:free()
			doPlayerSendChannelMessage(cid, "", "You cannot request ending for war with " .. enemyName .. ".", TALKTYPE_CHANNEL_HIGHLIGHT, CHANNEL_GUILD)
			return true
		end

		local id = enemyWar:getDataInt("id")
		enemyWar:free()

		db.executeQuery("UPDATE `guild_wars` SET `status` = 4, `end` = " .. os.time() .. " WHERE `id` = " .. id)

		doBroadcastMessage(getPlayerGuildName(cid) .. " has signed an armstice declaration on a war with " .. enemyName .. ".", MESSAGE_EVENT_ADVANCE)
		return true
	end

	doPlayerSendChannelMessage(cid, "", "Currently there's no active war with " .. enemyName .. ".", TALKTYPE_CHANNEL_HIGHLIGHT, CHANNEL_GUILD)
	return true
end
