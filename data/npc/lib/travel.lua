function npcTravelWithFare(cid, destination, fare)
	if isPlayerPzLocked(cid) then
		return false, "You cannot travel while in combat."
	end
	if not getTileInfo(destination) then
		return false, "Sorry, that destination is unavailable."
	end
	if not doPlayerRemoveMoney(cid, fare, true, true) then
		return false, "Sorry, you don't have enough gold."
	end
	if doTeleportThing(cid, destination) then
		return true, "Safe travels."
	end

	if getBooleanFromString(getConfigInfo("bankSystem")) then
		local balance = getPlayerBalance(cid)
		if type(balance) == "number" and doPlayerSetBalance(cid, balance + fare) then
			return false, "The trip failed. Your fare was refunded to your bank account."
		end
		print("[Error - " .. getNpcName() .. "] Failed to refund travel fare for " .. getPlayerName(cid) .. ".")
		return false, "The trip and refund failed. Please contact an administrator."
	end

	local money = getPlayerMoney(cid)
	local refunded = type(money) == "number" and doPlayerAddMoney(cid, fare)
	local newMoney = refunded and getPlayerMoney(cid)
	if type(newMoney) == "number" and newMoney >= money + fare then
		return false, "The trip failed. Your fare was refunded."
	end
	print("[Error - " .. getNpcName() .. "] Could not verify travel fare refund for " .. getPlayerName(cid) .. ".")
	return false, "The trip failed. Check your inventory and the ground for your refund; contact an administrator if it is missing."
end