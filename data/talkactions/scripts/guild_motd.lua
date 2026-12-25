function onSay(cid, words, param, channel)
	if not isPlayer(cid) or not getBooleanFromString(getConfigValue("ingameGuildManagement")) then
		return false
	end
	local guild = getPlayerGuildId(cid)
	if guild == 0 then
		doPlayerSendCancel(cid, "You are not in a guild.")
		return true
	end
	local setting = words:lower():sub(2) == "setmotd"
	if getPlayerGuildLevel(cid) ~= GUILDLEVEL_LEADER then
		doPlayerSendCancel(cid, "Only the leader of your guild can " .. (setting and "set" or "clean") .. " the guild motd.")
		return true
	end
	local message = param:match("^%s*(.-)%s*$")
	if setting and #message == 0 then
		doPlayerSendCancel(cid, "Invalid guildcommand parameters.")
		return true
	end
	if setting and (#message < 3 or #message > 224) then
		doPlayerSendCancel(cid, "That motd is invalid (too short or too long).")
		return true
	end
	if not setting then message = "" end
	local status = db.atomic(function()
		local row = db.storeQuery("SELECT id FROM guilds WHERE id = " .. guild .. " AND world_id = " .. getWorldId() .. " FOR UPDATE")
		if not row then return false end
		result.free(row)
		return db.query("UPDATE guilds SET motd = " .. db.escapeString(message) .. " WHERE id = " .. guild ..
			" AND world_id = " .. getWorldId() .. db.updateLimiter())
	end)
	if status ~= 0 then
		print("[Error - guild motd] Could not update guild " .. guild .. "; transaction status " .. tostring(status) .. ".")
		doPlayerSendCancel(cid, status == 2 and "The guild message update could not be verified. Please contact an administrator." or
			"Could not update the guild message. Please contact an administrator.")
		return true
	end
	local text = getCreatureName(cid) .. (setting and " has set the Message of the Day to: " .. message or " has cleaned the Message of the Day.")
	if not doGuildChannelMessage(cid, text, setting and TALKTYPE_GAMEMASTER_CHANNEL or TALKTYPE_CHANNEL_HIGHLIGHT) then
		print("[Error - guild motd] Could not notify guild " .. guild .. ".")
	end
	return true
end