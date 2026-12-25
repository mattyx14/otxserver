local descriptions = {
	["!guildcommands"] = {1, " [page]", "Show this list."},
	["!ranks"] = {1, " [page]", "List ranks and member counts."},
	["!members"] = {1, " [page]", "List guild members by rank and level."},
	["!balance"] = {1, "", "View guild funds.", "Donate: !balance donate <amount>", "Withdraw: !balance pick <amount> (leader only)."},
	["!leave"] = {1, "", "Members and vice-leaders can leave the guild."},
	["!invite"] = {2, " <player>", "Invite a player."},
	["!revoke"] = {2, " <player>", "Revoke an invitation."},
	["!nick"] = {2, " <player>, [nick]", "Set or remove a guild nickname."},
	["!promote"] = {3, " <player>", "Promote to vice-leader."},
	["!demote"] = {3, " <player>", "Move a vice-leader to the default member rank."},
	["!kick"] = {3, " <player>", "Remove a guild member."},
	["!setrankname"] = {3, " <name>", "Create a member rank."},
	["!rankorder"] = {3, " <rank>, <position>", "Reorder member ranks without changing permissions."},
	["!setrank"] = {3, " <player>, <rank>", "Move a member or vice-leader to a member rank."},
	["!renamerank"] = {3, " <old>, [new]", "Rename or restore a rank name."},
	["!deleterank"] = {3, " <rank>[, <replacement>]", "Delete an empty rank. Default ranks need an empty replacement."},
	["!setmotd"] = {3, " <message>", "Set the guild message."},
	["!cleanmotd"] = {3, "", "Remove the guild message."},
	["!passleadership"] = {3, " <player>", "Transfer leadership to a vice-leader."},
	["!disband"] = {3, "", "Show how to disband the guild."},
	["!war"] = {3, " <action>, <guild>", "Manage guild wars."},
	["!guildmeb"] = {1, " [guild]", "List guilds or members of a guild."},
	["!gc"] = {2, " [type,]message", "Send a message to online guild members.", "Use !gc for message type help."},
	["!go"] = {3, "", "Apply your outfit to online guild members."},
}

local optionalModCommands = { ["!guildmeb"] = true, ["!gc"] = true, ["!go"] = true }

local function allowedGroup(groups, group)
	if type(groups) ~= "table" or next(groups) == nil then return true end
	for _, value in ipairs(groups) do
		if value == group then return true end
	end
	return false
end

GuildCommandHelp = {}
GuildCommandHelp.pageSize = 4

function GuildCommandHelp.entries(cid)
	local talks = getTalkActionList()
	local access, group, level = getPlayerAccess(cid), getPlayerGroupId(cid), getPlayerGuildLevel(cid)
	if type(talks) ~= "table" or type(access) ~= "number" or type(group) ~= "number" or
		type(level) ~= "number" or level < GUILDLEVEL_MEMBER or level > GUILDLEVEL_LEADER then
		print("[Error - guild commands] Cannot read the available talk actions or player permissions.")
		return nil
	end
	local enabled = getBooleanFromString(getConfigValue("ingameGuildManagement"))
	local seen, commands, globalCommands, disband = {}, {{}, {}, {}, {}}, {}, false
	for _, talk in ipairs(talks) do
		if access >= talk.access and allowedGroup(talk.groups, group) then
			for _, word in ipairs(string.explode(talk.words, ";")) do
				local command = word:trim()
				local info = descriptions[command]
				if talk.channel == CHANNEL_GUILD and command:sub(1, 1) == "!" and not seen[command] and
					(not info or info[1] <= level) and (command ~= "!leave" or level < GUILDLEVEL_LEADER) and
					(enabled or not info or optionalModCommands[command] or command == "!guildcommands" or command == "!members" or command == "!balance" or command == "!war") then
					seen[command] = true
					local section = info and info[1] or 4
					commands[section][#commands[section] + 1] = command
				elseif talk.channel == -1 and optionalModCommands[command] and info[1] <= level and not seen[command] then
					seen[command] = true
					globalCommands[#globalCommands + 1] = command
				elseif talk.channel ~= CHANNEL_GUILD and command == "!disbandguild" then
					disband = true
				end
			end
		end
	end
	local entries = {}
	local headings = {"ALL MEMBERS", "LEADER AND VICE-LEADER", "LEADER", "OTHER COMMANDS"}
	for section, sectionCommands in ipairs(commands) do
		table.sort(sectionCommands)
		for _, command in ipairs(sectionCommands) do
			entries[#entries + 1] = {command = command, info = descriptions[command], heading = headings[section]}
		end
	end
	table.sort(globalCommands)
	for _, command in ipairs(globalCommands) do
		entries[#entries + 1] = {command = command, info = descriptions[command], heading = "ANY CHANNEL"}
	end
	if enabled and disband and level == GUILDLEVEL_LEADER then
		entries[#entries + 1] = {command = "!disbandguild", info = {3, " [confirm]", "Disband the guild (leader)."}, heading = "DEFAULT CHANNEL"}
	end
	if #entries == 0 then
		print("[Error - guild commands] No guild commands are available.")
		return nil
	end
	return entries, level
end