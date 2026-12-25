function onUse(cid, item, fromPosition, itemEx, toPosition)
	if not doRemoveItem(item.uid, 1) then
		doPlayerSendDefaultCancel(cid, RETURNVALUE_NOTPOSSIBLE)
		return true
	end

	local position = fromPosition.x == CONTAINER_POSITION and getThingPosition(cid) or fromPosition
	doSendMagicEffect(position, CONST_ME_EXPLOSIONAREA)
	doCreatureSay(cid, "KABOOOOOOOOOOM!", TALKTYPE_MONSTER)
	return true
end
