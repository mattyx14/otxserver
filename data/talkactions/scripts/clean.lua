--[[
	/clean
	Cleans the entire map immediately.
	Removes dropped items, trash, corpses, decay items, and other loose objects.
	Shows how many items were removed.

	Best used when:
	The map is full of trash.
	You want a quick manual clean.
	No scheduled clean is needed.

	/clean <minutes>
	Schedules a one-time map clean after X minutes.
	Example: /clean 5 - cleans in 5 minutes.

	Notes:
	Works even if the admin disconnects.
	Does NOT repeat automatically.
	Sends a broadcast warning to all players.
	Protected against invalid values:
		- No negative numbers
		- No zero
		- Maximum allowed: 1440 minutes (24 hours)

	Good for:
	Preparing for events
	Cleaning after a war
	Cleaning during low activity hours

	/clean tile
	Cleans ONLY the tile where the admin is standing.
	Useful for removing trash or bugged items in a specific spot.

	Optional:
	/clean tile,true → also removes loaded map items
	  (decorations, stones, barrels, etc.)

	/clean tile,false → removes only loose items
	  (default behavior)

	Safe behavior:
	Does NOT remove quest items
	Does NOT remove house items
	Does NOT remove protected items
	Does NOT remove items inside containers

	Perfect for:
	Cleaning bugged tiles
	Removing duplicated items
	Fixing messy areas without touching the whole map

	/clean stop
		Cancels any scheduled clean.
		If no clean is scheduled, it tells you.
--]]

local cleanEvent = 0

function onSay(cid, words, param, channel)
	param = param:trim()

	-- /clean - immediate full clean
	if param == "" then
		local removed = doCleanMap()
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Cleaned " .. removed .. " items.")
		print("[CLEAN] Immediate clean executed. Items removed: " .. removed)
		return true
	end

	-- /clean tile
	local t = string.explode(param, ",")
	if t[1] == "tile" then
		local removeLoaded = false
		if t[2] then
			removeLoaded = getBooleanFromString(t[2])
		end

		doCleanTile(getCreaturePosition(cid), removeLoaded)
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Tile cleaned.")
		print("[CLEAN] Tile cleaned at position: " .. getCreaturePosition(cid).x .. "," .. getCreaturePosition(cid).y)
		return true
	end

	-- /clean stop
	if param == "stop" then
		if cleanEvent > 0 then
			stopEvent(cleanEvent)
			cleanEvent = 0
			print("[CLEAN] Scheduled clean cancelled.")
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Scheduled clean cancelled.")
		else
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "No clean is scheduled.")
		end
		return true
	end

	-- /clean <minutes> (scheduled clean)
	local minutes = tonumber(param)
	if not minutes then
		doPlayerSendCancel(cid, "Numeric param required.")
		return true
	end

	-- Negative / zero / absurd protection
	if minutes <= 0 then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Minutes must be greater than zero.")
		return true
	end

	if minutes > 1440 then -- 24 hours
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Maximum allowed is 1440 minutes (24 hours).")
		return true
	end

	-- Cancel previous scheduled clean
	if cleanEvent > 0 then
		stopEvent(cleanEvent)
	end

	-- Schedule clean
	print("[CLEAN] Clean scheduled in " .. minutes .. " minute(s) by " .. (getCreatureName(cid) or "Console"))

	if minutes == 1 then
		doBroadcastMessage("Game map will be cleaned in 1 minute. Please pick up your items.")
	else
		doBroadcastMessage("Game map will be cleaned in " .. minutes .. " minutes.")
	end

	cleanEvent = addEvent(function()
		local removed = doCleanMap()
		print("[CLEAN] Scheduled clean executed. Items removed: " .. removed)
		doBroadcastMessage("Game map cleaned.")
		cleanEvent = 0
	end, minutes * 60000)

	return true
end
