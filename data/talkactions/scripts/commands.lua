local config = {
	ingameGuilds = getBooleanFromString(getConfigValue("ingameGuildManagement")),
}

local guildCommands = { ["!createguild"] = true, ["!joinguild"] = true, ["!disbandguild"] = true }

local function allowedGroup(groups, group)
	if type(groups) ~= "table" or next(groups) == nil then return true end
	for _, value in ipairs(groups) do
		if value == group then return true end
	end
	return false
end

function onSay(cid, words, param, channel)
	if not checkExhausted(cid, SYSTEM_STORAGE.COMMANDS_COOLDOWN) then return true end
	local access, group = getPlayerAccess(cid), getPlayerGroupId(cid)
	local players, staff, seen = {}, {}, {}
	for _, talk in ipairs(getTalkActionList()) do
		if not talk.hidden and access >= talk.access and allowedGroup(talk.groups, group) then
			for _, word in ipairs(string.explode(talk.words, ";")) do
				local command = word:trim()
				local prefix = command:sub(1, 1)
				if not seen[command] and (config.ingameGuilds or not guildCommands[command]) then
					if prefix == "!" or (prefix == "/" and talk.access == 0 and
						(type(talk.groups) ~= "table" or next(talk.groups) == nil)) then
						players[#players + 1] = command
						seen[command] = true
					elseif prefix == "/" then
						staff[#staff + 1] = command
						seen[command] = true
					end
				end
			end
		end
	end
	table.sort(players)
	table.sort(staff)
	local text = "Player commands:\n" .. table.concat(players, "\n")
	if #staff > 0 then text = text .. "\n\nStaff commands:\n" .. table.concat(staff, "\n") end
	doShowTextDialog(cid, ITEM_ACTION_BOOK, text)
	return true
end
