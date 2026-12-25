function onSay(cid, words, param, channel)
	if param == "" then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Raid name required.")
		return true
	end

	-- Trim spaces
	local raidName = param:trim()

	-- Check if raid exists before trying to execute
	if not getRaidByName or not getRaidByName(raidName) then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Raid '" .. raidName .. "' does not exist.")
		return true
	end

	-- Try to execute raid
	if not executeRaid(raidName) then
		doPlayerSendTextMessage(
			cid,
			MESSAGE_STATUS_CONSOLE_BLUE,
			"Could not execute raid. (Raid does not exist or another raid is already running)"
		)
		return true
	end

	doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Raid '" .. raidName .. "' started successfully.")
	return true
end
