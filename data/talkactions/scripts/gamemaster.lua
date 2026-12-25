-- /cli /clc /cll COMMANDS
-- GM utility toggles:
-- /cli - ignore private messages
-- /clc - click teleport
-- /cll - full light

-- Pre-create conditions
local condIgnore  = createConditionObject(CONDITION_GAMEMASTER, -1, false, GAMEMASTER_IGNORE,   CONDITIONID_DEFAULT)
local condTeleport = createConditionObject(CONDITION_GAMEMASTER, -1, false, GAMEMASTER_TELEPORT, CONDITIONID_DEFAULT)

local condLight = createConditionObject(CONDITION_LIGHT, -1, false, 0, CONDITIONID_DEFAULT)
setConditionParam(condLight, CONDITION_PARAM_LIGHT_LEVEL, 255)
setConditionParam(condLight, CONDITION_PARAM_LIGHT_COLOR, 215)

function onSay(cid, words, param, channel)
	-- Determine mode based on full command
	local mode = words

	local condition
	local condType
	local subId
	local name

	-- Mode selection (no conflict with /i)
	if mode == "/cli" then
		condition = condIgnore
		condType = CONDITION_GAMEMASTER
		subId = GAMEMASTER_IGNORE
		name = "private messages ignoring"

	elseif mode == "/clc" then
		condition = condTeleport
		condType = CONDITION_GAMEMASTER
		subId = GAMEMASTER_TELEPORT
		name = "map click teleport"

	elseif mode == "/cll" then
		condition = condLight
		condType = CONDITION_LIGHT
		subId = 0
		name = "full light"

	else
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
			"Invalid command. Use /cli, /clc or /cll.")
		return true
	end

	-- Toggle condition
	local action = "off"

	if not getCreatureCondition(cid, condType, subId, CONDITIONID_DEFAULT) then
		doAddCondition(cid, condition)
		action = "on"
	else
		doRemoveCondition(cid, condType, subId, CONDITIONID_DEFAULT)
	end

	-- Feedback
	doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
		"You have turned " .. action .. " " .. name .. ".")

	return true
end
