local config = {
	broadcast = false,
}

function onSay(cid, words, param, channel)
	if param == "" then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Command param required.")
		return true
	end

	local t = string.explode(param, ",", 1)
	local targetName = t[1]:trim()
	local pid = getPlayerByNameWildcard(targetName)

	if not pid then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Player " .. targetName .. " not found.")
		return true
	end

	-- Prevent modifying equal or higher access
	if getPlayerAccess(pid) >= getPlayerAccess(cid) then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "You cannot modify this player's rank.")
		return true
	end

	local currentGroup = getPlayerGroupId(pid)
	local direction = 1

	-- /ranksetd demote
	if words:sub(2, 2) == "d" then
		direction = -1
	end

	local newGroup = currentGroup + direction

	-- If a specific group was provided
	if t[2] ~= nil then
		local requested = t[2]:trim():lower()
		for _, id in ipairs(getGroupList()) do
			local info = getGroupInfo(id)
			if info and (requested == tostring(info.id):lower() or requested == info.name:lower()) then
				newGroup = id
				break
			end
		end
	end

	-- Validate new group
	local newInfo = getGroupInfo(newGroup)
	if not newInfo then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Invalid group.")
		return true
	end

	-- Prevent promoting someone above yourself
	if newInfo.access >= getPlayerAccess(cid) then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "You cannot assign a rank equal or higher than your own.")
		return true
	end

	-- Prevent no-change
	if newGroup == currentGroup then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Player is already in that group.")
		return true
	end

	-- Apply change
	if not setPlayerGroupId(pid, newGroup) then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Failed to change rank.")
		return true
	end

	-- Build message
	local action = (currentGroup < newGroup) and "promoted" or "demoted"
	local msg = getCreatureName(pid) .. " has been " .. action .. " to " .. newInfo.name .. "."

	-- Broadcast or private
	if not config.broadcast then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, msg)
	else
		doBroadcastMessage(msg, MESSAGE_EVENT_ADVANCE)
	end

	-- Notify target
	doPlayerSendTextMessage(pid, MESSAGE_EVENT_ADVANCE, "You have been " .. action .. " to " .. newInfo.name .. ".")
	return true
end
