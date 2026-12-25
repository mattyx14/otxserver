local keywordHandler = KeywordHandler:new()
local npcHandler = NpcHandler:new(keywordHandler)

NpcSystem.parseParameters(npcHandler)


local greeting = "Hello |PLAYERNAME|. I offer {Wisdom of Solitude}, {Spark of the Phoenix}, {Fire of the Suns}, {Spiritual Shielding} and {Embrace of Tibia}."
if getBooleanFromString(getConfigValue('enableModernBlessings')) then
	greeting = greeting .. " I also offer {Heart of the Mountain} and {Blood of the Mountain}."
end
if getBooleanFromString(getConfigValue('blessingPvpEnabled')) then
	greeting = greeting .. " Ask about {Twist of Fate} for PvP protection."
end
npcHandler:setMessage(MESSAGE_GREET, greeting)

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

-- Blessing nodes
local function getBlessingPricing(modern, pvp)
	if pvp then
		-- Twist of Fate uses the same classic/modern price mode as the other blessings.
		return {
			premium = getBooleanFromString(getConfigValue('blessingPvpPremium')),
			fixedPrice = getConfigValue('blessingPriceMode') == 'classic' and tonumber(getConfigValue('blessingClassicCost')) or nil,
			modern = getConfigValue('blessingPriceMode') == 'modern',
			enhanced = false
		}
	end

	return {
		premium = true,
		fixedPrice = not modern and tonumber(getConfigValue('blessingClassicCost')) or nil,
		modern = modern,
		enhanced = false
	}
end

local function blessNode(keyword, number, pricing)
	pricing = pricing or getBlessingPricing(getConfigValue('blessingPriceMode') == 'modern')

	local node = keywordHandler:addKeyword(
		{ keyword:lower() },
		StdModule.say,
		{
			npcHandler = npcHandler,
			onlyFocus = true,
			text = "Do you want to buy the " .. keyword .. "? I will check your eligibility and price. {yes} or {no}?"
		}
	)

	node:addChildKeyword(
		{ "yes" },
		StdModule.bless,
		{
			npcHandler = npcHandler,
			number = number,
			premium = pricing.premium,
			fixedPrice = pricing.fixedPrice,
			modern = pricing.modern,
			enhanced = pricing.enhanced
		}
	)

	node:addChildKeyword(
		{ "no" },
		StdModule.say,
		{
			npcHandler = npcHandler,
			onlyFocus = true,
			reset = true,
			text = "Too expensive, eh?"
		}
	)
end

-- Blessings
blessNode("Wisdom of Solitude", 1)
blessNode("Spark of the Phoenix", 2)
blessNode("Fire of the Suns", 3)
blessNode("Spiritual Shielding", 4)
blessNode("Embrace of Tibia", 5)
if getBooleanFromString(getConfigValue('enableModernBlessings')) then
	local enhancedPricing = getBlessingPricing(true)
	enhancedPricing.enhanced = true
	blessNode("Heart of the Mountain", 6, enhancedPricing)
	blessNode("Blood of the Mountain", 7, enhancedPricing)
end

if getBooleanFromString(getConfigValue('blessingPvpEnabled')) then
	local pvpPricing = getBlessingPricing(false, true)
	for _, keyword in ipairs({ "pvp bless", "twist of fate" }) do
		local twistOfFate = keywordHandler:addKeyword(
			{ keyword },
			StdModule.say,
			{
				npcHandler = npcHandler,
				onlyFocus = true,
				text = "Do you want to buy Twist of Fate? I will check your eligibility and price. {yes} or {no}?"
			}
		)

		twistOfFate:addChildKeyword(
			{ "yes" },
			StdModule.bless,
			{
				npcHandler = npcHandler,
				number = 0,
				premium = pvpPricing.premium,
				fixedPrice = pvpPricing.fixedPrice,
				modern = pvpPricing.modern,
				enhanced = pvpPricing.enhanced
			}
		)

		twistOfFate:addChildKeyword(
			{ "no" },
			StdModule.say,
			{
				npcHandler = npcHandler,
				onlyFocus = true,
				reset = true,
				text = "Perhaps another time."
			}
		)
	end
end

npcHandler:addModule(FocusModule:new())
