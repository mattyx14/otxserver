function onUse(cid, item, fromPosition, itemEx, toPosition)
	if item.aid > 0 and itemEx.aid > 0 then
		if isPlayerPzLocked(cid) and getTileInfo(toPosition).protection then
			doPlayerSendDefaultCancel(cid, RETURNVALUE_ACTIONNOTPERMITTEDINPROTECTIONZONE)
			return true
		end

		local targetInfo = getItemInfo(itemEx.itemid)
		local doors = targetInfo and targetInfo.transformUseTo or 0

		if doors ~= 0 then
			if item.actionid ~= itemEx.actionid then
				doPlayerSendCancel(cid, "The key does not match.")
			else
				doTransformItem(itemEx.uid, doors)
			end

			return true
		end
	end

	return false
end
