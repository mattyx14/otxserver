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

local equipment = {
	{ "royal helmet", 2498, 10000 }, { "warrior helmet", 2475, 1500 },
	{ "crusader helmet", 2497, 2250 }, { "crown helmet", 2491, 1250 },
	{ "devil helmet", 2462, 1000 }, { "mystic turban", 2663, 125 },
	{ "chain helmet", 2458, 10 }, { "iron helmet", 2459, 10 },
	{ "steel boots", 2645, 40000 }, { "boots of haste", 2195, 8000 },
	{ "golden boots", 2646, 20000 }, { "magic plate armor", 2472, 20000 },
	{ "dragon scale mail", 2492, 12000 }, { "demon armor", 2494, 18000 },
	{ "golden armor", 2466, 6000 }, { "crown armor", 2487, 4000 },
	{ "knight armor", 2476, 1250 }, { "blue robe", 2656, 3000 },
	{ "amazon armor", 2500, 625 }, { "plate armor", 2463, 100 },
	{ "brass armor", 2465, 50 }, { "chain armor", 2464, 25 },
	{ "golden legs", 2470, 16000 }, { "crown legs", 2488, 3000 },
	{ "knight legs", 2477, 1200 }, { "plate legs", 2647, 125 },
	{ "brass legs", 2478, 25 }, { "mastermind shield", 2514, 16000 },
	{ "demon shield", 2520, 8000 }, { "blessed shield", 2523, 30000 },
	{ "great shield", 2522, 20000 }, { "vampire shield", 2534, 5000 },
	{ "medusa shield", 2536, 1600 }, { "amazon shield", 2537, 800 },
	{ "crown shield", 2519, 1000 }, { "tower shield", 2528, 800 },
	{ "guardian shield", 2515, 40 }, { "bonelord shield", 2518, 300 },
	{ "dwarven shield", 2525, 25 }, { "magic longsword", 2390, 30000 },
	{ "warlord sword", 2408, 20000 }, { "magic sword", 2400, 18000 },
	{ "giant sword", 2393, 2000 }, { "bright sword", 2407, 1200 },
	{ "ice rapier", 2396, 800 }, { "fire sword", 2392, 600 },
	{ "serpent sword", 2409, 300 }, { "spike sword", 2383, 160 },
	{ "two handed sword", 2377, 80 }, { "broadsword", 2413, 15 },
	{ "short sword", 2406, 10 }, { "sword", 2376, 10 },
	{ "dragon lance", 2414, 2000 }, { "stonecutter axe", 2431, 18000 },
	{ "guardian halberd", 2427, 1500 }, { "fire axe", 2432, 2000 },
	{ "knight axe", 2430, 400 }, { "double axe", 2387, 40 },
	{ "halberd", 2381, 40 }, { "battle axe", 2378, 25 },
	{ "hatchet", 2388, 10 }, { "war hammer", 2391, 1200 },
	{ "thunder hammer", 2421, 18000 }, { "skull staff", 2436, 200 },
	{ "dragon hammer", 2434, 400 }, { "clerical mace", 2423, 40 },
	{ "battle hammer", 2417, 15 }, { "mace", 2398, 10 }
}

local shopModule = ShopModule:new()
npcHandler:addModule(shopModule)
for _, item in ipairs(equipment) do
	shopModule:addSellableItem({ item[1] }, item[2], item[3], item[1])
end

-- INFO KEYWORDS (NPC only talks, does not buy automatically)
keywordHandler:addKeyword(
	{ "helmets" },
	StdModule.say,
	{
		npcHandler = npcHandler,
		onlyFocus = true,
		text = "I buy royal, warrior, crusader, crown, devil, chain and iron helmets, as well as mystic turbans. Ask for {trade} to see my prices."
	}
)

keywordHandler:addKeyword(
	{ "boots" },
	StdModule.say,
	{
		npcHandler = npcHandler,
		onlyFocus = true,
		text = "I buy golden boots, steel boots and boots of haste. Ask for {trade} to see my prices."
	}
)

keywordHandler:addKeyword(
	{ "armors" },
	StdModule.say,
	{
		npcHandler = npcHandler,
		onlyFocus = true,
		text = "I buy several armors, including magic plate armor, dragon scale mail and blue robes. Ask for {trade} to see the full list and prices."
	}
)

keywordHandler:addKeyword(
	{ "legs" },
	StdModule.say,
	{
		npcHandler = npcHandler,
		onlyFocus = true,
		text = "I buy golden, crown, knight, plate and brass legs. Ask for {trade} to see my prices."
	}
)

keywordHandler:addKeyword(
	{ "shields" },
	StdModule.say,
	{
		npcHandler = npcHandler,
		onlyFocus = true,
		text = "I buy several shields, including blessed, great, demon and mastermind shields. Ask for {trade} to see the full list and prices."
	}
)

keywordHandler:addKeyword(
	{ "swords" },
	StdModule.say,
	{
		npcHandler = npcHandler,
		onlyFocus = true,
		text = "I buy several swords, including giant swords, magic swords and ice rapiers. Ask for {trade} to see the full list and prices."
	}
)

keywordHandler:addKeyword(
	{ "axes" },
	StdModule.say,
	{
		npcHandler = npcHandler,
		onlyFocus = true,
		text = "I buy several axes and polearms, including fire axes, guardian halberds and dragon lances. Ask for {trade} to see the full list and prices."
	}
)

keywordHandler:addKeyword(
	{ "clubs" },
	StdModule.say,
	{
		npcHandler = npcHandler,
		onlyFocus = true,
		text = "I buy hammers, skull staffs and maces. Ask for {trade} to see the full list and prices."
	}
)

npcHandler:addModule(FocusModule:new())
