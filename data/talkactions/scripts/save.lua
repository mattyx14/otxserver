--[[
	/save
		Saves the whole server immediately.
		This is a blocking save — the server pauses briefly.

	/save async
		Schedules a server save to run shortly afterward.
		The save itself still runs on the server thread.

	/save <minutes>
		Schedules a one-time regular server save.
		Example: /save 5 - saves in 5 minutes.

	/save global
		Starts a Global Save immediately, including its events and pending house purchases.
		Players are disconnected and shutdownAtGlobalSave controls whether the server shuts down.

	Rules:
	Must be greater than 0.
	Maximum: 1440 minutes (24 hours).
	Works even if the admin disconnects.

	/save stop
		Cancels any scheduled save.

	/save status
		Shows how many seconds remain until the scheduled save.

	/save <playername>
		Saves ONLY the specified player.
		The player must be online.

	/save safe
		Performs a safe save only if no async/scheduled/shutdown is active.

	/save force
		Forces a save ignoring async/scheduled/shutdown protections.

	/save allplayers
		Saves all online players.

	/save cancel-all
		Cancels ALL save-related events (async + scheduled).

	/save profile <player>
		Shows save profile of a specific player.

	/save history
		Shows last 10 save events.

	/save monitor
		Starts/stops live save monitor (admin only).
--]]

savingEvent = savingEvent or 0
saveExhaust = saveExhaust or 0
pendingSaveTime = pendingSaveTime or 0
asyncRunning = asyncRunning or false
shutdownEvent = shutdownEvent or 0

local saveHistory = saveHistory or {}
local monitorEvent = monitorEvent or 0
local asyncEvent = 0

local function asyncSave()
	if asyncRunning then
		print("[SAVE] Async save already running.")
		return false
	end

	asyncRunning = true
	print("[SAVE] Deferred save scheduled.")

	asyncEvent = addEvent(function()
		local saved = doSaveServer(13)
		asyncRunning = false
		asyncEvent = 0
		if saved then
			print("[SAVE] Deferred save completed.")
			table.insert(saveHistory, 1, "Deferred save at " .. os.date())
		else
			print("[Error - SAVE] Deferred server save failed; check the server log.")
		end
	end, 10)

	if not asyncEvent then
		asyncRunning = false
		asyncEvent = 0
		print("[Error - SAVE] Could not schedule deferred server save.")
		return false
	end

	return true
end

local function cancelAllSaves()
	local cancelled = true
	if savingEvent > 0 then
		if stopEvent(savingEvent) then
			savingEvent = 0
			pendingSaveTime = 0
		else
			print("[Error - SAVE] Could not cancel scheduled server save.")
			cancelled = false
		end
	end

	if asyncEvent > 0 then
		if stopEvent(asyncEvent) then
			asyncEvent = 0
			asyncRunning = false
		else
			print("[Error - SAVE] Could not cancel deferred server save.")
			cancelled = false
		end
	end

	if shutdownEvent > 0 then
		if stopEvent(shutdownEvent) then
			shutdownEvent = 0
			print("[SAVE] Shutdown cancelled.")
		else
			print("[Error - SAVE] Could not cancel shutdown.")
			cancelled = false
		end
	end

	if cancelled then
		print("[SAVE] All save events cancelled.")
	end
	return cancelled
end

local function saveAllPlayers()
	local list = getPlayersOnline()
	local failed = 0
	for _, pid in ipairs(list) do
		if not doPlayerSave(pid) then
			failed = failed + 1
			print("[Error - SAVE] Failed to save player " .. getCreatureName(pid) .. ".")
		end
	end
	if failed == 0 then
		table.insert(saveHistory, 1, "Saved all players at " .. os.date())
	end
	return #list, failed
end

local function safeSave()
	if asyncRunning then
		return nil
	end

	if savingEvent > 0 then
		return nil
	end

	if shutdownEvent > 0 then
		return nil
	end

	if not doSaveServer(13) then
		return false
	end
	table.insert(saveHistory, 1, "Safe save at " .. os.date())
	return true
end

local function saveProfile(cid, name)
	local pid = getPlayerByName(name)
	if not pid then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_WARNING, "Player not found.")
		return
	end

	local msg =
		"[SAVE PROFILE]\n" ..
		"Name: " .. getCreatureName(pid) .. "\n" ..
		"Level: " .. getPlayerLevel(pid) .. "\n" ..
		"Online: " .. (isPlayer(pid) and "YES" or "NO")

	doPlayerPopupFYI(cid, msg)
end

local function showSaveHistory(cid)
	local msg = "[SAVE HISTORY]\n"
	for i, v in ipairs(saveHistory) do
		msg = msg .. i .. ". " .. v .. "\n"
	end
	doPlayerPopupFYI(cid, msg)
end

local function monitorTick(cid)
	if not isPlayer(cid) then
		monitorEvent = 0
		return
	end

	local msg =
		"[SAVE MONITOR]\n" ..
		"Async: " .. tostring(asyncRunning) .. "\n" ..
		"Scheduled: " .. tostring(savingEvent > 0) .. "\n" ..
		"Pending: " .. pendingSaveTime .. "\n" ..
		"Shutdown: " .. tostring(shutdownEvent > 0)

	doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, msg)

	monitorEvent = addEvent(monitorTick, 5000, cid)
end

function onSay(cid, words, param, channel)
	local now = os.time()
	param = param:trim()

	-- Anti-spam
	if now < saveExhaust then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
			"Please wait " .. exhaustion.format(saveExhaust - now) .. " before saving again.")
		return true
	end
	saveExhaust = now + 3

	if param == "cancel-shutdown" then
		if shutdownEvent ~= 0 then
			stopEvent(shutdownEvent)
			shutdownEvent = 0
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Shutdown cancelled by save command.")
		else
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "No shutdown is active.")
		end

		addEvent(function() end, 1000)
		return true
	end

	if shutdownEvent ~= 0 and tonumber(param) then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_WARNING,
			"Cannot schedule a save while shutdown is active.")
		return true
	end

	if param == "global" then
		if asyncRunning or savingEvent > 0 or shutdownEvent > 0 then
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_WARNING,
				"Cannot start a Global Save while a save or shutdown is scheduled.")
		elseif type(doGlobalSave) ~= "function" then
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_WARNING, "Global Save is unavailable.")
		elseif doGlobalSave() then
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Global Save started.")
		else
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_WARNING,
				"Cannot start a Global Save while the server is closing or another Global Save is due.")
		end
		return true
	end

	if param == "safe" then
		local saved = safeSave()
		if saved then
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Safe save completed.")
		elseif saved == nil then
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_WARNING,
				"Safe save skipped (async/scheduled/shutdown active).")
		else
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_WARNING, "Safe save failed. Check the server log.")
		end
		return true
	end

	if param == "force" then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Forced save executing...")
		if doSaveServer(13) then
			table.insert(saveHistory, 1, "Forced save at " .. os.date())
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Forced save complete.")
		else
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_WARNING, "Forced save failed. Check the server log.")
		end
		return true
	end

	if param == "allplayers" then
		local count, failed = saveAllPlayers()
		if failed == 0 then
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
				"Saved all online players (" .. count .. ").")
		else
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_WARNING,
				"Failed to save " .. failed .. " of " .. count .. " online players. Check the server log.")
		end
		return true
	end

	if param == "cancel-all" then
		if cancelAllSaves() then
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "All save events cancelled.")
		else
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_WARNING, "Some events could not be cancelled. Check the server log.")
		end
		return true
	end

	if param:find("profile") == 1 then
		local name = param:sub(9):trim()
		saveProfile(cid, name)
		return true
	end

	if param == "history" then
		showSaveHistory(cid)
		return true
	end

	if param == "monitor" then
		if monitorEvent > 0 then
			stopEvent(monitorEvent)
			monitorEvent = 0
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Monitor stopped.")
		else
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Monitor started.")
			monitorEvent = addEvent(monitorTick, 1000, cid)
		end
		return true
	end

	if param == "stop" then
		if savingEvent > 0 then
			if stopEvent(savingEvent) then
				savingEvent = 0
				pendingSaveTime = 0
				doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Scheduled save cancelled.")
			else
				print("[Error - SAVE] Could not cancel scheduled server save.")
				doPlayerSendTextMessage(cid, MESSAGE_STATUS_WARNING, "Could not cancel scheduled save. Check the server log.")
			end
		else
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "There is no scheduled save.")
		end
		return true
	end

	if param == "status" then
		if savingEvent > 0 then
			local remaining = pendingSaveTime - now
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
				"A save is scheduled in " .. math.max(0, remaining) .. " seconds.")
		else
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "No save is scheduled.")
		end
		return true
	end

	if param == "async" then
		if asyncSave() then
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
				"Server save scheduled; the save may briefly pause the server.")
		else
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_WARNING, "Could not schedule server save. Check the server log.")
		end
		return true
	end

	local tmp = tonumber(param)
	if tmp ~= nil then
		if tmp <= 0 then
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Minutes must be greater than zero.")
			return true
		end

		if tmp > 1440 then
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Maximum allowed is 1440 minutes.")
			return true
		end

		if savingEvent > 0 then
			if not stopEvent(savingEvent) then
				print("[Error - SAVE] Could not replace scheduled server save.")
				doPlayerSendTextMessage(cid, MESSAGE_STATUS_WARNING, "Could not replace scheduled save. Check the server log.")
				return true
			end
			savingEvent = 0
			pendingSaveTime = 0
		end

		local delay = tmp * 60 * 1000
		pendingSaveTime = now + (tmp * 60)

		savingEvent = addEvent(function()
			if doSaveServer(13) then
				table.insert(saveHistory, 1, "Scheduled save at " .. os.date())
			else
				print("[Error - SAVE] Scheduled server save failed; check the server log.")
			end
			savingEvent = 0
			pendingSaveTime = 0
		end, delay)
		if not savingEvent then
			savingEvent = 0
			pendingSaveTime = 0
			print("[Error - SAVE] Could not schedule server save.")
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_WARNING, "Could not schedule server save. Check the server log.")
		else
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
				"Server will save once in " .. tmp .. " minute(s).")
		end

		return true
	end

	if param == "" then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Saving server...")
		if doSaveServer(13) then
			table.insert(saveHistory, 1, "Immediate save at " .. os.date())
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Save complete.")
		else
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_WARNING, "Save failed. Check the server log.")
		end
		return true
	end

	local tid = getPlayerByName(param)
	if not tid then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Player " .. param .. " not found.")
		return true
	end

	doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Saving player " .. getCreatureName(tid) .. "...")
	if doPlayerSave(tid) then
		table.insert(saveHistory, 1, "Saved player " .. getCreatureName(tid) .. " at " .. os.date())
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Player saved.")
	else
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_WARNING, "Player save failed. Check the server log.")
	end
	return true
end
