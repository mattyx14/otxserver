local function cancel(cid, message)
	doPlayerSendCancel(cid, message)
	return true
end

local function stopForUncertainRankName()
	doBroadcastMessage("A guild rank name change could not be verified. The server is shutting down for safety.", MESSAGE_STATUS_WARNING)
	if not doScheduleGameState(GAMESTATE_SHUTDOWN_NOW) then
		print("[Error - guild rank name] Could not schedule the emergency shutdown.")
	end
end

function onSay(cid, words, param, channel)
	if not isPlayer(cid) or not getBooleanFromString(getConfigValue("ingameGuildManagement")) then return false end
	local guild = getPlayerGuildId(cid)
	if guild == 0 then return cancel(cid, "You are not in a guild.") end
	local oldName, newName = param:match("^%s*([^,]*),%s*([^,]*)")
	if not oldName then return cancel(cid, "Invalid guildcommand parameters.") end
	oldName, newName = oldName:match("^%s*(.-)%s*$"), newName:match("^%s*(.-)%s*$")
	if getPlayerGuildLevel(cid) ~= GUILDLEVEL_LEADER then return cancel(cid, "You are not the leader of your guild.") end
	if oldName == "" or (newName == "" and not param:match("^%s*[^,]+,%s*$")) then
		return cancel(cid, "Invalid guildcommand parameters.")
	end
	local restore = newName == ""
	if not restore and (#newName < 3 or #newName > 20 or not std.checkName(newName, false)) then
		return cancel(cid, "The new guildrank is invalid (too short, too long, or bad characters).")
	end
	local players = getPlayersOnline()
	if type(players) ~= "table" then
		print("[Error - guild rank name] Cannot enumerate online players.")
		return cancel(cid, "Could not change the guild rank name. Please contact an administrator.")
	end
	local online = {}
	for _, player in ipairs(players) do
		local rank, level = getPlayerGuildRankId(player), getPlayerGuildLevel(player)
		if type(rank) ~= "number" or type(level) ~= "number" then
			print("[Error - guild rank name] Cannot check an online player's rank.")
			return cancel(cid, "Could not change the guild rank name. Please contact an administrator.")
		end
		online[#online + 1] = {player = player, rank = rank, level = level}
	end
	local rankId
	local reason = "Could not change the guild rank name. Please contact an administrator."
	local rejected = false
	local status = db.atomic(function()
		local engines = db.storeQuery("SELECT COUNT(*) AS valid FROM information_schema.TABLES WHERE TABLE_SCHEMA = DATABASE() " ..
			"AND TABLE_NAME IN ('guilds','guild_ranks') AND TABLE_TYPE = 'BASE TABLE' AND ENGINE = 'InnoDB'")
		if not engines then return false end
		local valid = result.getDataLong(engines, "valid")
		result.free(engines)
		if valid ~= 2 then return false end
		local guildRow = db.storeQuery("SELECT id FROM guilds WHERE id = " .. guild .. " AND world_id = " .. getWorldId() .. " FOR UPDATE")
		if not guildRow then return false end
		result.free(guildRow)
		local locked = db.storeQuery("SELECT id FROM guild_ranks WHERE guild_id = " .. guild .. " FOR UPDATE")
		if not locked then return false end
		result.free(locked)
		local oldEscaped = db.escapeString(oldName)
		local ranks = db.storeQuery("SELECT COUNT(CASE WHEN name = " .. oldEscaped .. " THEN 1 END) AS old_count, " ..
			"MAX(CASE WHEN name = " .. oldEscaped .. " THEN id ELSE 0 END) AS old_id, " ..
			"MAX(CASE WHEN name = " .. oldEscaped .. " THEN level ELSE 0 END) AS old_level FROM guild_ranks WHERE guild_id = " .. guild)
		if not ranks then return false end
		local oldCount, oldLevel = result.getDataInt(ranks, "old_count"), result.getDataInt(ranks, "old_level")
		rankId = result.getDataInt(ranks, "old_id")
		result.free(ranks)
		if oldCount == 0 then rejected = true; reason = "There is no such rankname in your guild."; return false end
		if oldCount ~= 1 or rankId <= 0 then return false end
		if restore then
			local defaults = {[GUILDLEVEL_MEMBER] = "Member", [GUILDLEVEL_VICE] = "Vice-Leader", [GUILDLEVEL_LEADER] = "Leader"}
			newName = defaults[oldLevel]
			if not newName then return false end
		end
		local newEscaped = db.escapeString(newName)
		local duplicate = db.storeQuery("SELECT COUNT(*) AS total, COUNT(CASE WHEN id = " .. rankId ..
			" THEN 1 END) AS current FROM guild_ranks WHERE guild_id = " .. guild .. " AND name = " .. newEscaped)
		if not duplicate then return false end
		local newCount, current = result.getDataInt(duplicate, "total"), result.getDataInt(duplicate, "current")
		result.free(duplicate)
		if restore and current == 1 and newCount == 1 then rejected = true; reason = "This guild rank already has its default name."; return false end
		if newCount ~= 0 then rejected = true; reason = "There is already a rank in your guild with that name."; return false end
		return db.query("UPDATE guild_ranks SET name = " .. newEscaped .. " WHERE id = " .. rankId .. " AND guild_id = " .. guild .. db.updateLimiter())
	end)
	if status == 2 then
		stopForUncertainRankName()
		return cancel(cid, "The guild rank name change could not be verified. Do not retry; contact an administrator.")
	elseif status ~= 0 then
		if not rejected or status ~= 1 then print("[Error - guild rank name] Rank name change failed for guild " .. guild .. "; status " .. tostring(status) .. ".") end
		return cancel(cid, reason)
	end
	local updated, failure = pcall(function()
		for _, member in ipairs(online) do
			if member.rank == rankId and not doPlayerSetGuildLevel(member.player, member.level, rankId) then
				error("cannot update an online player")
			end
		end
	end)
	if not updated then
		print("[Error - guild rank name] Rank name change committed but live state could not be updated: " .. tostring(failure))
		stopForUncertainRankName()
		return cancel(cid, "The guild rank name change could not be verified. Do not retry; contact an administrator.")
	end
	local message = getCreatureName(cid) .. ' has renamed the guildrank: "' .. oldName .. '", to: "' .. newName .. '".'
	if not doGuildChannelMessage(cid, message) then print("[Error - guild rank name] Could not notify guild " .. guild .. ".") end
	return true
end