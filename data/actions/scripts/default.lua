function onUse(cid, item, fromPosition, itemEx, toPosition)
	local info = getItemInfo(item.itemid)
	if info.isDoor and info.primaryType ~= "tables" and not isWindow(item.itemid) then
		return doUseDoor(cid, item, fromPosition, itemEx, toPosition)
	end

	if info.weaponType == WEAPON_SWORD or info.weaponType == WEAPON_CLUB or info.weaponType == WEAPON_AXE then
		return destroyItem(cid, itemEx, toPosition)
	end

	return false
end
