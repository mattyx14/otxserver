function onSay(cid, words, param, channel)
	-- Optional cooldown (remove if not needed)
	if not checkExhausted(cid, SYSTEM_STORAGE.UPTIME_COOLDOWN) then
		return true
	end

	local uptime = getWorldUpTime() -- seconds

	-- Convert uptime
	local hours = math.floor(uptime / 3600)
	local minutes = math.floor((uptime % 3600) / 60)

	-- Display
	doPlayerSendTextMessage(
		cid,
		MESSAGE_STATUS_CONSOLE_BLUE,
		"Uptime: " .. hours .. " hours and " .. minutes .. " minutes."
	)

	return true
end
