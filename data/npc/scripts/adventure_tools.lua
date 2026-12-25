local keywordHandler = KeywordHandler:new()
local npcHandler = NpcHandler:new(keywordHandler)

NpcSystem.parseParameters(npcHandler)

local shopModule = ShopModule:new()
npcHandler:addModule(shopModule)
local items = {
	{ "backpack", 1988, 20 },
	{ "pick", 2553, 10 },
	{ "shovel", 2554, 20 },
	{ "saw", 2558, 95 },
	{ "rope", 2120, 50 },
	{ "closed trap", 2578, 280 },
}
for _, item in ipairs(items) do
	shopModule:addBuyableItem({ item[1] }, item[2], item[3])
end

function onCreatureAppear(cid)
	npcHandler:onCreatureAppear(cid)
end

function onCreatureDisappear(cid)
	npcHandler:onCreatureDisappear(cid)
end

function onCreatureSay(cid, type, msg)
	npcHandler:onCreatureSay(cid, type, msg)
end

function onThink()
	if (type(npcHandler.focuses) == "table" and next(npcHandler.focuses) ~= nil) or
		(type(npcHandler.focuses) == "number" and npcHandler.focuses ~= 0) or
		(npcHandler.focus and npcHandler.focus ~= 0) then
		npcHandler:onThink()
	end
end

function onPlayerEndTrade(cid)
	npcHandler:onPlayerEndTrade(cid)
end

function onPlayerCloseChannel(cid)
	npcHandler:onPlayerCloseChannel(cid)
end

npcHandler:addModule(FocusModule:new())