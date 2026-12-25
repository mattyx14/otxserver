function npcCatalogOracleGreet(cid, state)
	if getPlayerLevel(cid) < getConfigValue("rookLevelToLeaveRook") then
		selfSay("CHILD, RETURN WHEN YOU HAVE GROWN UP.", cid)
		state.isidle = true
	elseif getPlayerVocation(cid) ~= 0 then
		selfSay("YOU HAVE ALREADY CHOSEN YOUR VOCATION.", cid)
		state.isidle = true
	else
		selfSay(getCreatureName(cid) .. ", ARE YOU READY TO CHOOSE YOUR DESTINY? {yes} OR {no}?", cid)
		state.topic = 1
	end
end

function npcCatalogOracleChooseTown(cid, state, town)
	if town == 2 and not isPremium(cid) then
		selfSay("RHYVES REQUIRES A PREMIUM ACCOUNT. SAY {hi} TO CHOOSE AGAIN.", cid)
		state.topic = -1
		return
	end
	state.n1 = town
	state.topic = 3
	selfSay("CHOOSE {sorcerer}, {druid}, {paladin} OR {knight}.", cid)
end

function npcCatalogOracleChooseVocation(cid, state, vocation, name)
	state.n2 = vocation
	state.topic = 4
	selfSay("BECOME A " .. name .. "? THIS DECISION IS IRREVERSIBLE. {yes} OR {no}?", cid)
end

function npcCatalogOracleConfirm(cid, state)
	if getPlayerLevel(cid) < getConfigValue("rookLevelToLeaveRook") or getPlayerVocation(cid) ~= 0 then
		selfSay("YOU ARE NO LONGER ELIGIBLE TO CHOOSE A VOCATION.", cid)
		return false
	end
	if (state.n1 ~= 1 and state.n1 ~= 2) or state.n2 < 1 or state.n2 > 4 then
		selfSay("YOUR CHOICE IS INVALID. SAY {hi} TO START AGAIN.", cid)
		return false
	end
	if state.n1 == 2 and not isPremium(cid) then
		selfSay("RHYVES REQUIRES A PREMIUM ACCOUNT.", cid)
		return false
	end
	local temple = getTownTemplePosition(state.n1)
	if type(temple) ~= "table" or not getTileInfo(temple) then
		selfSay("THE DESTINATION IS UNAVAILABLE. PLEASE CONTACT AN ADMINISTRATOR.", cid)
		return false
	end
	if not doTeleportThing(cid, temple) then
		selfSay("THE JOURNEY FAILED. YOUR VOCATION HAS NOT CHANGED.", cid)
		return false
	end
	if not doPlayerSetTown(cid, state.n1) or not doPlayerSetVocation(cid, state.n2) then
		print("[Error - Catalog Oracle] Could not complete the choice for " .. getCreatureName(cid) .. ".")
		selfSay("YOUR CHOICE COULD NOT BE COMPLETED. PLEASE CONTACT AN ADMINISTRATOR.", cid)
		return false
	end
	state.isidle = true
	selfSay("SO BE IT!", cid)
	return true
end
