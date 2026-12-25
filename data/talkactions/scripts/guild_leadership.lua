local function stopForUncertainTransfer(leader, target)
	for _, player in ipairs(target and {leader, target} or {leader}) do
		if isPlayerSaving(player) and not doPlayerSwitchSaving(player) then
			print("[Error - guild leadership] Could not disable player saving.")
		end
	end
	doBroadcastMessage("A guild leadership transfer could not be verified. The server is shutting down for safety.", MESSAGE_STATUS_WARNING)
	if not doScheduleGameState(GAMESTATE_SHUTDOWN_NOW) then
		print("[Error - guild leadership] Could not schedule the emergency shutdown.")
	end
end

local function cancel(cid, message)
	doPlayerSendCancel(cid, message)
	return true
end

function onSay(cid, words, param, channel)
	if not isPlayer(cid) or not getBooleanFromString(getConfigValue("ingameGuildManagement")) then
		return false
	end
	local guild = getPlayerGuildId(cid)
	if guild == 0 then return cancel(cid, "You are not in a guild.") end
	if getPlayerGuildLevel(cid) ~= GUILDLEVEL_LEADER then return cancel(cid, "You are not the leader of your guild.") end
	local name = param:match("^%s*(.-)%s*$")
	if name == "" then return cancel(cid, "Invalid guildcommand parameters.") end
	local minimumLevel = getConfigValue("levelToFormGuild")
	if type(minimumLevel) ~= "number" then
		print("[Error - guild leadership] Invalid guild level configuration.")
		return cancel(cid, "Guild leadership transfer is unavailable. Please contact an administrator.")
	end
	local target = getPlayerByNameWildcard(name)
	local targetGuid = target and getPlayerGUID(target) or nil
	local leaderGuid, world = getPlayerGUID(cid), getWorldId()
	local leaderRank, viceRank, targetName
	local reason = "Could not transfer guild leadership. Please contact an administrator."
	local rejected = false
	local status = db.atomic(function()
		local engines = db.storeQuery("SELECT COUNT(*) AS valid FROM information_schema.TABLES WHERE TABLE_SCHEMA = DATABASE() " ..
			"AND TABLE_NAME IN ('guilds','guild_ranks','players') AND TABLE_TYPE = 'BASE TABLE' AND ENGINE = 'InnoDB'")
		if not engines then return false end
		local valid = result.getDataLong(engines, "valid")
		result.free(engines)
		if valid ~= 3 then return false end
		local owner = db.storeQuery("SELECT id FROM guilds WHERE id = " .. guild .. " AND world_id = " .. world ..
			" AND ownerid = " .. leaderGuid .. " FOR UPDATE")
		if not owner then return false end
		result.free(owner)
		local leader = db.storeQuery("SELECT id FROM players WHERE id = " .. leaderGuid .. " AND world_id = " .. world .. " AND deleted = 0 FOR UPDATE")
		if not leader then return false end
		result.free(leader)
		local selector = targetGuid and ("p.id = " .. targetGuid) or ("LOWER(p.name) = LOWER(" .. db.escapeString(name) .. ")")
		local row = db.storeQuery("SELECT p.id, p.name, p.level, COALESCE(r.guild_id, 0) AS guild, COALESCE(r.level, 0) AS guildlevel " ..
			"FROM players p LEFT JOIN guild_ranks r ON r.id = p.rank_id WHERE " .. selector ..
			" AND p.world_id = " .. world .. " AND p.deleted = 0 LIMIT 1 FOR UPDATE")
		if not row then reason = "A player with that name could not be found or checked."; return false end
		targetGuid = result.getDataInt(row, "id")
		targetName = result.getDataString(row, "name")
		local level = target and getPlayerLevel(target) or result.getDataInt(row, "level")
		local targetGuild = target and getPlayerGuildId(target) or result.getDataInt(row, "guild")
		local targetGuildLevel = target and getPlayerGuildLevel(target) or result.getDataInt(row, "guildlevel")
		result.free(row)
		if targetGuid == leaderGuid or targetGuild ~= guild then rejected = true; reason = "You are not in the same guild as a player with that name."; return false end
		if targetGuildLevel ~= GUILDLEVEL_VICE then rejected = true; reason = "A player with that name is not a Vice-Leader."; return false end
		if level < minimumLevel then rejected = true; reason = "The new guild leader has to be at least Level " .. minimumLevel .. "."; return false end
		local ranks = db.storeQuery("SELECT COUNT(*) AS total, COUNT(DISTINCT level) AS levels, " ..
			"MAX(CASE WHEN level = 3 THEN id ELSE 0 END) AS leader, MAX(CASE WHEN level = 2 THEN id ELSE 0 END) AS vice " ..
			"FROM guild_ranks WHERE guild_id = " .. guild .. " AND level IN (2,3)")
		if not ranks then return false end
		local total, levels = result.getDataInt(ranks, "total"), result.getDataInt(ranks, "levels")
		leaderRank, viceRank = result.getDataInt(ranks, "leader"), result.getDataInt(ranks, "vice")
		result.free(ranks)
		if total ~= 2 or levels ~= 2 or leaderRank <= 0 or viceRank <= 0 then return false end
		return db.query("UPDATE players SET rank_id = " .. leaderRank .. " WHERE id = " .. targetGuid .. db.updateLimiter()) and
			db.query("UPDATE players SET rank_id = " .. viceRank .. " WHERE id = " .. leaderGuid .. db.updateLimiter()) and
			db.query("UPDATE guilds SET ownerid = " .. targetGuid .. " WHERE id = " .. guild .. " AND world_id = " .. world .. db.updateLimiter())
	end)
	if status == 2 then
		stopForUncertainTransfer(cid, target)
		return cancel(cid, "The leadership transfer could not be verified. Do not retry; contact an administrator.")
	elseif status ~= 0 then
		if not rejected or status ~= 1 then
			print("[Error - guild leadership] Transfer of guild " .. guild .. " did not commit; status " .. tostring(status) .. ".")
		end
		return cancel(cid, reason)
	end
	local updated, failure = pcall(function()
		if not doPlayerSetGuildLevel(cid, GUILDLEVEL_VICE, viceRank) then error("cannot update former leader") end
		if target and not doPlayerSetGuildLevel(target, GUILDLEVEL_LEADER, leaderRank) then error("cannot update new leader") end
	end)
	if not updated then
		print("[Error - guild leadership] Transfer committed but live state could not be updated: " .. tostring(failure))
		stopForUncertainTransfer(cid, target)
		return cancel(cid, "The leadership transfer could not be verified. Do not retry; contact an administrator.")
	end
	if not doGuildChannelMessage(cid, getCreatureName(cid) .. " has passed the guild leadership to " .. targetName .. ".", TALKTYPE_GAMEMASTER_CHANNEL) then
		print("[Error - guild leadership] Could not notify guild " .. guild .. ".")
	end
	return true
end