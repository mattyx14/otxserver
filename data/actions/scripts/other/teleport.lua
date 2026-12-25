local UP_FLOORS = { 1386, 3678, 5543, 8599, 10035 }
local FIELDS = { ITEM_MAGICWALL, ITEM_WILDGROWTH, ITEM_MAGICWALL_SAFE, ITEM_WILDGROWTH_SAFE }
local DRAW_WELL = 1369

local function hasWall(position)
	for _, id in ipairs(FIELDS) do
		if getTileItemById(position, id).uid ~= 0 then
			return true
		end
	end
	return false
end

function onUse(cid, item, fromPosition, itemEx, toPosition)
	if item.itemid == DRAW_WELL and item.actionid ~= 100 then
		return false
	end

	local check = false
	fromPosition.stackpos = STACKPOS_GROUND
	if isInArray(UP_FLOORS, item.itemid) then
		fromPosition.z = fromPosition.z - 1
		fromPosition.y = fromPosition.y + 1
		if doTileQueryAdd(cid, fromPosition, 38) ~= RETURNVALUE_NOERROR then
			if not hasWall(fromPosition) then
				fromPosition.y = fromPosition.y - 2
			else
				check = true
			end
		end
	else
		fromPosition.z = fromPosition.z + 1
	end

	if not check and doTileQueryAdd(cid, fromPosition, 38) ~= RETURNVALUE_NOERROR then
		if not hasWall(fromPosition) then
			return false
		end
	end

	local pos, dir = getCreaturePosition(cid), SOUTH
	if pos.x < fromPosition.x then
		dir = EAST
	elseif pos.x == fromPosition.x then
		if pos.y == fromPosition.y then
			dir = getCreatureLookDirection(cid)
		elseif pos.y > fromPosition.y then
			dir = NORTH
		end
	elseif pos.x > fromPosition.x then
		dir = WEST
	end

	if not doTeleportThing(cid, fromPosition, false) then
		return false
	end
	doCreatureSetLookDirection(cid, dir)
	return true
end
