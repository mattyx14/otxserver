local mutedCondition = createConditionObject(CONDITION_MUTED)
local STORAGE_HELP_MUTE = SYSTEM_STORAGE.HELP_MUTE

local function applyMute(target, seconds, helpOnly)
	if helpOnly then
		-- Help channel mute (storage-based)
		doPlayerSetStorageValue(target, STORAGE_HELP_MUTE, os.time() + seconds)
		return true
	end

	-- Global mute (condition-based)
	setConditionParam(mutedCondition, CONDITION_PARAM_TICKS, seconds * 1000)
	doAddCondition(target, mutedCondition)
end

function onSay(cid, words, param, channel)
	-- Basic validation
	if param == "" then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
			"Usage:\n/mute name, time\n/helpmute name, time\n/unmute name\n/desmute name")
		return true
	end

	-- Split parameters
	local t = string.explode(param, ",")
	local name = t[1] and t[1]:trim() or ""
	local time = tonumber(t[2]) or 60

	-- Find target
	local target = getPlayerByNameWildcard(name)
	if not target or (isPlayerGhost(target) and getPlayerGhostAccess(target) > getPlayerGhostAccess(cid)) then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
			name .. " is not online.")
		return true
	end

	-- Access protection
	if getPlayerAccess(cid) <= getPlayerAccess(target) or getPlayerFlagValue(target, PLAYERFLAG_CANNOTBEMUTED) then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
			"You cannot mute this player.")
		return true
	end

	-- HELPMUTE (storage-based)
	if words:sub(2, 2) == "h" then
		-- Limit for lower staff
		if time > 100000 and getPlayerAccess(cid) < 4 then
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
				"You cannot mute for more than 100000 seconds.")
			return true
		end

		applyMute(target, time, true)

		doPlayerSendTextMessage(target, MESSAGE_STATUS_CONSOLE_RED,
			"You were help-muted for " .. time .. " seconds.")
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
			name .. " was help-muted for " .. time .. " seconds.")

		return true
	end

	-- MUTE (global)
	if words:sub(2, 2) == "m" then
		applyMute(target, time, false)

		doPlayerSendTextMessage(target, MESSAGE_STATUS_CONSOLE_RED,
			"You have been muted for " .. time .. " seconds.")
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
			name .. " was muted for " .. time .. " seconds.")

		return true
	end

	-- UNMUTE / DESMUTE
	if words:sub(2, 2) == "u" then
		doRemoveCondition(target, CONDITION_MUTED)
		doPlayerSetStorageValue(target, STORAGE_HELP_MUTE, -1)

		doPlayerSendTextMessage(target, MESSAGE_STATUS_CONSOLE_RED,
			"You were unmuted by " .. getCreatureName(cid))
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
			name .. " was unmuted.")

		return true
	end

	-- Invalid command
	doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
		"Invalid mute command.")
	return true
end
