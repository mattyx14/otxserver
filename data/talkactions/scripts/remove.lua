function onSay(cid, words, param, channel)
	-- Get position the player is looking at
	local toPos = getCreatureLookPosition(cid)

	-- Full clean mode
	if param ~= "" and isInArray({ "full", "all" }, param:lower()) then
		doCleanTile(toPos, true)
		doSendMagicEffect(toPos, CONST_ME_MAGIC_RED)
		return true
	end

	-- Remove amount
	local amount = tonumber(param)
	if not amount or amount <= 0 then
		amount = 1
	end

	-- Remove creature on tile
	toPos.stackpos = STACKPOS_TOP_CREATURE
	local thing = getThingFromPos(toPos)

	if thing.uid ~= 0 and isCreature(thing.uid) then
		-- Ghost protection
		if isPlayer(thing.uid) then
			if isPlayerGhost(thing.uid) and getPlayerGhostAccess(cid) < getPlayerGhostAccess(thing.uid) then
				doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Cannot remove this creature.")
				return true
			end
		end

		doRemoveCreature(thing.uid)
		doSendMagicEffect(toPos, CONST_ME_MAGIC_RED)
		return true
	end

	-- Remove field (fire, poison, etc.)
	toPos.stackpos = STACKPOS_TOP_FIELD
	thing = getThingFromPos(toPos)

	if thing.uid ~= 0 then
		doRemoveItem(thing.uid)
		doSendMagicEffect(toPos, CONST_ME_MAGIC_RED)
		return true
	end

	-- Remove top moveable item
	toPos.stackpos = STACKPOS_TOP_MOVEABLE_ITEM_OR_CREATURE
	thing = getThingFromPos(toPos)

	if thing.uid ~= 0 then
		local removeCount = math.min(math.max(1, thing.type), amount)
		doRemoveItem(thing.uid, removeCount)
		doSendMagicEffect(toPos, CONST_ME_MAGIC_RED)
		return true
	end

	-- Deep tile scan (stackpos 5 to 1)
	for i = 5, 1, -1 do
		toPos.stackpos = i
		thing = getThingFromPos(toPos)

		if thing.uid ~= 0 then
			if isCreature(thing.uid) then
				doRemoveCreature(thing.uid)
			else
				local removeCount = math.min(math.max(1, thing.type), amount)
				doRemoveItem(thing.uid, removeCount)
			end

			doSendMagicEffect(toPos, CONST_ME_MAGIC_RED)
			return true
		end
	end

	-- Nothing found
	doSendMagicEffect(getCreaturePosition(cid), CONST_ME_POFF)
	return true
end
