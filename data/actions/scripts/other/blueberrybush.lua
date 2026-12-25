function onUse(cid, item, fromPosition, itemEx, toPosition)
	if fromPosition.x == CONTAINER_POSITION then
		doPlayerSendDefaultCancel(cid, RETURNVALUE_NOTPOSSIBLE)
		return true
	end

	if not doTransformItem(item.uid, 2786) or getThing(item.uid).itemid ~= 2786 then
		doPlayerSendDefaultCancel(cid, RETURNVALUE_NOTPOSSIBLE)
		return true
	end

	if not doCreateItem(2677, 3, fromPosition) then
		if not doTransformItem(item.uid, 2785) or getThing(item.uid).itemid ~= 2785 then
			print("[Error - blueberrybush] Could not restore bush " .. item.uid .. " after creating blueberries failed.")
			if getThing(item.uid).itemid == 2786 and not doDecayItem(item.uid) then
				print("[Error - blueberrybush] Could not start decay for bush " .. item.uid .. ".")
			end
		end
		doPlayerSendDefaultCancel(cid, RETURNVALUE_NOTPOSSIBLE)
		return true
	end

	if not doDecayItem(item.uid) then
		print("[Error - blueberrybush] Could not start decay for bush " .. item.uid .. ".")
		doPlayerSendDefaultCancel(cid, RETURNVALUE_NOTPOSSIBLE)
	end
	return true
end
