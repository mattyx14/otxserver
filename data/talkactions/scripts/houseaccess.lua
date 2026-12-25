local lists = {
	["aleta sio"] = HOUSE_GUEST_LIST,
	["aleta som"] = HOUSE_SUBOWNER_LIST,
}

function onSay(cid, words, param, channel)
	local command = string.lower(words)
	local listId = lists[command]
	if command == "aleta grav" then
		local houseId = getHouseFromPosition(getCreaturePosition(cid))
		if houseId then
			listId = getHouseDoorId(houseId, getCreatureLookPosition(cid))
		end
	elseif not listId then
		doPlayerSendDefaultCancel(cid, RETURNVALUE_NOTPOSSIBLE)
		return false
	end

	if listId and doPlayerOpenHouseWindow(cid, listId) then
		doSendMagicEffect(getCreaturePosition(cid), CONST_ME_MAGIC_BLUE)
	else
		doPlayerSendDefaultCancel(cid, RETURNVALUE_NOTPOSSIBLE)
		doSendMagicEffect(getCreaturePosition(cid), CONST_ME_POFF)
	end
	return false
end