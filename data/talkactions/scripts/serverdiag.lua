function onSay(cid, words, param, channel)
	local diagnostics = getServerDiagnostics()
	if not diagnostics then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
			"Command not available, please rebuild your software with -D__ENABLE_SERVER_DIAGNOSTIC__")
		return true
	end

	doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Server diagnostic:\n")
	doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
		"World:\n--------------------\n" ..
		"Player: " .. diagnostics.playersOnline .. " (" .. diagnostics.playerCount .. ")\n" ..
		"Npc: " .. diagnostics.npcsOnline .. " (" .. diagnostics.npcCount .. ")\n" ..
		"Monster: " .. diagnostics.monstersOnline .. " (" .. diagnostics.monsterCount .. ")\n\n")
	doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
		"Protocols:\n--------------------\n" ..
		"ProtocolGame: " .. diagnostics.protocolGameCount .. "\n" ..
		"ProtocolLogin: " .. diagnostics.protocolLoginCount .. "\n")
	doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
		"Connections:\n--------------------\nTracked: " .. diagnostics.connectionCount .. " (includes pending connections)\n")
	return true
end