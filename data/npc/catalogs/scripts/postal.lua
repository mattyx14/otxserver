function npcSellPostalItem(cid, parcel)
	local price = parcel and 15 or 8
	if getPlayerMoney(cid) < price then
		selfSay("You do not have enough gold.", cid)
		return false
	end

	local item = doCreateItemEx(parcel and 2595 or 2597, 1)
	if not item then
		selfSay("I could not prepare your purchase. Please try again later.", cid)
		return false
	end
	if parcel then
		local label = doCreateItemEx(2599, 1)
		if not label or doAddContainerItemEx(item, label) ~= RETURNVALUE_NOERROR then
			selfSay("I could not prepare your parcel. Please try again later.", cid)
			return false
		end
	end
	if doPlayerAddItemEx(cid, item, false) ~= RETURNVALUE_NOERROR then
		selfSay("You need enough room and capacity for your purchase.", cid)
		return false
	end
	if not doPlayerRemoveMoney(cid, price, true, true) then
		if not doRemoveItem(item) then
			print("[Error - Mailman Maily] Could not recover unpaid postal item from " .. getPlayerName(cid) .. ".")
		end
		selfSay("The payment failed. Please contact an administrator if your money changed.", cid)
		return false
	end
	if parcel then
		selfSay("Here is your parcel with a label inside. Write the recipient and destination on the label before mailing it.", cid)
	else
		selfSay("Here is your letter. Write the recipient on the first line and the destination on the second before mailing it.", cid)
	end
	return true
end
