function onSay(cid, words, param, channel)
	if param == "" then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Invalid param specified.")
		return true
	end

	local t = string.explode(param, ",")
	if not t[2] then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Invalid param specified.")
		return true
	end

	-- Trim params
	local name = t[1]:trim()
	local storageKey = t[2]:trim()
	local storageValue = t[3] and t[3]:trim() or nil

	-- Player lookup
	local tid = getPlayerByNameWildcard(name)
	if not tid or (isPlayerGhost(tid) and getPlayerGhostAccess(tid) > getPlayerGhostAccess(cid)) then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Player " .. name .. " not found.")
		return true
	end

	-- Storage key must be numeric
	local key = tonumber(storageKey)
	if not key then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Storage key must be numeric.")
		return true
	end

	-- READ MODE (no t[3])
	if not storageValue then
		local value = getPlayerStorageValue(tid, key)
		doPlayerSendTextMessage(
			cid,
			MESSAGE_STATUS_CONSOLE_BLUE,
			"[" .. name .. " - " .. key .. "] = " .. value
		)
		return true
	end

	-- WRITE MODE
	local val = tonumber(storageValue)
	if not val then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Storage value must be numeric.")
		return true
	end

	setPlayerStorageValue(tid, key, val)
	doPlayerSendTextMessage(
		cid,
		MESSAGE_STATUS_CONSOLE_BLUE,
		"Storage [" .. key .. "] for " .. name .. " set to " .. val .. "."
	)

	return true
end
