function onSay(cid)
	-- Cooldown check
	local remaining = getCreatureStorage(cid, SYSTEM_STORAGE.RESET_CHECK_COOLDOWN) - os.time()
	if remaining > 0 then
		doPlayerSendCancel(cid, "Please wait " .. exhaustion.format(remaining) .. " before trying this command again.")
		return true
	end
	doCreatureSetStorage(cid, SYSTEM_STORAGE.RESET_CHECK_COOLDOWN, os.time() + 2)

	local resetsCount = ResetSystem:getCount(cid)

	-- No resets yet
	if resetsCount <= 0 then
		local first = ResetSystem.resets[1]
		if not first then
			doPlayerPopupFYI(cid, "Reset System:\nNo reset data available.")
			return true
		end

		doPlayerPopupFYI(cid,
			"Reset System:\nRequired level: " .. first.needed_level
		)
		return true
	end

	-- Current bonus
	local bonus = ResetSystem.resets[resetsCount]
	if not bonus then
		doPlayerPopupFYI(cid, "Reset System:\nBonus data missing.")
		return true
	end

	-- Build bonus message
	local message = ""
	if bonus.damage_percent then
		message = message .. "\n+" .. bonus.damage_percent .. "% damage"
	end
	if bonus.hpmp_percent then
		message = message .. "\n+" .. bonus.hpmp_percent .. "% health/mana"
	end
	if bonus.exp_percent then
		message = message .. "\n+" .. bonus.exp_percent .. "% EXP"
	end

	-- Next reset info
	local nextInfo = ResetSystem.resets[resetsCount + 1]
	local nextLevel = nextInfo and nextInfo.needed_level or "No more resets"

	doPlayerPopupFYI(cid,
		"Reset System:\nCurrent reset: " ..
		resetsCount ..
		message ..
		"\nNext reset requires level: " .. nextLevel
	)

	return true
end
