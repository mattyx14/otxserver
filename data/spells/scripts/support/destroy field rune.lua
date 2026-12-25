UNREMOVABLE_FIELDS =
	{ ITEM_MAGICWALL, ITEM_MAGICWALL_STATIC, ITEM_WILDGROWTH, ITEM_MAGICWALL_SAFE, ITEM_WILDGROWTH_SAFE,
		ITEM_SMOKE, ITEM_SEARING_FIRE1, ITEM_SEARING_FIRE2, ITEM_ASHES,
		ITEM_FLAME_OF_LIFE1, ITEM_FLAME_OF_LIFE2, ITEM_FLAME_OF_LIFE3,
		ITEM_FLAME_OF_LIFE4, ITEM_FLAME_OF_LIFE5, ITEM_FLAME_OF_LIFE6,
		ITEM_FLAME_OF_LIFE7, ITEM_FLAME_OF_LIFE8, ITEM_FLAME_OF_LIFE9 }

local function doRemoveField(cid, pos)
	local field = getTileItemByType(pos, ITEM_TYPE_MAGICFIELD)
	if field.uid > 0 and not isInArray(UNREMOVABLE_FIELDS, field.itemid) then
		doRemoveItem(field.uid)
		doSendMagicEffect(pos, CONST_ME_POFF)
		return true
	end

	doPlayerSendDefaultCancel(cid, RETURNVALUE_NOTPOSSIBLE)
	doSendMagicEffect(getThingPosition(cid), CONST_ME_POFF)
	return false
end

function onCastSpell(cid, var)
	local pos = variantToPosition(var)
	if pos.x == CONTAINER_POSITION then
		pos = getThingPosition(cid)
	end

	if pos.x ~= 0 and pos.y ~= 0 then
		return doRemoveField(cid, pos)
	end

	doPlayerSendDefaultCancel(cid, RETURNVALUE_NOTPOSSIBLE)
	doSendMagicEffect(getThingPosition(cid), CONST_ME_POFF)
	return false
end
