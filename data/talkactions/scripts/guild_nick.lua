local function cancel(cid, message)
	doPlayerSendCancel(cid, message)
	return true
end

local function stopForUncertainNick(player)
	if player and isPlayerSaving(player) and not doPlayerSwitchSaving(player) then
		print("[Error - guild nick] Could not disable player saving.")
	end
	doBroadcastMessage("A guild nickname change could not be verified. The server is shutting down for safety.", MESSAGE_STATUS_WARNING)
	if not doScheduleGameState(GAMESTATE_SHUTDOWN_NOW) then
		print("[Error - guild nick] Could not schedule the emergency shutdown.")
	end
end

function onSay(cid, words, param, channel)
	if not isPlayer(cid) or not getBooleanFromString(getConfigValue("ingameGuildManagement")) then return false end
	local guild = getPlayerGuildId(cid)
	if guild == 0 then return cancel(cid, "You are not in a guild.") end
	local name, nick = param:match("^%s*([^,]*),%s*([^,]*)")
	if not name then return cancel(cid, "Invalid guildcommand parameters.") end
	name, nick = name:match("^%s*(.-)%s*$"), nick:match("^%s*(.-)%s*$")
	if name == "" then return cancel(cid, "Invalid guildcommand parameters.") end
	if nick == "" and not param:match("^%s*[^,]+,%s*$") then return cancel(cid, "Invalid guildcommand parameters.") end
	if nick ~= "" and (#nick < 3 or #nick > 20 or not std.checkName(nick, false)) then
		return cancel(cid, "That guildnick is invalid (too short, too long, or bad characters).")
	end
	local actorLevel = getPlayerGuildLevel(cid)
	local target = getPlayerByNameWildcard(name)
	local guid = target and getPlayerGUID(target) or nil
	local world = getWorldId()
	local targetName
	local rejected = false
	local reason = "Could not change the guild nickname. Please contact an administrator."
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
		if targetGuild ~= guild then rejected = true; reason = "A player with that name is not in your guild."; return false end
		if targetLevel >= actorLevel and not (target == cid and actorLevel > GUILDLEVEL_MEMBER) then
			rejected = true; reason = "You may only change the guild nick of players that have a lower rank than you."; return false
		end
		return db.query("UPDATE players SET guildnick = " .. db.escapeString(nick) .. " WHERE id = " .. guid .. db.updateLimiter())
	end)
	if status == 2 then
		stopForUncertainNick(target)
		return cancel(cid, "The guild nickname change could not be verified. Do not retry; contact an administrator.")
	elseif status ~= 0 then
		if not rejected or status ~= 1 then print("[Error - guild nick] Nickname change failed for guild " .. guild .. "; status " .. tostring(status) .. ".") end
		return cancel(cid, reason)
	end
	if target then
		local updated, failure = pcall(function()
			if not doPlayerSetGuildNick(target, nick) then error("cannot update the online player") end
		end)
		if not updated then
			print("[Error - guild nick] Nickname change committed but live state could not be updated: " .. tostring(failure))
			stopForUncertainNick(target)
			return cancel(cid, "The guild nickname change could not be verified. Do not retry; contact an administrator.")
		end
	end
	local actor = getCreatureName(cid)
	local message
	if target == cid then
		local possessive = getPlayerSex(cid) ~= 0 and "his" or "her"
		message = nick == "" and (actor .. " has removed " .. possessive .. " guildnick.") or
			(actor .. " has set " .. possessive .. " guildnick to \"" .. nick .. "\".")
	else
		message = nick == "" and (actor .. " has removed the guildnick of " .. targetName .. ".") or
			(actor .. " has set the guildnick of " .. targetName .. " to \"" .. nick .. "\".")
	end
	if not doGuildChannelMessage(cid, message) then print("[Error - guild nick] Could not notify guild " .. guild .. ".") end
	return true
end