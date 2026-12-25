local function cancel(cid, message)
	doPlayerSendCancel(cid, message)
	return true
end

local function updateOfflineInvitation(guild, world, name, invite)
	local reason = "Could not update the invitation. Please contact an administrator."
	local targetName
	local rejected = false
	local status = db.atomic(function()
		local engines = db.storeQuery("SELECT COUNT(*) AS valid FROM information_schema.TABLES WHERE TABLE_SCHEMA = DATABASE() " ..
			"AND TABLE_NAME IN ('guilds','guild_invites','players') AND TABLE_TYPE = 'BASE TABLE' AND ENGINE = 'InnoDB'")
		if not engines then return false end
		local valid = result.getDataLong(engines, "valid")
		result.free(engines)
		if valid ~= 3 then return false end
		local guildRow = db.storeQuery("SELECT id FROM guilds WHERE id = " .. guild .. " AND world_id = " .. world .. " FOR UPDATE")
		if not guildRow then return false end
		result.free(guildRow)
		local player = db.storeQuery("SELECT id, name, rank_id FROM players WHERE LOWER(name) = LOWER(" .. db.escapeString(name) ..
			") AND world_id = " .. world .. " AND deleted = 0 LIMIT 1 FOR UPDATE")
		if not player then reason = "A player with that name could not be found or checked."; return false end
		local guid = result.getDataInt(player, "id")
		targetName = result.getDataString(player, "name")
		local rank = result.getDataInt(player, "rank_id")
		result.free(player)
		if invite and rank ~= 0 then rejected = true; reason = "A player with that name is already in a guild."; return false end
		local invitation = db.storeQuery("SELECT COUNT(*) AS total FROM guild_invites WHERE player_id = " .. guid .. " AND guild_id = " .. guild)
		if not invitation then return false end
		local exists = result.getDataInt(invitation, "total") ~= 0
		result.free(invitation)
		if exists == invite then
			rejected = true
			reason = invite and "A player with that name has already been invited to your guild." or "A player with that name is not invited to your guild."
			return false
		end
		if invite then
			return db.query("INSERT INTO guild_invites (player_id, guild_id) VALUES (" .. guid .. ", " .. guild .. ")")
		end
		return db.query("DELETE FROM guild_invites WHERE player_id = " .. guid .. " AND guild_id = " .. guild)
	end)
	if status == 2 then
		print("[Error - guild invitations] Transaction outcome uncertain for guild " .. guild .. ".")
		return false, "The invitation update could not be verified. Do not retry; contact an administrator."
	elseif status ~= 0 then
		if not rejected or status ~= 1 then
			print("[Error - guild invitations] Transaction failed for guild " .. guild .. "; status " .. tostring(status) .. ".")
		end
		return false, reason
	end
	return true, targetName
end

function onSay(cid, words, param, channel)
	if not isPlayer(cid) or not getBooleanFromString(getConfigValue("ingameGuildManagement")) then return false end
	local guild = getPlayerGuildId(cid)
	if guild == 0 then return cancel(cid, "You are not in a guild.") end
	local invite = words:lower():sub(2) == "invite"
	if getPlayerGuildLevel(cid) <= GUILDLEVEL_MEMBER then
		return cancel(cid, invite and "You don't have rights to invite players to your guild." or "You don't have rights to revoke an invite of someone in your guild.")
	end
	local name = param:match("^%s*(.-)%s*$")
	if name == "" then return cancel(cid, "Invalid guildcommand parameters.") end
	local world = getWorldId()
	local row = db.storeQuery("SELECT id FROM guilds WHERE id = " .. guild .. " AND world_id = " .. world .. " LIMIT 1")
	if not row then
		print("[Error - guild invitations] Could not verify guild " .. guild .. ".")
		return cancel(cid, "Could not verify your guild. Please contact an administrator.")
	end
	result.free(row)
	local player = getPlayerByNameWildcard(name)
	local targetName
	if player then
		if getPlayerGuildId(player) ~= 0 then return cancel(cid, "A player with that name is already in a guild.") end
		local invited = isPlayerGuildInvited(player, guild)
		if invited == nil then return cancel(cid, "Could not check the invitation. Please contact an administrator.") end
		if invited == invite then
			return cancel(cid, invite and "A player with that name has already been invited to your guild." or "A player with that name is not invited to your guild.")
		end
		local updated = invite and doPlayerAddGuildInvitation(player, guild) or (not invite and doPlayerRemoveGuildInvitation(player, guild))
		if not updated then
			print("[Error - guild invitations] Could not update an online invitation for guild " .. guild .. ".")
			return cancel(cid, "Could not update the invitation. Please contact an administrator.")
		end
		targetName = getCreatureName(player)
		local actor = getCreatureName(cid)
		local message = invite and (actor .. " has invited you to join the guild, " .. getPlayerGuildName(cid) ..
			". You may join this guild by writing: !joinguild " .. getPlayerGuildName(cid)) or
			(actor .. " has revoked your guild invitation.")
		doPlayerSendTextMessage(player, MESSAGE_EVENT_GUILD, message)
	else
		local updated, value = updateOfflineInvitation(guild, world, name, invite)
		if not updated then return cancel(cid, value) end
		targetName = value
	end
	local actor = getCreatureName(cid)
	local message = invite and (actor .. " has invited " .. targetName .. " to the guild.") or
		(actor .. " has revoked the guildinvite of " .. targetName .. ".")
	if not doGuildChannelMessage(cid, message) then print("[Error - guild invitations] Could not notify guild " .. guild .. ".") end
	return true
end