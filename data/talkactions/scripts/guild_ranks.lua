local function cancel(cid, message)
	doPlayerSendCancel(cid, message)
	return true
end

local function stopForUncertainRank(player)
	if player and isPlayerSaving(player) and not doPlayerSwitchSaving(player) then
		print("[Error - guild ranks] Could not disable player saving.")
	end
	doBroadcastMessage("A guild rank operation could not be verified. The server is shutting down for safety.", MESSAGE_STATUS_WARNING)
	if not doScheduleGameState(GAMESTATE_SHUTDOWN_NOW) then
		print("[Error - guild ranks] Could not schedule the emergency shutdown.")
	end
end

local function lockGuild(guild)
	local engines = db.storeQuery("SELECT COUNT(*) AS valid FROM information_schema.TABLES WHERE TABLE_SCHEMA = DATABASE() " ..
		"AND TABLE_NAME IN ('guilds','guild_ranks','players') AND TABLE_TYPE = 'BASE TABLE' AND ENGINE = 'InnoDB'")
	if not engines then return false end
	local valid = result.getDataLong(engines, "valid")
	result.free(engines)
	if valid ~= 3 then return false end
	local row = db.storeQuery("SELECT id FROM guilds WHERE id = " .. guild .. " AND world_id = " .. getWorldId() .. " FOR UPDATE")
	if not row then return false end
	result.free(row)
	return true
end

local function findRank(guild, name)
	local row = db.storeQuery("SELECT COUNT(*) AS total, COALESCE(MAX(id), 0) AS id, COALESCE(MAX(level), 0) AS level, COALESCE(MAX(name), '') AS name " ..
		"FROM guild_ranks WHERE guild_id = " .. guild .. " AND name = " .. db.escapeString(name))
	if not row then return nil end
	local total, id, level = result.getDataInt(row, "total"), result.getDataInt(row, "id"), result.getDataInt(row, "level")
	local rankName = result.getDataString(row, "name")
	result.free(row)
	if total == 0 then return false end
	if total ~= 1 or id <= 0 then return nil end
	return {id = id, level = level, name = rankName}
end

local function occupied(rank)
	local row = db.storeQuery("SELECT COUNT(*) AS total FROM players WHERE rank_id = " .. rank .. " FOR UPDATE")
	if not row then return nil end
	local count = result.getDataLong(row, "total")
	result.free(row)
	local players = getPlayersOnline()
	if type(players) ~= "table" then return nil end
	for _, player in ipairs(players) do
		local current = getPlayerGuildRankId(player)
		if type(current) ~= "number" then return nil end
		if current == rank then return true end
	end
	return count > 0
end

local function defaultMember(guild, lock)
	local row = db.storeQuery("SELECT id FROM guild_ranks WHERE guild_id = " .. guild ..
		" AND level = " .. GUILDLEVEL_MEMBER .. " ORDER BY is_default DESC, id ASC LIMIT 1" .. (lock and " FOR UPDATE" or ""))
	if not row then return nil end
	local id = result.getDataInt(row, "id")
	result.free(row)
	return id > 0 and id or nil
end

local function finish(cid, guild, status, rejected, reason, target)
	if status == 2 then
		stopForUncertainRank(target)
		return cancel(cid, "The guild rank operation could not be verified. Do not retry; contact an administrator.")
	end
	if status ~= 0 then
		if not rejected or status ~= 1 then
			print("[Error - guild ranks] Operation failed for guild " .. guild .. "; status " .. tostring(status) .. ".")
		end
		return cancel(cid, reason)
	end
	return false
end

local function announce(cid, guild, message)
	if not doGuildChannelMessage(cid, message) then print("[Error - guild ranks] Could not notify guild " .. guild .. ".") end
	return true
end

local function listRanks(cid, guild, param)
	local pageText = param:match("^%s*(.-)%s*$")
	if pageText ~= "" and not pageText:match("^[1-9]%d*$") then return cancel(cid, "Use !ranks [page].") end
	local page = pageText == "" and 1 or tonumber(pageText)
	local count = db.storeQuery("SELECT COUNT(*) AS total, COALESCE(SUM(level > " .. GUILDLEVEL_MEMBER .. "), 0) AS higher FROM guild_ranks WHERE guild_id = " .. guild)
	if not count then
		print("[Error - guild ranks] Cannot count ranks for guild " .. guild .. ".")
		return cancel(cid, "Could not list guild ranks. Please contact an administrator.")
	end
	local total = result.getDataLong(count, "total")
	local higher = result.getDataLong(count, "higher")
	result.free(count)
	if total == 0 then
		print("[Error - guild ranks] Guild " .. guild .. " has no ranks.")
		return cancel(cid, "Could not list guild ranks. Please contact an administrator.")
	end
	local pages = math.ceil(total / 6)
	if not page or page > pages then return cancel(cid, "There is no such guild rank page.") end
	local default = defaultMember(guild, false)
	if not default then
		print("[Error - guild ranks] Guild " .. guild .. " has no default member rank.")
		return cancel(cid, "Could not list guild ranks. Please contact an administrator.")
	end
	local row = db.storeQuery("SELECT r.id, r.name, r.level, COUNT(p.id) AS members FROM guild_ranks r " ..
		"LEFT JOIN players p ON p.rank_id = r.id WHERE r.guild_id = " .. guild ..
		" GROUP BY r.id, r.name, r.level, r.display_order ORDER BY r.level DESC, r.display_order, r.name, r.id LIMIT 6 OFFSET " .. ((page - 1) * 6))
	if not row then
		print("[Error - guild ranks] Cannot list ranks for guild " .. guild .. ".")
		return cancel(cid, "Could not list guild ranks. Please contact an administrator.")
	end
	local labels = {[GUILDLEVEL_MEMBER] = "Member", [GUILDLEVEL_VICE] = "Vice-Leader", [GUILDLEVEL_LEADER] = "Leader"}
	local lines = {"GUILD RANKS - Page " .. page .. "/" .. pages, ""}
	local position = (page - 1) * 6
	repeat
		position = position + 1
		local level = result.getDataInt(row, "level")
		local label = labels[level] or "Unknown"
		if level == GUILDLEVEL_MEMBER then label = label .. " #" .. (position - higher) end
		if result.getDataInt(row, "id") == default then label = label .. ", default" end
		if #lines > 2 then lines[#lines + 1] = "" end
		lines[#lines + 1] = result.getDataString(row, "name")
		lines[#lines + 1] = "  " .. label .. " | Members: " .. result.getDataLong(row, "members")
	until not result.next(row)
	result.free(row)
	lines[#lines + 1] = ""
	lines[#lines + 1] = page < pages and "Next: !ranks " .. (page + 1) or "Use !ranks <page>."
	local text = table.concat(lines, "\n")
	if #text > 1018 then
		print("[Error - guild ranks] The rank page exceeds the popup text limit.")
		return cancel(cid, "The guild rank page is too long. Please contact an administrator.")
	end
	if not doPlayerPopupFYI(cid, text) then
		print("[Error - guild ranks] Could not show ranks to player " .. getPlayerGUID(cid) .. ".")
		return cancel(cid, "Could not show guild ranks. Please contact an administrator.")
	end
	return true
end

function onSay(cid, words, param, channel)
	if not isPlayer(cid) or not getBooleanFromString(getConfigValue("ingameGuildManagement")) then return false end
	local guild = getPlayerGuildId(cid)
	if guild == 0 then return cancel(cid, "You are not in a guild.") end
	local command = words:lower()
	if command == "!ranks" then return listRanks(cid, guild, param) end
	if getPlayerGuildLevel(cid) ~= GUILDLEVEL_LEADER then return cancel(cid, "You are not the leader of your guild.") end
	local first, second = param:match("^%s*([^,]+),%s*([^,]+)%s*$")
	if first then first, second = first:match("^%s*(.-)%s*$"), second:match("^%s*(.-)%s*$") end
	local single = not param:find(",", 1, true) and param:match("^%s*(.-)%s*$") or nil
	local rejected, reason = false, "Could not manage guild ranks. Please contact an administrator."
	local target, targetName, rankName, destination
	if command == "!rankorder" then
		if not first or first == "" or not second:match("^[1-9]%d*$") then
			return cancel(cid, "Use !rankorder <member rank>, <position>.")
		end
		local position = tonumber(second)
		local status = db.atomic(function()
			if not lockGuild(guild) then return false end
			local rank = findRank(guild, first)
			if rank == nil then return false end
			if not rank then
				rejected = true; reason = "Choose an existing member rank."; return false
			end
			if rank.level == GUILDLEVEL_LEADER then
				rejected = true; reason = "The leader rank cannot be moved; it always remains first."; return false
			end
			if rank.level ~= GUILDLEVEL_MEMBER then
				rejected = true; reason = "Only member ranks can be reordered; the vice-leader remains above them."; return false
			end
			local row = db.storeQuery("SELECT id FROM guild_ranks WHERE guild_id = " .. guild .. " AND level = " ..
				GUILDLEVEL_MEMBER .. " ORDER BY display_order, name, id FOR UPDATE")
			if not row then return false end
			local ranks, old = {}, nil
			repeat
				local id = result.getDataInt(row, "id")
				ranks[#ranks + 1] = id
				if id == rank.id then old = #ranks end
			until not result.next(row)
			result.free(row)
			if not old then return false end
			if not position or position > #ranks then
				rejected = true; reason = "Choose a member rank position from 1 to " .. #ranks .. "."; return false
			end
			if old == position then
				rejected = true; reason = "That rank is already in that position."; return false
			end
			table.remove(ranks, old)
			table.insert(ranks, position, rank.id)
			for index, id in ipairs(ranks) do
				if not db.query("UPDATE guild_ranks SET display_order = " .. index .. " WHERE guild_id = " .. guild .. " AND id = " .. id .. db.updateLimiter()) then return false end
			end
			rankName = rank.name
			return true
		end)
		if finish(cid, guild, status, rejected, reason) then return true end
		return announce(cid, guild, getCreatureName(cid) .. ' moved the guild rank "' .. rankName .. '" to member position ' .. position .. '.')
	elseif command == "!setrankname" then
		if not single or #single < 3 or #single > 20 or not std.checkName(single, false) then
			return cancel(cid, "Invalid rank name. Use !setrankname <name> (3 to 20 characters).")
		end
		local status = db.atomic(function()
			if not lockGuild(guild) then return false end
			local rank = findRank(guild, single)
			if rank == nil then return false end
			if rank then rejected = true; reason = "There is already a rank in your guild with that name."; return false end
			local last = db.storeQuery("SELECT COALESCE(MAX(display_order), 0) AS max_order FROM guild_ranks WHERE guild_id = " .. guild .. " AND level = " .. GUILDLEVEL_MEMBER)
			if not last then return false end
			local order = result.getDataLong(last, "max_order") + 1
			result.free(last)
			return db.query("INSERT INTO guild_ranks (guild_id, name, level, is_default, display_order) VALUES (" .. guild .. ", " ..
				db.escapeString(single) .. ", " .. GUILDLEVEL_MEMBER .. ", 0, " .. order .. ")")
		end)
		if finish(cid, guild, status, rejected, reason) then return true end
		return announce(cid, guild, getCreatureName(cid) .. ' has created the guild rank "' .. single .. '".')
	elseif command == "!setrank" then
		if not first or first == "" or second == "" then return cancel(cid, "Use !setrank <player>, <rank>.") end
		target = getPlayerByNameWildcard(first)
		local guid = target and getPlayerGUID(target) or nil
		local status = db.atomic(function()
			if not lockGuild(guild) then return false end
			local rank = findRank(guild, second)
			if rank == nil then return false end
			if not rank then rejected = true; reason = "There is no such rank in your guild."; return false end
			if rank.level ~= GUILDLEVEL_MEMBER then rejected = true; reason = "Use !promote to assign the vice-leader rank; leadership requires !passleadership."; return false end
			destination = rank.id
			local selector = guid and ("p.id = " .. guid) or ("LOWER(p.name) = LOWER(" .. db.escapeString(first) .. ")")
			local row = db.storeQuery("SELECT p.id, p.name, COALESCE(r.guild_id, 0) AS guild, COALESCE(r.level, 0) AS guildlevel, p.rank_id " ..
				"FROM players p LEFT JOIN guild_ranks r ON r.id = p.rank_id WHERE " .. selector ..
				" AND p.world_id = " .. getWorldId() .. " AND p.deleted = 0 LIMIT 1 FOR UPDATE")
			if not row then reason = "A player with that name could not be found or checked."; return false end
			guid, targetName = result.getDataInt(row, "id"), result.getDataString(row, "name")
			local targetGuild, level, current = result.getDataInt(row, "guild"), result.getDataInt(row, "guildlevel"), result.getDataInt(row, "rank_id")
			result.free(row)
			if target then
				local liveGuild, liveLevel, liveRank = getPlayerGuildId(target), getPlayerGuildLevel(target), getPlayerGuildRankId(target)
				if type(liveGuild) ~= "number" or type(liveLevel) ~= "number" or type(liveRank) ~= "number" or
					liveGuild ~= targetGuild or liveLevel ~= level or liveRank ~= current then
					print("[Error - guild ranks] Online player " .. guid .. " does not match the stored guild rank.")
					return false
				end
			end
			if targetGuild ~= guild then rejected = true; reason = "That player is not in your guild."; return false end
			if level ~= GUILDLEVEL_MEMBER and level ~= GUILDLEVEL_VICE then rejected = true; reason = "The guild leader cannot be moved to another rank."; return false end
			if current == rank.id then rejected = true; reason = "That player already has this rank."; return false end
			rankName = rank.name
			return db.query("UPDATE players SET rank_id = " .. rank.id .. " WHERE id = " .. guid .. db.updateLimiter())
		end)
		if finish(cid, guild, status, rejected, reason, target) then return true end
		if target then
			local updated, failure = pcall(function()
				if not doPlayerSetGuildLevel(target, GUILDLEVEL_MEMBER, destination) then error("cannot update the online player") end
			end)
			if not updated then
				print("[Error - guild ranks] Rank assignment committed but live state could not be updated: " .. tostring(failure))
				stopForUncertainRank(target)
				return cancel(cid, "The guild rank assignment could not be verified. Do not retry; contact an administrator.")
			end
		end
		return announce(cid, guild, getCreatureName(cid) .. ' has assigned ' .. targetName .. ' to the guild rank "' .. rankName .. '".')
	elseif command == "!deleterank" then
		local name, replacement = single, nil
		local replacementMessage
		if first and first ~= "" and second ~= "" then name, replacement = first, second end
		if not name or name == "" then return cancel(cid, "Use !deleterank <rank>[, <empty replacement>].") end
		local status = db.atomic(function()
			if not lockGuild(guild) then return false end
			local rank = findRank(guild, name)
			if rank == nil then return false end
			if not rank then rejected = true; reason = "There is no such rank in your guild."; return false end
			local used = occupied(rank.id)
			if used == nil then return false end
			if used then rejected = true; reason = "Move all players out of that rank before deleting it."; return false end
			if rank.level == GUILDLEVEL_LEADER then rejected = true; reason = "The leader rank cannot be deleted."; return false end
			local default = defaultMember(guild, true)
			if not default then return false end
			if rank.level == GUILDLEVEL_VICE or (rank.level == GUILDLEVEL_MEMBER and rank.id == default) then
				if not replacement then rejected = true; reason = "Provide an empty member rank as replacement."; return false end
				local nextRank = findRank(guild, replacement)
				if nextRank == nil then return false end
				if not nextRank or nextRank.id == rank.id or nextRank.level ~= GUILDLEVEL_MEMBER then
					rejected = true; reason = "The replacement must be a different member rank."; return false
				end
				local replacementUsed = occupied(nextRank.id)
				if replacementUsed == nil then return false end
				if replacementUsed then rejected = true; reason = "The replacement rank must be empty."; return false end
				if rank.level == GUILDLEVEL_VICE then
					if nextRank.id == default then rejected = true; reason = "The default member rank cannot become the vice-leader rank."; return false end
					if not db.query("UPDATE guild_ranks SET level = " .. GUILDLEVEL_VICE .. ", is_default = 0 WHERE id = " .. nextRank.id .. " AND guild_id = " .. guild .. db.updateLimiter()) then return false end
					replacementMessage = ' "' .. nextRank.name .. '" is now the vice-leader rank.'
				else
					if not db.query("UPDATE guild_ranks SET is_default = 0 WHERE guild_id = " .. guild .. " AND level = " .. GUILDLEVEL_MEMBER) then return false end
					if not db.query("UPDATE guild_ranks SET is_default = 1 WHERE id = " .. nextRank.id .. " AND guild_id = " .. guild .. db.updateLimiter()) then return false end
					replacementMessage = ' "' .. nextRank.name .. '" is now the default member rank.'
				end
			elseif replacement then
				rejected = true; reason = "A replacement is only needed for a default or vice-leader rank."; return false
			end
			return db.query("DELETE FROM guild_ranks WHERE id = " .. rank.id .. " AND guild_id = " .. guild .. db.updateLimiter())
		end)
		if finish(cid, guild, status, rejected, reason) then return true end
		return announce(cid, guild, getCreatureName(cid) .. ' has deleted the guild rank "' .. name .. '".' .. (replacementMessage or ""))
	end
	return false
end