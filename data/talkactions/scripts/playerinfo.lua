function onSay(cid, words, param, channel)
	if param == "" then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Command param required.")
		return true
	end

	local pid = getPlayerByNameWildcard(param)
	if not pid or (isPlayerGhost(pid) and getPlayerGhostAccess(pid) > getPlayerGhostAccess(cid)) then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Player " .. param .. " not found.")
		return true
	end

	local tmp = { accountId = getPlayerAccountId(pid), ip = getPlayerIp(pid) }
	local pos = getCreaturePosition(pid)

	doPlayerPopupFYI(
		cid,
		"Player Information"
			.. "\nName: "
			.. getCreatureName(pid)
			.. "\nGUID: "
			.. getPlayerGUID(pid)
			.. "\nGroup: "
			.. getPlayerGroupName(pid)
			.. "\nAccess: "
			.. getPlayerAccess(pid)
			.. "\nVocation: "
			.. getVocationInfo(getPlayerVocation(pid)).name

			.. "\nStatus:"
			.. "\nLevel - "
			.. getPlayerLevel(pid)
			.. ", Magic Level - "
			.. getPlayerMagLevel(pid)
			.. ", Speed - "
			.. getCreatureSpeed(pid)
			.. "\nHealth - "
			.. getCreatureHealth(pid)
			.. " / "
			.. getCreatureMaxHealth(pid)
			.. ", Mana - "
			.. getCreatureMana(pid)
			.. " / "
			.. getCreatureMaxMana(pid)

			.. "\nSkills:"
			.. "\nFist - "
			.. getPlayerSkillLevel(pid, SKILL_FIST)
			.. ", Club - "
			.. getPlayerSkillLevel(pid, SKILL_CLUB)
			.. ", Sword - "
			.. getPlayerSkillLevel(pid, SKILL_SWORD)
			.. ", Axe - "
			.. getPlayerSkillLevel(pid, SKILL_AXE)
			.. "\nDistance - "
			.. getPlayerSkillLevel(pid, SKILL_DISTANCE)
			.. ", Shielding - "
			.. getPlayerSkillLevel(pid, SKILL_SHIELD)
			.. ", Fishing - "
			.. getPlayerSkillLevel(pid, SKILL_FISHING)

			.. "\nCoins:"
			.. "\nCrystal - "
			.. getPlayerItemCount(pid, ITEM_CRYSTAL_COIN)
			.. ", Platinum - "
			.. getPlayerItemCount(pid, ITEM_PLATINUM_COIN)
			.. ", Gold - "
			.. getPlayerItemCount(pid, ITEM_GOLD_COIN)
			.. "\nTotal Money - "
			.. getPlayerMoney(pid)
			.. "\nBank Balance: "
			.. getPlayerBalance(pid)

			.. "\nPosition: [X - "
			.. pos.x
			.. " | Y - "
			.. pos.y
			.. " | Z - "
			.. pos.z
			.. "]"

			.. "\n\nAccount Information"
			.. "\nAccount Name: "
			.. getPlayerAccount(pid)
			.. "\nAccount ID: "
			.. tmp.accountId
			.. "\nNotations: "
			.. getNotationsCount(tmp.accountId)
			.. "\nIP: "
			.. doConvertIntegerToIp(tmp.ip)
			.. " ("
			.. tmp.ip
			.. ")"
	)
	return true
end
