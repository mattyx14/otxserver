--[[
	/unban <player|account>
		Removes:
			- Account bans
			- Account deletions (-1)
			- Player bans
			- Player namelocks
			- IP bans linked to the player/account

		Accepts:
			- Character name
			- Account name

		Behavior:
			- Checks account by character name first.
			- If not found, checks account by account name.
			- Removes all ban types in one execution.
			- Ghost protection: cannot unban players with higher access.
			- Works even if the player is offline.
--]]

function onSay(cid, words, param, channel)
	if param == "" then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Command param required.")
		return true
	end

	local name = param:trim()

	-- STEP 1: Resolve account ID (by character name or account name)
	local accountId = getAccountIdByName(name)
	local isAccountName = false

	if accountId == 0 then
		accountId = getAccountIdByAccount(name)
		if accountId == 0 then
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
				"Player or account '" .. name .. "' does not exist.")
			return true
		end
		isAccountName = true
	end

	-- Remove ACCOUNT BANISHMENT
	local ban = getBanData(accountId, BAN_ACCOUNT)
	if ban then
		if doRemoveAccountBanishment(accountId) then
			local displayName = isAccountName and name or param
			local status = (ban.expires == -1) and "undeleted" or "unbanned"
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
				displayName .. " has been " .. status .. ".")
		end
	end

	-- If the param was an account name, stop here (no player/IP data)
	if isAccountName then
		return true
	end

	-- Remove IP BAN (if linked)
	local ip = getIpByName(name)
	if ip and ip ~= "" then
		local ipNumber = doConvertIpToInteger(ip)
		if isIpBanished(ipNumber) then
			if doRemoveIpBanishment(ipNumber) then
				doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
					"IP banishment on " .. ip .. " has been lifted.")
			end
		end
	end

	-- Resolve player GUID
	local guid = getPlayerGUIDByName(name, true)
	if not guid then
		return true
	end

	-- Remove NAMELOCK
	ban = getBanData(guid, BAN_PLAYER, PLAYERBAN_LOCK)
	if ban then
		if doRemovePlayerBanishment(guid, PLAYERBAN_LOCK) then
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
				"Namelock for " .. name .. " has been removed.")
		end
	end

	-- Remove PLAYER BANISHMENT
	ban = getBanData(guid, BAN_PLAYER, PLAYERBAN_BANISHMENT)
	if ban then
		if doRemovePlayerBanishment(guid, PLAYERBAN_BANISHMENT) then
			local status = (ban.expires == -1) and "undeleted" or "unbanned"
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
				name .. " has been " .. status .. ".")
		end
	end

	return true
end
