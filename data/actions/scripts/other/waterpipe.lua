function onUse(cid, item, fromPosition, itemEx, toPosition)
	local position = fromPosition.x == CONTAINER_POSITION and getThingPosition(cid) or fromPosition
	doSendMagicEffect(position, CONST_ME_POFF)
	return true
end