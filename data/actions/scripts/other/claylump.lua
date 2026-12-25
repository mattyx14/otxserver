function onUse(cid, item, fromPosition, itemEx, toPosition)
	local roll = math.random(1, 10000)
	local statue
	if roll <= 110 then
		statue = 11342
	elseif roll <= 1052 then
		statue = 11341
	elseif roll <= 3538 then
		statue = 11340
	else
		if not doRemoveItem(item.uid, 1) then
			doPlayerSendDefaultCancel(cid, RETURNVALUE_NOTPOSSIBLE)
			return true
		end
		doCreatureSay(cid, "The clay falls apart.", TALKTYPE_MONSTER)
	end

	if statue then
		if not doTransformItem(item.uid, statue) then
			doPlayerSendDefaultCancel(cid, RETURNVALUE_NOTPOSSIBLE)
			return true
		end
		doItemSetAttribute(item.uid, "description", "It was made by " .. getPlayerName(cid) .. ".")
	end

	local position = fromPosition.x == CONTAINER_POSITION and getThingPosition(cid) or fromPosition
	doSendMagicEffect(position, CONST_ME_POFF)
	return true
end