local specialQuests = {
	[2001] = 30015, -- Annihilator
}

local questsExperience = {
	[30015] = 10000,
}

function onUse(cid, item, fromPosition, itemEx, toPosition)
	if getItemInfo(item.itemid).isDoor then
		return false
	end

	local storage = specialQuests[item.actionid]
	if not storage then
		storage = item.uid
	end

	if getBooleanFromString(getConfigValue("enableProtectionQuestForGM")) and
		getPlayerCustomFlagValue(cid, PLAYERCUSTOMFLAG_GAMEMASTERPRIVILEGES) then
		doSendMagicEffect(getCreaturePosition(cid), CONST_ME_POFF, cid)
		return true
	end

	return processQuestReward(cid, item, storage, questsExperience[storage] or 0)
end
