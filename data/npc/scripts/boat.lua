local keywordHandler = KeywordHandler:new()
local npcHandler = NpcHandler:new(keywordHandler)

NpcSystem.parseParameters(npcHandler)

-- Cache handler methods (performance)
local onAppear = npcHandler.onCreatureAppear
local onDisappear = npcHandler.onCreatureDisappear
local onSay = npcHandler.onCreatureSay
local onThinkHandler = npcHandler.onThink

function onCreatureAppear(cid)
	onAppear(npcHandler, cid)
end

function onCreatureDisappear(cid)
	onDisappear(npcHandler, cid)
end

function onCreatureSay(cid, type, msg)
	onSay(npcHandler, cid, type, msg)
end

function onThink()
	-- Optimization: only process think when NPC has focus
	if (type(npcHandler.focuses) == "table" and next(npcHandler.focuses) ~= nil) or
		(type(npcHandler.focuses) == "number" and npcHandler.focuses ~= 0) or
		(npcHandler.focus and npcHandler.focus ~= 0) then
		onThinkHandler(npcHandler)
	end
end

-- MAIN CALLBACK
local function creatureSayCallback(cid, messageType, msg)
	if not npcHandler:isFocused(cid) then
		return false
	end

	-- Block travel if player has PZ lock
	if isPlayerPzLocked(cid) then
		npcHandler:say("You can't travel, you have PZ!", cid)
		return true
	end

	local destination
	if msgcontains(msg, "rhyves") then
		destination = {x = 159, y = 338, z = 6}
	elseif msgcontains(msg, "jorvik") then
		destination = {x = 420, y = 256, z = 6}
	end

	if destination then
		local travelled, message = npcTravelWithFare(cid, destination, 50)
		npcHandler:say(message, cid)
		if travelled then
			npcHandler:releaseFocus(cid)
		end
		return true
	end

	return true
end

npcHandler:setCallback(CALLBACK_MESSAGE_DEFAULT, creatureSayCallback)
npcHandler:addModule(FocusModule:new())
