local config = {
	amount = 10,
}
function onUse(cid, item, fromPosition, itemEx, toPosition)
	local food = SPECIAL_FOODS[item.itemid]
	local ring = getPlayerSlotItem(cid, CONST_SLOT_RING)
	if food == nil then
		return false
	end

	if ring.itemid == 0 then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_SMALL, "You may want to equip a ring before eating this.")
		doSendMagicEffect(fromPosition, CONST_ME_POFF)
		return true
	end

	if getItemInfo(ring.itemid).showDuration then
		local capRequired, pFreeCap = (getItemInfo(ring.itemid).weight * config.amount / 100), getPlayerFreeCap(cid)

		if pFreeCap < capRequired then
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_SMALL, "You may want to free some capacity before doing this.")
			doSendMagicEffect(fromPosition, CONST_ME_POFF)
			return true
		end

		local delivered = 0
		for i = 1, config.amount do
			local copy = doCopyItem(ring)
			if not copy or copy.uid <= 0 or doPlayerAddItemEx(cid, copy.uid, true) ~= RETURNVALUE_NOERROR then
				if copy and copy.uid > 0 then
					doRemoveItem(copy.uid)
				end
				break
			end
			delivered = delivered + 1
		end
		if delivered == 0 then
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_SMALL, "The ring copies could not be delivered.")
			doSendMagicEffect(fromPosition, CONST_ME_POFF)
			return true
		elseif delivered < config.amount then
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_SMALL, "Only " .. delivered .. " ring copies could be delivered.")
		end
	else
		doPlayerSendTextMessage(
			cid,
			MESSAGE_STATUS_SMALL,
			"You may want to equip the correct type of ring before eating this."
		)
		doSendMagicEffect(fromPosition, CONST_ME_POFF)
		return true
	end

	doRemoveItem(item.uid, 1)
	doCreatureSay(cid, food, TALKTYPE_MONSTER)
	return true
end
