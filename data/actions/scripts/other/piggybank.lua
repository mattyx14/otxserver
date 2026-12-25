function onUse(cid, item, fromPosition, itemEx, toPosition)
	local isGold = math.random(1, 6) == 1
	local rewardId = isGold and ITEM_GOLD_COIN or ITEM_PLATINUM_COIN
	local reward = doCreateItemEx(rewardId, 1)
	if doPlayerAddItemEx(cid, reward, true) ~= RETURNVALUE_NOERROR then
		doRemoveItem(reward)
		return true
	end

	if isGold then
		doSendMagicEffect(fromPosition, CONST_ME_POFF)
		doTransformItem(item.uid, 2115)
	else
		doSendMagicEffect(fromPosition, CONST_ME_SOUND_YELLOW)
	end
	return true
end
