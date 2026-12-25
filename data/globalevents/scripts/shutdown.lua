function onTime(interval)
	return prepareShutdown(5)
end

function prepareShutdown(minutes)
	if minutes <= 0 then
		if asyncRunning then
			return false
		end

		doSaveServer()
		doSetGameState(GAMESTATE_SHUTDOWN)
		return false
	end

	if minutes == 1 then
		doBroadcastMessage("Server Save will take place in 1 minute, please disconnect!")
		for _, pid in pairs(getPlayersOnline()) do
			doPlayerSave(pid, true)
		end
	elseif minutes <= 3 then
		doBroadcastMessage("[Saving]: Server Save will take place in " .. minutes .. " minutes, please disconnect!")
	else
		doBroadcastMessage("Server Save will take place in " .. minutes .. " minutes.")
	end

	shutdownEvent = addEvent(prepareShutdown, 60000, minutes - 1)
	return true
end

function close()
	-- Respect /save async
	if asyncRunning then
		return
	end

	doSaveServer()
	addEvent(function()
		doSetGameState(GAMESTATE_CLOSED)
		addEvent(global, 15000)
	end, 5000)
end

function global()
	doSaveServer()
	doSetGameState(GAMESTATE_SHUTDOWN)
end
