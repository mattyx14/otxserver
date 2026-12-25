local FRUITS = { 2673, 2674, 2675, 2676, 2677, 2678, 2679, 2680, 2681, 2682, 2684, 2685, 5097, 8839, 8840, 8841 }
local EMPTY_FLASK = 11396

function onUse(cid, item, fromPosition, itemEx, toPosition)
	if not isInArray(FRUITS, itemEx.itemid) then
		return false
	end

	local flask = getPlayerItemById(cid, true, EMPTY_FLASK, 0)
	if flask.uid == 0 then
		doPlayerSendCancel(cid, "You need an empty special flask.")
		return true
	end

	local fluid = itemEx.itemid == 2678 and FLUID_COCONUTMILK or FLUID_FRUITJUICE
	doTransformItem(flask.uid, EMPTY_FLASK, fluid)
	local filled = getThing(flask.uid)
	if filled.itemid ~= EMPTY_FLASK or filled.type ~= fluid then
		doPlayerSendDefaultCancel(cid, RETURNVALUE_NOTPOSSIBLE)
		return true
	end
	if not doRemoveItem(itemEx.uid, 1) then
		doTransformItem(flask.uid, EMPTY_FLASK, 0)
		local restored = getThing(flask.uid)
		if restored.itemid ~= EMPTY_FLASK or restored.type ~= 0 then
			print("[Error - juicesqueezer] Could not restore flask " .. flask.uid .. ".")
		end
		doPlayerSendDefaultCancel(cid, RETURNVALUE_NOTPOSSIBLE)
	end
	return true
end