--[[
	alana grav
		Sell your house to the server. Stand inside your house and say this command.
		The payment is the house price minus houseSaleCommissionPercent in config.lua.

	alana grav <buyer>, <price>
		Offer your house to an online player for a positive whole number of gold coins.
		Stand inside your house when creating the offer.
		Example: alana grav Alice, 50000

	alana grav accept, <seller>
		The buyer accepts the offer and reserves the price from their bank balance.
		Example: alana grav accept, Bob
		In this example, Bob is the seller and Alice says the command.

	alana grav cancel
		The seller cancels their pending offer. Any reserved payment is refunded.
		The seller does not need to be inside the house to cancel.

	Sales are applied at the next daily or manual Global Save, not an ordinary save.
	The seller receives payment in their bank and portable belongings in the house inbox.
	Unaccepted offers remain pending until cancelled or the house is reclaimed. Each character has a configurable command cooldown.
	House sales, the bank system, player saving, and the daily Global Save must be enabled.

	After selling a house to the server, you no longer own it. To sell that same house
	to a player later, you must first acquire it again using alana res and wait for the
	Global Save to complete the purchase.
--]]

local function saleError(cid, message)
	doPlayerSendCancel(cid, message)
	doSendMagicEffect(getCreaturePosition(cid), CONST_ME_POFF)
	return false
end

local function saleGuide(cid, message)
	sendHouseConsoleMessage(cid, message)
	doSendMagicEffect(getCreaturePosition(cid), CONST_ME_POFF)
	return false
end

local function trim(value)
	return value:match("^%s*(.-)%s*$")
end

local function validName(name, wildcard)
	if wildcard and name:sub(-1) == "~" then
		name = name:sub(1, -2)
	end
	return name ~= "" and name:match("^[A-Za-z][A-Za-z '%-]*$") ~= nil
		and name:match("[A-Za-z]$") ~= nil and not name:find("[ '%-][ '%-]")
end

local function parsePrice(text)
	if not text:match("^%d+$") then
		return nil
	end
	local digits = text:gsub("^0+", "")
	if digits == "" or #digits > #HOUSE_SALE_MAX_SAFE_PRICE or
		(#digits == #HOUSE_SALE_MAX_SAFE_PRICE and digits > HOUSE_SALE_MAX_SAFE_PRICE) then
		return nil
	end
	return tonumber(digits)
end

local function checkSeller(cid)
	if type(getHouseSaleInfo) ~= "function" then
		return saleError(cid, "House sale is currently unavailable.")
	end
	local info = getHouseSaleInfo(cid)
	if type(info) ~= "table" or type(info.enabled) ~= "boolean" or
		type(info.guildHall) ~= "boolean" or type(info.sellerLeader) ~= "boolean" or
		type(info.inside) ~= "boolean" or
		(info.houseId ~= false and (type(info.houseId) ~= "number" or info.houseId <= 0)) then
		return saleError(cid, "Could not check the house sale. Please try again later.")
	end
	if not info.enabled then
		return false
	end
	if not info.houseId then
		return saleGuide(cid, "You do not own a house to sell. If you received an offer, " ..
			"use alana grav accept, <seller> to accept it.")
	end
	if info.guildHall and not info.sellerLeader then
		return saleError(cid, "You have to be at least a guild leader to sell this hall.")
	end
	if not info.inside then
		return saleError(cid, "You have to be inside the house you want to sell.")
	end
	return true
end

local function handleResult(cid, result, success)
	if result == 0 then
		sendHouseConsoleMessage(cid, success)
		doSendMagicEffect(getCreaturePosition(cid), CONST_ME_MAGIC_BLUE)
		return false
	elseif result == 1 then
		return saleError(cid, "The house sale is unavailable or conflicts with another transaction.")
	elseif result == 2 then
		return saleError(cid, "The house sale requirements are not met or the request is invalid.")
	elseif result == 3 then
		return saleError(cid, "There are insufficient funds in the bank account for this house sale.")
	elseif result == 4 then
		return saleError(cid, "The house sale could not be completed because of a database failure.")
	end
	return saleError(cid, "The house sale result is uncertain. Do not retry; contact an administrator.")
end

function onSay(cid, words, param, channel)
	if not isPlayer(cid) then
		return false
	end
	if not checkExhausted(cid, SYSTEM_STORAGE.HOUSESELL_COOLDOWN) then
		return false
	end
	if param ~= nil and type(param) ~= "string" then
		return saleError(cid, "Invalid house sale command.")
	end
	local input = trim(param or "")
	local action, name, price
	if input == "" then
		action = "server"
	elseif input:lower() == "cancel" then
		action = "cancel"
	else
		local first, second = input:match("^([^,]+),([^,]+)$")
		if not first then
			return saleGuide(cid,
				"Use alana grav to sell to the server, alana grav <player>, <price> to offer a sale, " ..
				"alana grav accept, <seller> to accept, or alana grav cancel to cancel. " ..
				"Examples: alana grav Alice, 50000; alana grav accept, Bob.")
		end
		first, second = trim(first), trim(second)
		if first:lower() == "accept" then
			action, name = "accept", second
			if not validName(name, false) then
				return saleError(cid, "Invalid seller name.")
			end
		else
			action, name, price = "offer", first, parsePrice(second)
			if not validName(name, true) or not price then
				return saleError(cid, "Provide a valid player name and positive integer price.")
			end
		end
	end

	if (action == "server" or action == "offer") and not checkSeller(cid) then
		return false
	end
	if action == "accept" then
		if type(doHouseSaleAccept) ~= "function" then
			return saleError(cid, "House sale acceptance is currently unavailable.")
		end
		return handleResult(cid, doHouseSaleAccept(cid, name),
			"The sale has been accepted and the agreed payment reserved from your bank account. " ..
			"The sale is pending until the global save.")
	elseif action == "cancel" then
		if type(doHouseSaleCancel) ~= "function" then
			return saleError(cid, "House sale cancellation is currently unavailable.")
		end
		return handleResult(cid, doHouseSaleCancel(cid),
			"The house sale has been cancelled and any reserved payment returned. It will not be applied at the global save.")
	end
	if type(doHouseSaleOffer) ~= "function" then
		return saleError(cid, "House sale is currently unavailable.")
	end
	if action == "server" then
		return handleResult(cid, doHouseSaleOffer(cid, 0, 0),
			"Your sale to the server is pending until the global save.")
	end

	local target = getPlayerByNameWildcard(name, true)
	if type(target) ~= "number" or not isPlayer(target) then
		if type(target) == "number" then
			doPlayerSendDefaultCancel(cid, target)
			doSendMagicEffect(getCreaturePosition(cid), CONST_ME_POFF)
			return false
		end
		return saleError(cid, "The player is not available.")
	end
	if target == cid then
		return saleError(cid, "You cannot sell to yourself.")
	end
	local result = doHouseSaleOffer(cid, target, price)
	if result == 0 then
		sendHouseConsoleMessage(target,
			getCreatureName(cid) .. " offers you a house for " .. price .. " gold. Use alana grav accept, " ..
			getCreatureName(cid) .. " to accept and reserve the payment from your bank account.")
	end
	return handleResult(cid, result,
		"Your house sale offer is awaiting the player's acceptance. " ..
		"If accepted, the sale is pending until the global save.")
end
