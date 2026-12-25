function onUse(cid, item, fromPosition, itemEx, toPosition)
	if itemEx.itemid == 5464 then
		doTransformItem(itemEx.uid, 5463)
		if getThing(itemEx.uid).itemid ~= 5463 then
			doPlayerSendDefaultCancel(cid, RETURNVALUE_NOTPOSSIBLE)
			return true
		end

		local cane = doCreateItemEx(5467, 1)
		if not cane or doTileAddItemEx(toPosition, cane) ~= RETURNVALUE_NOERROR then
			if cane and not doRemoveItem(cane) then
				print("[Error - scythe] Could not remove undelivered sugar cane " .. cane .. ".")
			end
			doTransformItem(itemEx.uid, 5464)
			if getThing(itemEx.uid).itemid ~= 5464 then
				print("[Error - scythe] Could not restore sugar cane " .. itemEx.uid .. ".")
			end
			doPlayerSendDefaultCancel(cid, RETURNVALUE_NOTPOSSIBLE)
			return true
		end

		doDecayItem(itemEx.uid)
		return true
	end

	return TOOLS.SCYTHE(cid, item, fromPosition, itemEx, toPosition, true)
end
