local LIQUID_CONTAINERS = { 1775, 2005, 2006, 2007, 2008, 2009, 2011, 2012, 2013, 2014, 2015, 2023, 2031, 2032, 2033, 11396, 11397, 11398, 11399 }
local MILLSTONES = { 1381, 1382, 1383, 1384 }
local OVENS = { 1786, 1788, 1790, 1792 }
local BAKED_GOODS = { [2693] = 2689, [6277] = 6278, [8846] = 8847, [9113] = 9111 }

local function transform(uid, id, subtype)
	doTransformItem(uid, id, subtype)
	local current = getThing(uid)
	return current.itemid == id and (subtype == -1 or current.type == subtype)
end

local function restore(uid, id, subtype)
	if not transform(uid, id, subtype) then
		print("[Error - createbread] Could not restore item " .. uid .. ".")
	end
end

local function removeResult(uid)
	if not doRemoveItem(uid, 1) then
		print("[Error - createbread] Could not remove result " .. uid .. ".")
	end
end

local function addResult(cid, id)
	return doPlayerAddItem(cid, id, 1, false) or doCreateItem(id, 1, getThingPosition(cid))
end

local function combine(cid, ingredient, target, resultId)
	if ingredient.type == 1 then
		-- A subtype of -1 avoids merging the transformed item into another stack.
		if not transform(ingredient.uid, resultId, -1) then
			restore(ingredient.uid, ingredient.itemid, -1)
			doPlayerSendDefaultCancel(cid, RETURNVALUE_NOTPOSSIBLE)
			return
		end
		if not doRemoveItem(target.uid, 1) then
			restore(ingredient.uid, ingredient.itemid, -1)
			doPlayerSendDefaultCancel(cid, RETURNVALUE_NOTPOSSIBLE)
		end
		return
	end

	local backup = doCreateItemEx(ingredient.itemid, 1)
	if not backup then
		doPlayerSendDefaultCancel(cid, RETURNVALUE_NOTPOSSIBLE)
		return
	end
	local result = addResult(cid, resultId)
	if not result then
		doPlayerSendDefaultCancel(cid, RETURNVALUE_NOTPOSSIBLE)
		return
	end
	if not doRemoveItem(ingredient.uid, 1) then
		removeResult(result)
		doPlayerSendDefaultCancel(cid, RETURNVALUE_NOTPOSSIBLE)
		return
	end
	if not doRemoveItem(target.uid, 1) then
		removeResult(result)
		if doAddItemToParentEx(ingredient.uid, backup) ~= RETURNVALUE_NOERROR
			and doTileAddItemEx(getThingPosition(cid), backup) ~= RETURNVALUE_NOERROR then
			print("[Error - createbread] Could not restore ingredient " .. ingredient.itemid .. ".")
		end
		doPlayerSendDefaultCancel(cid, RETURNVALUE_NOTPOSSIBLE)
	end
end

local function changeTargetAndConsume(cid, ingredient, target, id, subtype, resultId)
	if not transform(target.uid, id, subtype) then
		restore(target.uid, target.itemid, target.type)
		doPlayerSendDefaultCancel(cid, RETURNVALUE_NOTPOSSIBLE)
		return
	end
	local success
	if resultId then
		success = exchangeActionIngredient(cid, ingredient, resultId)
	else
		success = doRemoveItem(ingredient.uid, 1)
	end
	if not success then
		restore(target.uid, target.itemid, target.type)
		if not resultId then
			doPlayerSendDefaultCancel(cid, RETURNVALUE_NOTPOSSIBLE)
		end
	end
end

local function bakeTray(cid, tray)
	local results = {}
	for i = 1, 12 do
		local result = addResult(cid, 9116)
		if not result then
			break
		end
		results[#results + 1] = result
	end
	if #results == 12 then
		if transform(tray.uid, 2561, -1) then
			return
		end
		restore(tray.uid, tray.itemid, tray.type)
	end
	for i = #results, 1, -1 do
		removeResult(results[i])
	end
	doPlayerSendDefaultCancel(cid, RETURNVALUE_NOTPOSSIBLE)
end

function onUse(cid, item, fromPosition, itemEx, toPosition)
	if item.itemid == 2692 and itemEx.itemid == 7494 then
		changeTargetAndConsume(cid, item, itemEx, 11396, 0, 9112)
		return true
	elseif item.itemid == 2692 and isInArray(LIQUID_CONTAINERS, itemEx.itemid)
		and (itemEx.type == FLUID_WATER or itemEx.type == FLUID_MILK) then
		changeTargetAndConsume(cid, item, itemEx, itemEx.itemid, 0, itemEx.type == FLUID_WATER and 2693 or 6277)
		return true
	elseif item.itemid == 6277 and itemEx.itemid == 6574 then
		combine(cid, item, itemEx, 8846)
		return true
	elseif item.itemid == 9112 and itemEx.itemid == 9114 then
		combine(cid, item, itemEx, 9113)
		return true
	elseif item.itemid == 9113 and itemEx.itemid == 2561 then
		changeTargetAndConsume(cid, item, itemEx, 9115, -1)
		return true
	elseif item.itemid == 2694 and isInArray(MILLSTONES, itemEx.itemid) then
		exchangeActionIngredient(cid, item, 2692)
		return true
	elseif BAKED_GOODS[item.itemid] and isInArray(OVENS, itemEx.itemid) then
		exchangeActionIngredient(cid, item, BAKED_GOODS[item.itemid])
		return true
	elseif item.itemid == 9115 and isInArray(OVENS, itemEx.itemid) then
		bakeTray(cid, item)
		return true
	end

	return false
end
