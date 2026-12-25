function onSay(cid, words, param, channel)
	if not getBooleanFromString(getConfigValue("houseProtection")) then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
			"[House Protect]: This feature is disabled by the administrator.")
		return false
	end

	local houseId = getHouseFromPosition(getCreaturePosition(cid))
	if not houseId then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_RED,
			"[House Protect]: Error! You are not inside a house!")
		return false
	end

	local house = getHouseInfo(houseId, false)
	if not house then
		return false
	end
	if house.owner == 0 or (house.owner ~= getPlayerGUID(cid) and
		not getPlayerCustomFlagValue(cid, PLAYERCUSTOMFLAG_GAMEMASTERPRIVILEGES)) then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_RED,
			"[House Protect]: Error! You are not the owner of this house!")
		return false
	end

	local command = string.lower(string.trim(param))
	local protected = isHouseProtected(houseId)
	local newProtection
	if command == "on" and not protected then
		newProtection = true
	elseif command == "off" and protected then
		newProtection = false
	elseif command == "" then
		newProtection = not protected
	else
		return false
	end

	if not setHouseProtection(houseId, newProtection) then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_RED,
			"[House Protect]: Could not update house protection.")
		return false
	end

	doPlayerSendTextMessage(cid, MESSAGE_INFO_DESCR,
		newProtection and "[House Protect]: Your house is now protected." or
			"[House Protect]: Your house is now unprotected.")
	return true
end