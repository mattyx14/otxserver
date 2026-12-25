local charms = {
	[11258] = { 2, "Spark of the Phoenix" },
	[11259] = { 5, "Embrace of Tibia" },
	[11260] = { 4, "Spiritual Shielding" },
	[11261] = { 3, "Fire of the Suns" },
	[11262] = { 1, "Wisdom of Solitude" },
}

function onUse(cid, item, fromPosition, itemEx, toPosition)
	local blessing = charms[item.itemid]
	if not blessing then
		return false
	end

	if getPlayerBlessing(cid, blessing[1]) then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_SMALL, "You already have " .. blessing[2] .. ".")
		return true
	end

	if not doPlayerAddBlessing(cid, blessing[1]) then
		doPlayerSendDefaultCancel(cid, RETURNVALUE_NOTPOSSIBLE)
		return true
	end

	if not doRemoveItem(item.uid, 1) then
		print("[Error - blessingcharms] Could not consume charm " .. item.uid .. ".")
		doPlayerSendDefaultCancel(cid, RETURNVALUE_NOTPOSSIBLE)
		return true
	end

	doPlayerSendTextMessage(cid, MESSAGE_EVENT_ADVANCE, blessing[2] .. " protects you.")
	doSendMagicEffect(getThingPosition(cid), CONST_ME_LOSEENERGY)
	return true
end