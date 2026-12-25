local function cancel(cid, message)
	doPlayerSendCancel(cid, message)
	return true
end

local function stopForUncertainRank(player)
	if player and isPlayerSaving(player) and not doPlayerSwitchSaving(player) then
		print("[Error - guild rank] Could not disable player saving.")
	end
	doBroadcastMessage("A guild rank change could not be verified. The server is shutting down for safety.", MESSAGE_STATUS_WARNING)
	if not doScheduleGameState(GAMESTATE_SHUTDOWN_NOW) then
		print("[Error - guild rank] Could not schedule the emergency shutdown.")
	end
end

function onSay(cid, words, param, channel)
	if not isPlayer(cid) or not getBooleanFromString(getConfigValue("ingameGuildManagement")) then return false end
	local guild = getPlayerGuildId(cid)
	if guild == 0 then return cancel(cid, "You are not in a guild.") end
	if getPlayerGuildLevel(cid) ~= GUILDLEVEL_LEADER then return cancel(cid, "You are not the leader of your guild.") end
	local name = param:match("^%s*(.-)%s*$")
	if name == "" then return cancel(cid, "Invalid guildcommand parameters.") end
	local promote = words:lower():sub(2) == "promote"
	local oldLevel = promote and GUILDLEVEL_MEMBER or GUILDLEVEL_VICE
	local newLevel = promote and GUILDLEVEL_VICE or GUILDLEVEL_MEMBER
	local target = getPlayerByNameWildcard(name)
	local guid = target and getPlayerGUID(target) or nil
	local world = getWorldId()
	local rankId, rankName, targetName
	local reason = "Could not change the guild rank. Please contact an administrator."
	local rejected = false
	local status = db.atomic(function()
		local engines = db.storeQuery("SELECT COUNT(*) AS valid FROM information_schema.TABLES WHERE TABLE_SCHEMA = DATABASE() " ..
			"AND TABLE_NAME IN ('guilds','guild_ranks','players') AND TABLE_TYPE = 'BASE TABLE' AND ENGINE = 'InnoDB'")
		if not engines then return false end
		local valid = result.getDataLong(engines, "valid")
		result.free(engines)
		if valid ~= 3 then return false end
		local guildRow = db.storeQuery("SELECT id FROM guilds WHERE id = " .. guild .. " AND world_id = " .. world .. " FOR UPDATE")
		if not guildRow then return false end
		result.free(guildRow)
		local selector = guid and ("p.id = " .. guid) or ("LOWER(p.name) = LOWER(" .. db.escapeString(name) .. ")")
		local row = db.storeQuery("SELECT p.id, p.name, COALESCE(r.guild_id, 0) AS guild, COALESCE(r.level, 0) AS guildlevel " ..
			"FROM players p LEFT JOIN guild_ranks r ON r.id = p.rank_id WHERE " .. selector ..
			" AND p.world_id = " .. world .. " AND p.deleted = 0 LIMIT 1 FOR UPDATE")
		if not row then reason = "A player with that name could not be found or checked."; return false end
		guid, targetName = result.getDataInt(row, "id"), result.getDataString(row, "name")
		local targetGuild = target and getPlayerGuildId(target) or result.getDataInt(row, "guild")
		local targetLevel = target and getPlayerGuildLevel(target) or result.getDataInt(row, "guildlevel")
		result.free(row)
		if targetGuild ~= guild then rejected = true; reason = "You are not in the same guild as a player with that name."; return false end
		if targetLevel ~= oldLevel then
			rejected = true
			reason = promote and "You can only promote Members to Vice-Leaders." or "You can only demote Vice-Leaders to Members."
			return false
		end
		if newLevel ~= GUILDLEVEL_MEMBER then
			local ranks = db.storeQuery("SELECT COUNT(*) AS total FROM guild_ranks WHERE guild_id = " .. guild .. " AND level = " .. newLevel)
			if not ranks then return false end
			local total = result.getDataInt(ranks, "total")
			result.free(ranks)
			if total ~= 1 then return false end
		end
		local rank = db.storeQuery("SELECT id, name FROM guild_ranks WHERE guild_id = " .. guild .. " AND level = " .. newLevel ..
			" ORDER BY is_default DESC, id ASC LIMIT 1 FOR UPDATE")
		if not rank then return false end
		rankId = result.getDataInt(rank, "id")
		rankName = result.getDataString(rank, "name")
		result.free(rank)
		if rankId <= 0 then return false end
		return db.query("UPDATE players SET rank_id = " .. rankId .. " WHERE id = " .. guid .. db.updateLimiter())
	end)
	if status == 2 then
		stopForUncertainRank(target)
		return cancel(cid, "The rank change could not be verified. Do not retry; contact an administrator.")
	elseif status ~= 0 then
		if not rejected or status ~= 1 then print("[Error - guild rank] Rank change failed for guild " .. guild .. "; status " .. tostring(status) .. ".") end
		return cancel(cid, reason)
	end
	if target then
		local updated, failure = pcall(function()
			if not doPlayerSetGuildLevel(target, newLevel, rankId) then error("cannot update the online player") end
		end)
		if not updated then
			print("[Error - guild rank] Rank change committed but live state could not be updated: " .. tostring(failure))
			stopForUncertainRank(target)
			return cancel(cid, "The rank change could not be verified. Do not retry; contact an administrator.")
		end
	end
	local message = getCreatureName(cid) .. (promote and " has promoted " or " has demoted ") .. targetName .. " to " .. rankName .. "."
	if not doGuildChannelMessage(cid, message) then print("[Error - guild rank] Could not notify guild " .. guild .. ".") end
	return true
end