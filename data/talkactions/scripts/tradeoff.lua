--<talkaction words="/tradeoff;!tradeoff" event="script" value="tradeoff.lua"/>--
-- Trade Offline 2.0 by WooX --
-- edits by FeeTads & Matt Gomez
-- Optimized version (same behavior, less duplication, safer flow)

local config = {
	priceLimit = 2000000000,
	maxItemDuration = 2147483,
	offerLimit = 10,
	offerLimitStor = SYSTEM_STORAGE.TRADE_OFFERS,
	infoOnPopUp = true,
	infoMsgType = MESSAGE_STATUS_CONSOLE_BLUE,
	errorMsgType = MESSAGE_STATUS_CONSOLE_RED,
	successMsgType = MESSAGE_INFO_DESCR,
	helpMsg = "Enter the parameters (add, remove, active, buy, info).",

	goldItems = {2148, 2152, 2160, 9971},
	itemsVIP = {4540, 4545, 4560},
	blokedItems = {12716, 12717, 12718, 12745, 12746, 12747, 12748, 12749, 12750, 2122, 12707, 12708, 11302},
	id_points = {2157, 12778, 12779, 12780, 12781},
	blockedAttributes = {"lifeleech", "manaleech"},
}

local function setCooldown(cid, seconds)
	seconds = seconds or exhaustion.commandCooldown(cid)
	if seconds and seconds > 0 then
		setPlayerStorageValue(cid, SYSTEM_STORAGE.TRADE_COOLDOWN, os.time() + seconds)
	end
end

local function sendMsg(cid, msgType, msg)
	doPlayerSendTextMessage(cid, msgType, msg)
end

local function isBlockedItem(itemId)
	return isInArray(config.blokedItems, itemId)
end

local function isGoldItem(itemId)
	return isInArray(config.goldItems, itemId)
end

local function isPointItem(itemId)
	return isInArray(config.id_points, itemId)
end

local function getOfferID()
	local queryResult = db.storeQuery("SELECT LAST_INSERT_ID()")
	if queryResult then
		local offerID = result.getDataInt(queryResult, "LAST_INSERT_ID()")
		result.free(queryResult)
		return offerID
	end
	return false
end

local function getItemDefaultDuration(itemID)
	local info = getItemInfo(itemID)
	if info.decayTime <= 0 then
		if info.transformUseTo > 0 then
			return getItemInfo(info.transformUseTo).decayTime
		elseif info.transformEquipTo > 0 then
			return getItemInfo(info.transformEquipTo).decayTime
		end
	else
		return info.decayTime
	end
	return 0
end

local function getItemDuration(uid)
	local itemID = getItemIdByName(getItemName(uid))
	local t = getItemDurationTime(uid)
	if type(t) ~= "number" or t < 0 then
		return false
	end
	if t > 0 then
		return t
	end
	return getItemDefaultDuration(itemID)
end

local function getContainerItems(uid)
	if not isContainer(uid) then
		return false
	end
	local containerItems = {}
	local containerSize = getContainerSize(uid)
	for i = containerSize - 1, 0, -1 do
		local item = getContainerItem(uid, i)
		if isContainer(item.uid) and getContainerItem(item.uid, 0).uid > 0 then
			return false
		end
		local info = getItemInfo(item.id)
		local charges, count
		if info.charges > 0 then
			charges = item.type
			count = 1
		else
			charges = "DEFAULT"
			count = (item.type > 1 and item.type) or 1
		end
		local duration = getItemDuration(item.uid)
		if not duration or duration < 0 or duration > config.maxItemDuration then
			return false, "An item inside the container has an invalid duration."
		end
		duration = duration > 0 and duration or "DEFAULT"
		containerItems[#containerItems + 1] = {
			id = item.id,
			count = count,
			charges = charges,
			duration = duration
		}
	end
	return containerItems
end

local function buildContainerFromDB(offerID, itemID, duration)
	local itemsInside = db.storeQuery("SELECT c.offer_id AS child_offer_id, c.item_id, c.item_charges, c.item_duration, c.count FROM trade_off_offers o " ..
		"LEFT JOIN trade_off_container_items c ON c.offer_id = o.id WHERE o.id = " .. offerID)
	if not itemsInside then
		return false
	end
	local container = doCreateItemEx(itemID)
	if not container or container <= 0 or duration < 0 or duration > config.maxItemDuration or
		(duration > 0 and not doItemSetDuration(container, duration)) then
		result.free(itemsInside)
		return false
	end
	while true do
		local childOfferId = result.getDataInt(itemsInside, "child_offer_id")
		local subID = result.getDataInt(itemsInside, "item_id")
		if childOfferId > 0 then
			if subID <= 0 then
				result.free(itemsInside)
				return false
			end
			local subCharges = result.getDataInt(itemsInside, "item_charges")
			local subDuration = result.getDataInt(itemsInside, "item_duration")
			local subCount = result.getDataInt(itemsInside, "count")
			if subDuration < 0 or subDuration > config.maxItemDuration then
				result.free(itemsInside)
				return false
			end
			local subItem
			if subDuration > 0 then
				subItem = doCreateItemEx(subID)
			elseif subCharges > 0 then
				subItem = doCreateItemEx(subID, subCharges)
			else
				subItem = doCreateItemEx(subID, subCount)
			end
			if not subItem or subItem <= 0 or
				(subDuration > 0 and not doItemSetDuration(subItem, subDuration)) or
				doAddContainerItemEx(container, subItem) ~= RETURNVALUE_NOERROR then
				result.free(itemsInside)
				return false
			end
		end
		if not result.next(itemsInside) then
			break
		end
	end
	result.free(itemsInside)
	return container
end

local function addContainerItemsToDB(offerID, containerItems)
	for i = 1, #containerItems do
		local it = containerItems[i]
		db.query(
			"INSERT INTO trade_off_container_items (offer_id, item_id, item_charges, item_duration, count) VALUES (" ..
			offerID .. ", " .. it.id .. ", " .. it.charges .. ", " .. it.duration .. ", " .. it.count .. ")"
		)
	end
end

local function createParcelWithItem(itemID, itemCount, itemCharges, itemDuration)
	if itemDuration < 0 or itemDuration > config.maxItemDuration then
		return false
	end
	local parcel = doCreateItemEx(ITEM_PARCEL)
	if not parcel or parcel <= 0 then
		return false
	end
	local item
	if itemDuration > 0 then
		item = doCreateItemEx(itemID)
	elseif itemCharges > 0 then
		item = doCreateItemEx(itemID, itemCharges)
	else
		item = doCreateItemEx(itemID, itemCount)
	end
	if not item or item <= 0 or (itemDuration > 0 and not doItemSetDuration(item, itemDuration)) or
		doAddContainerItemEx(parcel, item) ~= RETURNVALUE_NOERROR then
		return false
	end
	return parcel
end

local function createOfferParcel(offerID, itemID, itemCount, itemCharges, itemDuration)
	if not isItemContainer(itemID) then
		return createParcelWithItem(itemID, itemCount, itemCharges, itemDuration)
	end
	local container = buildContainerFromDB(offerID, itemID, itemDuration)
	local parcel = container and doCreateItemEx(ITEM_PARCEL)
	if not container or not parcel or parcel <= 0 or
		doAddContainerItemEx(parcel, container) ~= RETURNVALUE_NOERROR then
		return false
	end
	return parcel
end

local function sendParcelToPlayer(name, parcel)
	return doPlayerSendMailByName(name, parcel)
end

local function checkBlockedAttributes(cid, item)
	for i = 1, #config.blockedAttributes do
		local attr = getItemAttribute(item.uid, config.blockedAttributes[i])
		if attr and attr > 0 then
			sendMsg(cid, config.errorMsgType,
				"Sorry, you cannot sell item with the attribute: " .. config.blockedAttributes[i] .. ".")
			setCooldown(cid)
			return false
		end
	end
	return true
end

local function checkBlockedInsideContainer(cid, item)
	if not isContainer(item.uid) then
		return true
	end
	local blockedFound = false
	for i = 1, #config.blokedItems do
		local list = getItemsInContainerById(item.uid, config.blokedItems[i])
		if #list > 0 then
			blockedFound = config.blokedItems[i]
			break
		end
	end
	if blockedFound then
		sendMsg(cid, config.errorMsgType,
			"Sorry, you cannot place the item " .. getItemNameById(blockedFound) .. " in TradeOff.")
		sendMsg(cid, config.errorMsgType, "Creating log character to ADM...")
		local log = 'Tried to place blocked item in tradeoff\nName:' .. getPlayerName(cid) ..
					'\nAcc: ' .. getPlayerAccount(cid) .. ' \n-------------------------------------------------------'
		doWriteLogFile('server-runtime/logs/tradeoffLog.log', log)
		setCooldown(cid)
		return false
	end
	return true
end

local function insertOffer(cid, tradeType, item, count, charges, duration, cost, costCount, isTrade)
	local name = getItemNameByCount(item.id, count)
	local tradeFlag = isTrade and 1 or "DEFAULT"
	local costCountVal = costCount or "DEFAULT"
	local query =
		"INSERT INTO trade_off_offers (id, player_id, type, item_id, item_count, item_charges, item_duration, item_name, item_trade, cost, cost_count, date) VALUES (" ..
		"NULL, " .. getPlayerGUID(cid) .. ", " .. tradeType .. ", " .. item.id .. ", " .. count .. ", " .. charges ..
		", " .. duration .. ", \"" .. name .. "\", " .. tradeFlag .. ", " .. cost .. ", " .. costCountVal .. ", " ..
		os.time() .. ")"
	db.query(query)
	return getOfferID()
end

local function handleAdd(cid, p, numOffer)
	local item = getPlayerSlotItem(cid, 10)
	if numOffer >= config.offerLimit then
		sendMsg(cid, config.errorMsgType,
			"Sorry, you already have " .. config.offerLimit .. " active offers.")
		setCooldown(cid)
		return
	end
	if item.uid <= 0 then
		sendMsg(cid, config.errorMsgType,
			"To create an offer, you must have an item in the Arrow Slot.")
		setCooldown(cid)
		return
	end
	if isCorpse(item.uid) then
		sendMsg(cid, config.errorMsgType, "Sorry, you can't sell corpse.")
		setCooldown(cid)
		return
	end
	if isBlockedItem(item.itemid) then
		sendMsg(cid, config.errorMsgType, "Sorry, you cannot list this item on TradeOff.")
		setCooldown(cid)
		return
	end
	if not checkBlockedAttributes(cid, item) then
		return
	end
	if not checkBlockedInsideContainer(cid, item) then
		return
	end

	local containerItems, containerError = getContainerItems(item.uid)
	if containerError then
		sendMsg(cid, config.errorMsgType, containerError)
		return
	end
	local tradeType = 0
	if isInArray(config.itemsVIP, item.id) and (not containerItems or (isContainer(item.uid) and not containerItems[1])) then
		tradeType = 1
	elseif isContainer(item.uid) then
		tradeType = 2
	end

	local info = getItemInfo(item.id)
	local charges, count
	if info.charges > 0 then
		charges = item.type
		count = 1
	else
		charges = "DEFAULT"
		count = (item.type > 1 and item.type) or 1
	end
	local duration = getItemDuration(item.uid)
	if not duration or duration < 0 or duration > config.maxItemDuration then
		sendMsg(cid, config.errorMsgType, "This item has an invalid duration and cannot be listed.")
		return
	end
	duration = duration > 0 and duration or "DEFAULT"
	local itemArticle = isItemStackable(item.id) and count or getItemArticleById(item.id)

	if not p[2] then
		sendMsg(cid, config.errorMsgType,
			"Please enter the value of the offer or the item you want to buy.")
		return
	end
	if tradeType == 2 and not containerItems then
		sendMsg(cid, config.errorMsgType,
			"You can not have containers with items inside the main container.")
		setCooldown(cid)
		return
	end

	-- add for gold
	if isNumber(p[2]) then
		local price = tonumber(p[2])
		if isGoldItem(item.id) then
			sendMsg(cid, config.errorMsgType, "You can't trade gold for gold.")
			return
		end
		if price <= 0 then
			sendMsg(cid, config.errorMsgType, "The offer must have a value greater than 0.")
			return
		end
		if price > config.priceLimit then
			sendMsg(cid, config.errorMsgType,
				"The offer may not exceed the value of " .. config.priceLimit .. " gold coins.")
			return
		end

		local offerID
		local itemsString = ""
		if tradeType == 2 then
			offerID = insertOffer(cid, tradeType, item, count, charges, duration, price, nil, false)
			addContainerItemsToDB(offerID, containerItems)
			itemsString = " with " .. #containerItems .. " items inside"
		else
			offerID = insertOffer(cid, tradeType, item, count, charges, duration, price, nil, false)
		end

		sendMsg(cid, config.successMsgType,
			"You announced " .. itemArticle .. " " .. getItemNameByCount(item.id, count) ..
			(itemsString ~= "" and itemsString or "") ..
			" for " .. price .. " gold coins, your offerID is " .. offerID .. ".")
		setPlayerStorageValue(cid, config.offerLimitStor, numOffer + 1)
		doRemoveItem(item.uid)
		setCooldown(cid)
		return
	end

	-- add for item
	errors(false)
	local tradeItemID = getItemIdByName(p[2])
	errors(true)
	if not tradeItemID then
		sendMsg(cid, config.errorMsgType,
			"This item does not exist, check if its name is correct.")
		return
	end
	local tradeInfo = getItemInfo(tradeItemID)
	if isGoldItem(tradeItemID) then
		sendMsg(cid, config.errorMsgType,
			"To sell for gold insert only the amount instead of item name.")
		setCooldown(cid)
		return
	end
	if tradeItemID == item.id then
		sendMsg(cid, config.errorMsgType, "You can not trade equal items.")
		setCooldown(cid)
		return
	end
	if tradeInfo.corpseType > 0 then
		sendMsg(cid, config.errorMsgType, "You can not buy a corpse.")
		setCooldown(cid)
		return
	end
	if not tradeInfo.pickupable then
		sendMsg(cid, config.errorMsgType,
			"You can not buy " .. getItemArticleById(tradeItemID) .. " " .. getItemNameById(tradeItemID) .. ".")
		setCooldown(cid)
		return
	end

	local costCount
	if p[3] then
		if not isItemStackable(tradeItemID) then
			sendMsg(cid, config.errorMsgType,
				"You can only select the quantity with stackable items.")
			setCooldown(cid)
			return
		end
		if not isNumber(p[3]) or tonumber(p[3]) < 1 or tonumber(p[3]) > 100 or
			tonumber(p[3]) ~= math.floor(tonumber(p[3])) then
			sendMsg(cid, config.errorMsgType,
				"You can only receive from 1 to 100 stackable items.")
			setCooldown(cid)
			return
		end
		costCount = tonumber(p[3])
		local offerID = insertOffer(cid, tradeType, item, count, charges, duration, tradeItemID, costCount, true)
		if tradeType == 2 then
			addContainerItemsToDB(offerID, containerItems)
		end
	else
		local offerID = insertOffer(cid, tradeType, item, count, charges, duration, tradeItemID, nil, true)
		if tradeType == 2 then
			addContainerItemsToDB(offerID, containerItems)
		end
	end

	local offerID = getOfferID()
	local itemsString = ""
	if tradeType == 2 and containerItems then
		itemsString = " with " .. #containerItems .. " items inside"
	end
	local displayCount = costCount and costCount > 1 and costCount or getItemArticleById(tradeItemID)
	itemsString = itemsString ~= "" and itemsString or ""
	sendMsg(cid, config.successMsgType,
		"You announced " .. itemArticle .. " " .. getItemNameByCount(item.id, count) ..
		itemsString .. " for " .. displayCount .. " " ..
		getItemNameByCount(tradeItemID, displayCount) .. ", your offerID is " .. offerID .. ".")
	setPlayerStorageValue(cid, config.offerLimitStor, numOffer + 1)
	doRemoveItem(item.uid)
	doPlayerSave(cid)
	setCooldown(cid)
end

local function handleRemove(cid, p, numOffer)
	if not p[2] then
		sendMsg(cid, config.errorMsgType,
			"Please enter the offerID you want to remove.")
		return
	end
	if not isNumber(p[2]) then
		sendMsg(cid, config.errorMsgType, "Please, insert only numbers.")
		return
	end
	local offerID = tonumber(p[2])
	local queryResult = db.storeQuery("SELECT * FROM trade_off_offers WHERE id = " .. offerID .. " AND player_id IN (SELECT id FROM players WHERE world_id = " .. getWorldId() .. ")")
	if not queryResult then
		sendMsg(cid, config.errorMsgType, "Please, insert a valid offer ID.")
		return
	end
	local playerID = result.getDataInt(queryResult, "player_id")
	if getPlayerGUID(cid) ~= playerID then
		result.free(queryResult)
		sendMsg(cid, config.errorMsgType, "You can not remove someone else's offer.")
		return
	end

	local itemID = result.getDataInt(queryResult, "item_id")
	local itemCount = result.getDataInt(queryResult, "item_count")
	local itemCharges = result.getDataInt(queryResult, "item_charges")
	local itemDuration = result.getDataInt(queryResult, "item_duration")

	local parcel = createOfferParcel(offerID, itemID, itemCount, itemCharges, itemDuration)
	result.free(queryResult)
	if not parcel then
		print("[Error - TradeOff] Could not reconstruct offer " .. offerID .. " for cancellation.")
		sendMsg(cid, config.errorMsgType, "The offer could not be prepared. Please contact an administrator.")
		return
	end
	if not db.query("DELETE FROM trade_off_offers WHERE id = " .. offerID .. " AND player_id IN (SELECT id FROM players WHERE world_id = " .. getWorldId() .. ")") then
		print("[Error - TradeOff] Cancellation of offer " .. offerID .. " could not be confirmed.")
		sendMsg(cid, config.errorMsgType, "The offer status could not be confirmed. Please contact an administrator.")
		return
	end
	if not db.query("DELETE FROM trade_off_container_items WHERE offer_id = " .. offerID) then
		print("[Error - TradeOff] Could not clean up container records for offer " .. offerID .. ".")
	end
	setPlayerStorageValue(cid, config.offerLimitStor, math.max(0, numOffer - 1))
	if not sendParcelToPlayer(getPlayerName(cid), parcel) then
		print("[Error - TradeOff] Delivery of canceled offer " .. offerID .. " could not be confirmed.")
		doPlayerSave(cid)
		sendMsg(cid, config.errorMsgType, "The offer was removed, but delivery could not be confirmed. Please contact an administrator.")
		return
	end
	sendMsg(cid, config.successMsgType,
		"You canceled your offer with ID: " .. offerID ..
		", the respective offer items were sent to " ..
		getTownName(getPlayerTown(cid)) .. " depot.")
	doPlayerSave(cid)
	setCooldown(cid)
end

local function handleActive(cid)
	local queryResult = db.storeQuery("SELECT * FROM trade_off_offers WHERE player_id = " .. getPlayerGUID(cid) .. " AND player_id IN (SELECT id FROM players WHERE world_id = " .. getWorldId() .. ")")
	if not queryResult then
		sendMsg(cid, config.infoMsgType, "You don't have any active offers.")
		return
	end
	local offersString = ""
	while queryResult ~= false do
		local offerID = result.getDataInt(queryResult, "id")
		if not result.next(queryResult) then
			offersString = offersString .. offerID
			break
		else
			offersString = offersString .. offerID .. ", "
		end
	end
	result.free(queryResult)
	sendMsg(cid, config.infoMsgType, "Active offers ID: " .. offersString .. ".")
	doPlayerSave(cid)
	setCooldown(cid)
end

local function handleInfo(cid, p)
	if not p[2] then
		sendMsg(cid, config.errorMsgType,
			"Please enter the offerID you want to know about.")
		return
	end
	if not isNumber(p[2]) then
		sendMsg(cid, config.errorMsgType, "Please, insert only numbers.")
		return
	end
	local offerID = tonumber(p[2])
	local queryResult = db.storeQuery("SELECT * FROM trade_off_offers WHERE id = " .. offerID .. " AND player_id IN (SELECT id FROM players WHERE world_id = " .. getWorldId() .. ")")
	if not queryResult then
		sendMsg(cid, config.errorMsgType, "Please, insert a valid offer ID.")
		return
	end

	local playerID = result.getDataInt(queryResult, "player_id")
	local tradeType = result.getDataInt(queryResult, "type")
	local itemID = result.getDataInt(queryResult, "item_id")
	local itemCount = result.getDataInt(queryResult, "item_count")
	local itemCharges  = result.getDataInt(queryResult, "item_charges")
	local itemDuration = result.getDataInt(queryResult, "item_duration")
	local itemName = result.getDataString(queryResult, "item_name")
	local isTrade = result.getDataInt(queryResult, "item_trade")
	local cost = result.getDataLong(queryResult, "cost")
	local costCount = result.getDataInt(queryResult, "cost_count")
	local addedDate = result.getDataLong(queryResult, "date")

	local normalItem, offerCount
	if itemDuration > 0 or itemCharges > 0 then
		normalItem = false
		if itemDuration > 0 then
			offerCount = " with " .. getTimeString(itemDuration) .. " left"
		else
			local plural = itemCharges > 1 and "s" or ""
			offerCount = " with " .. itemCharges .. " charge" .. plural .. " left"
		end
	else
		normalItem = true
		offerCount = itemCount > 1 and itemCount or getItemArticleById(itemID)
	end

	local tradeTypes = {[0] = "Sale", [1] = "Item VIP", [2] = "Container", [3] = "Trade"}
	local typeString = isTrade > 0 and tradeTypes[3] or tradeTypes[tradeType]

	local information = "[TRADE OFF] Information:\n"
	if normalItem then
		information = information .. "Offer: " .. offerCount .. " " .. itemName
	else
		information = information .. "Offer: " .. getItemArticleById(itemID) .. " " .. itemName .. offerCount
	end

	if isItemContainer(itemID) then
		local numItems = 0
		local itemsInside = db.storeQuery("SELECT * FROM trade_off_container_items WHERE offer_id = " .. offerID)
		if itemsInside then
			local itemsInsideString = "("
			while itemsInside ~= false do
				numItems = numItems + 1
				local subID = result.getDataInt(itemsInside, "item_id")
				local subCharges = result.getDataInt(itemsInside, "item_charges")
				local subDuration = result.getDataInt(itemsInside, "item_duration")
				local subCount = result.getDataInt(itemsInside, "count")

				local normalSub, offerSubCount
				if subDuration > 0 or subCharges > 0 then
					normalSub = false
					if subDuration > 0 then
						offerSubCount = " with " .. getTimeString(subDuration) .. " left"
					else
						local plural = subCharges > 1 and "s" or ""
						offerSubCount = " with " .. subCharges .. " charge" .. plural .. " left"
					end
				else
					normalSub = true
					offerSubCount = subCount > 1 and subCount or getItemArticleById(subID)
				end

				if not result.next(itemsInside) then
					if normalSub then
						itemsInsideString = itemsInsideString ..
							offerSubCount .. " " .. getItemNameByCount(subID, subCount) .. ").\n"
					else
						itemsInsideString = itemsInsideString ..
							getItemArticleById(subID) .. " " .. getItemNameById(subID) ..
							offerSubCount .. ").\n"
					end
					break
				else
					if normalSub then
						itemsInsideString = itemsInsideString ..
							offerSubCount .. " " .. getItemNameByCount(subID, subCount) .. ", "
					else
						itemsInsideString = itemsInsideString ..
							getItemArticleById(subID) .. " " .. getItemNameById(subID) ..
							offerSubCount .. ", "
					end
				end
			end
			result.free(itemsInside)
			information = information .. " with " .. numItems .. " items inside.\n"
			information = information .. itemsInsideString
		end
	else
		information = information .. ".\n"
	end

	if isTrade == 0 then
		information = information .. "Price: " .. cost .. " gold coins.\n"
	else
		local offerCostCount = costCount > 1 and costCount or getItemArticleById(cost)
		information = information .. "Price: " .. offerCostCount .. " " .. getItemNameById(cost) .. ".\n"
	end

	information = information .. "Type: " .. typeString .. ".\n"
	information = information .. "Added: " .. os.date("%d/%m/%Y at %X%p", addedDate) .. ".\n"
	information = information .. "Added by: " .. getPlayerNameByGUID(playerID) .. ".\n"

	result.free(queryResult)
	if config.infoOnPopUp then
		doPlayerPopupFYI(cid, information)
	else
		sendMsg(cid, config.infoMsgType, information)
	end
	doPlayerSave(cid)
	setCooldown(cid)
end

local function handleBuy(cid, p)
	if not p[2] then
		sendMsg(cid, config.errorMsgType,
			"Please enter the offerID you want to buy.")
		return
	end
	if not isNumber(p[2]) then
		sendMsg(cid, config.errorMsgType, "Please, insert only numbers.")
		return
	end

	local offerID = tonumber(p[2])
	local queryResult = db.storeQuery("SELECT * FROM trade_off_offers WHERE id = " .. offerID .. " AND player_id IN (SELECT id FROM players WHERE world_id = " .. getWorldId() .. ")")
	if not queryResult then
		sendMsg(cid, config.errorMsgType, "You can buy only active offers.")
		return
	end

	local owner = result.getDataInt(queryResult, "player_id")
	local itemID = result.getDataInt(queryResult, "item_id")
	local itemCount = result.getDataInt(queryResult, "item_count")
	local itemCharges = result.getDataInt(queryResult, "item_charges")
	local itemDuration = result.getDataInt(queryResult, "item_duration")
	local isTrade = result.getDataInt(queryResult, "item_trade")
	local cost = result.getDataLong(queryResult, "cost")
	local costCount = result.getDataInt(queryResult, "cost_count")

	if getPlayerGUID(cid) == owner then
		result.free(queryResult)
		sendMsg(cid, config.errorMsgType, "You can not buy your own offer.")
		return
	end
	if cost <= 0 or (isTrade > 0 and costCount <= 0) then
		result.free(queryResult)
		print("[Error - TradeOff] Offer " .. offerID .. " has an invalid price.")
		sendMsg(cid, config.errorMsgType, "The offer has an invalid price. Please contact an administrator.")
		return
	end
	local parcel = createOfferParcel(offerID, itemID, itemCount, itemCharges, itemDuration)
	if not parcel then
		result.free(queryResult)
		print("[Error - TradeOff] Could not reconstruct offer " .. offerID .. " for purchase.")
		sendMsg(cid, config.errorMsgType, "The offer could not be prepared. Please contact an administrator.")
		return
	end

	local sellerNotice
	if isTrade > 0 then
		local ogCostCount
		local exactPaymentUid
		local itemCostName = getItemNameByCount(cost, costCount)
		local countDisplay = costCount > 1 and costCount or getItemArticleById(cost)
		local pointsPayment = isPointItem(cost)
		if not pointsPayment and not getItemInfo(cost).stackable and costCount ~= 1 then
			result.free(queryResult)
			print("[Error - TradeOff] Offer " .. offerID .. " has an invalid non-stackable payment count.")
			sendMsg(cid, config.errorMsgType, "The offer has an invalid price. Please contact an administrator.")
			return
		end

		if pointsPayment then
			local points = getAccountPoints(cid)
			if type(points) ~= "number" then
				result.free(queryResult)
				print("[Error - TradeOff] Premium points for offer " .. offerID .. " could not be read.")
				sendMsg(cid, config.errorMsgType, "Your premium points could not be checked. Please contact an administrator.")
				return
			end
			if points < costCount then
				sendMsg(cid, config.errorMsgType,
					"You don't have " .. countDisplay .. " Premium points in account to buy this offer.")
				setCooldown(cid)
				result.free(queryResult)
				return
			end
		else
			if getItemDefaultDuration(cost) > 0 or getItemInfo(cost).charges > 0 then
				local ammo = getPlayerSlotItem(cid, 10)
				if ammo.uid <= 0 or ammo.id ~= cost then
					sendMsg(cid, config.errorMsgType,
						"You need to put the " .. itemCostName .. " in your ammunition slot.")
					setCooldown(cid)
					result.free(queryResult)
					return
				end
				if not getItemInfo(cost).stackable then
					exactPaymentUid = ammo.uid
				end
				if getItemDefaultDuration(cost) > 0 then
					local duration = getItemDuration(ammo.uid)
					if not duration then
						result.free(queryResult)
						print("[Error - TradeOff] Payment item duration for offer " .. offerID .. " could not be read.")
						sendMsg(cid, config.errorMsgType, "The payment item could not be checked. Please contact an administrator.")
						return
					end
					if duration < getItemDefaultDuration(cost) then
						sendMsg(cid, config.errorMsgType,
							"The " .. itemCostName .. " needs to be brand new.")
						setCooldown(cid)
						result.free(queryResult)
						return
					end
				elseif getItemInfo(cost).charges > 0 then
					ogCostCount = costCount
					costCount = ammo.type
					if ammo.type < getItemInfo(cost).charges then
						sendMsg(cid, config.errorMsgType,
							"The " .. itemCostName .. " needs to be brand new.")
						setCooldown(cid)
						result.free(queryResult)
						return
					end
				end
			else
				if getPlayerItemCount(cid, cost) < costCount then
					sendMsg(cid, config.errorMsgType,
						"You don't have " .. countDisplay .. " " .. itemCostName .. " to buy this offer.")
					result.free(queryResult)
					return
				end
			end
		end

		local parcelCost = doCreateItemEx(ITEM_PARCEL)
		if not parcelCost or parcelCost <= 0 then
			result.free(queryResult)
			print("[Error - TradeOff] Could not prepare seller payment for offer " .. offerID .. ".")
			sendMsg(cid, config.errorMsgType, "The payment could not be prepared. Please contact an administrator.")
			return
		end
		local chargedItemPayment = ogCostCount and not getItemInfo(cost).stackable
		local remaining = chargedItemPayment and ogCostCount or costCount
		while remaining > 0 do
			local stack = chargedItemPayment and costCount or math.min(remaining, 100)
			local paymentItem = doCreateItemEx(cost, stack)
			if not paymentItem or paymentItem <= 0 or doAddContainerItemEx(parcelCost, paymentItem) ~= RETURNVALUE_NOERROR then
				result.free(queryResult)
				print("[Error - TradeOff] Could not prepare seller payment for offer " .. offerID .. ".")
				sendMsg(cid, config.errorMsgType, "The payment could not be prepared. Please contact an administrator.")
				return
			end
			remaining = remaining - (chargedItemPayment and 1 or stack)
		end

		local paid
		if pointsPayment then
			paid = doAccountRemovePoints(cid, costCount)
		elseif exactPaymentUid then
			paid = doRemoveItem(exactPaymentUid, 1)
		else
			paid = doPlayerRemoveItem(cid, cost, ogCostCount or costCount)
		end
		if not paid then
			result.free(queryResult)
			print("[Error - TradeOff] Item payment for offer " .. offerID .. " could not be confirmed.")
			sendMsg(cid, config.errorMsgType, "Payment could not be confirmed. Please contact an administrator.")
			return
		end
		if not sendParcelToPlayer(getPlayerNameByGUID(owner), parcelCost) then
			result.free(queryResult)
			print("[Error - TradeOff] Seller delivery for offer " .. offerID .. " could not be confirmed after payment.")
			sendMsg(cid, config.errorMsgType, "Payment was taken, but seller delivery could not be confirmed. Please contact an administrator.")
			return
		end

		if isPlayerOnline(getPlayerNameByGUID(owner)) then
			local ownerCID = getPlayerByGUID(owner)
			local ownerTownID = getPlayerTown(ownerCID)
			sellerNotice =
				"The player " .. getPlayerName(cid) ..
				" just bought your offer with ID: " .. offerID .. ", " ..
				countDisplay .. " " .. itemCostName ..
				" was sent to your " .. getTownName(ownerTownID) .. " depot."
		end
	else
		if getPlayerMoney(cid) < cost then
			sendMsg(cid, config.errorMsgType,
				"You don't have enough money to buy this offer.")
			setCooldown(cid)
			result.free(queryResult)
			return
		end
		if not doPlayerRemoveMoney(cid, cost, true, true) then
			result.free(queryResult)
			print("[Error - TradeOff] Payment for offer " .. offerID .. " could not be confirmed.")
			sendMsg(cid, config.errorMsgType, "Payment could not be confirmed. Please contact an administrator.")
			return
		end

		if isPlayerOnline(getPlayerNameByGUID(owner)) then
			local ownerCID = getPlayerByGUID(owner)
			if not doPlayerSetBalance(ownerCID, getPlayerBalance(ownerCID) + cost) then
				result.free(queryResult)
				print("[Error - TradeOff] Seller payment for offer " .. offerID .. " failed after buyer payment.")
				sendMsg(cid, config.errorMsgType, "Payment was taken, but the seller could not be paid. Please contact an administrator.")
				return
			end
			sellerNotice =
				"The player " .. getPlayerName(cid) ..
				" just bought your offer with ID: " .. offerID ..
				", " .. cost .. " gold coins were transfered to your bank account."
		else
			local bank = db.storeQuery("SELECT balance FROM players WHERE id = " .. owner .. " AND world_id = " .. getWorldId())
			if not bank then
				result.free(queryResult)
				print("[Error - TradeOff] Seller balance for offer " .. offerID .. " could not be read after buyer payment.")
				sendMsg(cid, config.errorMsgType, "Payment was taken, but the seller balance could not be read. Please contact an administrator.")
				return
			end
			local balance = result.getDataLong(bank, "balance")
			result.free(bank)
			if not db.query("UPDATE players SET balance = " .. (balance + cost) .. " WHERE id = " .. owner .. " AND world_id = " .. getWorldId()) then
				result.free(queryResult)
				print("[Error - TradeOff] Seller payment for offer " .. offerID .. " could not be confirmed after buyer payment.")
				sendMsg(cid, config.errorMsgType, "Payment was taken, but the seller payment could not be confirmed. Please contact an administrator.")
				return
			end
		end
	end

	result.free(queryResult)
	if not db.query("DELETE FROM trade_off_offers WHERE id = " .. offerID .. " AND player_id IN (SELECT id FROM players WHERE world_id = " .. getWorldId() .. ")") then
		print("[Error - TradeOff] Purchase of offer " .. offerID .. " could not be confirmed after payment.")
		sendMsg(cid, config.errorMsgType, "Payment may have been taken, but the offer status could not be confirmed. Please contact an administrator.")
		return
	end
	if not db.query("DELETE FROM trade_off_container_items WHERE offer_id = " .. offerID) then
		print("[Error - TradeOff] Could not clean up container records for offer " .. offerID .. ".")
	end
	if isPlayerOnline(getPlayerNameByGUID(owner)) then
		local ownerCID = getPlayerByGUID(owner)
		setPlayerStorageValue(ownerCID, config.offerLimitStor,
			math.max(0, tonumber(getPlayerStorageValue(ownerCID, config.offerLimitStor)) - 1))
	else
		setOfflinePlayerStorage(owner, config.offerLimitStor,
			math.max(0, tonumber(getOfflinePlayerStorage(owner, config.offerLimitStor)) - 1))
	end
	if not sendParcelToPlayer(getPlayerName(cid), parcel) then
		print("[Error - TradeOff] Delivery of purchased offer " .. offerID .. " could not be confirmed after payment.")
		doPlayerSave(cid)
		sendMsg(cid, config.errorMsgType, "Payment was taken, but delivery could not be confirmed. Please contact an administrator.")
		return
	end
	if sellerNotice and isPlayerOnline(getPlayerNameByGUID(owner)) then
		sendMsg(getPlayerByGUID(owner), config.successMsgType, sellerNotice)
	end
	sendMsg(cid, config.successMsgType,
		"You bought the offer with ID: " .. offerID ..
		", the respective offer items were sent to " ..
		getTownName(getPlayerTown(cid)) .. " depot.")
	doPlayerSave(cid)
	setCooldown(cid)
end

function onSay(cid, words, param, channel)
	param = string.lower(param)
	local p = string.explode(param, ",")

	local cooldown = exhaustion.commandCooldown(cid)
	if cooldown == false then return true end
	local remaining = getPlayerStorageValue(cid, SYSTEM_STORAGE.TRADE_COOLDOWN) - os.time()
	if cooldown > 0 and remaining > 0 then
		sendMsg(cid, MESSAGE_INFO_DESCR, "Please wait " .. exhaustion.format(remaining) .. " before trying this command again.")
		return true
	end

	local numOffer = math.max(0, tonumber(getPlayerStorageValue(cid, config.offerLimitStor)))
	if not p[1] or p[1] == "" then
		sendMsg(cid, config.infoMsgType, config.helpMsg)
		setCooldown(cid)
		return true
	end

	local cmd = p[1]
	if cmd == "add" then
		handleAdd(cid, p, numOffer)
	elseif cmd == "remove" then
		handleRemove(cid, p, numOffer)
	elseif cmd == "active" then
		handleActive(cid)
	elseif cmd == "info" then
		handleInfo(cid, p)
	elseif cmd == "buy" then
		handleBuy(cid, p)
	else
		sendMsg(cid, config.infoMsgType, config.helpMsg)
		setCooldown(cid)
	end

	return true
end
