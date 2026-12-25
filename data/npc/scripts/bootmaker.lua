local keywordHandler = KeywordHandler:new()
local npcHandler = NpcHandler:new(keywordHandler)

NpcSystem.parseParameters(npcHandler)

-- Cache handler methods (performance)
local onAppear = npcHandler.onCreatureAppear
local onDisappear = npcHandler.onCreatureDisappear
local onSay = npcHandler.onCreatureSay
local onThinkHandler = npcHandler.onThink
local onEndTrade = npcHandler.onPlayerEndTrade
local onCloseChannel = npcHandler.onPlayerCloseChannel

local talkState = {}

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

function onPlayerEndTrade(cid)
	onEndTrade(npcHandler, cid)
end

function onPlayerCloseChannel(cid)
	onCloseChannel(npcHandler, cid)
end

-- MAIN CALLBACK
local function creatureSayCallback(cid, type, msg)
	if not npcHandler:isFocused(cid) then
		return false
	end

	local talkUser = npcHandler.conversationBehavior == CONVERSATION_DEFAULT and 0 or cid

	if msgcontains(msg, "soft") or msgcontains(msg, "boots") then
		selfSay("Do you want to repair your worn soft boots for 10000 gold coins? {yes} or {no}?", cid)
		talkState[talkUser] = 1

	elseif msgcontains(msg, "yes") and talkState[talkUser] == 1 then
		-- Worn soft boots IDs
		local worn1 = 6530
		local worn2 = 10021

		-- Repaired soft boots ID
		local repaired = 6132

		if getPlayerItemCount(cid, worn1) >= 1 then
			if doPlayerRemoveMoney(cid, 10000, true, true) then
				local item = getPlayerItemById(cid, true, worn1)
				doTransformItem(item.uid, repaired)
				selfSay("Here you are.", cid)
			else
				selfSay("Sorry, you don't have enough gold.", cid)
			end

		elseif getPlayerItemCount(cid, worn2) >= 1 then
			if doPlayerRemoveMoney(cid, 10000, true, true) then
				local item = getPlayerItemById(cid, true, worn2)
				doTransformItem(item.uid, repaired)
				selfSay("Here you are.", cid)
			else
				selfSay("Sorry, you don't have enough gold.", cid)
			end

		else
			selfSay("Sorry, you don't have the item.", cid)
		end

		talkState[talkUser] = 0

	elseif msgcontains(msg, "no") and talkState[talkUser] == 1 then
		talkState[talkUser] = 0
		selfSay("Ok then.", cid)
	end

	return true
end

npcHandler:setCallback(CALLBACK_MESSAGE_DEFAULT, creatureSayCallback)
npcHandler:addModule(FocusModule:new())
