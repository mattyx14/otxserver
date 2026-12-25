function onSay(cid, words, param, channel)
	local name = string.trim(param)
	local target = name ~= "" and getPlayerByNameWildcard(name) or nil
	target = target or cid

	if doHouseKickPlayer(cid, target) then
		doSendMagicEffect(getCreaturePosition(cid), CONST_ME_MAGIC_BLUE)
	else
		doSendMagicEffect(getCreaturePosition(cid), CONST_ME_POFF)
		doPlayerSendDefaultCancel(cid, RETURNVALUE_NOTPOSSIBLE)
	end
	return false
end