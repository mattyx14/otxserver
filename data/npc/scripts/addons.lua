local keywordHandler = KeywordHandler:new()
local npcHandler = NpcHandler:new(keywordHandler)

NpcSystem.parseParameters(npcHandler)

-- Cache handler methods (faster than table lookups every call)
local onAppear = npcHandler.onCreatureAppear
local onDisappear = npcHandler.onCreatureDisappear
local onSay = npcHandler.onCreatureSay
local onThinkHandler = npcHandler.onThink
local onEndTrade = npcHandler.onPlayerEndTrade
local onCloseChannel = npcHandler.onPlayerCloseChannel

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

-- Addon purchase handler
local function buyAddons(cid, message, keywords, parameters, node)
	if not npcHandler:isFocused(cid) then
		return false
	end

	local addon = parameters.addon
	local cost = parameters.cost
	local premiumRequired = parameters.premium

	-- Premium check
	if not premiumRequired or (isPlayerPremiumCallback and isPlayerPremiumCallback(cid)) then
		if doPlayerRemoveMoney(cid, cost, true, true) then
			doPlayerAddAddons(cid, addon)
			npcHandler:say("There, you are now able to use all addons!", cid)
		else
			npcHandler:say("Sorry, you do not have enough money.", cid)
		end
	else
		npcHandler:say("I only serve customers with premium accounts.", cid)
	end

	keywordHandler:moveUp(1)
	return true
end

-- First addon
local node1 = keywordHandler:addKeyword(
	{ "first addon" },
	StdModule.say,
	{ npcHandler = npcHandler, onlyFocus = true, text = "Do you want to buy the first addons set for 5000 gold coins?" }
)
node1:addChildKeyword({ "yes" }, buyAddons, { addon = 1, cost = 5000, premium = true })
node1:addChildKeyword(
	{ "no" },
	StdModule.say,
	{ npcHandler = npcHandler, onlyFocus = true, moveup = 1, text = "Too expensive, eh?" }
)

-- Second addon
local node2 = keywordHandler:addKeyword(
	{ "second addon" },
	StdModule.say,
	{ npcHandler = npcHandler, onlyFocus = true, text = "Would you like to buy the second addons set for 10000 gold coins?" }
)
node2:addChildKeyword({ "yes" }, buyAddons, { addon = 2, cost = 10000, premium = true })
node2:addChildKeyword(
	{ "no" },
	StdModule.say,
	{ npcHandler = npcHandler, onlyFocus = true, moveup = 1, text = "Too expensive, eh?" }
)

-- General addon info
keywordHandler:addKeyword(
	{ "addon" },
	StdModule.say,
	{
		npcHandler = npcHandler,
		onlyFocus = true,
		text = "I sell the first addons set for 5000 gold coins and the second addons set for 10000 gold coins.",
	}
)

npcHandler:addModule(FocusModule:new())
