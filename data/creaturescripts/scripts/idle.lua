local config = {
	idleWarning = getConfigValue("idleWarningTime"),
	idleKick = getConfigValue("idleKickTime"),
}
local maxIdleTime = 4294967295

function onThink(cid, interval)
	if not isPlayer(cid) then
		return false
	end

	local position = getThingPosition(cid)
	local tile = getTileInfo(position)
	if not tile then
		return false
	end
	if tile.noLogout or getCreatureNoMove(cid) or getPlayerCustomFlagValue(cid, PlayerCustomFlag_AllowIdle) then
		return true
	end

	local previousIdleTime = getPlayerIdleTime(cid)
	local idleTime = math.min(previousIdleTime + interval, maxIdleTime)
	if not doPlayerSetIdleTime(cid, idleTime) then
		return false
	end

	if idleTime < 5000 then
		return true
	end

	if config.idleKick > 0 and idleTime > config.idleKick then
		doRemoveCreature(cid)
		return true
	end

	local warningTime = math.max(config.idleWarning, 5000)
	if config.idleWarning > 0 and previousIdleTime < warningTime and idleTime >= warningTime then
		local message = "There was no variation in your behaviour for "
			.. math.ceil(config.idleWarning / 60000)
			.. " minutes"

		if config.idleKick > 0 then
			message = message .. ". You will be disconnected in "
			local diff = math.ceil((config.idleKick - config.idleWarning) / 60000)
			if diff > 1 then
				message = message .. diff .. " minutes"
			else
				message = message .. "one minute"
			end

			message = message .. " if there is no change in your actions until then"
		end

		doPlayerSendTextMessage(cid, MESSAGE_STATUS_WARNING, message .. ".")
	end

	return true
end
