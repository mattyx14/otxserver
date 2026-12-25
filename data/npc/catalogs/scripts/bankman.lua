local coinChanges = {
	gold = {from = 2148, fromCount = 100, to = 2152, toCount = 1, unit = "platinum coins", description = "100 gold coins for 1 platinum coin"},
	platinumGold = {from = 2152, fromCount = 1, to = 2148, toCount = 100, unit = "platinum coins", description = "1 platinum coin for 100 gold coins"},
	platinumCrystal = {from = 2152, fromCount = 100, to = 2160, toCount = 1, unit = "crystal coins", description = "100 platinum coins for 1 crystal coin"},
	crystal = {from = 2160, fromCount = 1, to = 2152, toCount = 100, unit = "crystal coins", description = "1 crystal coin for 100 platinum coins"}
}

local function bankmanReset(state)
	state.topic, state.s1, state.s2, state.s3 = 1, "", "", ""
end

local function bankmanEnabled()
	return getBooleanFromString(getConfigInfo("bankSystem"))
end

local function bankmanAmount(text)
	if not text:match("^%d+$") then return nil end
	local amount = tonumber(text)
	if not amount or not bank.validAmount(amount) then return nil end
	return amount
end

local function bankmanConfirmAmount(cid, state, amount)
	if not amount or not bank.validAmount(amount) then
		selfSay("Please enter a whole amount between 1 and 4294967295.", cid)
		return
	end
	local available = state.s1 == "deposit" and bank.getRealMoney(cid) or getPlayerBalance(cid)
	if type(available) ~= "number" then
		print("[Error - Bankman Billy] Could not read funds for " .. getPlayerName(cid) .. ".")
		selfSay("I could not check your funds. Please contact an administrator.", cid)
		bankmanReset(state)
		return
	end
	if amount > available then
		selfSay(state.s1 == "deposit" and "You do not have enough gold in your backpack." or "You do not have enough bank balance.", cid)
		bankmanReset(state)
		return
	end
	state.s2 = string.format("%.0f", amount)
	if state.s1 == "transfer" and state.s3 == "" then
		state.topic = 3
		selfSay("Who should receive " .. state.s2 .. " gold? Say the player's full name.", cid)
		return
	end
	state.topic = 4
	local target = state.s1 == "transfer" and " to " .. state.s3 or ""
	selfSay("Confirm " .. state.s1 .. " of " .. state.s2 .. " gold" .. target .. "? {yes} or {no}?", cid)
end

function npcBankmanTalk(cid, text, state)
	local input = text:match("^%s*(.-)%s*$")
	local lower = input:lower()
	if state.topic ~= 1 and lower == "no" then
		bankmanReset(state)
		selfSay("Cancelled. Ask for {help} if you need another service.", cid)
		return
	end
	if state.topic == 4 then
		if lower ~= "yes" then
			selfSay("Please answer {yes} or {no}.", cid)
			return
		end
		if state.s1 == "change" then
			local change, count = coinChanges[state.s3], tonumber(state.s2)
			if not change or not count or count < 1 or count > 100 or count ~= math.floor(count) then
				print("[Error - Bankman Billy] Invalid coin exchange state for " .. getPlayerName(cid) .. ".")
				selfSay("The exchange could not be completed. Please contact an administrator.", cid)
			else
				local _, message = npcExchangeCoins(cid, change.from, change.fromCount, change.to, change.toCount, count)
				selfSay(message, cid)
			end
		elseif not bankmanEnabled() then
			selfSay("Bank account services are currently disabled.", cid)
		else
			local amount = bankmanAmount(state.s2)
			local operation = bank[state.s1]
			if not amount or (state.s1 ~= "deposit" and state.s1 ~= "withdraw" and state.s1 ~= "transfer") or type(operation) ~= "function" then
				print("[Error - Bankman Billy] Invalid bank transaction state for " .. getPlayerName(cid) .. ".")
				selfSay("The transaction could not be completed. Please contact an administrator.", cid)
			else
				local ok, message = operation(cid, amount, state.s3)
				if type(message) ~= "string" then
					print("[Error - Bankman Billy] Bank transaction returned no message for " .. getPlayerName(cid) .. ".")
					message = ok and "Transaction completed." or "Transaction failed. Please contact an administrator."
				end
				selfSay(message, cid)
			end
		end
		bankmanReset(state)
		return
	end
	if state.topic == 5 then
		if lower == "gold" then state.s3 = "platinumGold"
		elseif lower == "crystal" then state.s3 = "platinumCrystal"
		else selfSay("Choose {gold}, {crystal}, or {no} to cancel.", cid); return end
		state.topic = 6
		selfSay("How many " .. coinChanges[state.s3].unit .. "? Enter a number from 1 to 100.", cid)
		return
	end
	if state.topic == 6 then
		local count, change = bankmanAmount(lower), coinChanges[state.s3]
		if not count or count > 100 or not change then
			selfSay("Enter a whole number from 1 to 100, or {no} to cancel.", cid)
			return
		end
		state.s1, state.s2, state.topic = "change", tostring(count), 4
		selfSay("Exchange " .. count .. " units at " .. change.description .. " per unit? {yes} or {no}?", cid)
		return
	end
	if (state.topic == 2 or state.topic == 3) and not bankmanEnabled() then
		selfSay("Bank account services are currently disabled. You may still {change} coins.", cid)
		bankmanReset(state)
		return
	end
	if state.topic == 2 then
		local amount = lower == "all" and (state.s1 == "deposit" and bank.getRealMoney(cid) or getPlayerBalance(cid)) or bankmanAmount(lower)
		bankmanConfirmAmount(cid, state, amount)
		return
	end
	if state.topic == 3 then
		if input == "" then selfSay("Please say the player's full name, or {no} to cancel.", cid); return end
		state.s3 = input
		bankmanConfirmAmount(cid, state, tonumber(state.s2))
		return
	end
	local verb, argument = lower:match("^(%S+)%s*(.-)$")
	if (verb == "balance" or verb == "deposit" or verb == "withdraw" or verb == "transfer") and not bankmanEnabled() then
		selfSay("Bank account services are currently disabled. You may still {change} coins.", cid)
		bankmanReset(state)
		return
	end
	if verb == "balance" then
		selfSay("Your account balance is " .. getPlayerBalance(cid) .. " gold.", cid)
	elseif verb == "deposit" or verb == "withdraw" or verb == "transfer" then
		state.s1, state.s3 = verb, ""
		if argument == "" then
			state.topic = 2
			selfSay("How much gold would you like to " .. verb .. "? Enter an amount or {all}.", cid)
			return
		end
		local amountText, target = argument:match("^(%d+)%s+to%s+(.+)$")
		if verb == "transfer" and target then
			state.s3 = input:match("^%S+%s+%d+%s+[Tt][Oo]%s+(.+)$") or target
			argument = amountText
		end
		local amount = argument == "all" and (verb == "deposit" and bank.getRealMoney(cid) or getPlayerBalance(cid)) or bankmanAmount(argument)
		bankmanConfirmAmount(cid, state, amount)
	elseif verb == "change" then
		if argument == "platinum" then
			state.topic = 5
			selfSay("Change platinum into {gold} or {crystal}?", cid)
		elseif argument == "gold" or argument == "crystal" then
			state.s3, state.topic = argument, 6
			selfSay("How many " .. coinChanges[argument].unit .. "? Enter a number from 1 to 100.", cid)
		else
			selfSay("Ask for {change gold}, {change platinum}, or {change crystal}.", cid)
		end
	elseif verb == "name" then
		selfSay("I am Bankman Billy.", cid)
	elseif verb == "job" or verb == "help" or verb == "guide" or verb == "bank" then
		selfSay("Use {balance}, {deposit}, {withdraw}, {transfer}, or {change}. For example: deposit 100, withdraw all, or transfer 100 to Player Name.", cid)
	else
		selfSay("Ask for {help} to see my banking services.", cid)
	end
end
