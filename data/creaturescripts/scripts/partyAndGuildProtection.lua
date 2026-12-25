function onCombat(cid, target)
	if not isPlayer(cid) or not isPlayer(target) then
		return true
	end

	local worldType = getConfigValue("worldType")

	-- OPTIONAL PVP:
	-- If the world is optional-PvP, we block damage if anyone is in a Protection Zone (PZ).
	if worldType == "optional" then
		local cidPos = getThingPos(cid)
		local targetPos = getThingPos(target)

		if getTilePzInfo(cidPos) or getTilePzInfo(targetPos) then
			return false
		end
	end

	-- CONFIGS
	local cfgGuild = getConfigValue("noDamageToGuildMates")
	local cfgParty = getConfigValue("noDamageToPartyMembers")
	local cfgSharedExp = getConfigValue("noDamagePartyOnlyIfSharedExp")
	local cfgRange = getConfigValue("noDamagePartyOnlyIfInRange")
	local cfgActive = getConfigValue("noDamagePartyOnlyIfActive")
	local cfgPvP = getConfigValue("noDamagePartyOnlyIfPvPOff")

	-- GUILD PROTECTION
	local guildCid = getPlayerGuildId(cid)
	local guildTarget = getPlayerGuildId(target)

	if cfgGuild then
		if guildCid > 0 and guildCid == guildTarget then
			return false
		end
	end

	-- PARTY PROTECTION
	local partyCid = getPlayerParty(cid)
	local partyTarget = getPlayerParty(target)

	if cfgParty then
		if partyCid > 0 and partyCid == partyTarget then
			if cfgPvP and worldType ~= "optional" then
				return true
			end

			-- Optional: only if shared XP is active
			if cfgSharedExp and not isSharedExperienceActive(cid) then
				return true
			end

			-- Optional: only if they are within the shared exp range
			if cfgRange and not isInSharedExpRange(cid, target) then
				return true
			end

			-- Optional: only if both are active (not AFK)
			if cfgActive and (isPlayerAFK(cid) or isPlayerAFK(target)) then
				return true
			end

			-- If conditions are met regarding no damage between party members
			return false
		end
	end

	-- If not blocked by guild/party/optional allow combat
	return true
end
