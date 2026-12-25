function onSay(cid, words, param)
	if not checkExhausted(cid, SYSTEM_STORAGE.SPY_COOLDOWN) then
		return true
	end

	doPlayerSendCastList(cid)
	return true
end
