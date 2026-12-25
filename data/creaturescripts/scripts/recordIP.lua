function onLogin(cid)
	local tmp = { playerName = getPlayerName(cid), ip = getPlayerIp(cid) }
	db.executeQuery(
		"UPDATE `players` SET `ip` = '" .. doConvertIntegerToIp(tmp.ip) .. "' WHERE name = "
			.. db.escapeString(tmp.playerName)
			.. " AND `world_id` = "
			.. getWorldId()
			.. ";"
	)
	return true
end
