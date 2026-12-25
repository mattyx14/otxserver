-- Prevent spamm commands --
function checkExhausted(cid, storage, seconds)
	local shared = seconds == nil
	if shared then
		seconds = exhaustion.commandCooldown(cid)
		if seconds == false then return false end
		if seconds == 0 then return true end
	end
	local v = exhaustion.get(cid, storage)
	if not v or (shared and v == 0) then
		exhaustion.set(cid, storage, seconds)
	else
		doPlayerSendTextMessage(
			cid,
			MESSAGE_EVENT_DEFAULT,
			"Please wait " .. exhaustion.format(v) .. " before trying this command again."
		)
		return false
	end

	return true
end

function sendHouseConsoleMessage(cid, message)
	local guid = getPlayerGUID(cid)
	local event = addEvent(function(playerId, playerGuid, text)
		if isPlayer(playerId) and getPlayerGUID(playerId) == playerGuid then
			doPlayerSendTextMessage(playerId, MESSAGE_STATUS_CONSOLE_RED, text)
		end
	end, 50, cid, guid, message)
	if not event then
		print("[Error - house commands] Could not schedule the house message.")
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_RED, message)
	end
end
