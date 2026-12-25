local rubyDestinations = {
	rhyves = {x = 159, y = 338, z = 6},
	jorvik = {x = 420, y = 256, z = 6}
}

function npcRubyGreet(cid)
	local title = getPlayerSex(cid) == 0 and "Madam " or "Sir "
	selfSay("Welcome on board, " .. title .. getCreatureName(cid) .. ". Ask for {Rhyves} or {Jorvik}, or say {trade} to see my offers.", cid)
end

function npcRubyRespondToInsult(cid)
	selfSay("Take this!", cid)
	doTargetCombatHealth(getNpcId(), cid, COMBAT_LIFEDRAIN, -100, -200, CONST_ME_BLOCKHIT)
end

function npcRubyTravel(cid, state, destination)
	local position = rubyDestinations[destination]
	if not position then
		print("[Error - Ruby] Unknown destination: " .. tostring(destination))
		selfSay("That destination is unavailable. Please contact an administrator.", cid)
		return false
	end
	local travelled, message = npcTravelWithFare(cid, position, 200)
	selfSay(message, cid)
	if travelled then
		state.isidle = true
	end
	return travelled
end
