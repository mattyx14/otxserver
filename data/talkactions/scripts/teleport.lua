--[[
	This single script handles ALL of the following commands:

	/t
		Teleports yourself — or another player — to their home town.
		/t
		/t PlayerName

	/town
		Teleports you or another player to a specific town (by name or ID).
		/town Thais
		/town 5
		/town Thais, PlayerName

	/send
		Sends a player to:
			- another player
			- a creature
			- a waypoint (created with /waypoint)
			- raw coordinates (X,Y,Z)
		/send PlayerName; 100,100,7
		/send PlayerName; Dragon
		/send PlayerName; depot_thais <-- waypoint

	/to
		Teleports YOU to:
			- a player
			- a creature
			- raw coordinates (X,Y,Z)
		(Waypoints are NOT supported here)
		/to Matt
		/to Dragon Lord
		/to 100,100,7

	/goto
		Teleports YOU to:
			- a player
			- a creature
			- a waypoint (created with /waypoint)
			- raw coordinates (X,Y,Z)
		/goto Mattius
		/goto Dragon
		/goto depot_thais <-- waypoint
		/goto 100,100,7

	/here
		Pulls a player or creature to your position.
		/here Matt
		/here Dragon

	/pos
		Teleports YOU to exact coordinates.
		/pos 100,100,7

	/tiles
		Moves YOU forward N tiles based on your look direction.
		/tiles 3
		/tiles 5, PlayerName

	/up
		Moves YOU up floors (Z-level).
		/up
		/up 3

	/down
		Moves YOU down floors (Z-level).
		/down
		/down 2

	WAYPOINT SYSTEM (separate command)
	/waypoint <name>
		Creates a temporary waypoint at your current position.

	/waypoint
		Shows a list of all waypoint names.

	Waypoints can be used with:
		/send PlayerName; waypointName
		/goto waypointName
--]]

function onSay(cid, words, param, channel)
	-- Convert command to mode (remove "/")
	local mode = words:sub(2):lower()

	-- Split parameters
	local args = string.explode(param, ",")
	for i = 1, #args do
		args[i] = args[i]:trim()
	end

	-- Helper: find player safely
	local function findPlayer(name)
		local pid = getPlayerByNameWildcard(name)
		if not pid or (isPlayerGhost(pid) and getPlayerGhostAccess(pid) > getPlayerGhostAccess(cid)) then
			return nil
		end
		return pid
	end

	-- Helper: teleport safely
	local function safeTeleport(creature, pos, strict)
		if not pos or pos.x == 0 or pos.y == 0 then
			return false
		end

		local destination = nil

		if strict then
			local offsets = {
				{ x = 0, y = 0 },
				{ x = -1, y = -1 }, { x = -1, y = 0 }, { x = -1, y = 1 },
				{ x = 0, y = -1 }, { x = 0, y = 1 },
				{ x = 1, y = -1 }, { x = 1, y = 0 }, { x = 1, y = 1 },
				{ x = -2, y = 0 }, { x = 0, y = -2 }, { x = 0, y = 2 }, { x = 2, y = 0 }
			}

			for _, offset in ipairs(offsets) do
				local candidate = { x = pos.x + offset.x, y = pos.y + offset.y, z = pos.z }
				if isWalkable(candidate, true, true, false, true) then
					destination = candidate
					break
				end
			end
		else
			destination = getClosestFreeTile(creature, pos, true)
		end

		if not destination or destination.x == 0 or destination.y == 0 then
			return false
		end

		local old = getCreaturePosition(creature)
		if doTeleportThing(creature, destination, true) and not isPlayerGhost(creature) then
			doSendMagicEffect(old, CONST_ME_POFF)
			doSendMagicEffect(destination, CONST_ME_TELEPORT)
		end
		return true
	end

	-- MODE: /t teleport to home town
	if mode == "t" then
		local target = cid

		if args[1] ~= "" then
			target = findPlayer(args[1])
			if not target then
				doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Player not found.")
				return true
			end
		end

		local townId = getPlayerTown(target)
		local pos = getTownTemplePosition(townId)

		if not safeTeleport(target, pos, true) then
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Home town invalid or unreachable.")
		end
		return true
	end

	-- MODE: /town
	if mode == "town" then
		if args[1] == "" then
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Town name or ID required.")
			return true
		end

		local townId = tonumber(args[1]) or getTownId(args[1])
		if not townId then
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Town does not exist.")
			return true
		end

		local target = cid
		if args[2] and args[2] ~= "" then
			target = findPlayer(args[2])
			if not target then
				doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Player not found.")
				return true
			end
		end

		local pos = getTownTemplePosition(townId)
		if not safeTeleport(target, pos, true) then
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Invalid temple position.")
		end
		return true
	end

	-- MODE: /to
	if mode == "to" then
		if args[1] == "" then
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Target required.")
			return true
		end

		local target = findPlayer(args[1]) or getCreatureByName(args[1])

		if not target then
			local tile = string.explode(args[1], ",")
			if tile[2] and tile[3] then
				local pos = { x = tonumber(tile[1]), y = tonumber(tile[2]), z = tonumber(tile[3]) }
				if not safeTeleport(cid, pos) then
					doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Invalid coordinates.")
				end
				return true
			end

			doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Creature or coordinates not found.")
			return true
		end

		safeTeleport(cid, getCreaturePosition(target))
		return true
	end

	-- MODE: /send
	if mode == "send" then
		if args[1] == "" or args[2] == "" then
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Player and destination required.")
			return true
		end

		local target = findPlayer(args[1])
		if not target then
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Player not found.")
			return true
		end

		local dest = args[2]
		local pos = nil

		local player = findPlayer(dest)
		if player then pos = getCreaturePosition(player) end

		if not pos then
			local creature = getCreatureByName(dest)
			if creature then pos = getCreaturePosition(creature) end
		end

		if not pos then
			local waypoint = getWaypointPosition(dest)
			if waypoint and waypoint.x ~= 0 then pos = waypoint end
		end

		if not pos then
			local tile = string.explode(dest, ",")
			if tile[2] and tile[3] then
				pos = { x = tonumber(tile[1]), y = tonumber(tile[2]), z = tonumber(tile[3]) }
			end
		end

		if not safeTeleport(target, pos) then
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Invalid destination.")
		end
		return true
	end

	-- MODE: /here
	if mode == "here" then
		if args[1] == "" then
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Target required.")
			return true
		end

		local target = findPlayer(args[1]) or getCreatureByName(args[1])
		if not target then
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Creature not found.")
			return true
		end

		safeTeleport(target, getCreaturePosition(cid))
		return true
	end

	-- MODE: /pos
	if mode == "pos" then
		if not (args[1] and args[2] and args[3]) then
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Coordinates required.")
			return true
		end

		local pos = { x = tonumber(args[1]), y = tonumber(args[2]), z = tonumber(args[3]) }
		if not safeTeleport(cid, pos) then
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Invalid coordinates.")
		end
		return true
	end

	-- MODE: /tiles
	if mode == "tiles" then
		local n = tonumber(args[1]) or 1
		local target = cid

		if args[2] and args[2] ~= "" then
			target = findPlayer(args[2])
			if not target then
				doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Player not found.")
				return true
			end
		end

		local pos = getPosByDir(getCreaturePosition(target), getCreatureLookDirection(target), n)
		if not safeTeleport(target, pos) then
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Destination not reachable.")
		end
		return true
	end

	-- MODE: /up
	if mode == "up" then
		local n = tonumber(args[1]) or 1
		local pos = getCreaturePosition(cid)
		pos.z = pos.z - n

		if pos.z < 0 then
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Invalid floor level.")
			return true
		end

		pos = getClosestFreeTile(cid, pos, false, false)
		if not safeTeleport(cid, pos) then
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Destination not reachable.")
		end
		return true
	end

	-- MODE: /down
	if mode == "down" then
		local n = tonumber(args[1]) or 1
		local pos = getCreaturePosition(cid)
		pos.z = pos.z + n

		if pos.z > 15 then
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Invalid floor level.")
			return true
		end

		pos = getClosestFreeTile(cid, pos, false, false)
		if not safeTeleport(cid, pos) then
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Destination not reachable.")
		end
		return true
	end

	-- MODE: /goto (YOU to dest: player/creature/waypoint/coords)
	if mode == "goto" then
		if args[1] == "" then
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Destination required.")
			return true
		end

		local dest = args[1]
		local pos = nil

		-- Player
		local player = findPlayer(dest)
		if player then pos = getCreaturePosition(player) end

		-- Creature
		if not pos then
			local creature = getCreatureByName(dest)
			if creature then pos = getCreaturePosition(creature) end
		end

		-- Waypoint
		if not pos then
			local waypoint = getWaypointPosition(dest)
			if waypoint and waypoint.x ~= 0 then pos = waypoint end
		end

		-- Raw coordinates
		if not pos then
			local tile = string.explode(dest, ",")
			if tile[2] and tile[3] then
				pos = { x = tonumber(tile[1]), y = tonumber(tile[2]), z = tonumber(tile[3]) }
			end
		end

		if not safeTeleport(cid, pos) then
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Invalid destination.")
		end
		return true
	end

	doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Unknown teleport mode.")
	return true
end
