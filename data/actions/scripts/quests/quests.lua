function onUse(cid, item, fromPosition, itemEx, toPosition)
	if getBooleanFromString(getConfigValue("enableProtectionQuestForGM")) and
		getPlayerCustomFlagValue(cid, PLAYERCUSTOMFLAG_GAMEMASTERPRIVILEGES) then
		doSendMagicEffect(getCreaturePosition(cid), CONST_ME_POFF, cid)
		return true
	end

	return processQuestReward(cid, item, item.uid, 0)
end
