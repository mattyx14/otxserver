-- /i COMMAND
-- Examples:
-- /i 2160, 10 - gives 10 crystal coins to inventory
-- /i magic wall rune, 3 - gives 3 magic wall runes to inventory
-- /i 2148, 100, tile - places 100 gold coins on the ground
-- /i 2152, 5, tile, look - places 5 platinum coins where you are looking
-- /i stone - creates a stone on the ground (auto tile for non-movable)
-- /i 5860, 1, tile, look - creates a rock/wall-like thing where you are looking (if the ID is map-placeable)

local function getCreateItemErrorMessage(ret)
	return getReturnValueDescription(ret):lower()
end

local function findContainerWithSpace(containerUid)
	if getContainerSize(containerUid) < getContainerCap(containerUid) then
		return containerUid
	end

	for slot = 0, getContainerSize(containerUid) - 1 do
		local child = getContainerItem(containerUid, slot)
		if child.uid > 0 and isContainer(child.uid) then
			local available = findContainerWithSpace(child.uid)
			if available then
				return available
			end
		end
	end

	return nil
end

local function findFullContainer(containerUid)
	for slot = 0, getContainerSize(containerUid) - 1 do
		local child = getContainerItem(containerUid, slot)
		if child.uid > 0 and isContainer(child.uid) then
			local nested = findFullContainer(child.uid)
			if nested then
				return nested
			end
		end
	end

	if getContainerSize(containerUid) >= getContainerCap(containerUid) then
		return containerUid
	end
	return nil
end

local function createNestedBackpack(containerUid)
	local fullContainer = findFullContainer(containerUid)
	if not fullContainer then
		return nil, RETURNVALUE_CONTAINERNOTENOUGHROOM
	end

	local displaced = getContainerItem(fullContainer, 0)
	if displaced.uid <= 0 then
		return nil, RETURNVALUE_CONTAINERNOTENOUGHROOM
	end

	local nestedUid, ret = doCreateNestedBackpack(fullContainer, displaced.uid, CREATEITEM_AUTO_BACKPACK_ID)
	if ret ~= RETURNVALUE_NOERROR or nestedUid <= 0 then
		return nil, ret or RETURNVALUE_NOTPOSSIBLE
	end
	return nestedUid, ret
end

function onSay(cid, words, param, channel)
	if param == "" then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
			"Usage: /i item, amount, tile(optional), look(optional)")
		return true
	end

	local t = string.explode(param, ",")
	local rawId	 = t[1] and t[1]:trim() or ""
	local rawAmount = t[2] and t[2]:trim() or ""

	-- flags as text, not generic boolean
	local flag3 = t[3] and t[3]:trim():lower() or ""
	local flag4 = t[4] and t[4]:trim():lower() or ""

	local tileMode = (flag3 == "tile" or flag3 == "ground")
	local lookMode = (flag4 == "look" or flag4 == "target")

	-- Resolve item ID
	local id = tonumber(rawId)
	if not id then
		id = getItemIdByName(rawId)
		if not id then
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
				"Item \"" .. rawId .. "\" does not exist.")
			return true
		end
	end

	local itemInfo = getItemInfo(id)
	local hasCharges = itemInfo and itemInfo.charges and itemInfo.charges > 0
	local maxCharges = hasCharges and math.min(itemInfo.charges, MAX_ITEM_CHARGES) or 0

	-- Validate amount
	local amount = tonumber(rawAmount)
	if not amount or amount <= 0 then
		amount = hasCharges and maxCharges or 1
	end
	amount = math.floor(amount)

	-- Stackable validation
	if isItemStackable(id) then
		if amount > 100 then
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
				"Stackable item amount limited to 100.")
			amount = 100
		end
	elseif hasCharges then
		if amount > maxCharges then
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
				"Item charges limited to " .. maxCharges .. ".")
			amount = maxCharges
		end
	elseif amount > 1 then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
			"This item is not stackable. Amount forced to 1.")
		amount = 1
	end

	-- Position base
	local pos = getCreaturePosition(cid)
	if tileMode and lookMode then
		pos = getCreatureLookPosition(cid)
	end

	-- Special case: non-movable items - use doCreateItem directly on the map
	if not isItemMovable(id) then
		if amount > 1 then
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
				"Map item amount forced to 1.")
		end
		amount = 1

		if not tileMode then
			-- No se puede poner en inventario, forzamos tile
			tileMode = true
		end

		-- Create directly on the tile (walls, rocks, decorations)
		local created = doCreateItem(id, pos)
		if not created then
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
				"Could not create \"" .. rawId .. "\" at the target position.")
			return true
		end

		if not isPlayerGhost(cid) then
			doSendMagicEffect(pos, CONST_ME_MAGIC_RED)
		end

		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
			"\"" .. getItemNameById(id) .. "\" created successfully on the ground.")
		return true
	end

	-- Movable items - normal flow (inventory or tile)
	local isContainerItem = itemInfo and itemInfo.type == ITEM_TYPE_CONTAINER
	local item = doCreateItemEx(id, amount)
	if not item then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
			"Failed to create item: " .. rawId)
		return true
	end

	local ret
	if tileMode then
		ret = doTileAddItemEx(pos, item)
	elseif getPlayerSlotItem(cid, CONST_SLOT_BACKPACK).uid > 0 then
		-- All movable inventory items go inside the equipped backpack.
		local mainBackpack = getPlayerSlotItem(cid, CONST_SLOT_BACKPACK)
		local target = findContainerWithSpace(mainBackpack.uid)
		if not target then
			local nestedUid, nestedRet = createNestedBackpack(mainBackpack.uid)
			if nestedUid then
				target = nestedUid
			else
				ret = nestedRet
			end
		end
		if target == mainBackpack.uid and
			getContainerSize(mainBackpack.uid) >= getContainerCap(mainBackpack.uid) - 1 then
			-- Reserve one slot for the next automatic backpack before this
			-- container becomes completely full.
			local nestedUid, nestedRet = createNestedBackpack(mainBackpack.uid)
			if nestedUid then
				target = nestedUid
			else
				ret = nestedRet
			end
		end

		if target then
			if target == mainBackpack.uid then
				ret = doPlayerAddItemEx(cid, item, false, CONST_SLOT_BACKPACK)
			else
				ret = doAddContainerItemEx(target, item)
			end
		end
		if ret == RETURNVALUE_CONTAINERNOTENOUGHROOM or ret == RETURNVALUE_NOTENOUGHCAPACITY then
			local nestedUid, nestedRet = createNestedBackpack(mainBackpack.uid)
			if nestedUid then
				ret = doAddContainerItemEx(nestedUid, item)
			else
				ret = nestedRet
			end
		end
	elseif isContainerItem then
		-- A container can be created without an existing backpack. If no player
		-- slot is available, the normal engine behavior drops it on the map.
		ret = doPlayerAddItemEx(cid, item, true)
	else
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
			"Could not add item: " .. rawId .. ". Equip a backpack first.")
		return true
	end

	if ret ~= RETURNVALUE_NOERROR then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
			"Could not add item: " .. rawId .. ": " .. getCreateItemErrorMessage(ret) .. ".")
		return true
	end

	doDecayItem(item)

	if not isPlayerGhost(cid) then
		doSendMagicEffect(pos, CONST_ME_MAGIC_RED)
	end

	doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
		"Item \"" .. getItemNameById(id) .. "\" added successfully.")

	return true
end
