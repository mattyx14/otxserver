local function split(value, separator)
	local result, start = {}, 1
	while true do
		local pos = value:find(separator, start, true)
		local part = pos and value:sub(start, pos - 1) or value:sub(start)
		result[#result + 1] = part:match("^%s*(.-)%s*$")
		if not pos then return result end
		start = pos + 1
	end
end

local function failure(cid)
	print("[Error - autoloot] Could not update or read autoloot for player " .. cid .. ".")
	doPlayerSendCancel(cid, "Could not process autoloot. Please check the server log.")
end

local function titleCase(name)
	return name:sub(1, 1):upper() .. name:sub(2):gsub(" (%l)", function(letter) return " " .. letter:upper() end)
end

function onSay(cid, words, param, channel)
	local state = getPlayerAutoLootState(cid)
	if not state then failure(cid); return true end
	if not state.enabled then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Autoloot is disabled.")
		return true
	end
	local params = split(param, ",")
	local command = params[1]:lower()
	if command == "on" and state.limitReached and not state.premium then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_RED, "[AUTOLOOT]: You reached the maximum items in autoloot.")
		return true
	end
	if command == "on" or command == "off" then
		local enabled = command == "on"
		if not configurePlayerAutoLoot(cid, "enabled", enabled) then failure(cid); return true end
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Autoloot Status: " .. (enabled and "Enabled" or "Disabled") .. ".")
		return true
	end
	if command == "clear" or command == "clean" then
		if not configurePlayerAutoLoot(cid, "clear") then failure(cid); return true end
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "All items removed from Autoloot.")
		return true
	end
	local moneyIds, moneyParts = {}, split(state.moneyIds, ";")
	for _, value in ipairs(moneyParts) do
		local number = value:match("^%s*([+-]?%d+)")
		local id = number and tonumber(number)
		if id and id >= -2147483648 and id <= 2147483647 then moneyIds[id % 65536] = true end
	end
	if command == "list" or command == "lista" then
		local items = {}
		for _, item in ipairs(state.items) do
			if not moneyIds[item.id] then items[#items + 1] = #items + 1 .. ": " .. titleCase(item.name) .. "\n" end
		end
		if not doPlayerPopupFYI(cid, #items == 0 and "Nothing Added." or table.concat(items)) then failure(cid) end
		return true
	end
	if command == "money" then
		if #params < 2 then
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Usage: !autoloot money, bank/bag")
			return true
		end
		local mode = params[2]:lower()
		if mode ~= "bank" and mode ~= "bag" then
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Invalid money mode. Use bank or bag.")
			return true
		end
		if not configurePlayerAutoLoot(cid, "moneyToBank", mode == "bank") then failure(cid); return true end
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "AutoMoney Collect Mode: " .. (mode == "bank" and "Bank" or "Bag") .. ".")
		return true
	end
	if command == "add" or command == "remove" then
		if #params < 2 then
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Usage: !autoloot add, item name")
			return true
		end
		local adding, success, errors = command == "add", {}, {}
		for i = 2, #params do
			local name = params[i]
			local id = name ~= "" and getItemIdByName(name, true) or false
			if id and id > 0 then
				local result = changePlayerAutoLootItem(cid, id, adding)
				if not result then failure(cid); return true end
				local list = result == "changed" and success or errors
				list[#list + 1] = name
			else
				errors[#errors + 1] = name == "" and "<empty>" or name
			end
		end
		local message = "Autoloot -> " .. (adding and "Added" or "Removed") .. ": " ..
			(#success > 0 and table.concat(success, ", ") or "None") .. ". Errors: " ..
			(#errors > 0 and table.concat(errors, ", ") or "None") .. "."
		doPlayerSendTextMessage(cid, adding and MESSAGE_STATUS_CONSOLE_RED or MESSAGE_STATUS_CONSOLE_ORANGE, message)
		state = getPlayerAutoLootState(cid)
		if not state then failure(cid); return true end
		if state.limitReached and not state.premium then
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_RED,
				"[AUTOLOOT]: You reached the maximum items in autoloot, buy Premium to unlock more slots.")
		end
		return true
	end
	local used = (#state.items - #moneyParts) % 65536
	local maximum = (state.premium and state.premiumSlots or state.freeSlots) % 65536
	local message = "_____Perfect AutoLoot System_____\n\n" ..
		"AutoLoot Status: " .. state.status .. "\nAutoMoney Mode: " .. state.moneyMode .. "\n\n" ..
		"Commands:\n!autoloot on/off\n!autoloot money, bank/bag\n" ..
		"!autoloot add, item name, item name, ...\n!autoloot remove, item name, item name, ...\n" ..
		"!autoloot list\n!autoloot clear\n\n------------------------------\n" ..
		"Slots used: " .. used .. "/" .. maximum .. "\n-----------------------------\n\n" ..
		"Free Account slots: " .. state.freeSlots .. "\nPremium Account Slots: " .. state.premiumSlots
	if not doPlayerPopupFYI(cid, message) then failure(cid) end
	return true
end