local STORAGE_MW = SYSTEM_STORAGE.MAGIC_WALL_DISPLAY

function onSay(cid, words, param, channel)
	-- Get current MW mode
	local current = getPlayerStorageValue(cid, STORAGE_MW)

	-- Normalize invalid storage values
	if current ~= 1 and current ~= -1 then
		current = -1 -- default: Old MW
	end

	-- Toggle mode
	local newMode = (current == 1) and -1 or 1
	setPlayerStorageValue(cid, STORAGE_MW, newMode)

	-- Build message
	local action = (newMode == 1) and "Activated" or "Deactivated"
	local mwType = (newMode == 1) and "New" or "Old"

	doPlayerSendTextMessage(
		cid,
		MESSAGE_INFO_DESCR,
		"[MW System]: " .. action .. ". You now see " .. mwType .. " MW."
	)

	return true
end
