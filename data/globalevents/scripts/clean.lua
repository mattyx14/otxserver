local scheduledClean = 0

local function executeClean(seconds)
	if seconds == 30 then
		doBroadcastMessage("Game map cleaning in 30 seconds, pick up your items!")
	end

	if seconds > 0 then
		scheduledClean = addEvent(executeClean, 1000, seconds - 1)
	else
		local removed = doCleanMap()
		doBroadcastMessage("Game map cleaned (" .. removed .. " items removed).")
		scheduledClean = 0
	end
end

function onThink(interval)
	-- Prevent conflict with /clean command system
	if cleanEvent and cleanEvent > 0 then
		return true
	end

	-- Prevent multiple global cleans
	if scheduledClean > 0 then
		return true
	end

	scheduledClean = addEvent(executeClean, 1000, 30)
	return true
end
