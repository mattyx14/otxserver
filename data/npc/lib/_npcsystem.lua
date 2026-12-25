-- Advanced NPC System (Created by Jiddo),
-- Modified by TheForgottenServer Team,
-- Modified by The OTX Server Team.

if NpcSystem == nil then
	if not dodirectory(getDataDir() .. "npc/lib/npcsystem") then
		error("Failed to load NPC system libraries.")
	end

	KEYWORD_BEHAVIOR = BEHAVIOR_NORMAL_EXTENDED
	FOCUS_GREETWORDS = { "hi", "hello" }
	FOCUS_FAREWELLWORDS = { "bye", "farewell" }
	SHOP_TRADEREQUEST = { "offer", "trade" }
	SHOP_YESWORD = { "yes" }
	SHOP_NOWORD = { "no" }
	PATTERN_COUNT = "%d+"
	NPCHANDLER_TALKDELAY = TALKDELAY_ONTHINK
	NPCHANDLER_CONVBEHAVIOR = CONVERSATION_PRIVATE

	TAG_PLAYERNAME = "|PLAYERNAME|"
	TAG_ITEMCOUNT = "|ITEMCOUNT|"
	TAG_TOTALCOST = "|TOTALCOST|"
	TAG_ITEMNAME = "|ITEMNAME|"
	TAG_QUEUESIZE = "|QUEUESIZE|"

	NpcSystem = {}

	function NpcSystem.getParameter(key)
		local ret = getNpcParameter(tostring(key))
		if (type(ret) == "number" and ret == 0) or ret == nil then
			return nil
		end
		return ret
	end

	function NpcSystem.parseParameters(npcHandler)
		local ret

		ret = NpcSystem.getParameter("message_greet")
		if ret then npcHandler:setMessage(MESSAGE_GREET, ret) end

		ret = NpcSystem.getParameter("message_farewell")
		if ret then npcHandler:setMessage(MESSAGE_FAREWELL, ret) end

		ret = NpcSystem.getParameter("message_decline")
		if ret then npcHandler:setMessage(MESSAGE_DECLINE, ret) end

		ret = NpcSystem.getParameter("message_sendtrade")
		if ret then npcHandler:setMessage(MESSAGE_SENDTRADE, ret) end

		ret = NpcSystem.getParameter("message_noshop")
		if ret then npcHandler:setMessage(MESSAGE_NOSHOP, ret) end

		ret = NpcSystem.getParameter("message_oncloseshop")
		if ret then npcHandler:setMessage(MESSAGE_ONCLOSESHOP, ret) end

		ret = NpcSystem.getParameter("message_onbuy")
		if ret then npcHandler:setMessage(MESSAGE_ONBUY, ret) end

		ret = NpcSystem.getParameter("message_onsell")
		if ret then npcHandler:setMessage(MESSAGE_ONSELL, ret) end

		ret = NpcSystem.getParameter("message_missingmoney")
		if ret then npcHandler:setMessage(MESSAGE_MISSINGMONEY, ret) end

		ret = NpcSystem.getParameter("message_needmoney")
		if ret then npcHandler:setMessage(MESSAGE_NEEDMONEY, ret) end

		ret = NpcSystem.getParameter("message_missingitem")
		if ret then npcHandler:setMessage(MESSAGE_MISSINGITEM, ret) end

		ret = NpcSystem.getParameter("message_needitem")
		if ret then npcHandler:setMessage(MESSAGE_NEEDITEM, ret) end

		ret = NpcSystem.getParameter("message_idletimeout")
		if ret then npcHandler:setMessage(MESSAGE_IDLETIMEOUT, ret) end

		ret = NpcSystem.getParameter("message_walkaway")
		if ret then npcHandler:setMessage(MESSAGE_WALKAWAY, ret) end

		ret = NpcSystem.getParameter("message_alreadyfocused")
		if ret then npcHandler:setMessage(MESSAGE_ALREADYFOCUSED, ret) end

		ret = NpcSystem.getParameter("message_placedinqueue")
		if ret then npcHandler:setMessage(MESSAGE_PLACEDINQUEUE, ret) end

		ret = NpcSystem.getParameter("message_buy")
		if ret then npcHandler:setMessage(MESSAGE_BUY, ret) end

		ret = NpcSystem.getParameter("message_sell")
		if ret then npcHandler:setMessage(MESSAGE_SELL, ret) end

		ret = NpcSystem.getParameter("message_bought")
		if ret then npcHandler:setMessage(MESSAGE_BOUGHT, ret) end

		ret = NpcSystem.getParameter("message_sold")
		if ret then npcHandler:setMessage(MESSAGE_SOLD, ret) end

		for parameter, module in pairs(Modules.parseableModules) do
			local ret = NpcSystem.getParameter(parameter)
			if ret ~= nil then
				local number = tonumber(ret)
				if number ~= nil and number ~= 0 then
					npcHandler:addModule(module:new())
				end
			end
		end
	end
end
