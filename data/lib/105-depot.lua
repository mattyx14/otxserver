local depotSwitches = { 416, 417, 426, 425, 446, 447, 3216, 3217, 3202, 3215, 11062, 11063 }
local adjacentOffsets = { { 0, -1 }, { 1, 0 }, { 0, 1 }, { -1, 0 } }

function sendDepotItemCount(cid, mailReceived)
	local summary = getPlayerDepotSummary(cid)
	if type(summary) ~= "table" or type(summary.depotItems) ~= "number" or type(summary.houseItems) ~= "number"
		or type(summary.mailDeliveries) ~= "number" then
		print("[Error - sendDepotItemCount] Could not read depot, house inbox and mail for player " .. cid .. ".")
		return false
	end
	local depotCount, houseCount, mailCount = summary.depotItems, summary.houseItems, summary.mailDeliveries

	doPlayerSendTextMessage(cid, MESSAGE_STATUS_DEFAULT,
		(mailReceived and "New mail arrived. " or "") ..
		"Depot: " .. depotCount .. " item" .. (depotCount == 1 and "" or "s") ..
		". House inbox: " .. houseCount .. " item" .. (houseCount == 1 and "" or "s") ..
		". Mail: " .. mailCount .. " deliver" .. (mailCount == 1 and "y" or "ies") .. ".")
	return true
end

function isPlayerOnDepotSwitch(cid)
	local position = getThingPosition(cid)
	local tile = getTileInfo(position)
	if not tile or not tile.protection then
		return false
	end

	local onSwitch = false
	for _, itemId in ipairs(depotSwitches) do
		if getTileItemById(position, itemId).itemid ~= 0 then
			onSwitch = true
			break
		end
	end
	if not onSwitch then
		return false
	end

	for _, offset in ipairs(adjacentOffsets) do
		local nearby = { x = position.x + offset[1], y = position.y + offset[2], z = position.z }
		if getTileItemByType(nearby, ITEM_TYPE_DEPOT).itemid ~= 0 then
			return true
		end
	end
	return false
end