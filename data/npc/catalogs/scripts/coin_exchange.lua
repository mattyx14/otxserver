function npcExchangeCoins(cid, fromId, fromCount, toId, toCount, count)
	if type(count) ~= "number" or count < 1 or count > 100 or count ~= math.floor(count) then
		return false, "Enter a whole number from 1 to 100."
	end
	local available = getPlayerItemCount(cid, fromId)
	if type(available) ~= "number" then
		print("[Error - npcExchangeCoins] Could not count coins for " .. getPlayerName(cid) .. ".")
		return false, "I could not check your coins. Please contact an administrator."
	end
	if available < fromCount * count then
		return false, "You do not have enough of those coins."
	end
	local completed = 0
	for i = 1, count do
		local reward = doCreateItemEx(toId, toCount)
		local refund = doCreateItemEx(fromId, fromCount)
		if not reward or not refund then
			if reward then doRemoveItem(reward) end
			if refund then doRemoveItem(refund) end
			print("[Error - npcExchangeCoins] Could not prepare coin exchange for " .. getPlayerName(cid) .. ".")
			return false, "Coin exchange stopped after " .. completed .. " units. Please contact an administrator."
		end
		if not doPlayerRemoveItem(cid, fromId, fromCount) then
			doRemoveItem(reward)
			doRemoveItem(refund)
			return false, "Coin exchange stopped after " .. completed .. " units because the coins could not be removed."
		end
		if doPlayerAddItemEx(cid, reward, false) ~= RETURNVALUE_NOERROR then
			doRemoveItem(reward)
			if doPlayerAddItemEx(cid, refund, true) ~= RETURNVALUE_NOERROR then
				doRemoveItem(refund)
				print("[Error - npcExchangeCoins] Failed to return coins to " .. getPlayerName(cid) .. ".")
				return false, "Coin exchange stopped after " .. completed .. " units and a refund failed. Contact an administrator."
			end
			return false, "Coin exchange stopped after " .. completed .. " units. The last coins were returned; check your inventory and the ground."
		end
		doRemoveItem(refund)
		completed = completed + 1
	end
	return true, "Exchanged " .. completed .. " units."
end
