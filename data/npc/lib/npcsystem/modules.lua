-- Advanced NPC System (Created by Jiddo),
-- Modified by TheForgottenServer Team,
-- Modified by The OTX Server Team.

if Modules == nil then
	-- Constants used to separate buying from selling.
	SHOPMODULE_SELL_ITEM = 1
	SHOPMODULE_BUY_ITEM = 2
	SHOPMODULE_BUY_ITEM_CONTAINER = 3

	-- Constants used for shop mode. Notice: addBuyableItemContainer is working on all modes
	SHOPMODULE_MODE_TALK = 1 -- Old system used before Tibia 8.2: sell/buy item name
	SHOPMODULE_MODE_TRADE = 2 -- Trade window system introduced in Tibia 8.2
	SHOPMODULE_MODE_BOTH = 3 -- Both working at one time

	-- Used in shop mode
	SHOPMODULE_MODE = SHOPMODULE_MODE_BOTH

	-- Constants used for outfit giving mode
	OUTFITMODULE_FUNCTION_OLD = { doPlayerAddOutfit, canPlayerWearOutfit } -- lookType usage
	OUTFITMODULE_FUNCTION_NEW = { doPlayerAddOutfitId, canPlayerWearOutfitId } -- OutfitId usage

	-- Used in outfit module
	OUTFITMODULE_FUNCTION = OUTFITMODULE_FUNCTION_NEW
	if OUTFITMODULE_FUNCTION[1] == nil or OUTFITMODULE_FUNCTION[2] == nil then
		OUTFITMODULE_FUNCTION = OUTFITMODULE_FUNCTION_OLD
	end

	Modules = {
		parseableModules = {},
	}

	StdModule = {}

	-- These callback function must be called with parameters.npcHandler = npcHandler in the parameters table or they will not work correctly.
	-- Notice: The members of StdModule have not yet been tested. If you find any bugs, please report them to me.
	-- Usage:
	-- keywordHandler:addKeyword({'offer'}, StdModule.say, {npcHandler = npcHandler, text = 'I sell many powerful melee weapons.'})
	function StdModule.say(cid, message, keywords, parameters, node)
		local npcHandler = parameters.npcHandler
		if npcHandler == nil then
			print(
				"[Warning - " .. getCreatureName(getNpcId()) .. "] NpcSystem:",
				"StdModule.say - Call without any npcHandler instance."
			)
			return false
		end

		local onlyFocus = (parameters.onlyFocus == nil or parameters.onlyFocus == true)
		if not npcHandler:isFocused(cid) and onlyFocus then
			return false
		end

		local parseInfo = { [TAG_PLAYERNAME] = getCreatureName(cid) or "" }
		local text = parameters.text or parameters.message

		npcHandler:say(
			npcHandler:parseMessage(text, parseInfo),
			cid,
			parameters.publicize and true
		)

		if parameters.reset then
			npcHandler:resetNpc(cid)
		elseif parameters.moveup and type(parameters.moveup) == "number" then
			npcHandler.keywordHandler:moveUp(parameters.moveup)
		end

		return true
	end

	--Usage:
	-- local node1 = keywordHandler:addKeyword({'promot'}, StdModule.say, {npcHandler = npcHandler, text = 'I can promote you for 20000 brozne coins. Do you want me to promote you?'})
	-- node1:addChildKeyword({'yes'}, StdModule.promotePlayer, {npcHandler = npcHandler, cost = 20000, promotion = 1, level = 20}, text = 'Congratulations! You are now promoted.')
	-- node1:addChildKeyword({'no'}, StdModule.say, {npcHandler = npcHandler, text = 'Alright then, come back when you are ready.'}, reset = true)
	function StdModule.promotePlayer(cid, message, keywords, parameters, node)
		local npcHandler = parameters.npcHandler
		if npcHandler == nil then
			print(
				"[Warning - " .. getCreatureName(getNpcId()) .. "] NpcSystem:",
				"StdModule.promotePlayer - Call without any npcHandler instance."
			)
			return false
		end

		if not npcHandler:isFocused(cid) then
			return false
		end

		if isPremium(cid) or not getBooleanFromString(getConfigValue("premiumForPromotion")) then
			if getPlayerPromotionLevel(cid) >= parameters.promotion then
				npcHandler:say("You are already promoted!", cid)

			elseif getPlayerLevel(cid) < parameters.level then
				npcHandler:say(
					"I am sorry, but I can only promote you once you have reached level " .. parameters.level .. ".",
					cid
				)

			elseif not doPlayerRemoveMoney(cid, parameters.cost, true, true) then
				npcHandler:say("You do not have enough money!", cid)

			elseif not doPlayerSetPromotionLevel(cid, parameters.promotion) then
				npcHandler:say("Your payment was taken, but the promotion could not be completed. Please contact an administrator.", cid)
				print("[Error - StdModule.promotePlayer] Promotion failed after payment for player " .. cid .. ".")

			else
				npcHandler:say(parameters.text, cid)
			end

		else
			npcHandler:say("You need a premium account in order to get promoted.", cid)
		end

		npcHandler:resetNpc(cid)
		return true
	end

	function StdModule.learnSpell(cid, message, keywords, parameters, node)
		local npcHandler = parameters.npcHandler
		if npcHandler == nil then
			print(
				"[Warning - " .. getCreatureName(getNpcId()) .. "] NpcSystem:",
				"StdModule.learnSpell - Call without any npcHandler instance."
			)
			return false
		end

		if not npcHandler:isFocused(cid) then
			return false
		end

		if isPremium(cid) or not parameters.premium then
			if getPlayerLearnedInstantSpell(cid, parameters.spellName) then
				npcHandler:say("You already know this spell.", cid)

			elseif getPlayerLevel(cid) < parameters.level then
				npcHandler:say(
					"You need to obtain a level of " .. parameters.level ..
					" or higher to be able to learn " .. parameters.spellName .. ".",
					cid
				)

			elseif not parameters.vocation(cid) then
				npcHandler:say("This spell is not for your vocation", cid)

			elseif not doPlayerRemoveMoney(cid, parameters.price, true, true) then
				npcHandler:say(
					"You do not have enough money, this spell costs " .. parameters.price .. " gold coins.",
					cid
				)

			else
				npcHandler:say("You have learned " .. parameters.spellName .. ".", cid)
				doPlayerLearnInstantSpell(cid, parameters.spellName)
			end

		else
			npcHandler:say("You need a premium account in order to buy " .. parameters.spellName .. ".", cid)
		end

		npcHandler:resetNpc(cid)
		return true
	end

	local function getBlessingPrice(level, parameters)
		if parameters.fixedPrice then
			return parameters.fixedPrice
		end

		local lowLevelEnd = tonumber(getConfigValue("blessingModernStartLevel"))
		local highLevelStart = tonumber(getConfigValue("blessingModernHighLevelStart"))
		local enhanced = parameters.enhanced == true
		local price
		if level >= highLevelStart then
			price = tonumber(getConfigValue("blessingModernHighLevelBase")) +
				((level - highLevelStart) * tonumber(getConfigValue("blessingModernHighLevelCost")))
		else
			price = tonumber(getConfigValue("blessingModernBaseCost"))
			if level > lowLevelEnd then
				local levelOffset = tonumber(getConfigValue("blessingModernLevelOffset"))
				price = tonumber(getConfigValue("blessingModernLevelCost")) * (level - levelOffset)
			end
		end

		if enhanced then
			price = price * tonumber(getConfigValue("blessingModernEnhancedMultiplier"))
		end

		if getBooleanFromString(getConfigValue("blessingModernEnableLevelMultiplier")) and
			level >= tonumber(getConfigValue("blessingModernConsiderLevelMultiplier")) then
			price = price * tonumber(getConfigValue("blessingModernLevelMultiplier"))
		end

		return price
	end

	function StdModule.bless(cid, message, keywords, parameters, node)
		local npcHandler = parameters.npcHandler
		if npcHandler == nil then
			print(
				"[Warning - " .. getCreatureName(getNpcId()) .. "] NpcSystem:",
				"StdModule.bless - Call without any npcHandler instance."
			)
			return false
		end

		if not getBooleanFromString(getConfigValue("blessings")) then
			npcHandler:say("Sorry, but Gods moved back my permission to bless anyone.", cid)
			return false
		end

		if not npcHandler:isFocused(cid) then
			return false
		end

		if isPremium(cid)
			or not getBooleanFromString(getConfigValue("blessingsOnlyPremium"))
			or not parameters.premium
		then
			local price = getBlessingPrice(getPlayerLevel(cid), parameters)

			if parameters.number > 0 then
				if getPlayerBlessing(cid, parameters.number) then
					npcHandler:say("Gods have already blessed you with this blessing!", cid)

				elseif not doPlayerRemoveMoney(cid, price, true, true) then
					npcHandler:say("You don't have enough money for blessing.", cid)

				else
					npcHandler:say("You have been blessed by one of the five gods!", cid)
					doPlayerAddBlessing(cid, parameters.number)
				end

			else
				local any = false
				for i = 1, 7 do
					if getPlayerBlessing(cid, i) then
						any = true
						break
					end
				end

				if getPlayerPVPBlessing(cid) then
					npcHandler:say("Gods have already blessed you with this blessing!", cid)

				elseif not any then
					npcHandler:say("You need to be blessed by at least one god to get this blessing.", cid)

				elseif not doPlayerRemoveMoney(cid, price, true, true) then
					npcHandler:say("You don't have enough money for blessing.", cid)

				else
					npcHandler:say("You have received Twist of Fate.", cid)
					doPlayerSetPVPBlessing(cid)
				end
			end

		else
			npcHandler:say("You need a premium account in order to be blessed.", cid)
		end

		npcHandler:resetNpc(cid)
		return true
	end

	function StdModule.travel(cid, message, keywords, parameters, node)
		local npcHandler = parameters.npcHandler
		if npcHandler == nil then
			print(
				"[Warning - " .. getCreatureName(getNpcId()) .. "] NpcSystem:",
				"StdModule.travel - Call without any npcHandler instance."
			)
			return false
		end

		if not npcHandler:isFocused(cid) then
			return false
		end

		local storage = parameters.storageValue or (EMPTY_STORAGE + 1)
		local pzLocked = parameters.allowLocked or false

		if parameters.premium and not isPremium(cid) then
			npcHandler:say("I'm sorry, but you need a premium account in order to travel onboard our ships.", cid)

		elseif parameters.level ~= nil and getPlayerLevel(cid) < parameters.level then
			npcHandler:say("You must reach level " .. parameters.level .. " before I can let you go there.", cid)

		elseif parameters.storageId ~= nil and getPlayerStorageValue(cid, parameters.storageId) < storage then
			npcHandler:say(parameters.storageInfo or "You may not travel there yet!", cid)

		elseif not pzLocked and isPlayerPzLocked(cid) then
			npcHandler:say("First get rid of those blood stains! You are not going to ruin my vehicle!", cid)

		elseif not doPlayerRemoveMoney(cid, parameters.cost, true, true) then
			npcHandler:say("You don't have enough money.", cid)

		else
			npcHandler:say("Set the sails!", cid)
			npcHandler:releaseFocus(cid)

			doTeleportThing(cid, parameters.destination, false)
			doSendMagicEffect(parameters.destination, CONST_ME_TELEPORT)
		end

		npcHandler:resetNpc(cid)
		return true
	end

	FocusModule = {
		npcHandler = nil,
	}

	-- Creates a new instance of FocusModule without an associated NpcHandler.
	function FocusModule:new()
		local obj = {}
		setmetatable(obj, self)
		self.__index = self
		return obj
	end

	-- Inits the module and associates handler to it.
	function FocusModule:init(handler)
		self.npcHandler = handler

		for _, word in pairs(FOCUS_GREETWORDS) do
			local obj = { word }
			obj.callback = FOCUS_GREETWORDS.callback or FocusModule.messageMatcher
			handler.keywordHandler:addKeyword(obj, FocusModule.onGreet, { module = self })
		end

		for _, word in pairs(FOCUS_FAREWELLWORDS) do
			local obj = { word }
			obj.callback = FOCUS_FAREWELLWORDS.callback or FocusModule.messageMatcher
			handler.keywordHandler:addKeyword(obj, FocusModule.onFarewell, { module = self })
		end
	end

	-- Greeting callback function.
	function FocusModule.onGreet(cid, message, keywords, parameters)
		parameters.module.npcHandler:onGreet(cid)
		return true
	end

	-- UnGreeting callback function.
	function FocusModule.onFarewell(cid, message, keywords, parameters)
		local handler = parameters.module.npcHandler
		if not handler:isFocused(cid) then
			return false
		end

		handler:onFarewell(cid)
		handler:resetNpc(cid)
		return true
	end

	-- Custom message matching callback function for greeting messages.
	function FocusModule.messageMatcher(keywords, message)
		local npcId = getNpcId()
		local npcName = getCreatureName(npcId) or ""
		local spectators = getSpectators(getCreaturePosition(npcId), 7, 7)

		for _, word in pairs(keywords) do
			if type(word) == "string" then
				if string.find(message, word)
					and not string.find(message, "[%w+]" .. word)
					and not string.find(message, word .. "[%w+]") then

					if string.find(message, npcName) then
						return true
					end

					for _, uid in ipairs(spectators) do
						local name = getCreatureName(uid)
						if name and string.find(message, name) then
							return false
						end
					end

					return true
				end
			end
		end

		return false
	end

	KeywordModule = {
		npcHandler = nil,
	}
	Modules.parseableModules["module_keywords"] = KeywordModule

	function KeywordModule:new()
		local obj = {}
		setmetatable(obj, self)
		self.__index = self
		return obj
	end

	function KeywordModule:init(handler)
		self.npcHandler = handler
	end

	-- Parses all known parameters.
	function KeywordModule:parseParameters()
		local ret = NpcSystem.getParameter("keywords")
		if ret ~= nil then
			self:parseKeywords(ret)
		end
	end

	function KeywordModule:parseKeywords(data)
		local n = 1
		for keys in string.gmatch(data, "[^;]+") do
			local keywords = {}

			for temp in string.gmatch(keys, "[^,]+") do
				table.insert(keywords, temp)
			end

			if #keywords > 0 then
				local reply = NpcSystem.getParameter("keyword_reply" .. n)
				if reply ~= nil then
					self:addKeyword(keywords, reply)
				else
					print(
						"[Warning - " .. getCreatureName(getNpcId()) .. "] NpcSystem:",
						"Parameter 'keyword_reply" .. n .. "' missing. Skipping..."
					)
				end
			else
				print(
					"[Warning - " .. getCreatureName(getNpcId()) .. "] NpcSystem:",
					"No keywords found for keyword set #" .. n .. ". Skipping..."
				)
			end

			n = n + 1
		end
	end

	function KeywordModule:addKeyword(keywords, reply)
		self.npcHandler.keywordHandler:addKeyword(
			keywords,
			StdModule.say,
			{ npcHandler = self.npcHandler, onlyFocus = true, text = reply, reset = true }
		)
	end

	TravelModule = {
		npcHandler = nil,
		destinations = nil,
		yesNode = nil,
		noNode = nil,
	}
	Modules.parseableModules["module_travel"] = TravelModule

	function TravelModule:new()
		local obj = {}
		setmetatable(obj, self)
		self.__index = self
		return obj
	end

	function TravelModule:init(handler)
		self.npcHandler = handler
		self.yesNode = KeywordNode:new(SHOP_YESWORD, TravelModule.onConfirm, { module = self })
		self.noNode = KeywordNode:new(SHOP_NOWORD, TravelModule.onDecline, { module = self })
		self.destinations = {}
	end

	function TravelModule:parseParameters()
		local ret = NpcSystem.getParameter("travel_destinations")
		if ret ~= nil then
			self:parseDestinations(ret)

			for _, word in ipairs({ "destination", "list", "where", "travel" }) do
				self.npcHandler.keywordHandler:addKeyword({ word }, TravelModule.listDestinations, { module = self })
			end
		end
	end

	function TravelModule:parseDestinations(data)
		for destination in string.gmatch(data, "[^;]+") do
			local i = 1
			local name, pos, cost, premium = nil, { x = nil, y = nil, z = nil }, nil, false

			for tmp in string.gmatch(destination, "[^,]+") do
				if i == 1 then name = tmp
				elseif i == 2 then pos.x = tonumber(tmp)
				elseif i == 3 then pos.y = tonumber(tmp)
				elseif i == 4 then pos.z = tonumber(tmp)
				elseif i == 5 then cost = tonumber(tmp)
				elseif i == 6 then premium = getBooleanFromString(tmp)
				else
					print(
						"[Warning - " .. getCreatureName(getNpcId()) .. "] NpcSystem:",
						"Unknown parameter found in travel destination parameter.",
						tmp,
						destination
					)
				end
				i = i + 1
			end

			if name and pos.x and pos.y and pos.z and cost then
				self:addDestination(name, pos, cost, premium)
			else
				print(
					"[Warning - " .. getCreatureName(getNpcId()) .. "] NpcSystem:",
					"Parameter(s) missing for travel destination:",
					name,
					pos,
					cost,
					premium
				)
			end
		end
	end

	function TravelModule:addDestination(name, position, price, premium)
		table.insert(self.destinations, name)

		local parameters = {
			cost = price,
			destination = position,
			premium = premium,
			module = self,
		}

		local keywords = { name }
		local bringWords = { "bring me to " .. name }

		self.npcHandler.keywordHandler:addKeyword(bringWords, TravelModule.bring, parameters)

		local node = self.npcHandler.keywordHandler:addKeyword(keywords, TravelModule.travel, parameters)
		node:addChildKeywordNode(self.yesNode)
		node:addChildKeywordNode(self.noNode)
	end

	function TravelModule.travel(cid, message, keywords, parameters, node)
		local module = parameters.module
		if not module.npcHandler:isFocused(cid) then
			return false
		end

		module.npcHandler:say(
			"Do you want to travel to " .. keywords[1] .. " for " .. parameters.cost .. " gold coins? {yes} or {no}?",
			cid
		)
		return true
	end

	function TravelModule.onConfirm(cid, message, keywords, parameters, node)
		local module = parameters.module
		if not module.npcHandler:isFocused(cid) then
			return false
		end

		local parent = node:getParent():getParameters()

		if isPremium(cid) or not parent.premium then
			if not isPlayerPzLocked(cid) then
				if doPlayerRemoveMoney(cid, parent.cost, true, true) then
					module.npcHandler:say("Set the sails!", cid)
					module.npcHandler:releaseFocus(cid)

					doTeleportThing(cid, parent.destination, true)
					doSendMagicEffect(parent.destination, CONST_ME_TELEPORT)
				else
					module.npcHandler:say("You don't have enough money.", cid)
				end
			else
				module.npcHandler:say("First get rid of those blood stains! You are not going to ruin my vehicle!", cid)
			end
		else
			module.npcHandler:say(
				"I'm sorry, but you need a premium account in order to travel onboard our ships.",
				cid
			)
		end

		module.npcHandler:resetNpc(cid)
		return true
	end

	-- onDecline keyword callback function. Generally called when the player sais 'no' after wanting to buy an item.
	function TravelModule.onDecline(cid, message, keywords, parameters, node)
		local module = parameters.module
		if not module.npcHandler:isFocused(cid) then
			return false
		end

		module.npcHandler:say(
			module.npcHandler:parseMessage(
				module.npcHandler:getMessage(MESSAGE_DECLINE),
				{ [TAG_PLAYERNAME] = getCreatureName(cid) }
			),
			cid
		)
		module.npcHandler:resetNpc(cid)
		return true
	end

	function TravelModule.bring(cid, message, keywords, parameters, node)
		local module = parameters.module
		if not module.npcHandler:isFocused(cid) then
			return false
		end

		if (isPremium(cid) or not parameters.premium)
			and not isPlayerPzLocked(cid)
			and doPlayerRemoveMoney(cid, parameters.cost, true, true)
		then
			module.npcHandler:say("Set the sails!", cid)
			module.npcHandler:releaseFocus(cid)

			doTeleportThing(cid, parameters.destination, false)
			doSendMagicEffect(parameters.destination, CONST_ME_TELEPORT)
		end

		module.npcHandler:releaseFocus(cid)
		return true
	end

	function TravelModule.listDestinations(cid, message, keywords, parameters, node)
		local module = parameters.module
		if not module.npcHandler:isFocused(cid) then
			return false
		end

		local msg = nil
		for _, destination in ipairs(module.destinations) do
			if msg ~= nil then
				msg = msg .. ", "
			else
				msg = ""
			end

			msg = msg .. "{" .. destination .. "}"
		end

		module.npcHandler:say(msg .. ".", cid)
		module.npcHandler:resetNpc(cid)
		return true
	end

	OutfitModule = {
		npcHandler = nil,
		outfits = nil,
		yesNode = nil,
		noNode = nil,
	}
	Modules.parseableModules["module_outfit"] = OutfitModule

	function OutfitModule:new()
		if OUTFITMODULE_FUNCTION[1] == nil or OUTFITMODULE_FUNCTION[2] == nil then
			return nil
		end

		local obj = {}
		setmetatable(obj, self)
		self.__index = self
		return obj
	end

	function OutfitModule:init(handler)
		self.npcHandler = handler
		self.yesNode = KeywordNode:new(SHOP_YESWORD, OutfitModule.onConfirm, { module = self })
		self.noNode = KeywordNode:new(SHOP_NOWORD, OutfitModule.onDecline, { module = self })

		self.outfits = {}
	end

	function OutfitModule:parseParameters()
		local ret = NpcSystem.getParameter("outfits")
		if ret ~= nil then
			self:parseKeywords(ret)

			for _, word in ipairs({ "outfits", "addons" }) do
				self.npcHandler.keywordHandler:addKeyword({ word }, OutfitModule.listOutfits, { module = self })
			end
		end
	end

	function OutfitModule:parseKeywords(data)
		local n = 1
		for outfit in string.gmatch(data, "[^;]+") do
			local keywords = {}
			for tmp in string.gmatch(outfit, "[^,]+") do
				table.insert(keywords, tmp)
			end

			if #keywords > 0 then
				local ret = NpcSystem.getParameter("outfit" .. n)
				if ret ~= nil then
					self:parseList(keywords, ret)
				else
					print(
						"[Warning - " .. getCreatureName(getNpcId()) .. "] NpcSystem:",
						"Missing 'outfit" .. n .. "' parameter, skipping..."
					)
				end
			else
				print(
					"[Warning - " .. getCreatureName(getNpcId()) .. "] NpcSystem:",
					"No keywords found for outfit set #" .. n .. ", skipping..."
				)
			end

			n = n + 1
		end
	end

	function OutfitModule:parseList(keywords, data)
		local outfit, items = nil, {}

		for list in string.gmatch(data, "[^;]+") do
			local a, b, c, d, e = nil, nil, nil, nil, 1

			for tmp in string.gmatch(list, "[^,]+") do
				if e == 1 then a = tmp
				elseif e == 2 then b = tmp
				elseif e == 3 then c = tmp
				elseif e == 4 then d = tmp
				else
					print(
						"[Warning - " .. getCreatureName(getNpcId()) .. "] NpcSystem:",
						"Unknown parameter found in outfit list while parsing "
							.. (outfit == nil and "outfit" or "item") .. ".",
						tmp,
						list
					)
				end
				e = e + 1
			end

			if outfit == nil then
				outfit = { tonumber(a), tonumber(b), getBooleanFromString(c), d }

			elseif a ~= nil then
				local tmp = tonumber(a)

				if (tmp ~= nil or tostring(a) == "money") and b ~= nil and c ~= nil then
					a = tmp or 20000
					tmp = tonumber(d)
					if tmp == nil then tmp = -1 end

					items[a] = { b, tmp, c }

				else
					print(
						"[Warning - " .. getCreatureName(getNpcId()) .. "] NpcSystem:",
						"Missing parameter(s) for outfit items.",
						b,
						c,
						d
					)
				end

			else
				print(
					"[Warning - " .. getCreatureName(getNpcId()) .. "] NpcSystem:",
					"Missing base parameter for outfit items.",
					a
				)
			end
		end

		if type(outfit) == "table" then
			local valid = true
			for i = 1, 2 do
				if outfit[i] == nil then
					valid = false
					break
				end
			end

			if valid and table.maxn(items) > 0 then
				self:addOutfit(keywords, outfit, items)
			else
				print(
					"[Warning - " .. getCreatureName(getNpcId()) .. "] NpcSystem:",
					"Invalid outfit, addon or empty items pool.",
					data
				)
			end
		end
	end

	function OutfitModule:addOutfit(keywords, outfit, items)
		table.insert(self.outfits, keywords[1])

		local parameters = {
			outfit = outfit[1],
			addon = outfit[2],
			premium = outfit[3],
			gender = nil,
			items = items,
			module = self,
		}

		if outfit[4] ~= nil then
			local tmp = string.lower(tostring(outfit[4]))
			if tmp == "male" or tmp == "1" then
				parameters.gender = 1
			elseif tmp == "female" or tmp == "0" then
				parameters.gender = 0
			end
		end

		for _, name in pairs(keywords) do
			local words = { name }

			local node = self.npcHandler.keywordHandler:addKeyword(words, OutfitModule.obtain, parameters)
			node:addChildKeywordNode(self.yesNode)
			node:addChildKeywordNode(self.noNode)
		end
	end

	function OutfitModule.obtain(cid, message, keywords, parameters, node)
		local module = parameters.module
		if not module.npcHandler:isFocused(cid) then
			return false
		end

		local itemsText = nil
		local size = table.maxn(parameters.items)
		local i = 0

		for k, v in pairs(parameters.items) do
			if v[1] ~= "storageset" then
				i = i + 1

				if itemsText ~= nil then
					if i == size then
						itemsText = itemsText .. " and "
					else
						itemsText = itemsText .. ", "
					end
				else
					itemsText = ""
				end

				if tonumber(v[1]) ~= nil and tonumber(v[1]) > 1 then
					itemsText = itemsText .. v[1] .. " "
				end

				itemsText = itemsText .. v[3]
			end
		end

		module.npcHandler:say(
			"Do you want " .. keywords[1] .. " " .. (parameters.addon == 0 and "outfit" or "addon") ..
			" for " .. itemsText .. "? {yes} or {no}?",
			cid
		)
		return true
	end

	function OutfitModule.onConfirm(cid, message, keywords, parameters, node)
		local module = parameters.module
		if not module.npcHandler:isFocused(cid) then
			return false
		end

		local parent = node:getParent():getParameters()

		if isPremium(cid) or not parent.premium then
			if not OUTFITMODULE_FUNCTION[2](cid, parent.outfit, parent.addon) then
				if parent.addon == 0 or OUTFITMODULE_FUNCTION[2](cid, parent.outfit) then
					if parent.gender == nil or parent.gender == getPlayerSex(cid) then

						local found = true
						for k, v in pairs(parent.items) do
							local tmp = tonumber(v[1])

							if tmp == nil then
								if v[1] == "storagecheck" then
									if getCreatureStorage(cid, k) < v[2] then
										found = false
									end

								elseif v[1] == "outfitid" then
									if not canPlayerWearOutfitId(cid, k, v[2]) then
										found = false
									end

								elseif v[1] == "outfit" then
									if not canPlayerWearOutfit(cid, k, v[2]) then
										found = false
									end

								else
									found = false
								end

							elseif k == 20000 then
								if getPlayerMoney(cid) < tmp then
									found = false
								end

							elseif getPlayerItemCount(cid, k, v[2]) < tmp then
								found = false
							end

							if not found then
								break
							end
						end

						if found then
							for k, v in pairs(parent.items) do
								if tonumber(v[1]) ~= nil then
									if k == 20000 then
										doPlayerRemoveMoney(cid, v[1], true, true)
									else
										doPlayerRemoveItem(cid, k, v[1], v[2])
									end

								elseif v[1] == "storageset" then
									doCreatureSetStorage(cid, k, v[2])
								end
							end

							module.npcHandler:say("It was a pleasure to dress you.", cid)
							OUTFITMODULE_FUNCTION[1](cid, parent.outfit, parent.addon)

						else
							module.npcHandler:say("You don't have these items!", cid)
						end

					else
						module.npcHandler:say(
							"Sorry, this " .. (parent.addon == 0 and "outfit" or "addon") ..
							" is not for your gender.",
							cid
						)
					end

				else
					module.npcHandler:say("I will not dress you with addon of outfit you cannot wear!", cid)
				end

			else
				module.npcHandler:say(
					"You already have this " .. (parent.addon == 0 and "outfit" or "addon") .. "!",
					cid
				)
			end

		else
			module.npcHandler:say("Sorry, I dress only premium players.", cid)
		end

		module.npcHandler:resetNpc(cid)
		return true
	end

	function OutfitModule.onDecline(cid, message, keywords, parameters, node)
		local module = parameters.module
		if not module.npcHandler:isFocused(cid) then
			return false
		end

		module.npcHandler:say(
			module.npcHandler:parseMessage(
				module.npcHandler:getMessage(MESSAGE_DECLINE),
				{ [TAG_PLAYERNAME] = getCreatureName(cid) }
			),
			cid
		)
		module.npcHandler:resetNpc(cid)
		return true
	end

	function OutfitModule.listOutfits(cid, message, keywords, parameters, node)
		local module = parameters.module
		if not module.npcHandler:isFocused(cid) then
			return false
		end

		local msg = nil
		local size = table.maxn(module.outfits)

		if size > 0 then
			for i, outfit in ipairs(module.outfits) do
				if msg ~= nil then
					if i == size then
						msg = msg .. " and "
					else
						msg = msg .. ", "
					end
				else
					msg = "I can dress you into "
				end

				msg = msg .. "{" .. outfit .. "}"
			end
		else
			msg = "Sorry, I have nothing to offer right now."
		end

		module.npcHandler:say(msg .. ".", cid)
		module.npcHandler:resetNpc(cid)
		return true
	end

	ShopModule = {
		npcHandler = nil,
		yesNode = nil,
		noNode = nil,
		noText = "",
		maxCount = 100,
		amount = 0,
	}

	Modules.parseableModules["module_shop"] = ShopModule

	function ShopModule:new()
		local obj = {}
		obj.amounts = {}
		setmetatable(obj, self)
		self.__index = self
		return obj
	end

	function ShopModule:parseParameters()
		local ret = NpcSystem.getParameter("shop_buyable")
		if ret ~= nil then
			self:parseBuyable(ret)
		end

		ret = NpcSystem.getParameter("shop_sellable")
		if ret ~= nil then
			self:parseSellable(ret)
		end

		ret = NpcSystem.getParameter("shop_buyable_containers")
		if ret ~= nil then
			self:parseBuyableContainers(ret)
		end
	end

	function ShopModule:parseBuyable(data)
		for item in string.gmatch(data, "[^;]+") do
			local i, name, itemid, cost, subType, realName = 1, nil, nil, nil, nil, nil

			for tmp in string.gmatch(item, "[^,]+") do
				if i == 1 then name = tmp
				elseif i == 2 then itemid = tonumber(tmp)
				elseif i == 3 then cost = tonumber(tmp)
				elseif i == 4 then subType = tonumber(tmp)
				elseif i == 5 then realName = tmp
				else
					print(
						"[Warning - " .. getCreatureName(getNpcId()) .. "] NpcSystem:",
						"Unknown parameter found in buyable items parameter.",
						tmp,
						item
					)
				end
				i = i + 1
			end

			if SHOPMODULE_MODE == SHOPMODULE_MODE_TRADE then
				if itemid ~= nil and cost ~= nil then
					if isItemFluidContainer(itemid) and subType == nil then
						print(
							"[Warning - " .. getCreatureName(getNpcId()) .. "] NpcSystem:",
							"SubType missing for parameter item:",
							item
						)
					else
						self:addBuyableItem(nil, itemid, cost, subType, realName)
					end
				else
					print(
						"[Warning - " .. getCreatureName(getNpcId()) .. "] NpcSystem:",
						"Parameter(s) missing for item:",
						itemid,
						cost
					)
				end

			elseif name ~= nil and itemid ~= nil and cost ~= nil then
				if isItemFluidContainer(itemid) and subType == nil then
					print(
						"[Warning - " .. getCreatureName(getNpcId()) .. "] NpcSystem:",
						"SubType missing for parameter item:",
						item
					)
				else
					self:addBuyableItem({ name }, itemid, cost, subType, realName)
				end

			else
				print(
					"[Warning - " .. getCreatureName(getNpcId()) .. "] NpcSystem:",
					"Parameter(s) missing for item:",
					name,
					itemid,
					cost
				)
			end
		end
	end

	function ShopModule:parseSellable(data)
		for item in string.gmatch(data, "[^;]+") do
			local i, name, itemid, cost, realName = 1, nil, nil, nil, nil

			for tmp in string.gmatch(item, "[^,]+") do
				if i == 1 then name = tmp
				elseif i == 2 then itemid = tonumber(tmp)
				elseif i == 3 then cost = tonumber(tmp)
				elseif i == 4 then realName = tmp
				else
					print(
						"[Warning - " .. getCreatureName(getNpcId()) .. "] NpcSystem:",
						"Unknown parameter found in sellable items parameter.",
						tmp,
						item
					)
				end
				i = i + 1
			end

			if SHOPMODULE_MODE == SHOPMODULE_MODE_TRADE then
				if itemid ~= nil and cost ~= nil then
					self:addSellableItem(nil, itemid, cost, realName)
				else
					print(
						"[Warning - " .. getCreatureName(getNpcId()) .. "] NpcSystem:",
						"Parameter(s) missing for item:",
						itemid,
						cost
					)
				end

			elseif name ~= nil and itemid ~= nil and cost ~= nil then
				self:addSellableItem({ name }, itemid, cost, realName)

			else
				print(
					"[Warning - " .. getCreatureName(getNpcId()) .. "] NpcSystem:",
					"Parameter(s) missing for item:",
					name,
					itemid,
					cost
				)
			end
		end
	end

	-- Parse a string contaning a set of buyable items.
	function ShopModule:parseBuyableContainers(data)
		for item in string.gmatch(data, "[^;]+") do
			local i, name, container, itemid, cost, subType, realName = 1, nil, nil, nil, nil, nil, nil

			for temp in string.gmatch(item, "[^,]+") do
				if i == 1 then
					name = temp
				elseif i == 2 then
					container = tonumber(temp)
				elseif i == 3 then
					itemid = tonumber(temp)
				elseif i == 4 then
					cost = tonumber(temp)
				elseif i == 5 then
					subType = tonumber(temp)
				elseif i == 6 then
					realName = temp
				else
					print(
						"[Warning - " .. getCreatureName(getNpcId()) .. "] NpcSystem:",
						"Unknown parameter found in buyable container parameter.",
						temp,
						item
					)
				end
				i = i + 1
			end

			if name ~= nil and container ~= nil and itemid ~= nil and cost ~= nil then
				if isItemFluidContainer(itemid) and subType == nil then
					print(
						"[Warning - " .. getCreatureName(getNpcId()) .. "] NpcSystem:",
						"SubType missing for parameter item:",
						item
					)
				else
					self:addBuyableItemContainer({ name }, container, itemid, cost, subType, realName)
				end
			else
				print(
					"[Warning - " .. getCreatureName(getNpcId()) .. "] NpcSystem:",
					"Parameter(s) missing for container:",
					name,
					container,
					itemid,
					cost
				)
			end
		end
	end

	function ShopModule:init(handler)
		self.npcHandler = handler
		self.yesNode = KeywordNode:new(SHOP_YESWORD, ShopModule.onConfirm, { module = self })
		self.noNode = KeywordNode:new(SHOP_NOWORD, ShopModule.onDecline, { module = self })

		self.noText = handler:getMessage(MESSAGE_DECLINE)

		if SHOPMODULE_MODE ~= SHOPMODULE_MODE_TALK then
			for _, word in pairs(SHOP_TRADEREQUEST) do
				local obj = { word }
				obj.callback = SHOP_TRADEREQUEST.callback or ShopModule.messageMatcher
				handler.keywordHandler:addKeyword(obj, ShopModule.requestTrade, { module = self })
			end
		end
	end

	function ShopModule.messageMatcher(keywords, message)
		for _, word in pairs(keywords) do
			if type(word) == "string"
				and string.find(message, word)
				and not string.find(message, "[%w+]" .. word)
				and not string.find(message, word .. "[%w+]") then
				return true
			end
		end
		return false
	end

	function ShopModule:reset(cid)
		if cid ~= nil then
			self.amounts[cid] = nil
		else
			self.amounts = {}
		end
	end

	function ShopModule:getCount(message)
		local ret, b, e = 1, string.find(message, PATTERN_COUNT)
		if b ~= nil and e ~= nil then
			ret = tonumber(string.sub(message, b, e))
		end
		return math.max(1, math.min(self.maxCount, ret))
	end

	function ShopModule:addBuyableItem(names, itemid, cost, subType, realName)
		if type(subType) == "string" and realName == nil then
			realName = subType
			subType = nil
		end

		local v = getItemInfo(itemid)

		if SHOPMODULE_MODE ~= SHOPMODULE_MODE_TALK then
			local item = {
				id = itemid,
				buy = cost,
				sell = 0,
				subType = tonumber(subType) or (v.charges > 0 and v.charges or 0),
				name = realName or v.name,
			}

			for i, shopItem in ipairs(self.npcHandler.shopItems) do
				if shopItem.id == item.id and (shopItem.subType == item.subType or shopItem.subType == 0) then
					if item.sell ~= shopItem.sell then
						item.sell = shopItem.sell
					end
					self.npcHandler.shopItems[i] = item
					item = nil
					break
				end
			end

			if item ~= nil then
				table.insert(self.npcHandler.shopItems, item)
			end
		end

		if names ~= nil and SHOPMODULE_MODE ~= SHOPMODULE_MODE_TRADE then
			local parameters = {
				itemid = itemid,
				cost = cost,
				eventType = SHOPMODULE_BUY_ITEM,
				module = self,
				realName = realName or v.name,
				subType = tonumber(subType) or (v.charges > 0 and v.charges or 1),
			}

			for _, name in pairs(names) do
				local keywords = { "buy", name }
				local node = self.npcHandler.keywordHandler:addKeyword(keywords, ShopModule.tradeItem, parameters)
				node:addChildKeywordNode(self.yesNode)
				node:addChildKeywordNode(self.noNode)
			end
		end
	end

	function ShopModule:addBuyableItemContainer(names, container, itemid, cost, subType, realName)
		if names ~= nil then
			local v = getItemInfo(itemid)
			local parameters = {
				container = container,
				itemid = itemid,
				cost = cost,
				eventType = SHOPMODULE_BUY_ITEM_CONTAINER,
				module = self,
				realName = realName or v.name,
				subType = tonumber(subType) or (v.charges > 0 and v.charges or 1),
			}

			for _, name in pairs(names) do
				local keywords = { "buy", name }
				local node = self.npcHandler.keywordHandler:addKeyword(keywords, ShopModule.tradeItem, parameters)
				node:addChildKeywordNode(self.yesNode)
				node:addChildKeywordNode(self.noNode)
			end
		end
	end

	function ShopModule:addSellableItem(names, itemid, cost, realName)
		local v = getItemInfo(itemid)

		if SHOPMODULE_MODE ~= SHOPMODULE_MODE_TALK then
			local item = {
				id = itemid,
				buy = 0,
				sell = cost,
				subType = ((v.charges > 0 and v.stackable) and v.charges or 0),
				name = realName or v.name,
			}

			for i, shopItem in ipairs(self.npcHandler.shopItems) do
				if shopItem.id == item.id and shopItem.subType == item.subType then
					if item.buy ~= shopItem.buy then
						item.buy = shopItem.buy
					end
					self.npcHandler.shopItems[i] = item
					item = nil
					break
				end
			end

			if item ~= nil then
				table.insert(self.npcHandler.shopItems, item)
			end
		end

		if names ~= nil and SHOPMODULE_MODE ~= SHOPMODULE_MODE_TRADE then
			local parameters = {
				itemid = itemid,
				cost = cost,
				eventType = SHOPMODULE_SELL_ITEM,
				module = self,
				realName = realName or v.name,
			}

			for _, name in pairs(names) do
				local keywords = { "sell", name }
				local node = self.npcHandler.keywordHandler:addKeyword(keywords, ShopModule.tradeItem, parameters)
				node:addChildKeywordNode(self.yesNode)
				node:addChildKeywordNode(self.noNode)
			end
		end
	end

	-- onModuleReset callback function. Calls ShopModule:reset()
	function ShopModule:callbackOnModuleReset(cid)
		self:reset(cid)
		return true
	end

	-- Callback onBuy() function. If you wish, you can change certain Npc to use your onBuy().
	function ShopModule:callbackOnBuy(cid, itemid, subType, amount, ignoreCap, inBackpacks)
		local shopItem = nil
		for _, item in ipairs(self.npcHandler.shopItems) do
			if item.id == itemid and item.subType == subType then
				shopItem = item
				break
			end
		end

		if shopItem == nil then
			print(
				"[Warning - " .. getCreatureName(getNpcId()) .. "] NpcSystem:",
				"ShopModule.onBuy - Item not found on shopItems list"
			)
			return false
		end

		if shopItem.buy == 0 then
			print(
				"[Warning - " .. getCreatureName(getNpcId()) .. "] NpcSystem:",
				"ShopModule.onBuy - Attempt to purchase an item which is only sellable"
			)
			return false
		end

		if amount <= 0 then
			print(
				"[Warning - " .. getCreatureName(getNpcId()) .. "] NpcSystem:",
				"ShopModule.onBuy - Attempt to purchase " .. amount .. " items"
			)
			return false
		end

		local subTypeBuy = shopItem.subType or 0
		local backpack = 1988
		local backpackPrice = 20
		local totalCost = amount * shopItem.buy

		local backpackCount = 0
		if inBackpacks then
			local containerUnits = isItemStackable(itemid) and math.ceil(amount / 100) or amount
			backpackCount = math.max(1, math.ceil(containerUnits / getContainerCapById(backpack)))
			totalCost = totalCost + (backpackCount * backpackPrice)
		end

		local parseInfo = {
			[TAG_PLAYERNAME] = getPlayerName(cid),
			[TAG_ITEMCOUNT] = amount,
			[TAG_TOTALCOST] = totalCost,
			[TAG_ITEMNAME] = shopItem.name,
		}
		if getPlayerMoney(cid) < totalCost then
			local msg = self.npcHandler:getMessage(MESSAGE_NEEDMONEY)
			doPlayerSendCancel(cid, self.npcHandler:parseMessage(msg, parseInfo))
			return false
		end

		local cfgDrop = getBooleanFromString(getConfigValue("shopDropOnNoCapacity"))
		if not cfgDrop and not ignoreCap and not inBackpacks and itemid ~= ITEM_PARCEL then
			local info = getItemInfo(itemid)
			if not info then
				doPlayerSendCancel(cid, "This item cannot be bought.")
				return false
			end

			local totalWeight = info.weight * amount / 100
			if getPlayerFreeCap(cid) < totalWeight then
				local msg = self.npcHandler:getMessage(MESSAGE_NEEDSPACE)
				doPlayerSendCancel(cid, self.npcHandler:parseMessage(msg, parseInfo))

				if self.npcHandler.conversationBehavior ~= CONVERSATION_DEFAULT then
					self.npcHandler.talkStart[cid] = os.time()
				else
					self.npcHandler.talkStart = os.time()
				end

				return false
			end
		end

		local a, b, deliveryError
		if inBackpacks or itemid == ITEM_PARCEL then
			a, b, deliveryError = doNpcSellItem(cid, itemid, amount, subTypeBuy,
				ignoreCap or cfgDrop, inBackpacks, backpack)
		else
			a = doNpcSellItemDrop(cid, itemid, subTypeBuy, amount)
		end
		b = b or 0
		local function chargeDelivered(cost)
			if doPlayerRemoveMoney(cid, cost, false, true) then
				return true
			end
			doPlayerSendCancel(cid, "Items were delivered, but payment could not be confirmed. Please contact an administrator.")
			print("[Error - ShopModule] Payment could not be confirmed after delivery for " .. getPlayerName(cid) .. ".")
			return false
		end

		if a < amount then
			parseInfo[TAG_ITEMCOUNT] = a
			if deliveryError == "prepare" then
				doPlayerSendCancel(cid, "The item could not be prepared for delivery.")
				print("[Warning - ShopModule] Failed to prepare item " .. itemid .. " for " .. getPlayerName(cid) .. ".")
			else
				local msgId = (a == 0) and MESSAGE_NEEDSPACE or MESSAGE_NEEDMORESPACE
				local msg = self.npcHandler:getMessage(msgId)
				doPlayerSendCancel(cid, self.npcHandler:parseMessage(msg, parseInfo))
			end

			if self.npcHandler.conversationBehavior ~= CONVERSATION_DEFAULT then
				self.npcHandler.talkStart[cid] = os.time()
			else
				self.npcHandler.talkStart = os.time()
			end

			if a > 0 then
				local deliveredBackpacks = inBackpacks and b or 0
				chargeDelivered((a * shopItem.buy) + (deliveredBackpacks * backpackPrice))
				return true
			end

			return false
		end

		if chargeDelivered(totalCost) then
			local msg = self.npcHandler:getMessage(MESSAGE_BOUGHT)
			doPlayerSendTextMessage(cid, MESSAGE_INFO_DESCR, self.npcHandler:parseMessage(msg, parseInfo))
		end

		if self.npcHandler.conversationBehavior ~= CONVERSATION_DEFAULT then
			self.npcHandler.talkStart[cid] = os.time()
		else
			self.npcHandler.talkStart = os.time()
		end

		return true
	end

	-- Callback onSell() function. If you wish, you can change certain Npc to use your onSell().
	function ShopModule:callbackOnSell(cid, itemid, subType, amount, ignoreEquipped, dummy)
		local shopItem = nil
		for _, item in ipairs(self.npcHandler.shopItems) do
			if item.id == itemid and item.subType == subType then
				shopItem = item
				break
			end
		end

		if shopItem == nil then
			print(
				"[Warning - " .. getCreatureName(getNpcId()) .. "] NpcSystem:",
				"ShopModule.onSell - Item not found on shopItems list"
			)
			return false
		end

		if shopItem.sell == 0 then
			print(
				"[Warning - " .. getCreatureName(getNpcId()) .. "] NpcSystem:",
				"ShopModule.onSell - Attempt to sell an item which is only buyable"
			)
			return false
		end

		local parseInfo = {
			[TAG_PLAYERNAME] = getPlayerName(cid),
			[TAG_ITEMCOUNT] = amount,
			[TAG_TOTALCOST] = amount * shopItem.sell,
			[TAG_ITEMNAME] = shopItem.name,
		}

		if subType < 1 or getItemInfo(itemid).stackable then
			subType = -1
		end

		local alwaysIgnoreEquipped = getConfigValue("alwaysIgnoreEquippedWhenSelling")
		local containerItem = isNpcTradeContainer(itemid)
		local sold = false

		if containerItem then
			amount = doPlayerRemoveEmptyContainers(cid, itemid, amount, subType,
				alwaysIgnoreEquipped or ignoreEquipped, true)
			sold = amount > 0
			if sold then
				parseInfo[TAG_ITEMCOUNT] = amount
				parseInfo[TAG_TOTALCOST] = amount * shopItem.sell
			end
		else
			for a = 1, amount do
				if doPlayerRemoveItem(cid, itemid, 1, subType, (alwaysIgnoreEquipped or ignoreEquipped)) then
					amount = a
					sold = true
				end
			end
		end

		if sold then
			local msg = self.npcHandler:getMessage(MESSAGE_SOLD)
			doPlayerSendTextMessage(cid, MESSAGE_INFO_DESCR, self.npcHandler:parseMessage(msg, parseInfo))

			doPlayerAddMoney(cid, amount * shopItem.sell)

			if self.npcHandler.conversationBehavior ~= CONVERSATION_DEFAULT then
				self.npcHandler.talkStart[cid] = os.time()
			else
				self.npcHandler.talkStart = os.time()
			end

			return true
		end

		if containerItem then
			doPlayerSendCancel(cid, "You do not have an empty container to sell.")
		else
			local msg = self.npcHandler:getMessage(MESSAGE_NEEDITEM)
			doPlayerSendCancel(cid, self.npcHandler:parseMessage(msg, parseInfo))
		end

		if self.npcHandler.conversationBehavior ~= CONVERSATION_DEFAULT then
			self.npcHandler.talkStart[cid] = os.time()
		else
			self.npcHandler.talkStart = os.time()
		end

		return false
	end

	-- Callback for requesting a trade window with the NPC.
	function ShopModule.requestTrade(cid, message, keywords, parameters, node)
		local module = parameters.module
		if not module.npcHandler:isFocused(cid) then
			if module.npcHandler.conversationBehavior == CONVERSATION_DEFAULT then
				if not module.npcHandler.queue:isInQueue(cid) then
					module.npcHandler.queue:push(cid)
				end

				local parseInfo = {
					[TAG_PLAYERNAME] = getPlayerName(cid),
					[TAG_QUEUESIZE] = module.npcHandler.queue:getSize()
				}
				local msg = module.npcHandler:parseMessage(
					module.npcHandler:getMessage(MESSAGE_PLACEDINQUEUE),
					parseInfo
				)
				module.npcHandler:say(msg)
			end
			return true
		end

		local shop = getShopOwner(cid)
		if shop and shop == getNpcId() then
			return true
		end

		if table.maxn(module.npcHandler.shopItems) == 0 then
			local parseInfo = { [TAG_PLAYERNAME] = getPlayerName(cid) }
			local msg = module.npcHandler:parseMessage(module.npcHandler:getMessage(MESSAGE_NOSHOP), parseInfo)

			module.npcHandler:say(msg, cid)
			return true
		end

		local parseInfo = { [TAG_PLAYERNAME] = getPlayerName(cid) }
		local msg = module.npcHandler:parseMessage(module.npcHandler:getMessage(MESSAGE_SENDTRADE), parseInfo)

		addEvent(
			openShopWindow,
			100,
			cid,
			module.npcHandler.shopItems,
			function(cid, itemid, subType, amount, ignoreCap, inBackpacks)
				return module.npcHandler:processModuleCallback(CALLBACK_ONBUY, cid, itemid, subType, amount, ignoreCap, inBackpacks)
			end,
			function(cid, itemid, subType, amount, ignoreCap, inBackpacks)
				return module.npcHandler:processModuleCallback(CALLBACK_ONSELL, cid, itemid, subType, amount, ignoreCap, inBackpacks)
			end
		)

		module.npcHandler:say(msg, cid)
		return true
	end

	-- onConfirm keyword callback function. Sells/buys the actual item.
	function ShopModule.onConfirm(cid, message, keywords, parameters, node)
		local module = parameters.module
		if not module.npcHandler:isFocused(cid) then
			return false
		end

		local amount = module.amounts[cid] or 0
		if amount <= 0 then
			return false
		end

		local parentParameters = node:getParent():getParameters()
		local parseInfo = {
			[TAG_PLAYERNAME] = getPlayerName(cid),
			[TAG_ITEMCOUNT] = amount,
			[TAG_TOTALCOST] = parentParameters.cost * amount,
			[TAG_ITEMNAME] = parentParameters.realName,
		}
		local function reportPurchase(ok, reason)
			if ok then
				local msg = module.npcHandler:getMessage(MESSAGE_ONBUY)
				module.npcHandler:say(module.npcHandler:parseMessage(msg, parseInfo), cid)
			elseif reason == "delivery" then
				module.npcHandler:say("Your payment was taken, but delivery could not be confirmed. Please contact an administrator.", cid)
			elseif reason == "payment" then
				module.npcHandler:say("Your payment could not be confirmed. Please contact an administrator if your balance changed.", cid)
			else
				local msg = module.npcHandler:getMessage(MESSAGE_MISSINGMONEY)
				module.npcHandler:say(module.npcHandler:parseMessage(msg, parseInfo), cid)
			end
		end

		if parentParameters.eventType == SHOPMODULE_SELL_ITEM then
			local ret = doPlayerSellItem(cid, parentParameters.itemid, amount, parentParameters.cost * amount)
			if ret then
				local msg = module.npcHandler:getMessage(MESSAGE_ONSELL)
				module.npcHandler:say(module.npcHandler:parseMessage(msg, parseInfo), cid)
			else
				local msg = module.npcHandler:getMessage(MESSAGE_MISSINGITEM)
				module.npcHandler:say(module.npcHandler:parseMessage(msg, parseInfo), cid)
			end

		elseif parentParameters.eventType == SHOPMODULE_BUY_ITEM then
			local ret, reason = doPlayerBuyItem(
				cid,
				parentParameters.itemid,
				amount,
				parentParameters.cost * amount,
				parentParameters.subType
			)

			reportPurchase(ret, reason)

		elseif parentParameters.eventType == SHOPMODULE_BUY_ITEM_CONTAINER then
			local ret, reason = doPlayerBuyItemContainer(
				cid,
				parentParameters.container,
				parentParameters.itemid,
				amount,
				parentParameters.cost * amount,
				parentParameters.subType
			)

			reportPurchase(ret, reason)
		end

		module.npcHandler:resetNpc(cid)
		return true
	end

	-- onDecline keyword callback function. Generally called when the player sais 'no' after wanting to buy an item.
	function ShopModule.onDecline(cid, message, keywords, parameters, node)
		local module = parameters.module
		if not module.npcHandler:isFocused(cid) then
			return false
		end

		local amount = module.amounts[cid] or 0

		local parentParameters = node:getParent():getParameters()
		local parseInfo = {
			[TAG_PLAYERNAME] = getPlayerName(cid),
			[TAG_ITEMCOUNT] = amount,
			[TAG_TOTALCOST] = parentParameters.cost * amount,
			[TAG_ITEMNAME] = parentParameters.realName,
		}

		local msg = module.npcHandler:parseMessage(module.noText, parseInfo)
		module.npcHandler:say(msg, cid)
		module.npcHandler:resetNpc(cid)
		return true
	end

	-- tradeItem callback function. Makes the npc say the message defined by MESSAGE_BUY or MESSAGE_SELL
	function ShopModule.tradeItem(cid, message, keywords, parameters, node)
		local module = parameters.module
		if not module.npcHandler:isFocused(cid) then
			return false
		end

		local count = module:getCount(message)
		module.amounts[cid] = count
		local parseInfo = {
			[TAG_PLAYERNAME] = getPlayerName(cid),
			[TAG_ITEMCOUNT] = count,
			[TAG_TOTALCOST] = parameters.cost * count,
			[TAG_ITEMNAME] = parameters.realName,
		}

		if parameters.eventType == SHOPMODULE_SELL_ITEM then
			local msg = module.npcHandler:getMessage(MESSAGE_SELL)
			module.npcHandler:say(module.npcHandler:parseMessage(msg, parseInfo), cid)

		elseif parameters.eventType == SHOPMODULE_BUY_ITEM then
			local msg = module.npcHandler:getMessage(MESSAGE_BUY)
			module.npcHandler:say(module.npcHandler:parseMessage(msg, parseInfo), cid)

		elseif parameters.eventType == SHOPMODULE_BUY_ITEM_CONTAINER then
			local msg = module.npcHandler:getMessage(MESSAGE_BUY)
			module.npcHandler:say(module.npcHandler:parseMessage(msg, parseInfo), cid)
		end

		return true
	end
end
