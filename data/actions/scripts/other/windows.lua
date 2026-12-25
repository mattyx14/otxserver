function onUse(cid, item, fromPosition, itemEx, toPosition)
	if not isWindow(item.itemid) then
		return false
	end

	local window = windowTransforms[item.itemid]
	if not window then
		return false
	end

	local house, position = getHouseFromPos(fromPosition), fromPosition
	if not house then
		position.y = position.y - 1
		house = getHouseFromPos(position)
		if not house then
			position.y = position.y + 1
			position.x = position.x - 1
			house = getHouseFromPos(position)
		end
	end

	if
		house
		and getHouseFromPos(getThingPosition(cid)) ~= house
		and not getPlayerCustomFlagValue(cid, PLAYERCUSTOMFLAG_GAMEMASTERPRIVILEGES)
	then
		return false
	end

	doTransformItem(item.uid, window)
	return true
end
