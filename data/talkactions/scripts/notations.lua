function onSay(cid, words, param, channel)
	-- Basic validation
	if param == "" then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
			"Command param required. Use a player name or account number.")
		return true
	end

	-- Try to resolve account ID by player name
	local accountId = getAccountIdByName(param)

	-- If not found, try direct account number
	if accountId == 0 then
		accountId = getAccountIdByAccount(param)
		if accountId == 0 then
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
				"Player or account '" .. param .. "' does not exist.")
			return true
		end
	end

	-- Fetch notations
	local list = getBanList(BAN_NOTATION, accountId)

	if type(list) ~= "table" or #list == 0 then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
			"This account has no notations.")
		return true
	end

	-- Build output
	local text = "Notations for account " .. accountId .. ":\n"

	for _, ban in ipairs(list) do
		local adminName = (ban.adminId ~= 0)
			and getPlayerNameByGUID(ban.adminId)
			or "unknown"

		text = text ..
			"\nAdded at " .. os.date("%c", ban.added) ..
			" by " .. adminName ..
			" with comment: " .. ban.comment .. "."
	end

	-- Show popup
	doPlayerPopupFYI(cid, text)
	return true
end
