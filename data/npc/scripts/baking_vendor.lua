local keywordHandler = KeywordHandler:new()
local npcHandler = NpcHandler:new(keywordHandler)

NpcSystem.parseParameters(npcHandler)

local shopModule = ShopModule:new()
npcHandler:addModule(shopModule)
local items = {
	{ "brown bread", 2691, 8 },
	{ "ham", 2671, 8 },
	{ "carrot", 2684, 8 },
	{ "meat", 2666, 8 },
	{ "red apple", 2674, 8, "apple" },
	{ "brown mushroom", 2789, 8 },
	{ "egg", 2695, 8 },
	{ "flour", 2692, 30 },
	{ "baking tray", 2561, 20 },
	{ "bulb of garlic", 9114, 4 },
	{ "juice squeezer", 5865, 100 },
	{ "special flask", 11396, 20, "vial", 0 },
}
for _, item in ipairs(items) do
	local names = { item[1] }
	if item[4] then
		table.insert(names, item[4])
	end
	shopModule:addBuyableItem(names, item[2], item[3], item[5])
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