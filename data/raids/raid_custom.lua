-- raid_custom.lua
-- This script is executed by ScriptEvent inside a raid.
-- The variable "name" contains the raid name passed from C++.
function onRaid(name)
	print("Raid script executed for: " .. name)

	-- Example: broadcast a message
	doBroadcastMessage("A scripted raid event has been triggered!", MESSAGE_EVENT_ADVANCE)

	-- Example: spawn a monster
	local position = {x = 100, y = 100, z = 7}
	doCreateMonster("Demon", position)

	-- Return true to continue the raid
	_result = true
end
