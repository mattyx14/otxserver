local function appendWrapped(lines, text, indent)
	local prefix = string.rep(" ", indent)
	local line = prefix
	for word in text:gmatch("%S+") do
		local remaining = word
		while #remaining > 40 - indent do
			if line ~= prefix then lines[#lines + 1] = line; line = prefix end
			lines[#lines + 1] = prefix .. remaining:sub(1, 40 - indent)
			remaining = remaining:sub(41 - indent)
		end
		if #line + (line ~= prefix and 1 or 0) + #remaining > 40 then
			lines[#lines + 1] = line
			line = prefix
		end
		line = line .. (line ~= prefix and " " or "") .. remaining
	end
	if line ~= prefix then lines[#lines + 1] = line end
end

function onSay(cid, words, param, channel)
	if not isPlayer(cid) then return false end
	if getPlayerGuildId(cid) == 0 then
		doPlayerSendCancel(cid, "You are not in a guild.")
		return true
	end
	local entries, level = GuildCommandHelp.entries(cid)
	if not entries then
		doPlayerSendCancel(cid, "Could not list guild commands. Please contact an administrator.")
		return true
	end
	local pageText = param:match("^%s*(.-)%s*$")
	if pageText ~= "" and not pageText:match("^[1-9]%d*$") then
		doPlayerSendCancel(cid, "Use !guildcommands [page].")
		return true
	end
	local page = pageText == "" and 1 or tonumber(pageText)
	local pages = math.ceil(#entries / GuildCommandHelp.pageSize)
	if not page or page > pages then
		doPlayerSendCancel(cid, "There is no such guild command page.")
		return true
	end
	local lines = {"GUILD COMMANDS - Page " .. page .. "/" .. pages}
	local currentHeading
	for index = (page - 1) * GuildCommandHelp.pageSize + 1, math.min(page * GuildCommandHelp.pageSize, #entries) do
		local entry = entries[index]
		if entry.heading ~= currentHeading then
			lines[#lines + 1] = ""
			lines[#lines + 1] = entry.heading
			currentHeading = entry.heading
		end
		lines[#lines + 1] = ""
		appendWrapped(lines, entry.command .. (entry.info and entry.info[2] or ""), 0)
		if entry.info then
			for detail = 3, #entry.info do
				if entry.command ~= "!balance" or detail ~= 5 or level == GUILDLEVEL_LEADER then
					appendWrapped(lines, entry.info[detail], 2)
				end
			end
		end
	end
	lines[#lines + 1] = ""
	if page < pages then
		lines[#lines + 1] = "Next: !guildcommands " .. (page + 1)
	else
		lines[#lines + 1] = "Use !guildcommands <page>."
	end
	local text = table.concat(lines, "\n")
	if #text > 1018 then
		print("[Error - guild commands] The command page exceeds the popup text limit.")
		doPlayerSendCancel(cid, "The guild command page is too long. Please contact an administrator.")
		return true
	end
	if not doPlayerPopupFYI(cid, text) then
		print("[Error - guild commands] Cannot show the guild command list.")
		doPlayerSendCancel(cid, "Could not show guild commands. Please contact an administrator.")
	end
	return true
end