function onSay(cid, words, param, channel)
	if not isPlayer(cid) or not getBooleanFromString(getConfigValue("ingameGuildManagement")) then
		return false
	end
	local guild = getPlayerGuildId(cid)
	if guild == 0 then
		doPlayerSendCancel(cid, "You are not in a guild.")
		return true
	end
	local row = db.storeQuery("SELECT id FROM guilds WHERE id = " .. guild .. " AND world_id = " .. getWorldId() .. " LIMIT 1")
	if not row then
		print("[Error - guild leave] Could not verify guild " .. guild .. ".")
		doPlayerSendCancel(cid, "Could not verify your guild. Please contact an administrator.")
		return true
	end
	result.free(row)
	if getPlayerGuildLevel(cid) >= GUILDLEVEL_LEADER then
		doPlayerSendCancel(cid, "You cannot leave your guild because you are the leader of it, you have to pass the leadership to another member of your guild or disband the guild.")
		return true
	end
	local war = isPlayerInGuildWar(cid)
	if war == nil then
		doPlayerSendCancel(cid, "Could not check the guild's war status. Please contact an administrator.")
		return true
	end
	if war then
		doPlayerSendCancel(cid, "Your guild is currently at war, you cannot leave it right now.")
		return true
	end
	if not doGuildChannelMessage(cid, getCreatureName(cid) .. " has left the guild.") then
		print("[Error - guild leave] Could not notify the guild channel.")
	end
	if not doPlayerSetGuildId(cid, 0) then
		print("[Error - guild leave] Could not clear the player's guild.")
		doPlayerSendCancel(cid, "Could not leave the guild. Please contact an administrator.")
	end
	return true
end