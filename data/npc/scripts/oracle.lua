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

-- ORACLE CALLBACK
local function oracle(cid, message, keywords, parameters, node)
	local npcHandler = parameters.npcHandler
	if not npcHandler then
		print("[Warning - Oracle NPC] Missing npcHandler instance.")
		return false
	end

	if not npcHandler:isFocused(cid) then
		return false
	end

	-- Extract parameters from keyword tree
	local cityNode = node:getParent():getParent()
	local vocationNode = node:getParent()

	local params = {
		vocation = vocationNode:getParameters().vocation,
		town = cityNode:getParameters().town,
		premium = cityNode:getParameters().premium or false,
		items = vocationNode:getParameters().items or nil
	}

	-- Validation
	if not params.town or not params.vocation then
		npcHandler:resetNpc(cid)
		error("Oracle error: invalid parameters for player " .. getCreatureName(cid))
		return true
	end

	-- Requirements
	if getPlayerLevel(cid) < parameters.level then
		npcHandler:say("You must first reach level {" .. parameters.level .. "}!", cid)
		return true
	end

	if getPlayerVocation(cid) > 0 then
		npcHandler:say("Sorry, you already have a vocation!", cid)
		return true
	end

	if params.premium and not isPremium(cid) then
		npcHandler:say("Sorry, this town is reserved only for premium players!", cid)
		return true
	end

	local temple = getTownTemplePosition(params.town)
	if not temple or not getTileInfo(temple) then
		print("[Error - Oracle NPC] Invalid destination town " .. params.town .. ".")
		npcHandler:say("The destination is unavailable. Please contact an administrator.", cid)
		return true
	end

	-- Give starter items (parcel)
	local parcel, target
	if params.items then
		parcel = doCreateItemEx(ITEM_PARCEL)
		if not parcel or parcel <= 0 then
			npcHandler:say("Your starter parcel could not be prepared. Please try again.", cid)
			return true
		end
		local time = os.time()
		local label = doAddContainerItemVirtual(parcel, ITEM_LABEL, 1)
		if not label or label <= 0 then
			doRemoveItem(parcel)
			npcHandler:say("Your starter parcel could not be prepared. Please try again.", cid)
			return true
		end
		target = getCreatureName(cid)

		doItemSetAttribute(label, "text", target .. "\n" .. getTownName(params.town))
		doItemSetAttribute(label, "date", time)
		doItemSetAttribute(label, "writer", getCreatureName(getNpcId()))

		for _, item in ipairs(params.items) do
			if type(item[2]) == "string" then
				local tmp = doCreateItemEx(item[1])
				if not tmp or tmp <= 0 or
					not doItemSetAttribute(tmp, "text", item[2]) or
					not doItemSetAttribute(tmp, "date", time) or
					not doItemSetAttribute(tmp, "writer", getCreatureName(getNpcId())) or
					doAddContainerItemEx(parcel, tmp) ~= RETURNVALUE_NOERROR then
					if tmp and tmp > 0 then
						doRemoveItem(tmp)
					end
					doRemoveItem(parcel)
					npcHandler:say("Your starter parcel could not be prepared. Please try again.", cid)
					return true
				end
			else
				if not doAddContainerItemVirtual(parcel, item[1], item[2] or 1) then
					doRemoveItem(parcel)
					npcHandler:say("Your starter parcel could not be prepared. Please try again.", cid)
					return true
				end
			end
		end

	end

	-- Apply vocation and town
	if not doPlayerSetVocation(cid, params.vocation) then
		if parcel then
			doRemoveItem(parcel)
		end
		print("[Error - Oracle NPC] Could not change vocation for " .. getCreatureName(cid) .. ".")
		npcHandler:say("Your vocation could not be changed. Please contact an administrator.", cid)
		return true
	end
	if not doPlayerSetTown(cid, params.town) then
		if parcel then
			doRemoveItem(parcel)
		end
		print("[Error - Oracle NPC] Vocation changed, but town could not be set for " .. getCreatureName(cid) .. ".")
		npcHandler:say("Your town could not be set. Please contact an administrator.", cid)
		return true
	end

	if parcel and not doPlayerSendMailByName(target, parcel) then
		print("[Warning - Oracle NPC] Starter parcel delivery failed for " .. target .. ".")
		npcHandler:say("Your starter parcel could not be delivered. Please contact an administrator.", cid)
	end

	-- Teleport player
	local oldPos = getThingPosition(cid)
	if not doTeleportThing(cid, temple) then
		print("[Error - Oracle NPC] Could not teleport " .. getCreatureName(cid) .. " to the selected town.")
		npcHandler:say("Your journey could not be completed. Please contact an administrator.", cid)
		return true
	end

	selfSay("SO BE IT!", cid)
	doSendMagicEffect(oldPos, CONST_ME_POFF)
	doSendMagicEffect(temple, CONST_ME_TELEPORT)

	return true
end

-- GREET CALLBACK
local function greetCallback(cid)
	if getPlayerLevel(cid) >= getConfigValue("rookLevelToLeaveRook") then
		return true
	end

	npcHandler:say("COME BACK WHEN YOU GROW UP, CHILD!")
	return false
end

npcHandler:setCallback(CALLBACK_GREET, greetCallback)
npcHandler:setMessage(MESSAGE_GREET, "Hello |PLAYERNAME|. Are you ready to choose your town and vocation? {yes} or {no}?")

-- YES/NO nodes
local yesNode = KeywordNode:new({ "yes" }, oracle, { npcHandler = npcHandler, level = getConfigValue("rookLevelToLeaveRook") })
local noNode = KeywordNode:new(
	{ "no" },
	function(cid)
		if not npcHandler:isFocused(cid) then
			return false
		end
		npcHandler.keywordHandler:moveUp(cid, 2)
		npcHandler:say("Choose {sorcerer}, {druid}, {paladin} or {knight}.", cid)
		return true
	end,
	{}
)

-- CITY → VOCATION → CONFIRMATION TREE
local node1 = keywordHandler:addKeyword(
	{ "yes" },
	StdModule.say,
	{
		npcHandler = npcHandler,
		onlyFocus = true,
		text = "Where do you wish to live? {Varak} or {Rhyves}? Rhyves requires a premium account."
	}
)

-- VARAK
local node2 = node1:addChildKeyword(
	{ "varak" },
	StdModule.say,
	{
		npcHandler = npcHandler,
		onlyFocus = true,
		town = 1,
		text = "Varak, eh? So what vocation do you wish to become? {Sorcerer}, {druid}, {paladin} or {knight}?"
	}
)

local function addVocation(node, vocId, name, text)
	local n = node:addChildKeyword(
		{ name },
		StdModule.say,
		{
			npcHandler = npcHandler,
			vocation = vocId,
			onlyFocus = true,
			text = text
		}
	)
	n:addChildKeywordNode(yesNode)
	n:addChildKeywordNode(noNode)
end

addVocation(node2, 1, "sorcerer", "Become a sorcerer? This decision is irreversible. {yes} or {no}?")
addVocation(node2, 2, "druid", "Become a druid? This decision is irreversible. {yes} or {no}?")
addVocation(node2, 3, "paladin", "Become a paladin? This decision is irreversible. {yes} or {no}?")
addVocation(node2, 4, "knight", "Become a knight? This decision is irreversible. {yes} or {no}?")

-- RHYVES (premium)
local nodeR = node1:addChildKeyword(
	{ "rhyves" },
	StdModule.say,
	{
		npcHandler = npcHandler,
		onlyFocus = true,
		town = 2,
		premium = true,
		text = "Rhyves, eh? So what vocation do you wish to become? {Sorcerer}, {druid}, {paladin} or {knight}?"
	}
)

addVocation(nodeR, 1, "sorcerer", "Become a sorcerer? This decision is irreversible. {yes} or {no}?")
addVocation(nodeR, 2, "druid", "Become a druid? This decision is irreversible. {yes} or {no}?")
addVocation(nodeR, 3, "paladin", "Become a paladin? This decision is irreversible. {yes} or {no}?")
addVocation(nodeR, 4, "knight", "Become a knight? This decision is irreversible. {yes} or {no}?")

-- FALLBACK "no"
keywordHandler:addKeyword(
	{ "no" },
	StdModule.say,
	{ npcHandler = npcHandler, onlyFocus = true, text = "Then come back when you are ready." }
)

npcHandler:addModule(FocusModule:new())
