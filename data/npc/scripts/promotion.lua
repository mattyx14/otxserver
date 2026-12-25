local keywordHandler = KeywordHandler:new()
local npcHandler = NpcHandler:new(keywordHandler)

NpcSystem.parseParameters(npcHandler)
npcHandler:setMessage(MESSAGE_GREET, "Welcome, |PLAYERNAME|. Ask me about {promotion} to learn the requirements and price.")

-- Cache handler methods (faster)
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

-- Promotion keyword
local node1 = keywordHandler:addKeyword(
	{ "promot" },
	StdModule.say,
	{
		npcHandler = npcHandler,
		onlyFocus = true,
		text = "I can promote eligible players from level 20 for 20000 gold coins. Do you want a promotion? {yes} or {no}?"
	}
)

node1:addChildKeyword(
	{ "yes" },
	StdModule.promotePlayer,
	{
		npcHandler = npcHandler,
		cost = 20000,
		level = 20,
		promotion = 1,
		text = "Congratulations! You are now promoted."
	}
)

node1:addChildKeyword(
	{ "no" },
	StdModule.say,
	{
		npcHandler = npcHandler,
		onlyFocus = true,
		text = "Alright then, come back when you are ready.",
		reset = true
	}
)

npcHandler:addModule(FocusModule:new())
