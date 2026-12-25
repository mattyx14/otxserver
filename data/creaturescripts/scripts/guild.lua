local function sendGuildCommandIndex(cid, guildId)
	if not isPlayer(cid) or getPlayerGuildId(cid) ~= guildId then return end
	local level = getPlayerGuildLevel(cid)
	if type(level) ~= "number" then
		print("[Error - guild commands] Cannot read the player's guild level.")
		doPlayerSendCancel(cid, "Could not list guild commands. Please contact an administrator.")
		return
	end
	if level < GUILDLEVEL_VICE then return end
	local entries = GuildCommandHelp.entries(cid)
	if not entries then
		doPlayerSendCancel(cid, "Could not list guild commands. Please contact an administrator.")
		return
	end
	local messages = {"Guild commands: use !guildcommands <page> in this channel for details."}
	local pages = math.ceil(#entries / GuildCommandHelp.pageSize)
	for page = 1, pages do
		local names = {}
		for index = (page - 1) * GuildCommandHelp.pageSize + 1, math.min(page * GuildCommandHelp.pageSize, #entries) do
			names[#names + 1] = entries[index].command
		end
		messages[#messages + 1] = "Page " .. page .. ": " .. table.concat(names, ", ")
	end
	for _, message in ipairs(messages) do
		if #message > 8192 then
			print("[Error - guild commands] The command index exceeds the channel message limit.")
			doPlayerSendCancel(cid, "Could not show the guild command index. Please contact an administrator.")
			return
		end
	end
	for _, message in ipairs(messages) do
		if not doPlayerSendChannelMessage(cid, "", message, TALKTYPE_GAMEMASTER_CHANNEL, CHANNEL_GUILD) then
			print("[Error - guild commands] Cannot send the guild command index.")
			doPlayerSendCancel(cid, "Could not show the guild command index. Please contact an administrator.")
			return
		end
	end
end

function onChannelJoin(cid, channelId, users)
	if channelId ~= CHANNEL_GUILD then
		return true
	end

	for _, pid in pairs(users) do
		doPlayerSendChannelMessage(
			pid,
			"",
			"Player " .. getCreatureName(cid) .. " has entered the channel.",
			TALKTYPE_CHANNEL_HIGHLIGHT,
			CHANNEL_GUILD
		)
	end

	local guildId = getPlayerGuildId(cid)
	if guildId and guildId ~= 0 then
		local guildMotd = getGuildMotd(guildId)
		if guildMotd and guildMotd ~= "" then
			addEvent(
				valid(doPlayerSendChannelMessage),
				150,
				cid,
				"",
				"Message of the Day: " .. guildMotd,
				TALKTYPE_GAMEMASTER_CHANNEL,
				CHANNEL_GUILD
			)
		end
		addEvent(sendGuildCommandIndex, 250, cid, guildId)
	end

	return true
end

function onChannelLeave(cid, channelId, users)
	if channelId ~= CHANNEL_GUILD then
		return true
	end

	for _, pid in pairs(users) do
		doPlayerSendChannelMessage(
			pid,
			"",
			"Player " .. getCreatureName(cid) .. " has left the channel.",
			TALKTYPE_CHANNEL_HIGHLIGHT,
			CHANNEL_GUILD
		)
	end

	return true
end
