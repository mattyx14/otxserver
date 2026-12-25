local worlds = {
	[WORLDTYPE_OPTIONAL] = "Optional PvP",
	[WORLDTYPE_OPEN] = "Open PvP",
	[WORLDTYPE_HARDCORE] = "Hardcore PvP",
}

function onSay(cid, words, param, channel)
	if not checkExhausted(cid, SYSTEM_STORAGE.PVP_COOLDOWN) then
		return true
	end

	local world = worlds[getWorldType()]
	if not world then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "World type could not be determined.")
		return true
	end

	doPlayerSendTextMessage(
		cid,
		MESSAGE_STATUS_CONSOLE_BLUE,
		"World type is currently set to " .. world .. "."
	)
	return true
end
