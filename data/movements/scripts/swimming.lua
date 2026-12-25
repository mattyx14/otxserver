local outfit =
	{ lookType = 267, lookHead = 0, lookBody = 0, lookLegs = 0, lookFeet = 0, lookTypeEx = 0, lookAddons = 0 }

local inwardDirections = {
	[7943] = NORTH, [7944] = WEST, [7945] = SOUTH, [7946] = EAST,
	[7947] = SOUTHEAST, [7948] = SOUTHWEST, [7949] = NORTHEAST, [7950] = NORTHWEST,
	[7951] = SOUTHEAST, [7952] = SOUTHWEST, [7953] = NORTHEAST, [7954] = NORTHWEST,
}

local function isSwimmingItem(id)
	return (id >= 4620 and id <= 4625) or (id >= 4820 and id <= 4825)
		or (id >= 7943 and id <= 7954)
end

local function isSwimmingTile(position)
	if not position or position.x == 0 and position.y == 0 and position.z == 0 then
		return false
	end

	local ground = getTileThingByPos({x = position.x, y = position.y, z = position.z, stackpos = STACKPOS_GROUND})
	return ground and isSwimmingItem(ground.itemid) or false
end

local function setSwimmingOutfit(cid, position)
	if getCreatureOutfit(cid).lookType ~= outfit.lookType then
		if not doSetCreatureOutfit(cid, outfit, -1) then
			return false
		end

		if not isPlayerGhost(cid) then
			doSendMagicEffect(position, CONST_ME_WATERSPLASH)
		end
	end
	return true
end

local function removeSwimmingOutfit(cid)
	if hasCondition(cid, CONDITION_OUTFIT, 0, CONDITIONID_COMBAT) and getCreatureOutfit(cid).lookType == outfit.lookType then
		return doRemoveCondition(cid, CONDITION_OUTFIT)
	end
	return true
end

local function canCrossSwimmingEdge(cid, position, destination)
	if destination.x ~= position.x and destination.y ~= position.y then
		local horizontal = {x = destination.x, y = position.y, z = position.z}
		local vertical = {x = position.x, y = destination.y, z = position.z}
		if doTileQueryAdd(cid, horizontal, 0, false) ~= RETURNVALUE_NOERROR
			or doTileQueryAdd(cid, vertical, 0, false) ~= RETURNVALUE_NOERROR then
			return false
		end
	end
	return doTileQueryAdd(cid, destination, 0, false) == RETURNVALUE_NOERROR
end

local function crossSwimmingEdge(cid, position, destination, direction, intoWater)
	if not isPlayer(cid) or not doComparePositions(getCreaturePosition(cid), position) then
		return
	end

	if isSwimmingTile(destination) ~= intoWater then
		return
	end

	if not canCrossSwimmingEdge(cid, position, destination) then
		doPlayerSendCancel(cid, "There is not enough room to cross the water's edge.")
		return
	end

	local moveResult = doMoveCreature(cid, direction, 0)
	if moveResult == RETURNVALUE_NOERROR and intoWater and isPlayer(cid)
		and doComparePositions(getCreaturePosition(cid), destination) and not setSwimmingOutfit(cid, destination) then
		print("[Error - swimming] Could not apply the swimming outfit after crossing the water's edge.")
	end
end

function onStepCheck(cid, item, position, lastPosition, fromPosition, toPosition, actor)
	if not isPlayer(cid) or getCreatureOutfit(cid).lookType ~= outfit.lookType
		or not isSwimmingTile(fromPosition) or position.z ~= fromPosition.z then
		return true
	end

	local dx, dy = position.x - fromPosition.x, position.y - fromPosition.y
	if math.max(math.abs(dx), math.abs(dy)) ~= 1 then
		return true
	end

	local direction = getDirectionTo(fromPosition, position)
	local destination = getPositionByDirection({x = position.x, y = position.y, z = position.z}, direction)
	return isSwimmingTile(destination) or canCrossSwimmingEdge(cid, position, destination)
end

function onStepIn(cid, item, position, lastPosition, fromPosition, toPosition, actor)
	if not isPlayer(cid) then
		return true
	end

	if item.itemid >= 7943 and item.itemid <= 7954 then
		local dx, dy = position.x - fromPosition.x, position.y - fromPosition.y
		if position.z == fromPosition.z and math.max(math.abs(dx), math.abs(dy)) == 1 then
			local direction = getDirectionTo(fromPosition, position)
			local fromWater = isSwimmingTile(fromPosition)
			if not fromWater then
				direction = inwardDirections[item.itemid]
			end
			local destination = getPositionByDirection({x = position.x, y = position.y, z = position.z}, direction)
			local toWater = isSwimmingTile(destination)
			if fromWater ~= toWater then
				if not addEvent(crossSwimmingEdge, 50, cid, position, destination, direction, toWater) then
					print("[Error - swimming] Could not schedule the water transition.")
					return false
				end
			elseif not fromWater then
				doPlayerSendCancel(cid, "There is not enough room to cross the water's edge.")
			end
		end
		return true
	end

	return setSwimmingOutfit(cid, position)
end

function onStepOut(cid, item, position, lastPosition, fromPosition, toPosition, actor)
	if not isPlayer(cid) or isSwimmingTile(toPosition) then
		return true
	end

	return removeSwimmingOutfit(cid)
end
