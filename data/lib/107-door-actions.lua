
local LEVEL_DOOR_ACTIONID_BASE = 1000

function getLevelAccessRequirement(actionid)
	local maximumLevel = getConfigInfo("maximumDoorLevel")
	if type(maximumLevel) ~= "number" or maximumLevel < 1 or maximumLevel > 9999 or maximumLevel % 1 ~= 0 then
		error("maximumDoorLevel must be an integer between 1 and 9999")
	end

	local requiredLevel = actionid - LEVEL_DOOR_ACTIONID_BASE
	if requiredLevel >= 1 and requiredLevel <= maximumLevel then
		return requiredLevel
	end
	return nil
end

local function checkStackpos(item, position)
	position.stackpos = STACKPOS_TOP_MOVEABLE_ITEM_OR_CREATURE
	local thing = getThingfromPos(position)
	position.stackpos = STACKPOS_TOP_FIELD
	local field = getThingfromPos(position)
	if item.uid ~= thing.uid and thing.itemid >= 100 or field.itemid ~= 0 then
		return false
	end

	return true
end

function doUseDoor(cid, item, fromPosition, itemEx, toPosition)
	local itemInfo = getItemInfo(item.itemid)
	local transformTo = itemInfo and itemInfo.transformUseTo or 0
	if transformTo == 0 then
		return false
	end
	local closesOnStepOut = isSpecialDoor(item.itemid)
	local opensToKnownOrientation = itemInfo.blockSolid
		and (isInArray(verticalOpenDoors, transformTo) or isInArray(horizontalOpenDoors, transformTo))
	if closesOnStepOut
		and not isInArray(verticalOpenDoors, item.itemid)
		and not isInArray(horizontalOpenDoors, item.itemid)
		and not opensToKnownOrientation then
		doPlayerSendTextMessage(cid, MESSAGE_INFO_DESCR, "The door is blocked.")
		return true
	end

	if itemInfo.name == "gate of expertise" and itemInfo.blockSolid then
		local requiredLevel = getLevelAccessRequirement(item.actionid)
		if requiredLevel and getPlayerLevel(cid) >= requiredLevel then
			doTransformItem(item.uid, transformTo)
			doTeleportThing(cid, toPosition, true)
		else
			doPlayerSendTextMessage(cid, MESSAGE_INFO_DESCR, "Only the worthy may pass.")
		end

		return true
	end

	if closesOnStepOut and itemInfo.blockSolid then
		if item.actionid ~= 0 and getPlayerStorageValue(cid, item.actionid) ~= -1 then
			doTransformItem(item.uid, transformTo)
			doTeleportThing(cid, toPosition, true)
		else
			doPlayerSendTextMessage(cid, MESSAGE_INFO_DESCR, "The door seems to be sealed against unwanted intruders.")
		end

		return true
	end

	if isInArray(keys, item.itemid) == true then
		if itemEx.actionid > 0 then
			if item.actionid == itemEx.actionid then
				local keyTargetInfo = getItemInfo(itemEx.itemid)
				local keyTarget = keyTargetInfo and keyTargetInfo.transformUseTo or 0
				if keyTarget ~= 0 then
					doTransformItem(itemEx.uid, keyTarget)
					return true
				end
			end

			doPlayerSendCancel(cid, "The key does not match.")
			return true
		end
		return false
	end

	if not checkStackpos(item, fromPosition) then
		doPlayerSendTextMessage(cid, MESSAGE_INFO_DESCR, "The door is blocked.")
		return true
	end

	if isInArray(horizontalOpenDoors, item.itemid) == true then
		local newPosition = toPosition
		newPosition.y = newPosition.y + 1
		local doorPosition = fromPosition
		doorPosition.stackpos = STACKPOS_TOP_MOVEABLE_ITEM_OR_CREATURE
		local doorCreature = getThingfromPos(doorPosition)
		if doorCreature.itemid ~= 0 then
			if
				getTilePzInfo(doorPosition) == true
				and getTilePzInfo(newPosition) == false
				and doorCreature.uid ~= cid
			then
				doPlayerSendDefaultCancel(cid, RETURNVALUE_NOTPOSSIBLE)
			else
				doTeleportThing(doorCreature.uid, newPosition, true)
				if not closesOnStepOut or isWalkbackOnlyDoor(item.itemid) then
					doTransformItem(item.uid, transformTo)
				end
			end
			return true
		end

		doTransformItem(item.uid, transformTo)
		return true
	end

	if isInArray(verticalOpenDoors, item.itemid) == true then
		local newPosition = toPosition
		newPosition.x = newPosition.x + 1
		local doorPosition = fromPosition
		doorPosition.stackpos = STACKPOS_TOP_MOVEABLE_ITEM_OR_CREATURE
		local doorCreature = getThingfromPos(doorPosition)
		if doorCreature.itemid ~= 0 then
			if
				getTilePzInfo(doorPosition) == true
				and getTilePzInfo(newPosition) == false
				and doorCreature.uid ~= cid
			then
				doPlayerSendDefaultCancel(cid, RETURNVALUE_NOTPOSSIBLE)
			else
				doTeleportThing(doorCreature.uid, newPosition, true)
				if not closesOnStepOut or isWalkbackOnlyDoor(item.itemid) then
					doTransformItem(item.uid, transformTo)
				end
			end

			return true
		end

		doTransformItem(item.uid, transformTo)
		return true
	end

	if item.actionid == 0 then
		doTransformItem(item.uid, transformTo)
	else
		doPlayerSendTextMessage(cid, MESSAGE_INFO_DESCR, "It is locked.")
	end

	return true
end