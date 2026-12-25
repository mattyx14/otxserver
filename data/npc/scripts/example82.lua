-- Optimized manual-focus shop NPC

local focuses = {}

local function isFocused(cid)
	for _, v in ipairs(focuses) do
		if v == cid then
			return true
		end
	end
	return false
end

local function addFocus(cid)
	if not isFocused(cid) then
		table.insert(focuses, cid)
	end
end

local function removeFocus(cid)
	for i, v in ipairs(focuses) do
		if v == cid then
			table.remove(focuses, i)
			break
		end
	end
end

local function lookAtFocus()
	for _, v in ipairs(focuses) do
		if isPlayer(v) then
			doNpcSetCreatureFocus(v)
			return
		end
	end
	doNpcSetCreatureFocus(0)
end

-- SHOP ITEMS
local itemWindow = {
	{ id = 2160, subType = 0, buy = 10000, sell = 10000, name = "Test1" },
	{ id = 2152, subType = 0, buy = 100, sell = 100, name = "Test2" },
	{ id = 2148, subType = 0, buy = 1, sell = 1, name = "Test3" },
	{ id = 2173, subType = 0, buy = 10000, sell = 5000, name = "Test4" }
}

local items = {}
for _, item in ipairs(itemWindow) do
	items[item.id] = {
		buyPrice = item.buy,
		sellPrice = item.sell,
		subType = item.subType,
		realName = item.name
	}
end

-- BUY CALLBACK
local function onBuy(cid, item, subType, amount, ignoreCap, inBackpacks)
	local info = items[item]
	if not info then
		selfSay("Ehm... sorry... I'm not selling that.", cid)
		return
	end

	local total = amount * info.buyPrice
	if getPlayerMoney(cid) < total then
		selfSay("Stfu noob, you don't have money.", cid)
		return
	end

	local soldItem, count = doNpcSellItem(cid, item, amount, subType, ignoreCap, inBackpacks)
	if count < amount then
		if count == 0 then
			selfSay("Sorry, but you don't have space to take it.", cid)
		else
			selfSay("You could only carry part of it. I won't take more money than necessary.", cid)
			doPlayerRemoveMoney(cid, count * info.buyPrice, true, true)
		end
	else
		selfSay("Thanks for the money!", cid)
		doPlayerRemoveMoney(cid, total, true, true)
	end
end

-- SELL CALLBACK
local function onSell(cid, item, subType, amount)
	local info = items[item]
	if not info then
		selfSay("Ehm... sorry... I'm not buying that.", cid)
		return
	end

	if subType < 1 then
		subType = -1
	end

	if isNpcTradeContainer(item) then
		local removed = doPlayerRemoveEmptyContainers(cid, item, amount, subType, false, false)
		if removed > 0 then
			doPlayerAddMoney(cid, info.sellPrice * removed)
			selfSay(removed == amount and "Here you are." or "Only " .. removed .. " empty container(s) could be sold.", cid)
		else
			selfSay("You do not have enough empty containers.", cid)
		end
	elseif doPlayerRemoveItem(cid, item, amount, subType) then
		doPlayerAddMoney(cid, info.sellPrice * amount)
		selfSay("Here you are.", cid)
	else
		selfSay("No item, no deal.", cid)
	end
end

-- EVENTS
function onCreatureAppear(cid)
	-- No need to do anything here
end

function onCreatureDisappear(cid)
	if isFocused(cid) then
		selfSay("Hmph!")
		removeFocus(cid)
		if isPlayer(cid) then
			closeShopWindow(cid)
		end
	end
end

function onCreatureSay(cid, type, msg)
	if msg == "hi" and not isFocused(cid) then
		selfSay("Welcome, " .. getCreatureName(cid) .. ".", cid, true)
		selfSay("Ask for {wares} or {trade} to see my example shop.", cid)
		addFocus(cid)

	elseif isFocused(cid) and (msg == "wares" or msg == "trade") then
		selfSay("Pretty nice, right?", cid)
		openShopWindow(cid, itemWindow, onBuy, onSell)

	elseif isFocused(cid) and (msg == "bye" or msg == "goodbye" or msg == "cya") then
		selfSay("Goodbye!", cid, true)
		closeShopWindow(cid)
		removeFocus(cid)
	end
end

function onPlayerCloseChannel(cid)
	if isFocused(cid) then
		selfSay("Hmph!")
		closeShopWindow(cid)
		removeFocus(cid)
	end
end

function onPlayerEndTrade(cid)
	selfSay("It was a pleasure doing business with you.", cid)
end

function onThink()
	for _, focus in ipairs(focuses) do
		if not isCreature(focus) then
			removeFocus(focus)
		else
			local distance = getDistanceTo(focus) or -1
			if distance == -1 or distance > 4 then
				selfSay("Hmph!")
				closeShopWindow(focus)
				removeFocus(focus)
			end
		end
	end

	lookAtFocus()
end
