local pageSize = 3

local function cancel(cid, message)
	doPlayerSendCancel(cid, message)
	return true
end

function onSay(cid, words, param, channel)
	if not isPlayer(cid) then return false end
	local guild = getPlayerGuildId(cid)
	if guild == 0 then return cancel(cid, "You are not in a guild.") end
	local pageText = param:match("^%s*(.-)%s*$")
	if pageText ~= "" and not pageText:match("^[1-9]%d*$") then return cancel(cid, "Use !members [page].") end
	local page = pageText == "" and 1 or tonumber(pageText)
	local where = " FROM players p JOIN guild_ranks r ON p.rank_id = r.id WHERE r.guild_id = " .. guild ..
		" AND p.world_id = " .. getWorldId() .. " AND p.deleted = 0"
	local count = db.storeQuery("SELECT COUNT(*) AS total" .. where)
	if not count then
		print("[Error - guild members] Cannot count members for guild " .. guild .. ".")
		return cancel(cid, "Could not list guild members. Please contact an administrator.")
	end
	local total = result.getDataLong(count, "total")
	result.free(count)
	if total == 0 then return cancel(cid, "There are no members in your guild.") end
	local rows = db.storeQuery("SELECT p.id, p.name, p.level, p.vocation, p.guildnick, r.id AS rankId, r.name AS rankName" ..
		where .. " ORDER BY r.level DESC, r.display_order, r.name, r.id")
	if not rows then
		print("[Error - guild members] Cannot list members for guild " .. guild .. ".")
		return cancel(cid, "Could not list guild members. Please contact an administrator.")
	end
	local members, rankSequence, nextRank = {}, {}, 0
	repeat
		local member = {
			id = result.getDataInt(rows, "id"), name = result.getDataString(rows, "name"),
			level = result.getDataInt(rows, "level"), vocation = result.getDataInt(rows, "vocation"),
			nick = result.getDataString(rows, "guildnick"), rankId = result.getDataInt(rows, "rankId"),
			rankName = result.getDataString(rows, "rankName")
		}
		if not rankSequence[member.rankId] then
			nextRank = nextRank + 1
			rankSequence[member.rankId] = nextRank
		end
		local online = getPlayerByGUID(member.id)
		if online then
			if getPlayerGuildId(online) ~= guild or getPlayerGuildRankId(online) ~= member.rankId then
				result.free(rows)
				print("[Error - guild members] Online player " .. member.id .. " has an inconsistent guild rank.")
				return cancel(cid, "Could not list guild members. Please contact an administrator.")
			end
			member.level, member.vocation, member.nick = getPlayerLevel(online), getPlayerVocation(online), getPlayerGuildNick(online)
		end
		members[#members + 1] = member
	until not result.next(rows)
	result.free(rows)
	table.sort(members, function(a, b)
		if a.rankId ~= b.rankId then return rankSequence[a.rankId] < rankSequence[b.rankId] end
		if a.level ~= b.level then return a.level > b.level end
		if a.name ~= b.name then return a.name < b.name end
		return a.id < b.id
	end)
	local pages = math.ceil(#members / pageSize)
	if not page or page > pages then return cancel(cid, "There is no such guild member page.") end
	local lines, previousRank = {"GUILD MEMBERS - Page " .. page .. "/" .. pages}, nil
	for index = (page - 1) * pageSize + 1, math.min(page * pageSize, #members) do
		local member = members[index]
		local vocation = getVocationInfo(member.vocation)
		if not vocation or type(vocation.name) ~= "string" then
			print("[Error - guild members] Invalid vocation " .. tostring(member.vocation) .. " for player " .. member.id .. ".")
			return cancel(cid, "Could not list guild members. Please contact an administrator.")
		end
		lines[#lines + 1] = ""
		if member.rankId ~= previousRank then
			lines[#lines + 1] = member.rankName .. ":"
			previousRank = member.rankId
		end
		lines[#lines + 1] = member.level .. " - " .. member.name
		lines[#lines + 1] = "  " .. vocation.name .. " - Nick: " .. (member.nick ~= "" and member.nick or "-")
	end
	lines[#lines + 1] = ""
	lines[#lines + 1] = page < pages and "Next: !members " .. (page + 1) or "Use !members <page>."
	local text = table.concat(lines, "\n")
	if #text > 1018 then
		print("[Error - guild members] The member page exceeds the popup text limit.")
		return cancel(cid, "The guild member page is too long. Please contact an administrator.")
	end
	if not doPlayerPopupFYI(cid, text) then
		print("[Error - guild members] Could not show members to player " .. getPlayerGUID(cid) .. ".")
		return cancel(cid, "Could not show guild members. Please contact an administrator.")
	end
	return true
end