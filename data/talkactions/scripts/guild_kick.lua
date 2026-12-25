local function cancel(cid, message)
	doPlayerSendCancel(cid, message)
	return true
end

local function stopForUncertainKick(player)
	if player and isPlayerSaving(player) and not doPlayerSwitchSaving(player) then
		print("[Error - guild kick] Could not disable player saving.")
	end
	doBroadcastMessage("A guild expulsion could not be verified. The server is shutting down for safety.", MESSAGE_STATUS_WARNING)
	if not doScheduleGameState(GAMESTATE_SHUTDOWN_NOW) then
		print("[Error - guild kick] Could not schedule the emergency shutdown.")
	end
end

function onSay(cid, words, param, channel)
	if not isPlayer(cid) or not getBooleanFromString(getConfigValue("ingameGuildManagement")) then return false end
	local guild = getPlayerGuildId(cid)
	if guild == 0 then return cancel(cid, "You are not in a guild.") end
	local leaderLevel = getPlayerGuildLevel(cid)
	if leaderLevel ~= GUILDLEVEL_LEADER then return cancel(cid, "You are not the leader of your guild.") end
	local name = param:match("^%s*(.-)%s*$")
	if name == "" then return cancel(cid, "Invalid guildcommand parameters.") end
	local war = isPlayerInGuildWar(cid)
	if war == nil then return cancel(cid, "Could not check the guild's war status. Please contact an administrator.") end
	if war then return cancel(cid, "Your guild is currently at war, you cannot kick right now.") end
	local target = getPlayerByNameWildcard(name)
	local guid = target and getPlayerGUID(target) or nil
	local world = getWorldId()
	local targetName
	local reason = "Could not remove the guild member. Please contact an administrator."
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
		if targetLevel >= leaderLevel or targetLevel < GUILDLEVEL_MEMBER then
			rejected = true; reason = "You may only kick players with a guild rank below yours."; return false
		end
		return db.query("UPDATE players SET rank_id = 0, guildnick = '' WHERE id = " .. guid .. db.updateLimiter())
	end)
	if status == 2 then
		stopForUncertainKick(target)
		return cancel(cid, "The guild expulsion could not be verified. Do not retry; contact an administrator.")
	elseif status ~= 0 then
		if not rejected or status ~= 1 then print("[Error - guild kick] Expulsion failed for guild " .. guild .. "; status " .. tostring(status) .. ".") end
		return cancel(cid, reason)
	end
	local message = targetName .. " has been kicked from the guild by " .. getCreatureName(cid) .. "."
	local announced, notified = pcall(doGuildChannelMessage, cid, message)
	if not announced or not notified then print("[Error - guild kick] Could not notify guild " .. guild .. ".") end
	if target then
		local updated, failure = pcall(function()
			if not doPlayerSetGuildId(target, 0) then error("cannot update the online player") end
		end)
		if not updated then
			print("[Error - guild kick] Expulsion committed but live state could not be updated: " .. tostring(failure))
			stopForUncertainKick(target)
			return cancel(cid, "The guild expulsion could not be verified. Do not retry; contact an administrator.")
		end
	end
	return true
end