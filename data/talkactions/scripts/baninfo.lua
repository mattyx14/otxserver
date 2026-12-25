local function numberPrefix(value)
	local prefix = value:match("^%s*([+-]?%d+)")
	local number = prefix and tonumber(prefix)
	if number and number > 0 and number <= 4294967295 then
		return number
	end
	return 0
end

local function accountId(value)
	local id = numberPrefix(value)
	if id == 0 then id = getAccountIdByAccount(value) end
	if id == 0 then id = getAccountIdByName(value) end
	return id
end

function onSay(cid, words, param, channel)
	local params = string.explode(param, ",")
	if #params == 0 then params = {""} end
	local character = #params > 1 and params[1]:lower():sub(1, 1) == "p"
	local target = #params > 1 and params[2] or params[1]
	local what = character and "Character" or "Account"
	local id
	if character then
		id = numberPrefix(target)
		if id == 0 then id = getPlayerGUIDByName(target, true) or 0 end
		if id == 0 then id = getAccountIdByName(target) end
	else
		id = accountId(target)
	end
	if id == 0 then
		doPlayerSendCancel(cid, "Invalid " .. what:lower() .. " name or id.")
		return true
	end

	local ban
	if character then
		ban = getBanData(id, BAN_PLAYER, PLAYERBAN_BANISHMENT)
	else
		ban = getBanData(id, BAN_ACCOUNT)
	end
	if not ban then
		doPlayerSendCancel(cid, "That player or account is not banished or deleted.")
		return true
	end
	local deletion = ban.expires < 0
	local admin = "Automatic " .. (deletion and "deletion" or "banishment")
	if ban.adminId ~= 0 then
		admin = getPlayerNameByGUID(ban.adminId, true)
		if not admin then
			print("[Error - baninfo] Cannot resolve administrator " .. ban.adminId .. ".")
			doPlayerSendCancel(cid, "Could not identify the administrator. Please check the server log.")
			return true
		end
	end
	local added = ban.added == 0 and os.time() or ban.added
	local text = what .. " has been " .. (deletion and "deleted" or "banished") .. " at:\n" ..
		os.date("%d %b %Y", added) .. " by: " .. admin .. ".\nThe comment given was:\n" .. ban.comment .. ".\n"
	if deletion then
		text = text .. what .. " won't be undeleted.."
	else
		local expires = ban.expires == 0 and os.time() or ban.expires
		text = text .. "Banishment will be lifted at:\n" .. os.date("%d %b %Y, %H:%M:%S", expires) .. "."
	end
	if not doPlayerPopupFYI(cid, text) then
		print("[Error - baninfo] Cannot show banishment information to player " .. cid .. ".")
		doPlayerSendCancel(cid, "Could not show banishment information. Please check the server log.")
	end
	return true
end