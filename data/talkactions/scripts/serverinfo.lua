local config = {
	rateExperience = getConfigInfo("rateExperience"),
	rateSkill = getConfigInfo("rateSkill"),
	rateLoot = getConfigInfo("rateLoot"),
	rateMagic = getConfigInfo("rateMagic"),
	rateSpawnMin = getConfigInfo("rateSpawnMin"),
	rateSpawnMax = getConfigInfo("rateSpawnMax"),
	protectionLevel = getConfigInfo("protectionLevel"),
	stages = getBooleanFromString(getConfigInfo("experienceStages")),
}

function onSay(cid, words, param, channel)
	-- Cooldown check
	if not checkExhausted(cid, SYSTEM_STORAGE.SERVERINFO_COOLDOWN) then
		return true
	end

	-- Experience rate (stages or static)
	local expRate = config.rateExperience
	if config.stages then
		local voc = getPlayerVocation(cid)
		local vocInfo = getVocationInfo(voc)
		expRate = getExperienceStage(getPlayerLevel(cid), vocInfo.experienceMultiplier)
	end

	-- Popup
	doPlayerPopupFYI(
		cid,
		"Server Information:"
		.. "\n\nExperience rate: x" .. expRate
		.. "\nSkills rate: x" .. config.rateSkill
		.. "\nLoot rate: x" .. config.rateLoot
		.. "\nMagic rate: x" .. config.rateMagic
		.. "\nSpawn rate: x" .. config.rateSpawnMin .. " - x" .. config.rateSpawnMax
		.. "\nProtection level: " .. config.protectionLevel
	)

	return true
end
