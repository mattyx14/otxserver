local config = {
	broadcast = { 120, 30 },
	flags = 13,
	delay = 120,
	step = 30
}

local scheduledSave = 0

local function scheduleSave(callback, delay, seconds)
	local event = addEvent(callback, delay, seconds)
	if not event then
		print("[Error - Server Save] Could not schedule the server save countdown.")
		return 0
	end
	return event
end

local function executeGlobalSave(seconds)
	if isInArray(config.broadcast, seconds) then
		doBroadcastMessage("Server save in " .. seconds .. " seconds.")
	end

	if seconds > 0 then
		scheduledSave = scheduleSave(executeGlobalSave, config.step * 1000, seconds - config.step)
	else
		doBroadcastMessage("Server save in progress...")
		if doSaveServer(config.flags) then
			doBroadcastMessage("Server save complete.")
		else
			print("[Error - Server Save] Scheduled server save failed; check the server log.")
			doBroadcastMessage("Server save failed. Please contact an administrator.")
		end
		scheduledSave = 0
	end
end

function onThink(interval)
	-- Respect /save system
	if scheduledSave > 0 then
		return true
	end

	-- Prevent conflict with async save
	if savingEvent and savingEvent > 0 then
		return true
	end

	-- Prevent multiple global saves
	if asyncRunning then
		return true
	end

	scheduledSave = scheduleSave(executeGlobalSave, 1000, config.delay)
	return true
end
