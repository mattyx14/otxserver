local function cancel(cid, message)
	doPlayerSendCancel(cid, message)
	return true
end

local function stopForUncertainDisband(members)
	for _, player in ipairs(members) do
		if isPlayerSaving(player) and not doPlayerSwitchSaving(player) then
			print("[Error - guild] Could not disable saving for a guild member.")
		end
	end
	doBroadcastMessage("A guild disband could not be verified. The server is shutting down for safety.", MESSAGE_STATUS_WARNING)
	if not doScheduleGameState(GAMESTATE_SHUTDOWN_NOW) then
		print("[Error - guild] Could not schedule the emergency shutdown.")
	end
end

local function disbandGuild(cid)
	local guild = getPlayerGuildId(cid)
	local world = getWorldId()
	local leader = getPlayerGUID(cid)
	local players = getPlayersOnline()
	if type(players) ~= "table" then
		print("[Error - guild] Cannot enumerate online players.")
		return 1
	end
	if getGuildHouse(guild) then
		return 3
	end

	local ids, members = {}, {}
	for _, player in ipairs(players) do
		if getPlayerGuildId(player) == guild then
			ids[#ids + 1] = getPlayerGUID(player)
			members[#members + 1] = player
		end
	end
	if #ids == 0 then
		print("[Error - guild] Cannot find the online guild leader.")
		return 1
	end
	local online = table.concat(ids, ",")
	local reason = 1
	local status = db.atomic(function()
		local tables = db.storeQuery("SELECT COUNT(*) AS valid FROM information_schema.TABLES WHERE TABLE_SCHEMA = DATABASE() " ..
			"AND TABLE_NAME IN ('guilds','guild_ranks','guild_invites','guild_wars','guild_kills','players'," ..
			"'houses','house_auctions','house_purchase_reservations','house_sale_offers') " ..
			"AND TABLE_TYPE = 'BASE TABLE' AND ENGINE = 'InnoDB'")
		if not tables then
			print("[Error - guild] Cannot check transaction table engines.")
			return false
		end
		local valid = result.getDataLong(tables, "valid")
		result.free(tables)
		if valid ~= 10 then
			print("[Error - guild] Guild and house tables must exist and use InnoDB.")
			return false
		end
		local owner = db.storeQuery("SELECT balance = 0 AS empty_balance FROM guilds WHERE id = " .. guild ..
			" AND world_id = " .. world .. " AND ownerid = " .. leader .. " FOR UPDATE")
		if not owner then
			print("[Error - guild] Cannot verify the guild owner or lock the guild.")
			return false
		end
		local emptyBalance = result.getDataInt(owner, "empty_balance")
		result.free(owner)
		if emptyBalance == 0 then reason = 5; return false end

		local member = "(r.guild_id = " .. guild .. " OR p.id IN (" .. online .. "))"
		local checks = db.storeQuery("SELECT (SELECT COUNT(*) FROM houses WHERE world_id = " .. world ..
			" AND guild = 1 AND owner = " .. guild .. ") AS halls, " ..
			"(SELECT COUNT(*) FROM house_purchase_reservations WHERE world_id = " .. world .. " AND guild_id = " .. guild .. ") + " ..
			"(SELECT COUNT(*) FROM house_sale_offers s JOIN houses h ON h.id = s.house_id AND h.world_id = s.world_id " ..
			"JOIN players p ON p.id IN (s.seller_id, s.buyer_id) LEFT JOIN guild_ranks r ON r.id = p.rank_id " ..
			"WHERE s.world_id = " .. world .. " AND h.guild = 1 AND " .. member .. ") + " ..
			"(SELECT COUNT(*) FROM house_auctions a JOIN houses h ON h.id = a.house_id AND h.world_id = a.world_id " ..
			"JOIN players p ON p.id = a.player_id LEFT JOIN guild_ranks r ON r.id = p.rank_id " ..
			"WHERE a.world_id = " .. world .. " AND h.guild = 1 AND " .. member .. ") AS pending, " ..
			"(SELECT COUNT(*) FROM guild_wars WHERE (guild_id = " .. guild .. " OR enemy_id = " .. guild ..
			") AND status IN (0,1,2,3,4,6)) AS wars")
		if not checks then
			print("[Error - guild] Cannot verify guild assets and wars.")
			return false
		end
		local halls = result.getDataLong(checks, "halls")
		local pending = result.getDataLong(checks, "pending")
		local wars = result.getDataLong(checks, "wars")
		result.free(checks)
		if halls ~= 0 then reason = 3; return false end
		if pending ~= 0 then reason = 4; return false end
		if wars ~= 0 then reason = 6; return false end

		local queries = {
			"UPDATE players SET rank_id = 0, guildnick = '' WHERE rank_id IN (SELECT id FROM guild_ranks WHERE guild_id = " .. guild .. ") OR id IN (" .. online .. ")",
			"DELETE FROM guild_kills WHERE guild_id = " .. guild .. " OR war_id IN (SELECT id FROM guild_wars WHERE guild_id = " .. guild .. " OR enemy_id = " .. guild .. ")",
			"DELETE FROM guild_wars WHERE guild_id = " .. guild .. " OR enemy_id = " .. guild,
			"DELETE FROM guild_invites WHERE guild_id = " .. guild,
			"DELETE FROM guild_ranks WHERE guild_id = " .. guild,
			"DELETE FROM guilds WHERE id = " .. guild .. " AND world_id = " .. world .. db.updateLimiter(),
		}
		for _, query in ipairs(queries) do
			if not db.query(query) then
				print("[Error - guild] Failed to disband guild " .. guild .. "; rolling back.")
				return false
			end
		end
		return true
	end)
	if status == 2 then
		stopForUncertainDisband(members)
		return 2
	elseif status ~= 0 then
		return reason
	end

	local finalized, failure = pcall(function()
		if not doGuildChannelMessage(cid, "The guild has been disbanded.", TALKTYPE_GAMEMASTER_CHANNEL) then
			error("cannot notify the guild channel")
		end
		if not doPlayerDeleteGuildChannel(cid) then error("cannot delete the guild channel") end
		for _, player in ipairs(players) do
			if getPlayerGuildId(player) == guild then
				if not doPlayerSetGuildId(player, 0) then error("cannot clear a guild member") end
			elseif not doPlayerRemoveGuildInvitation(player, guild) then
				error("cannot clear a guild invitation")
			end
		end
	end)
	if not finalized then
		print("[Error - guild] Disband committed but live state could not be updated: " .. tostring(failure))
		stopForUncertainDisband(members)
		return 2
	end
	return 0
end

-- In the default channel: !createguild <name>, !joinguild <name>, or !disbandguild confirm.
-- Guild members can leave with !leave in their guild channel.
function onSay(cid, words, param, channel)
	if not isPlayer(cid) or not getBooleanFromString(getConfigValue("ingameGuildManagement")) then
		return false
	end
	local name = param:match("^%s*(.-)%s*$")
	if words:lower() == "!disband" or words:lower() == "/disband" then
		if getPlayerGuildLevel(cid) == GUILDLEVEL_LEADER then
			return cancel(cid, "To disband your guild, use !disbandguild confirm in the default channel.")
		end
		return cancel(cid, "You are not the leader of your guild.")
	end
	if words:lower() == "!disbandguild" then
		if getPlayerGuildId(cid) == 0 then
			return cancel(cid, "You are not in a guild.")
		end
		if getPlayerGuildLevel(cid) ~= GUILDLEVEL_LEADER then
			return cancel(cid, "Only the guild leader can disband the guild. Members can use !leave in the guild channel.")
		end
		if name:lower() ~= "confirm" then
			return cancel(cid, "Disbanding removes the guild, membership, invitations and war history. Use !disbandguild confirm to proceed.")
		end
		local result = disbandGuild(cid)
		if result == 0 then
			doPlayerSendTextMessage(cid, MESSAGE_EVENT_GUILD, "Your guild has been disbanded.")
			return true
		elseif result == 2 then
			return cancel(cid, "Guild disbanding could not be verified. Do not retry; contact an administrator.")
		elseif result == 3 then
			return cancel(cid, "Your guild owns a guild hall. Sell it and wait for the Global Save before disbanding.")
		elseif result == 4 then
			return cancel(cid, "Resolve the guild hall purchase, sale or auction before disbanding.")
		elseif result == 5 then
			return cancel(cid, "Withdraw the guild balance using !balance pick <amount> before disbanding.")
		elseif result == 6 then
			return cancel(cid, "Resolve all pending or active guild wars before disbanding.")
		end
		return cancel(cid, "Could not disband the guild. Please contact an administrator.")
	end
	if getPlayerGuildId(cid) ~= 0 then
		return cancel(cid, "You are already in a guild.")
	end

	if words:lower() == "!joinguild" then
		if name == "" then
			return cancel(cid, "Provide a guild name. Usage: !joinguild <name>. You must be invited first.")
		end
		local guildId = getGuildId(name)
		if not guildId or guildId == 0 then
			return cancel(cid, "There's no guild with that name.")
		end
		local invited = isPlayerGuildInvited(cid, guildId)
		if invited == nil then
			return cancel(cid, "Could not check your guild invitation. Please try again later.")
		end
		if not invited then
			return cancel(cid, "You are not invited to that guild.")
		end
		if not doPlayerSetGuildId(cid, guildId) then
			return cancel(cid, "Could not join the guild. Please contact an administrator.")
		end
		doPlayerSendTextMessage(cid, MESSAGE_EVENT_GUILD, "You have joined the guild.")
		if not doGuildChannelMessage(cid, getCreatureName(cid) .. " has joined the guild.") then
			print("[Error - guild] Could not notify the guild channel of a new member.")
		end
		return true
	end

	if name == "" then
		return cancel(cid, "You must provide a guild name. Usage: !createguild <name>.")
	end
	if not std.checkName(name) then
		return cancel(cid, "That guild name contains illegal characters, please choose another name.")
	end
	local minLength = getConfigValue("guildNameMinLength")
	local maxLength = getConfigValue("guildNameMaxLength")
	local level = getConfigValue("levelToFormGuild")
	local premiumDays = getConfigValue("premiumDaysToFormGuild")
	if type(minLength) ~= "number" or type(maxLength) ~= "number" or
		type(level) ~= "number" or type(premiumDays) ~= "number" then
		print("[Error - guild] Invalid guild creation configuration.")
		return cancel(cid, "Guild creation is unavailable. Please contact an administrator.")
	end
	if #name < minLength then
		return cancel(cid, "That guild name is too short, please select a longer name.")
	end
	if #name > maxLength then
		return cancel(cid, "That guild name is too long, please select a shorter name.")
	end
	if getGuildId(name) then
		return cancel(cid, "There is already a guild with that name.")
	end
	if getPlayerLevel(cid) < level then
		return cancel(cid, "You have to be at least Level " .. level .. " to form a guild.")
	end
	if getPlayerPremiumDays(cid) < premiumDays and not getBooleanFromString(getConfigValue("freePremium")) then
		return cancel(cid, "You need to have at least " .. premiumDays .. " premium days to form a guild.")
	end
	local result = doPlayerCreateGuild(cid, name)
	if result == 2 then
		return cancel(cid, "Guild creation could not be verified. Do not retry; contact an administrator.")
	elseif result ~= 0 then
		return cancel(cid, "Could not create the guild. Please contact an administrator.")
	end
	doPlayerSendTextMessage(cid, MESSAGE_EVENT_GUILD, 'You have formed guild "' .. name .. '"!')
	return true
end