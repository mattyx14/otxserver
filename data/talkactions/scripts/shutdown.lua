shutdownEvent = shutdownEvent or 0
asyncRunning  = asyncRunning  or false
savingEvent   = savingEvent   or 0

function onSay(cid, words, param, channel)
	if param == "" then
		return prepareShutdown(1, "")
	end

	local params = string.explode(param, ",")
	local action = params[1]:lower():trim()
	local reason = params[2] and params[2]:trim() or ""

	-- stop / cancel
	if action == "stop" or action == "cancel" then
		if shutdownEvent ~= 0 then
			stopEvent(shutdownEvent)
			shutdownEvent = 0
			doPlayerSendTextMessage(cid, MESSAGE_EVENT_ADVANCE, "Shutdown cancelled.")
		else
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_WARNING, "Server is not in shutdown phase.")
		end
		return true
	end

	-- kill
	if action == "kill" then
		doSetGameState(GAMESTATE_SHUTDOWN_NOW)
		return true
	end

	-- numeric minutes
	local mins = tonumber(action)
	if not mins or mins < 0 then
		doPlayerSendCancel(cid, "Minutes must be >= 0.")
		return true
	end

	-- Respect /save async
	if asyncRunning then
		doPlayerSendCancel(cid, "Cannot shutdown while async save is running.")
		return true
	end

	-- Respect /save X
	if savingEvent > 0 then
		doPlayerSendCancel(cid, "Cannot shutdown while a scheduled save is active.")
		return true
	end

	if shutdownEvent ~= 0 then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_WARNING,
			'Server is already in shutdown. Use "/shutdown stop" to cancel.')
		return true
	end

	return prepareShutdown(math.ceil(mins), reason)
end

function prepareShutdown(minutes, reason)
	if minutes <= 0 then
		doSaveServer()
		doSetGameState(GAMESTATE_SHUTDOWN)
		return false
	end

	local change = (minutes <= 5) and 1 or 5
	local r = (reason ~= "" and " Reason: " .. reason or "")

	if minutes == 1 then
		doBroadcastMessage("Server is going down in 1 minute, please log out now!" .. r)
	elseif minutes <= 5 then
		doBroadcastMessage("Server is going down in " .. minutes .. " minutes, please log out." .. r)
	else
		doBroadcastMessage("Server is going down in " .. minutes .. " minutes." .. r)
	end

	shutdownEvent = addEvent(prepareShutdown, change * 60 * 1000, minutes - change, reason)
	return true
end
