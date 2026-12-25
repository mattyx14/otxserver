function onUse(cid, item, fromPosition, itemEx, toPosition)
	if itemEx.itemid ~= 5554 then
		return false
	end

	if math.random(10) ~= 1 then
		doCreatureSay(cid, "The golden fish escaped.", TALKTYPE_MONSTER)
		return true
	end

	if not doTransformItem(item.uid, 5929) then
		doPlayerSendDefaultCancel(cid, RETURNVALUE_NOTPOSSIBLE)
		return true
	end
	doCreatureSay(cid, "You catch a golden fish in the bowl.", TALKTYPE_MONSTER)
	doSendMagicEffect(toPosition, CONST_ME_MAGIC_BLUE)
	return true
end