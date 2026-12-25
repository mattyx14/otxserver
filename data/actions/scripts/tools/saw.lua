function onUse(cid, item, fromPosition, itemEx, toPosition)
	if itemEx.itemid ~= 5901 then
		return false
	end

	if exchangeActionIngredient(cid, itemEx, 10033) then
		local position = toPosition.x == CONTAINER_POSITION and getThingPosition(cid) or toPosition
		doSendMagicEffect(position, CONST_ME_POFF)
	end
	return true
end