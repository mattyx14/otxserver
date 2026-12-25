--[[
	/ban
		Applies account bans, player bans, namelocks,
		deletions, and optional IP bans.

	/ban <player>
		Bans the player AND their account.
		Applies:
			- Account ban
			- Player banishment
			- Namelock (optional)
			- Account deletion (-1) if requested
			- IP ban (optional)
		Example:
			/ban Matt

	/ban <account>
		Bans the account directly.
		Example:
			/ban MyAccountName

	/ban <player>, delete
		Deletes the account (expires = -1).

	/ban <player>, namelock
		Applies a namelock.

	/ban <player>, ip
		Bans the player's IP.

	/ban <player>, full
		Applies ALL ban types:
			- Account ban
			- Player ban
			- Namelock
			- IP ban
			- Account deletion (-1)

	Behavior:
		- Resolves account by character name first.
		- If not found, resolves by account name.
		- Ghost protection: cannot ban players with higher access.
		- Works even if the player is offline.
		- Accepts both character names and account names.
		- If multiple ban types are requested, applies all.
--]]

function onSay(cid, words, param, channel)
	if param == "" then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Command param required.")
		return true
	end

	local raw = param:trim()
	local args = string.explode(raw, ",")
	for i = 1, #args do args[i] = args[i]:trim() end

	local name = args[1]
	local mode = args[2] and args[2]:lower() or ""

	-- Resolve account ID (by character name or account name)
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

	-- Ghost protection (only applies to players)
	local pid = getPlayerByNameWildcard(name)
	if pid then
		if isPlayerGhost(pid) and getPlayerGhostAccess(pid) > getPlayerGhostAccess(cid) then
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
				"Cannot ban higher-access staff.")
			return true
		end
	end

	-- Apply ACCOUNT BAN or ACCOUNT DELETION
	local expires = 0 -- normal ban

	if mode == "delete" or mode == "full" then
		expires = -1 -- deletion
	end

	if doAddAccountBanishment(accountId, expires) then
		local msg = (expires == -1) and "deleted" or "banned"
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
			"Account " .. accountId .. " has been " .. msg .. ".")
	end

	-- If account name was used, stop here (no player GUID/IP)
	if isAccountName then
		return true
	end

	-- Resolve player GUID
	local guid = getPlayerGUIDByName(name, true)
	if not guid then
		return true
	end

	-- Apply PLAYER BANISHMENT
	if mode == "" or mode == "full" then
		if doAddPlayerBanishment(guid, expires) then
			local msg = (expires == -1) and "deleted" or "banned"
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
				name .. " has been " .. msg .. ".")
		end
	end

	-- Apply NAMELOCK
	if mode == "namelock" or mode == "full" then
		if doAddPlayerBanishment(guid, 0, PLAYERBAN_LOCK) then
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
				"Namelock applied to " .. name .. ".")
		end
	end

	-- Apply IP BAN
	if mode == "ip" or mode == "full" then
		local ip = getIpByName(name)
		if ip and ip ~= "" then
			local ipNumber = doConvertIpToInteger(ip)
			if doAddIpBanishment(ipNumber) then
				doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
					"IP ban applied to " .. ip .. ".")
			end
		else
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
				"IP not found for player " .. name .. ".")
		end
	end

	return true
end
