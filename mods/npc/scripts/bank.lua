-- NPC SYSTEM MUST BE DECLARED FIRST
local keywordHandler = KeywordHandler:new()
local npcHandler = NpcHandler:new(keywordHandler)
NpcSystem.parseParameters(npcHandler)

-- CONFIG
local config = {
	pinEnabled = false,
	pinMin = 4,
	pinMax = 4,
	pinStorage = SYSTEM_STORAGE.BANK_PIN,
	blockedVocations = {0},

	spamCooldown = 2,
	spamMaxWarnings = 3
}

-- STATE TABLES
local Topic, count, transfer = {}, {}, {}
local pin = {}
local lastAction = {}
local spamCount = {}

-- USE GLOBAL BANK LIB
-- bank.getRealMoney(cid)
-- bank.deposit(cid, amount)
-- bank.withdraw(cid, amount)
-- bank.transfer(cid, amount, target)

-- ANTI-SPAM
local function canAct(cid)
	if Topic[cid] ~= nil then return true end

	local now = os.time()
	if not lastAction[cid] then
		lastAction[cid] = now
		spamCount[cid] = 0
		return true
	end

	if now - lastAction[cid] < config.spamCooldown then
		spamCount[cid] = spamCount[cid] + 1
		if spamCount[cid] >= config.spamMaxWarnings then
			npcHandler:say("Please slow down.", cid)
		else
			npcHandler:say("You are sending messages too fast.", cid)
		end
		return false
	end

	lastAction[cid] = now
	spamCount[cid] = 0
	return true
end

-- UTILITIES
local function getCount(s)
	local value = s:match("^%s*(%d+)%s*$") or s:match("^%s*%S+%s+(%d+)%s*$") or
		s:match("^%s*%S+%s+(%d+)%s+to%s+.+$")
	if not value then return s:find("%d") and 0 or -1 end
	local amount = tonumber(value)
	return bank.validAmount(amount) and amount or 0
end

local function findPlayer(name)
	local q = db.getResult(
		"SELECT name FROM players WHERE name="
			.. db.escapeString(name)
			.. " AND world_id = "
			.. getWorldId()
			.. " LIMIT 1"
	)
	if q:getID() == -1 then return nil end
	local r = q:getDataString("name")
	q:free()
	return r
end

-- NPC CALLBACKS
function onCreatureAppear(cid)
	if not isPlayer(cid) then return true end
	npcHandler:onCreatureAppear(cid)
end

function onCreatureDisappear(cid)
	if not isPlayer(cid) then return true end
	npcHandler:onCreatureDisappear(cid)
	Topic[cid], count[cid], transfer[cid], pin[cid] = nil, nil, nil, nil
	lastAction[cid], spamCount[cid] = nil, nil
end

function onCreatureSay(cid, type, msg)
	if not isPlayer(cid) then return true end
	npcHandler:onCreatureSay(cid, type, msg)
end

function onThink()
	npcHandler:onThink()
end

-- GREET
function greet(cid)
	Topic[cid], count[cid], transfer[cid], pin[cid] = nil, nil, nil, nil
	return true
end

-- MAIN LOGIC
function creatureSayCallback(cid, type, msg)
	if not npcHandler:isFocused(cid) then return false end

	if Topic[cid] == nil then
		if not canAct(cid) then return true end
	end

	local originalMessage = msg
	msg = msg:lower()
	local number = getCount(msg)

	if not getBooleanFromString(getConfigInfo("bankSystem")) and
		((Topic[cid] and Topic[cid] >= 1 and Topic[cid] <= 7) or
		msgcontains(msg, "balance") or msgcontains(msg, "deposit") or
		msgcontains(msg, "withdraw") or msgcontains(msg, "transfer")) then
		Topic[cid], count[cid], transfer[cid] = nil, nil, nil
		npcHandler:say("Bank account services are currently disabled. You may still change coins.", cid)
		return true
	end

	if Topic[cid] == 6 then
		local name = originalMessage:match("^%s*(.-)%s*$")
		if name == "" then
			npcHandler:say("Please tell me the recipient's name.", cid)
			return true
		end
		transfer[cid] = name
		npcHandler:say("Transfer " .. count[cid] .. " gold to " .. name .. "? {yes} or {no}?", cid)
		Topic[cid] = 7
		return true
	end

	if Topic[cid] == 7 then
		if msg == "yes" then
			local _, text = bank.transfer(cid, count[cid], transfer[cid])
			npcHandler:say(text, cid)
		elseif msg == "no" then
			npcHandler:say("Transfer cancelled.", cid)
		else
			npcHandler:say("Please answer {yes} or {no}.", cid)
			return true
		end
		count[cid], transfer[cid], Topic[cid] = nil, nil, nil
		return true
	end

	-- GUIDE
	if msgcontains(msg, "guide") then
		npcHandler:say("Commands: balance, deposit, withdraw, transfer.", cid)
		npcHandler:say("Coin change: change gold, platinum, crystal.", cid)
		npcHandler:say("Examples: deposit 100, withdraw 50, transfer 100 to Player.", cid)
		Topic[cid] = nil
		return true
	end

	-- BALANCE
	if msgcontains(msg, "balance") then
		npcHandler:say("Your account balance is " .. getPlayerBalance(cid) .. " gold.", cid)
		Topic[cid] = nil
		return true
	end

	-- WITHDRAW
	if msgcontains(msg, "withdraw") and number ~= -1 then
		if not bank.validAmount(number) then
			npcHandler:say("Invalid amount.", cid)
			Topic[cid] = nil
		elseif getPlayerBalance(cid) < number then
			npcHandler:say("Not enough balance.", cid)
			Topic[cid] = nil
		else
			npcHandler:say("Withdraw " .. number .. " gold?", cid)
			count[cid] = number
			Topic[cid] = 4
		end
		return true
	end

	if msgcontains(msg, "withdraw all") then
		local bal = getPlayerBalance(cid)
		if bal <= 0 then
			npcHandler:say("You have no money.", cid)
			Topic[cid] = nil
		else
			npcHandler:say("Withdraw " .. bal .. " gold?", cid)
			count[cid] = bal
			Topic[cid] = 4
		end
		return true
	end

	if msgcontains(msg, "withdraw") and number == -1 then
		npcHandler:say("How much do you want to withdraw?", cid)
		Topic[cid] = 3
		return true
	end

	if Topic[cid] == 3 then
		if not bank.validAmount(number) then
			npcHandler:say("Invalid amount.", cid)
			Topic[cid] = nil
		elseif getPlayerBalance(cid) < number then
			npcHandler:say("Not enough balance.", cid)
			Topic[cid] = nil
		else
			npcHandler:say("Withdraw " .. number .. " gold?", cid)
			count[cid] = number
			Topic[cid] = 4
		end
		return true
	end

	if Topic[cid] == 4 then
		if msgcontains(msg, "yes") then
			local ok, text = bank.withdraw(cid, count[cid])
			npcHandler:say(text, cid)
		else
			npcHandler:say("Withdraw cancelled.", cid)
		end
		count[cid] = nil
		Topic[cid] = nil
		return true
	end

	-- DEPOSIT
	if msgcontains(msg, "deposit all") then
		local money = bank.getRealMoney(cid)
		if money <= 0 then
			npcHandler:say("You don't have any gold.", cid)
			Topic[cid] = nil
		else
			npcHandler:say("Deposit " .. money .. " gold?", cid)
			count[cid] = money
			Topic[cid] = 2
		end
		return true
	end

	if msgcontains(msg, "deposit") and number ~= -1 then
		local money = bank.getRealMoney(cid)
		if not bank.validAmount(number) then
			npcHandler:say("Invalid amount.", cid)
			Topic[cid] = nil
		elseif money >= number then
			npcHandler:say("Deposit " .. number .. " gold?", cid)
			count[cid] = number
			Topic[cid] = 2
		else
			npcHandler:say("You do not have enough gold.", cid)
			Topic[cid] = nil
		end
		return true
	end

	if msgcontains(msg, "deposit") then
		npcHandler:say("How much do you want to deposit?", cid)
		Topic[cid] = 1
		return true
	end

	if Topic[cid] == 1 then
		local money = bank.getRealMoney(cid)
		if number <= 0 then
			npcHandler:say("Invalid amount.", cid)
			Topic[cid] = nil
		elseif money < number then
			npcHandler:say("You do not have enough gold.", cid)
			Topic[cid] = nil
		else
			npcHandler:say("Deposit " .. number .. " gold?", cid)
			count[cid] = number
			Topic[cid] = 2
		end
		return true
	end

	if Topic[cid] == 2 then
		if msgcontains(msg, "yes") then
			local ok, text = bank.deposit(cid, count[cid])
			npcHandler:say(text, cid)
		else
			npcHandler:say("Deposit cancelled.", cid)
		end
		count[cid] = nil
		Topic[cid] = nil
		return true
	end

	-- TRANSFER
	if msgcontains(msg, "transfer") and number ~= -1 then
		if not bank.validAmount(number) then
			npcHandler:say("Invalid amount.", cid)
			Topic[cid] = nil
		elseif getPlayerBalance(cid) >= number then
			count[cid] = number
			local target = originalMessage:match("^%s*%S+%s+%d+%s+[Tt][Oo]%s+(.+)%s*$")
			if target then
				transfer[cid] = target:match("^%s*(.-)%s*$")
				npcHandler:say("Transfer " .. number .. " gold to " .. transfer[cid] .. "? {yes} or {no}?", cid)
				Topic[cid] = 7
			else
				npcHandler:say("Who do you want to transfer to?", cid)
				Topic[cid] = 6
			end
		else
			npcHandler:say("Not enough balance.", cid)
			Topic[cid] = nil
		end
		return true
	end

	if msgcontains(msg, "transfer") then
		npcHandler:say("How much do you want to transfer?", cid)
		Topic[cid] = 5
		return true
	end

	if Topic[cid] == 5 then
		if number <= 0 then
			npcHandler:say("Invalid amount.", cid)
			Topic[cid] = nil
		elseif getPlayerBalance(cid) < number then
			npcHandler:say("Not enough balance.", cid)
			Topic[cid] = nil
		else
			npcHandler:say("Who do you want to transfer to?", cid)
			count[cid] = number
			Topic[cid] = 6
		end
		return true
	end

	-- COIN CHANGE
	if msgcontains(msg, "change gold") then
		npcHandler:say("How many platinum coins?", cid)
		Topic[cid] = 8
		return true
	end

	if Topic[cid] == 8 then
		local _, text = npcExchangeCoins(cid, 2148, 100, 2152, 1, number)
		npcHandler:say(text, cid)
		Topic[cid] = nil
		return true
	end

	if msgcontains(msg, "change platinum") then
		npcHandler:say("Gold or crystal?", cid)
		Topic[cid] = 9
		return true
	end

	if Topic[cid] == 9 then
		if msgcontains(msg, "gold") then
			npcHandler:say("How many platinum coins?", cid)
			Topic[cid] = 10
		elseif msgcontains(msg, "crystal") then
			npcHandler:say("How many crystal coins?", cid)
			Topic[cid] = 12
		else
			npcHandler:say("Invalid option.", cid)
			Topic[cid] = nil
		end
		return true
	end

	if Topic[cid] == 10 then
		local _, text = npcExchangeCoins(cid, 2152, 1, 2148, 100, number)
		npcHandler:say(text, cid)
		Topic[cid] = nil
		return true
	end

	if Topic[cid] == 12 then
		local _, text = npcExchangeCoins(cid, 2152, 100, 2160, 1, number)
		npcHandler:say(text, cid)
		Topic[cid] = nil
		return true
	end

	if msgcontains(msg, "change crystal") then
		npcHandler:say("How many crystal coins?", cid)
		Topic[cid] = 13
		return true
	end

	if Topic[cid] == 13 then
		local _, text = npcExchangeCoins(cid, 2160, 1, 2152, 100, number)
		npcHandler:say(text, cid)
		Topic[cid] = nil
		return true
	end

	return true
end

-- REGISTER CALLBACKS
npcHandler:setCallback(CALLBACK_GREET, greet)
npcHandler:setCallback(CALLBACK_MESSAGE_DEFAULT, creatureSayCallback)
npcHandler:addModule(FocusModule:new())
