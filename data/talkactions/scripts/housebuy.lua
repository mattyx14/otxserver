local function purchaseError(cid, message)
	doPlayerSendCancel(cid, message)
	doSendMagicEffect(getCreaturePosition(cid), CONST_ME_POFF)
	return false
end

local function purchaseGuide(cid, message)
	sendHouseConsoleMessage(cid, message)
	doSendMagicEffect(getCreaturePosition(cid), CONST_ME_POFF)
	return false
end

local function validPurchaseInfo(info)
	return type(info) == "table"
		and type(info.enabled) == "boolean"
		and (info.houseId == false or (type(info.houseId) == "number" and info.houseId > 0))
		and type(info.bidded) == "boolean"
		and type(info.ownReservation) == "boolean"
		and type(info.guildHall) == "boolean"
		and type(info.ownsHouse) == "boolean"
		and type(info.accountHouseCount) == "number" and info.accountHouseCount >= 0
		and type(info.accountLimit) == "number" and info.accountLimit >= 0
		and type(info.needPremium) == "boolean"
		and type(info.premium) == "boolean"
		and type(info.minimumLevel) == "number" and info.minimumLevel >= 0
		and type(info.guildOwnsHouse) == "boolean"
		and type(info.owner) == "number" and info.owner >= 0
		and type(info.price) == "number" and info.price >= 0
end

function onSay(cid, words, param, channel)
	if not isPlayer(cid) then
		return false
	end
	if not checkExhausted(cid, SYSTEM_STORAGE.HOUSEBUY_COOLDOWN) then
		return false
	end
	if param ~= nil and type(param) ~= "string" then
		return purchaseError(cid, "Invalid house purchase command.")
	end
	local input = (param or ""):match("^%s*(.-)%s*$"):lower()
	if input ~= "" and input ~= "cancel" then
		return purchaseGuide(cid, "Face the house door and use alana res to reserve the purchase, " ..
			"or alana res cancel to cancel your reservation.")
	end

	if type(getHousePurchaseInfo) ~= "function" then
		return purchaseError(cid, "House purchase is currently unavailable.")
	end

	local info = getHousePurchaseInfo(cid, getCreatureLookPosition(cid))
	if not validPurchaseInfo(info) then
		return purchaseError(cid, "Could not check the house purchase. Please try again later.")
	end
	if not info.enabled and not info.ownReservation then
		return purchaseError(cid, "House buying is currently disabled.")
	end
	if not info.houseId then
		return purchaseError(cid, "You have to be looking at the door of the flat you want to purchase.")
	end
	if info.ownReservation then
		if type(doHouseCancelPurchase) ~= "function" then
			return purchaseError(cid, "House purchase cancellation is currently unavailable.")
		end
		local result = doHouseCancelPurchase(cid, info.houseId)
		if result == 0 then
			sendHouseConsoleMessage(cid,
				"Your house purchase reservation has been cancelled and the payment returned to your bank account.")
			doSendMagicEffect(getCreaturePosition(cid), CONST_ME_MAGIC_BLUE)
		elseif result == 2 then
			return purchaseError(cid, "The refund result is uncertain. Do not retry; contact an administrator.")
		else
			return purchaseError(cid, "Could not cancel this house purchase. Please try again later.")
		end
		return false
	end
	if input == "cancel" then
		return purchaseGuide(cid, "You do not have a purchase reservation for this house.")
	end
	if info.bidded then
		return purchaseError(cid, "You cannot buy a house that is currently bidded on an auction.")
	end

	if not info.guildHall then
		if info.ownsHouse then
			return purchaseError(cid, "You already rent another house or have a pending purchase.")
		end
		if info.accountLimit > 0 and info.accountHouseCount >= info.accountLimit then
			return purchaseError(cid, "You may own only " .. info.accountLimit .. " house" ..
				(info.accountLimit ~= 1 and "s" or "") .. " per account.")
		end
		if info.needPremium and not info.premium then
			doPlayerSendDefaultCancel(cid, RETURNVALUE_YOUNEEDPREMIUMACCOUNT)
			doSendMagicEffect(getCreaturePosition(cid), CONST_ME_POFF)
			return false
		end
		local level = getPlayerLevel(cid)
		if type(level) ~= "number" then
			return purchaseError(cid, "Could not check your level. Please try again later.")
		end
		if level < info.minimumLevel then
			return purchaseError(cid, "You have to be at least Level " .. info.minimumLevel .. " to purchase a house.")
		end
	else
		local guildId = getPlayerGuildId(cid)
		if type(guildId) ~= "number" or guildId == 0 or getPlayerGuildLevel(cid) ~= GUILDLEVEL_LEADER then
			return purchaseError(cid, "You must be a guild leader to purchase a hall.")
		end
		if info.guildOwnsHouse then
			return purchaseError(cid, "Your guild already rents another hall.")
		end
	end

	if info.owner ~= 0 then
		return purchaseError(cid, "This flat is already owned by someone else.")
	end
	if type(doHouseReservePurchase) ~= "function" then
		return purchaseError(cid, "House purchase is currently unavailable.")
	end

	local result = doHouseReservePurchase(cid, info.houseId)
	if result == 2 then
		return purchaseError(cid, "Could not reserve this purchase. Please try again later.")
	elseif result == 1 then
		return purchaseError(cid, "You do not have enough money in your bank account.")
	elseif result == 3 then
		return purchaseError(cid, "The house or purchase is no longer available, or another reservation conflicts.")
	elseif result == 4 then
		return purchaseError(cid, "The purchase result is uncertain. Do not retry; contact an administrator.")
	elseif result ~= 0 then
		return purchaseError(cid, "Could not reserve this purchase. Please try again later.")
	end

	sendHouseConsoleMessage(cid,
		"The payment of " .. info.price .. " gold has been reserved from your bank account. " ..
		"The purchase remains pending until the global save. " ..
		"To cancel, face this door and say alana res cancel after the command cooldown.")
	doSendMagicEffect(getCreaturePosition(cid), CONST_ME_MAGIC_BLUE)
	return false
end