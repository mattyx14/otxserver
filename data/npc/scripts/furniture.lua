local keywordHandler = KeywordHandler:new()
local npcHandler = NpcHandler:new(keywordHandler)

NpcSystem.parseParameters(npcHandler)

local shopModule = ShopModule:new()
npcHandler:addModule(shopModule)

local furniture = {
	{ "red cushioned chair kit", 3901, 500 },
	{ "green cushioned chair kit", 3902, 500 },
	{ "wooden chair kit", 3903, 500 },
	{ "rocking chair kit", 3904, 500 },
	{ "sofa chair kit", 3905, 500 },
	{ "tusk chair kit", 3906, 500 },
	{ "ivory chair kit", 3907, 500 },
	{ "small table kit", 3908, 500 },
	{ "round table kit", 3909, 500 },
	{ "square table kit", 3910, 500 },
	{ "big table kit", 3911, 500 },
	{ "stone table kit", 3912, 500 },
	{ "tusk table kit", 3913, 500 },
	{ "bamboo table kit", 3914, 500 },
	{ "drawer kit", 3915, 500 },
	{ "dresser kit", 3916, 500 },
	{ "locker kit", 3917, 500 },
	{ "trough kit", 3918, 500 },
	{ "barrel kit", 3919, 500 },
	{ "trunk kit", 3920, 500 },
	{ "bamboo drawer kit", 3921, 500 },
	{ "birdcage kit", 3922, 500 },
	{ "globe kit", 3923, 500 },
	{ "table lamp kit", 3924, 500 },
	{ "telescope kit", 3925, 500 },
	{ "rocking horse kit", 3926, 500 },
	{ "pendulum clock kit", 3927, 500 },
	{ "knight statue kit", 3928, 500 },
	{ "minotaur statue kit", 3929, 500 },
	{ "goblin statue kit", 3930, 500 },
	{ "large amphora kit", 3931, 500 },
	{ "coal basin kit", 3932, 500 },
	{ "piano kit", 3933, 500 },
	{ "harp kit", 3934, 500 },
	{ "trunk chair kit", 3935, 500 },
	{ "trunk table kit", 3936, 500 },
	{ "indoor plant kit", 3937, 500 },
	{ "christmas tree package", 3938, 500 },
	{ "monkey statue 'see' kit", 5086, 500 },
	{ "monkey statue 'hear' kit", 5087, 500 },
	{ "monkey statue 'speak' kit", 5088, 500 },
	{ "armor rack kit", 6114, 500 },
	{ "weapon rack kit", 6115, 500 },
	{ "oven kit", 6372, 500 },
	{ "bookcase kit", 6373, 500 },
	{ "heavy package", 7503, 500 },
	{ "amazon disguise kit", 7700, 500 },
	{ "mysterious package", 7960, 500, "mysterious package 7960" },
	{ "mysterious package", 7961, 500, "mysterious package 7961" },
	{ "mysterious package", 7962, 500, "mysterious package 7962" },
	{ "chimney kit", 8692, 500 },
	{ "empty goldfish bowl", 5928, 50 },
	{ "snowman package", 11124, 500 },
	{ "lizard weapon rack kit", 11126, 500 },
	{ "dragon statue kit", 11133, 500 },
	{ "dragon throne kit", 11205, 500 },
	{ "blue tapestry", 1872, 500 },
	{ "green tapestry", 1860, 500 },
	{ "orange tapestry", 1866, 500 },
	{ "purple tapestry", 1857, 500 },
	{ "red tapestry", 1869, 500 },
	{ "white tapestry", 1880, 500 },
	{ "yellow tapestry", 1863, 500 },
	{ "small purple pillow", 1678, 500 },
	{ "small green pillow", 1679, 500 },
	{ "small red pillow", 1680, 500 },
	{ "small blue pillow", 1681, 500 },
	{ "small turquoise pillow", 1683, 500 },
	{ "small white pillow", 1684, 500 },
	{ "heart pillow", 1685, 500 },
	{ "blue pillow", 1686, 500 },
	{ "red pillow", 1687, 500 },
	{ "green pillow", 1688, 500 },
	{ "yellow pillow", 1689, 500 },
	{ "round blue pillow", 1690, 500 },
	{ "round red pillow", 1691, 500 },
	{ "round purple pillow", 1692, 500 },
	{ "round turquoise pillow", 1693, 500 },
	{ "wall mirror", 1845, 750, "wall mirror 1845" },
	{ "wall mirror", 1848, 750, "wall mirror 1848" },
	{ "wall mirror", 1851, 750, "wall mirror 1851" },
	{ "green bed kit", 7904, 1000 },
	{ "yellow bed kit", 7905, 1000 },
	{ "red bed kit", 7906, 1000 },
	{ "blue bed kit", 7907, 1000 },
	{ "wooden stake", 5941, 10000 },
}

for _, item in ipairs(furniture) do
	local names = { item[4] or item[1] }
	if not item[4] then
		local shortName = item[1]:gsub(" kit$", "")
		if shortName ~= item[1] then
			table.insert(names, shortName)
		end
	end
	shopModule:addBuyableItem(names, item[2], item[3])
end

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

-- INFO KEYWORDS (NPC only talks, does not sell automatically)
keywordHandler:addKeyword(
	{ "chairs" },
	StdModule.say,
	{
		npcHandler = npcHandler,
		onlyFocus = true,
		text = "I sell wooden, sofa, red cushioned, green cushioned, tusk and ivory chairs."
	}
)

keywordHandler:addKeyword(
	{ "tables" },
	StdModule.say,
	{
		npcHandler = npcHandler,
		onlyFocus = true,
		text = "I sell big, square, round, small, stone, tusk and bamboo tables."
	}
)

keywordHandler:addKeyword(
	{ "plants" },
	StdModule.say,
	{
		npcHandler = npcHandler,
		onlyFocus = true,
		text = "I sell pink and green flowers, also christmas trees."
	}
)

keywordHandler:addKeyword(
	{ "furniture" },
	StdModule.say,
	{
		npcHandler = npcHandler,
		onlyFocus = true,
		text = "I sell large trunks, boxes, drawers, dressers, lockers and troughs."
	}
)

keywordHandler:addKeyword(
	{ "more" },
	StdModule.say,
	{
		npcHandler = npcHandler,
		onlyFocus = true,
		text = "I sell coal basins, birdcages, harps, pianos, globes, clocks and lamps."
	}
)

keywordHandler:addKeyword(
	{ "destination" },
	StdModule.say,
	{
		npcHandler = npcHandler,
		onlyFocus = true,
		text = "I sell blue, green, orange, pink, red, white and yellow tapestries."
	}
)

keywordHandler:addKeyword(
	{ "small" },
	StdModule.say,
	{
		npcHandler = npcHandler,
		onlyFocus = true,
		text = "I sell small purple, small green, small red, small blue, small orange, small turquoise and small white pillows."
	}
)

keywordHandler:addKeyword(
	{ "round" },
	StdModule.say,
	{
		npcHandler = npcHandler,
		onlyFocus = true,
		text = "I sell round blue, round red, round purple and round turquoise pillows."
	}
)

keywordHandler:addKeyword(
	{ "square" },
	StdModule.say,
	{
		npcHandler = npcHandler,
		onlyFocus = true,
		text = "I sell blue, red, green and yellow pillows."
	}
)

keywordHandler:addKeyword(
	{ "pillows" },
	StdModule.say,
	{
		npcHandler = npcHandler,
		onlyFocus = true,
		text = "I sell heart, small, square and round pillows."
	}
)

keywordHandler:addKeyword(
	{ "beds" },
	StdModule.say,
	{
		npcHandler = npcHandler,
		onlyFocus = true,
		text = "I sell green, yellow, red and blue bed kits for 1000 gold coins each. Ask for {trade} to see them."
	}
)

npcHandler:addModule(FocusModule:new())
