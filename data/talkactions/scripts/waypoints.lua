--[[
	/waypoint <name>
		Creates a temporary waypoint at your current position.

	/waypoint
		Shows a list of all waypoint names.

	Waypoints can ONLY be used with:
		/send PlayerName; waypointName
--]]

function onSay(cid, words, param, channel)
	-- Create waypoint
	if param ~= "" then
		local name = param:trim()
		doWaypointAddTemporial(name, getCreaturePosition(cid))
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Temporary waypoint '" .. name .. "' saved.")
		return true
	end

	-- List waypoints
	local str = ""
	for _, waypoint in ipairs(getWaypointList()) do
		str = str .. waypoint.name .. "\n"
	end

	doShowTextDialog(cid, ITEM_ACTION_BOOK, str)
	return true
end
