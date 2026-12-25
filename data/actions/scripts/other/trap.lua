local TRAP_TRANSFORMS = { [2578] = 2579, [2579] = 2578 }

function onUse(cid, item, fromPosition, itemEx, toPosition)
	local target = TRAP_TRANSFORMS[item.itemid]
	if not target then
		return false
	end

	if not doTransformItem(item.uid, target) then
		doPlayerSendDefaultCancel(cid, RETURNVALUE_NOTPOSSIBLE)
		return true
	end
	if item.itemid == 2578 then
		doDecayItem(item.uid)
	else
		local position = fromPosition.x == CONTAINER_POSITION and getThingPosition(cid) or fromPosition
		doSendMagicEffect(position, CONST_ME_POFF)
	end
	return true
end