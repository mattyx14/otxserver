local TRAINING_ACTION_ID = 57321
local statue = {
	[1444] = SKILL_SWORD,
	[1449] = SKILL_AXE,
	[3705] = SKILL_CLUB,
	[3739] = SKILL_DISTANCE,
	[1448] = SKILL__MAGLEVEL,
}

function onUse(cid, item, fromPosition, itemEx, toPosition)
	local skill = statue[item.itemid]
	if not skill or item.actionid ~= TRAINING_ACTION_ID or fromPosition.x == CONTAINER_POSITION then
		return false
	end

	if isPlayerPzLocked(cid) then
		doPlayerSendDefaultCancel(cid, RETURNVALUE_YOUMAYNOTLOGOUTDURINGAFIGHT)
		return true
	end

	if not isPremium(cid) and not getPlayerFlagValue(cid, PLAYERFLAG_ISALWAYSPREMIUM) then
		doPlayerSendDefaultCancel(cid, RETURNVALUE_YOUNEEDPREMIUMACCOUNT)
		return true
	end

	local tile = getTileInfo(getThingPosition(cid))
	if not tile then
		doPlayerSendDefaultCancel(cid, RETURNVALUE_NOTPOSSIBLE)
		return true
	end
	if tile.noLogout then
		doPlayerSendDefaultCancel(cid, RETURNVALUE_YOUCANNOTLOGOUTHERE)
		return true
	end
	if not tile.protection and hasCreatureCondition(cid, CONDITION_INFIGHT) then
		doPlayerSendDefaultCancel(cid, RETURNVALUE_YOUMAYNOTLOGOUTDURINGAFIGHT)
		return true
	end
	local savePlayerData = getConfigValue("savePlayerData")
	if not isPlayerSaving(cid) or (savePlayerData ~= nil and not getBooleanFromString(savePlayerData)) then
		doPlayerSendCancel(cid, "Offline training requires player data saving to be enabled.")
		return true
	end

	if not doPlayerSetOfflineTrainingSkill(cid, skill) then
		doPlayerSendDefaultCancel(cid, RETURNVALUE_NOTPOSSIBLE)
		return true
	end
	if not doRemoveCreature(cid) then
		if not doPlayerSetOfflineTrainingSkill(cid, -1) then
			print("[Error - offlinetraining] Could not reset the training skill for player " .. cid .. ".")
		end
		doPlayerSendDefaultCancel(cid, RETURNVALUE_NOTPOSSIBLE)
	end

	return true
end
