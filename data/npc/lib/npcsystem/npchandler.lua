-- Advanced NPC System (Created by Jiddo),
-- Modified by TheForgottenServer Team,
-- Modified by The OTX Server Team.

if NpcHandler == nil then
	-- Constant talkdelay behaviors.
	TALKDELAY_NONE = 0
	TALKDELAY_ONTHINK = 1
	TALKDELAY_EVENT = 2

	NPCHANDLER_TALKDELAY = TALKDELAY_ONTHINK

	-- Constant conversation behaviors.
	CONVERSATION_DEFAULT = 0
	CONVERSATION_PRIVATE = 1

	NPCHANDLER_CONVBEHAVIOR = NPCHANDLER_CONVBEHAVIOR or CONVERSATION_PRIVATE

	-- Constant indexes for defining default messages.
	MESSAGE_GREET = 1
	MESSAGE_FAREWELL = 2
	MESSAGE_BUY = 3
	MESSAGE_ONBUY = 4
	MESSAGE_BOUGHT = 5
	MESSAGE_SELL = 6
	MESSAGE_ONSELL = 7
	MESSAGE_SOLD = 8
	MESSAGE_MISSINGMONEY = 9
	MESSAGE_MISSINGITEM = 10
	MESSAGE_NEEDMONEY = 11
	MESSAGE_NEEDITEM = 12
	MESSAGE_NEEDSPACE = 13
	MESSAGE_NEEDMORESPACE = 14
	MESSAGE_IDLETIMEOUT = 15
	MESSAGE_WALKAWAY = 16
	MESSAGE_DECLINE = 17
	MESSAGE_SENDTRADE = 18
	MESSAGE_NOSHOP = 19
	MESSAGE_ONCLOSESHOP = 20
	MESSAGE_ALREADYFOCUSED = 21
	MESSAGE_PLACEDINQUEUE = 22

	-- Constant indexes for callback functions.
	CALLBACK_CREATURE_APPEAR = 1
	CALLBACK_CREATURE_DISAPPEAR = 2
	CALLBACK_CREATURE_SAY = 3
	CALLBACK_ONTHINK = 4
	CALLBACK_GREET = 5
	CALLBACK_FAREWELL = 6
	CALLBACK_MESSAGE_DEFAULT = 7
	CALLBACK_PLAYER_ENDTRADE = 8
	CALLBACK_PLAYER_CLOSECHANNEL = 9
	CALLBACK_ONBUY = 10
	CALLBACK_ONSELL = 11

	-- Additional module callback ids
	CALLBACK_MODULE_INIT = 12
	CALLBACK_MODULE_RESET = 13

	-- Constant strings defining the keywords to replace in the default messages.
	TAG_PLAYERNAME = "|PLAYERNAME|"
	TAG_ITEMCOUNT = "|ITEMCOUNT|"
	TAG_TOTALCOST = "|TOTALCOST|"
	TAG_ITEMNAME = "|ITEMNAME|"
	TAG_QUEUESIZE = "|QUEUESIZE|"

	NpcHandler = {
		keywordHandler = nil,
		focuses = nil,
		talkStart = nil,
		idleTime = 300,
		talkRadius = 4,
		talkDelayTime = 350,
		queue = nil,
		talkDelay = nil,
		callbackFunctions = nil,
		modules = nil,
		shopItems = nil,
		messages = {
			[MESSAGE_GREET] = "Welcome, |PLAYERNAME|! I have been expecting you.",
			[MESSAGE_FAREWELL] = "Good bye, |PLAYERNAME|!",
			[MESSAGE_BUY] = "Do you want to buy |ITEMCOUNT| |ITEMNAME| for |TOTALCOST| gold coins? {yes} or {no}?",
			[MESSAGE_ONBUY] = "It was a pleasure doing business with you.",
			[MESSAGE_BOUGHT] = "Bought |ITEMCOUNT|x |ITEMNAME| for |TOTALCOST| gold.",
			[MESSAGE_SELL] = "Do you want to sell |ITEMCOUNT| |ITEMNAME| for |TOTALCOST| gold coins? {yes} or {no}?",
			[MESSAGE_ONSELL] = "Thank you for this |ITEMNAME|, |PLAYERNAME|.",
			[MESSAGE_SOLD] = "Sold |ITEMCOUNT|x |ITEMNAME| for |TOTALCOST| gold.",
			[MESSAGE_MISSINGMONEY] = "Sorry, you don't have enough money.",
			[MESSAGE_MISSINGITEM] = "You don't even have that item, |PLAYERNAME|!",
			[MESSAGE_NEEDMONEY] = "You do not have enough money.",
			[MESSAGE_NEEDITEM] = "You do not have this object.",
			[MESSAGE_NEEDSPACE] = "You do not have enough capacity.",
			[MESSAGE_NEEDMORESPACE] = "You do not have enough capacity for all items.",
			[MESSAGE_IDLETIMEOUT] = "Next, please!",
			[MESSAGE_WALKAWAY] = "How rude!",
			[MESSAGE_DECLINE] = "Not good enough, is it... ?",
			[MESSAGE_SENDTRADE] = "Here's my offer, |PLAYERNAME|. Don't you like it?",
			[MESSAGE_NOSHOP] = "Sorry, I'm not offering anything.",
			[MESSAGE_ONCLOSESHOP] = "Thank you, come back when you want something more.",
			[MESSAGE_ALREADYFOCUSED] = "|PLAYERNAME|! I am already talking to you...",
			[MESSAGE_PLACEDINQUEUE] = "|PLAYERNAME|, please wait for your turn. There are |QUEUESIZE| customers before you.",
		},
	}

	function NpcHandler:new(keywordHandler)
		local obj = {}
		obj.messages = {}

		obj.keywordHandler = keywordHandler
		local conversation = getNpcParameter("conversation")
		obj.conversationBehavior = conversation and
			(string.lower(tostring(conversation)) == "private" and CONVERSATION_PRIVATE or CONVERSATION_DEFAULT) or
			NPCHANDLER_CONVBEHAVIOR

		if obj.conversationBehavior ~= CONVERSATION_DEFAULT then
			obj.focuses = {}
			obj.talkStart = {}
		else
			obj.queue = Queue:new(obj)
			obj.focuses = 0
			obj.talkStart = 0
		end

		obj.callbackFunctions = {}
		obj.modules = {}
		obj.talkDelay = {}
		obj.shopItems = {}

		setmetatable(obj.messages, self.messages)
		self.messages.__index = self.messages

		setmetatable(obj, self)
		self.__index = self
		return obj
	end

	-- Re-defines the maximum idle time allowed for a player when talking to this npc.
	function NpcHandler:setMaxIdleTime(newTime)
		self.idleTime = newTime
	end

	-- Attaches a new keyword handler to this npchandler
	function NpcHandler:setKeywordHandler(newHandler)
		self.keywordHandler = newHandler
	end

	-- Function used to change the focus of this npc.
	function NpcHandler:addFocus(newFocus)
		if not isCreature(newFocus) then
			return
		end

		if self.conversationBehavior ~= CONVERSATION_DEFAULT then
			if self:isFocused(newFocus, true) then
				return
			end

			table.insert(self.focuses, newFocus)
		else
			self.focuses = newFocus
		end

		self:updateFocus(true)
	end
	NpcHandler.changeFocus = NpcHandler.addFocus

	-- Function used to verify if npc is focused to certain player
	function NpcHandler:isFocused(focus, creatureCheck)
		local creatureCheck = creatureCheck or false

		if self.conversationBehavior ~= CONVERSATION_DEFAULT then
			for k, v in pairs(self.focuses) do
				if v == focus then
					if creatureCheck or isCreature(v) then
						return true
					end

					self:unsetFocus(focus, k)
					return false
				end
			end

			return false
		end

		if creatureCheck or isCreature(self.focuses) then
			return self.focuses == focus
		end

		self:changeFocus(0)
		return false
	end

	-- This function should be called on each onThink and makes sure the npc faces the player it is talking to.
	function NpcHandler:updateFocus(creatureCheck)
		local creatureCheck = creatureCheck or false

		if self.conversationBehavior ~= CONVERSATION_DEFAULT then
			for _, focus in pairs(self.focuses) do
				if creatureCheck or isCreature(focus) then
					doNpcSetCreatureFocus(focus)
					return
				end
			end
		elseif creatureCheck or isCreature(self.focuses) then
			doNpcSetCreatureFocus(self.focuses)
			return
		end

		doNpcSetCreatureFocus(0)
	end

	-- Used when the npc should un-focus the player.
	function NpcHandler:releaseFocus(focus)
		if self.conversationBehavior ~= CONVERSATION_DEFAULT then
			if not self:isFocused(focus) then
				return
			end

			local pos = nil
			for k, v in pairs(self.focuses) do
				if v == focus then
					pos = k
				end
			end

			if pos ~= nil then
				closeShopWindow(focus)
				self:unsetFocus(focus, pos)
			end
		elseif self.focuses == focus then
			if isCreature(focus) then
				closeShopWindow(focus)
			end

			self:changeFocus(0)
		end
	end

	-- Internal un-focusing function, beware using!
	function NpcHandler:unsetFocus(focus, pos)
		if type(self.focuses) ~= "table" or pos == nil or self.focuses[pos] == nil then
			return
		end

		table.remove(self.focuses, pos)
		self.talkStart[focus] = nil
		self:updateFocus()
	end

	-- Returns the callback function with the specified id or nil if no such callback function exists.
	function NpcHandler:getCallback(id)
		local ret = nil
		if self.callbackFunctions ~= nil then
			ret = self.callbackFunctions[id]
		end
		return ret
	end

	-- Changes the callback function for the given id to callback.
	function NpcHandler:setCallback(id, callback)
		if self.callbackFunctions ~= nil then
			self.callbackFunctions[id] = callback
		end
	end

	-- Adds a module to this npchandler and inits it.
	function NpcHandler:addModule(module)
		if self.modules == nil or module == nil then
			return false
		end

		module:init(self)

		if module.parseParameters ~= nil then
			module:parseParameters()
		end

		table.insert(self.modules, module)
		return true
	end

	-- Calls the callback function represented by id for all modules added to this npchandler with the given arguments.
	function NpcHandler:processModuleCallback(id, ...)
		local ret = true

		for _, module in pairs(self.modules) do
			local tmpRet = true

			if id == CALLBACK_CREATURE_APPEAR and module.callbackOnCreatureAppear ~= nil then
				tmpRet = module:callbackOnCreatureAppear(...)
			elseif id == CALLBACK_CREATURE_DISAPPEAR and module.callbackOnCreatureDisappear ~= nil then
				tmpRet = module:callbackOnCreatureDisappear(...)
			elseif id == CALLBACK_CREATURE_SAY and module.callbackOnCreatureSay ~= nil then
				tmpRet = module:callbackOnCreatureSay(...)
			elseif id == CALLBACK_PLAYER_ENDTRADE and module.callbackOnPlayerEndTrade ~= nil then
				tmpRet = module:callbackOnPlayerEndTrade(...)
			elseif id == CALLBACK_PLAYER_CLOSECHANNEL and module.callbackOnPlayerCloseChannel ~= nil then
				tmpRet = module:callbackOnPlayerCloseChannel(...)
			elseif id == CALLBACK_ONBUY and module.callbackOnBuy ~= nil then
				tmpRet = module:callbackOnBuy(...)
			elseif id == CALLBACK_ONSELL and module.callbackOnSell ~= nil then
				tmpRet = module:callbackOnSell(...)
			elseif id == CALLBACK_ONTHINK and module.callbackOnThink ~= nil then
				tmpRet = module:callbackOnThink(...)
			elseif id == CALLBACK_GREET and module.callbackOnGreet ~= nil then
				tmpRet = module:callbackOnGreet(...)
			elseif id == CALLBACK_FAREWELL and module.callbackOnFarewell ~= nil then
				tmpRet = module:callbackOnFarewell(...)
			elseif id == CALLBACK_MESSAGE_DEFAULT and module.callbackOnMessageDefault ~= nil then
				tmpRet = module:callbackOnMessageDefault(...)
			elseif id == CALLBACK_MODULE_RESET and module.callbackOnModuleReset ~= nil then
				tmpRet = module:callbackOnModuleReset(...)
			end
			if not tmpRet then
				ret = false
				break
			end
		end

		return ret
	end

	-- Returns the message represented by id.
	function NpcHandler:getMessage(id)
		local ret = nil
		if self.messages ~= nil then
			ret = self.messages[id]
		end
		return ret
	end

	-- Changes the default response message with the specified id to newMessage.
	function NpcHandler:setMessage(id, newMessage)
		if self.messages ~= nil then
			self.messages[id] = newMessage
		end
	end

	-- Translates all message tags found in msg using parseInfo
	function NpcHandler:parseMessage(msg, parseInfo)
		for search, replace in pairs(parseInfo) do
			if replace ~= nil then
				msg = msg:gsub(search, replace)
			end
		end
		return msg
	end

	-- Makes sure the npc un-focuses the currently focused player
	function NpcHandler:unGreet(cid)
		if not self:isFocused(cid) then
			return
		end

		local callback = self:getCallback(CALLBACK_FAREWELL)
		if callback == nil or callback(cid) then
			if self:processModuleCallback(CALLBACK_FAREWELL) then
				local msg = self:getMessage(MESSAGE_FAREWELL)
				msg = self:parseMessage(msg, { [TAG_PLAYERNAME] = getPlayerName(cid) or -1 })

				self:resetNpc(cid)

				if self.conversationBehavior ~= CONVERSATION_DEFAULT then
					self:say(msg, cid, 0, true)
				else
					self:say(msg)
				end

				self:releaseFocus(cid)
				if self.queue ~= nil then
					self.queue:greetNext()
				end
			end
		end
	end

	-- Greets a new player.
	function NpcHandler:greet(cid)
		local callback = self:getCallback(CALLBACK_GREET)
		if callback == nil or callback(cid) then
			if self:processModuleCallback(CALLBACK_GREET, cid) then
				local msg = self:getMessage(MESSAGE_GREET)
				msg = self:parseMessage(msg, { [TAG_PLAYERNAME] = getCreatureName(cid) })

				self:addFocus(cid)

				if self.conversationBehavior ~= CONVERSATION_DEFAULT then
					self:say(msg, cid, 0, true)
				else
					self:say(msg)
				end
			end
		end
	end

	-- Handles onCreatureAppear events.
	function NpcHandler:onCreatureAppear(cid)
		local callback = self:getCallback(CALLBACK_CREATURE_APPEAR)
		if callback == nil or callback(cid) then
			self:processModuleCallback(CALLBACK_CREATURE_APPEAR, cid)
		end
	end

	-- Handles onCreatureDisappear events.
	function NpcHandler:onCreatureDisappear(cid)
		local callback = self:getCallback(CALLBACK_CREATURE_DISAPPEAR)
		if callback == nil or callback(cid) then
			if self:processModuleCallback(CALLBACK_CREATURE_DISAPPEAR, cid) then
				if self:isFocused(cid) then
					self:unGreet(cid)
				end
			end
		end
	end

	-- Handles onCreatureSay events.
	function NpcHandler:onCreatureSay(cid, class, msg)
		local callback = self:getCallback(CALLBACK_CREATURE_SAY)
		if callback == nil or callback(cid, class, msg) then
			if self:processModuleCallback(CALLBACK_CREATURE_SAY, cid, class, msg) then

				if not self:isInRange(cid) then
					return
				end

				if self.keywordHandler ~= nil then
					if
						(
							self:isFocused(cid)
							and (class == TALKTYPE_PRIVATE_PN or self.conversationBehavior == CONVERSATION_DEFAULT)
						)
						or not self:isFocused(cid)
					then
						local ret = self.keywordHandler:processMessage(cid, msg)

						if not ret then
							local callback = self:getCallback(CALLBACK_MESSAGE_DEFAULT)
							if callback ~= nil and callback(cid, class, msg) then
								if self.conversationBehavior ~= CONVERSATION_DEFAULT then
									self.talkStart[cid] = os.time()
								else
									self.talkStart = os.time()
								end
							end
						elseif self.conversationBehavior ~= CONVERSATION_DEFAULT then
							self.talkStart[cid] = os.time()
						else
							self.talkStart = os.time()
						end
					end
				end
			end
		end
	end

	-- Handles onPlayerEndTrade events. If you wish to handle this yourself, use the CALLBACK_PLAYER_ENDTRADE callback.
	function NpcHandler:onPlayerEndTrade(cid)
		local callback = self:getCallback(CALLBACK_PLAYER_ENDTRADE)
		if callback == nil or callback(cid) then
			if self:processModuleCallback(CALLBACK_PLAYER_ENDTRADE, cid) then
				if self:isFocused(cid) then
					local parseInfo = { [TAG_PLAYERNAME] = getPlayerName(cid) }
					local msg = self:parseMessage(self:getMessage(MESSAGE_ONCLOSESHOP), parseInfo)
					self:say(msg, cid)
				end
			end
		end
	end

	-- Handles onPlayerCloseChannel events. If you wish to handle this yourself, use the CALLBACK_PLAYER_CLOSECHANNEL callback.
	function NpcHandler:onPlayerCloseChannel(cid)
		local callback = self:getCallback(CALLBACK_PLAYER_CLOSECHANNEL)
		if callback == nil or callback(cid) then
			if self:processModuleCallback(CALLBACK_PLAYER_CLOSECHANNEL, cid) then
				if self:isFocused(cid) then
					self:unGreet(cid)
				end
			end
		end
	end

	-- Handles onBuy events. If you wish to handle this yourself, use the CALLBACK_ONBUY callback.
	function NpcHandler:onBuy(cid, itemid, subType, amount, ignoreCap, inBackpacks)
		local callback = self:getCallback(CALLBACK_ONBUY)

		local callbackRet = (callback == nil) or callback(cid, itemid, subType, amount, ignoreCap, inBackpacks)

		if callbackRet then
			local moduleRet = self:processModuleCallback(CALLBACK_ONBUY, cid, itemid, subType, amount, ignoreCap, inBackpacks)
			return moduleRet
		else
			return false
		end
	end

	-- Handles onSell events. If you wish to handle this yourself, use the CALLBACK_ONSELL callback.
	function NpcHandler:onSell(cid, itemid, subType, amount, ignoreCap, inBackpacks)
		local callback = self:getCallback(CALLBACK_ONSELL)
		if callback == nil or callback(cid, itemid, subType, amount, ignoreCap, inBackpacks) then
			return self:processModuleCallback(CALLBACK_ONSELL, cid, itemid, subType, amount, ignoreCap, inBackpacks)
		end
		return false
	end

	-- Handles onThink events. If you wish to handle this yourself, please use the CALLBACK_ONTHINK callback.
	function NpcHandler:onThink()
		local callback = self:getCallback(CALLBACK_ONTHINK)
		if callback == nil or callback() then

			for i, speech in pairs(self.talkDelay) do
				if (speech.cid == nil or speech.cid == 0) and speech.time ~= nil and speech.message ~= nil then
					if os.mtime() >= speech.time then
						selfSay(speech.message)
						self.talkDelay[i] = nil
					end

				elseif isCreature(speech.cid)
					and speech.start ~= nil
					and speech.time ~= nil
					and speech.message ~= nil
				then
					if os.mtime() >= speech.time then
						local talkStart = (
							self.conversationBehavior ~= CONVERSATION_DEFAULT and self.talkStart[speech.cid]
							or self.talkStart
						)

						if speech.force or (self:isFocused(speech.cid) and talkStart == speech.start) then
							if self.conversationBehavior ~= CONVERSATION_DEFAULT then
								selfSay(speech.message, speech.cid)
							else
								selfSay(speech.message)
							end
						end

						self.talkDelay[i] = nil
					end

				else
					self.talkDelay[i] = nil
				end
			end

			if self:processModuleCallback(CALLBACK_ONTHINK) then
				if self.conversationBehavior ~= CONVERSATION_DEFAULT then
					for _, focus in pairs(self.focuses) do
						if focus ~= nil then
							if not self:isInRange(focus) then
								self:onWalkAway(focus)

							elseif (os.time() - self.talkStart[focus]) > self.idleTime then
								self:unGreet(focus)

							else
								self:updateFocus()
							end
						end
					end

				elseif self.focuses ~= 0 then
					if not self:isInRange(self.focuses) then
						self:onWalkAway(self.focuses)

					elseif (os.time() - self.talkStart) > self.idleTime then
						self:unGreet(self.focuses)

					else
						self:updateFocus()
					end
				end
			end
		end
	end

	-- Tries to greet the player with the given cid.
	function NpcHandler:onGreet(cid)
		if self:isInRange(cid) then
					if self.conversationBehavior == CONVERSATION_PRIVATE then
				if not self:isFocused(cid) then
					self:greet(cid)
					return
				end

					elseif self.conversationBehavior == CONVERSATION_DEFAULT then
				if self.focuses == 0 then
					self:greet(cid)

				elseif self.focuses == cid then
					local msg = self:getMessage(MESSAGE_ALREADYFOCUSED)
					local parseInfo = { [TAG_PLAYERNAME] = getCreatureName(cid) }
					msg = self:parseMessage(msg, parseInfo)
					self:say(msg)

				else
					if not self.queue:isInQueue(cid) then
						self.queue:push(cid)
					end

					local msg = self:getMessage(MESSAGE_PLACEDINQUEUE)
					local parseInfo = {
						[TAG_PLAYERNAME] = getCreatureName(cid),
						[TAG_QUEUESIZE] = self.queue:getSize()
					}
					msg = self:parseMessage(msg, parseInfo)
					self:say(msg)
				end
			end
		end
	end

	-- Simply calls the underlying unGreet function.
	function NpcHandler:onFarewell(cid)
		self:unGreet(cid)
	end

	-- Should be called on this npc's focus if the distance to focus is greater then talkRadius.
	function NpcHandler:onWalkAway(cid)
		if self:isFocused(cid) then
			local callback = self:getCallback(CALLBACK_CREATURE_DISAPPEAR)
			if callback == nil or callback(cid) then
				if self:processModuleCallback(CALLBACK_CREATURE_DISAPPEAR, cid) then
					local msg = self:getMessage(MESSAGE_WALKAWAY)
					self:resetNpc(cid)
					self:say(self:parseMessage(msg, { [TAG_PLAYERNAME] = getPlayerName(cid) or -1 }))
					self:releaseFocus(cid)
					if self.queue ~= nil then
						self.queue:greetNext()
					end
				end
			end
		end
	end

	-- Returns true if cid is within the talkRadius of this npc.
	function NpcHandler:isInRange(cid)
		if not isPlayer(cid) then
			return false
		end

		local distance = getNpcDistanceTo(cid) or -1
		return distance ~= -1 and distance <= self.talkRadius
	end

	-- Resets the npc into it's initial state (in regard of the keywordhandler).
	function NpcHandler:resetNpc(cid)
		if self:processModuleCallback(CALLBACK_MODULE_RESET, cid) then
			self.keywordHandler:reset(cid)
		end
	end

	-- Makes the npc represented by this instance of NpcHandler say something.
	function NpcHandler:say(message, focus, delay, force)
		local delay = delay or 0

		if NPCHANDLER_TALKDELAY == TALKDELAY_NONE or delay <= 0 then
			if self.conversationBehavior ~= CONVERSATION_DEFAULT then
				selfSay(message, focus)
			else
				selfSay(message)
			end
			return
		end

		table.insert(self.talkDelay, {
			id = getNpcId(),
			cid = focus,
			message = message,
			time = os.mtime() + (delay and delay or self.talkDelayTime),
			start = os.time(),
			force = force or false,
		})
	end
end
