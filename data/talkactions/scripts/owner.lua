local NO_OWNER_PHRASE = { "none", "nobody", "0" }

function onSay(cid, words, param, channel)
	if param == "" then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
			"Command param required. Usage: /houseowner <name or none>, <clean>")
		return true
	end

	local t = string.explode(param, ",")
	local name = t[1] and t[1]:trim() or ""

	if name == "" then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
			"Invalid name specified.")
		return true
	end

	-- Clean flag (optional)
	local clean = true
	if t[2] then
		clean = getBooleanFromString(t[2])
	end

	-- Determine owner GUID
	local guid = 0
	local lowerName = name:lower()

	-- If name is not "none", "nobody", "0", try to resolve player GUID
	if not table.isStrIn(lowerName, NO_OWNER_PHRASE) then
		guid = getPlayerGUIDByName(name)

		if guid == 0 then
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
				"Player '" .. name .. "' not found.")
			return true
		end
	end

	-- Check if GOD is inside a house
	local houseId = getHouseFromPos(getCreaturePosition(cid))
	if not houseId then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
			"You are not inside a house.")
		return true
	end

	-- Apply owner change
	setHouseOwner(houseId, guid, clean)

	local msg = (guid == 0)
		and "House owner cleared."
		or ("House owner set to: " .. name .. ".")

	doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, msg)
	return true
end
