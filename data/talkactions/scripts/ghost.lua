function onSay(cid, words, param, channel)
	if getPlayerFlagValue(cid, PLAYERFLAG_CANNOTBESEEN) then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
			"Command disabled for players with special, invisibility flag.")
		return true
	end

	local enabled = not getCreatureCondition(cid, CONDITION_GAMEMASTER, GAMEMASTER_INVISIBLE, CONDITIONID_DEFAULT)
	if not doPlayerSetGhostMode(cid, enabled) then
		print("[Error - ghost] Could not change ghost mode for player " .. cid .. ".")
		doPlayerSendCancel(cid, "Could not change ghost mode. Please check the server log.")
		return true
	end
	doPlayerSendTextMessage(cid, MESSAGE_INFO_DESCR, enabled and "You are now invisible." or "You are visible again.")
	return true
end