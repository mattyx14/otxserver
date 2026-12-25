local COOLDOWN_SECONDS = 20 * 60 * 60
local PEARLS = { 7632, 7633 }

function onUse(cid, item, fromPosition, itemEx, toPosition)
	if exhaustion.check(cid, SYSTEM_STORAGE.SEASHELL_COOLDOWN) then
		doCreatureSay(cid, "You have already opened a shell recently.", TALKTYPE_MONSTER)
		return true
	end

	local previousCooldown = getCreatureStorage(cid, SYSTEM_STORAGE.SEASHELL_COOLDOWN)
	if not doCreatureSetStorage(cid, SYSTEM_STORAGE.SEASHELL_COOLDOWN, os.time() + COOLDOWN_SECONDS) then
		print("[Error - seashell] Could not store the cooldown for player " .. cid .. ".")
		doPlayerSendDefaultCancel(cid, RETURNVALUE_NOTPOSSIBLE)
		return true
	end

	local roll = math.random(100)
	local pearl
	if roll > 16 and roll <= 64 then
		pearl = doCreateItemEx(PEARLS[math.random(#PEARLS)], 1)
		local result = pearl and doPlayerAddItemEx(cid, pearl, false, CONST_SLOT_BACKPACK)
		if result ~= RETURNVALUE_NOERROR then
			if pearl and not doRemoveItem(pearl) then
				print("[Error - seashell] Could not remove undelivered pearl " .. pearl .. ".")
			end
			if not doCreatureSetStorage(cid, SYSTEM_STORAGE.SEASHELL_COOLDOWN, previousCooldown) then
				print("[Error - seashell] Could not restore the cooldown for player " .. cid .. ".")
			end
			doPlayerSendDefaultCancel(cid, type(result) == "number" and result or RETURNVALUE_NOTPOSSIBLE)
			return true
		end
	end

	doTransformItem(item.uid, 7553)
	doDecayItem(item.uid)
	doSendMagicEffect(fromPosition, CONST_ME_BUBBLES)
	if roll <= 16 then
		doTargetCombatHealth(0, cid, COMBAT_PHYSICALDAMAGE, -200, -200, CONST_ME_NONE)
		doCreatureSay(cid, "The shell pinches your fingers.", TALKTYPE_MONSTER)
	elseif pearl then
		doCreatureSay(cid, "You found a pearl.", TALKTYPE_MONSTER)
	else
		doCreatureSay(cid, "The shell is empty.", TALKTYPE_MONSTER)
	end
	return true
end