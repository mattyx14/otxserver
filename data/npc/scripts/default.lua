local keywordHandler = KeywordHandler:new()
local npcHandler = NpcHandler:new(keywordHandler)

NpcSystem.parseParameters(npcHandler)

local handlerAppear = npcHandler.onCreatureAppear
local handlerDisappear = npcHandler.onCreatureDisappear
local handlerSay = npcHandler.onCreatureSay
local handlerThink = npcHandler.onThink
local handlerEndTrade = npcHandler.onPlayerEndTrade
local handlerCloseChannel = npcHandler.onPlayerCloseChannel

function onCreatureAppear(cid)
	handlerAppear(npcHandler, cid)
end

function onCreatureDisappear(cid)
	handlerDisappear(npcHandler, cid)
end

function onCreatureSay(cid, type, msg)
	handlerSay(npcHandler, cid, type, msg)
end

function onThink()
	-- Only process think if NPC has focus
	if (type(npcHandler.focuses) == "table" and next(npcHandler.focuses) ~= nil) or
		(type(npcHandler.focuses) == "number" and npcHandler.focuses ~= 0) or
		(npcHandler.focus and npcHandler.focus ~= 0) then
		handlerThink(npcHandler)
	end
end

function onPlayerEndTrade(cid)
	handlerEndTrade(npcHandler, cid)
end

function onPlayerCloseChannel(cid)
	handlerCloseChannel(npcHandler, cid)
end

npcHandler:addModule(FocusModule:new())
