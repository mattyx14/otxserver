function onSay(cid, words, param, channel)
	if param == "" then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Monster name required.")
		return true
	end

	local t = string.explode(param, ",")
	local monsterName = t[1] and t[1]:trim() or ""

	if monsterName == "" then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Monster name cannot be empty.")
		return true
	end

	-- Default: summon on yourself
	local pid = cid

	-- Optional: summon on another player
	if t[2] then
		local targetName = t[2]:trim()
		pid = getPlayerByNameWildcard(targetName)

		if not pid or (isPlayerGhost(pid) and getPlayerGhostAccess(pid) > getPlayerGhostAccess(cid)) then
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Player " .. targetName .. " not found.")
			return true
		end
	end

	-- Summon
	local effect = CONST_ME_MAGIC_RED
	local ret = doSummonMonster(pid, monsterName)

	if ret ~= RETURNVALUE_NOERROR then
		effect = CONST_ME_POFF
		doPlayerSendDefaultCancel(cid, ret)
	end

	doSendMagicEffect(getCreaturePosition(cid), effect)
	return true
end
