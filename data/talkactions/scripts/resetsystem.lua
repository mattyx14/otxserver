function onSay(cid, words, param, channel)
	-- Check if reset system is enabled
	if not getConfigValue("resetSystemEnable") then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_WARNING, "[Reset System]: Disabled.")
		return true
	end

	-- Must be in protection zone
	local tile = getTileInfo(getThingPosition(cid))
	if not tile or not tile.protection then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_SMALL, "You must be in protection zone.")
		doSendMagicEffect(getThingPosition(cid), CONST_ME_POFF)
		return true
	end

	-- Current resets
	local resetsCount = ResetSystem:getCount(cid)

	-- Max resets reached
	if resetsCount >= ResetSystem.max_resets then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_SMALL, "You reached the maximum resets.")
		return true
	end

	-- Next reset info
	local resetInfo = ResetSystem.resets[resetsCount + 1]
	if not resetInfo then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_SMALL, "Reset not available.")
		return true
	end

	-- Level requirement
	local playerLevel = getPlayerLevel(cid)
	if resetInfo.needed_level > playerLevel then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_SMALL, "Required level: " .. resetInfo.needed_level)
		return true
	end

	-- Execute reset
	ResetSystem:execute(cid)

	-- Visual effect
	doSendMagicEffect(getThingPosition(cid), CONST_ME_MAGIC_BLUE)

	-- Save player
	doPlayerSave(cid)

	return true
end
