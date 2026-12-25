local reloadInfo = {
	{ RELOAD_LIBS, "libs", "libraries", "library" },
	{ RELOAD_ACTIONS, "actions", "action" },
	{ RELOAD_CHAT, "chat", "channels" },
	{ RELOAD_CONFIG, "config", "configuration" },
	{
		RELOAD_CREATUREEVENTS,
		"creatureevents", "creature events", "creaturescripts", "creature scripts",
		"creatureevent", "creature event", "creature script", "creaturescript", "creature"
	},
	-- Game servers are available only in login-server builds.
	{ RELOAD_GAMESERVERS, "gameservers", "game servers", "servers" },
	{ RELOAD_GLOBALEVENTS, "globalevents", "global events", "globalevent", "global event", "global" },
	{ RELOAD_GROUPS, "groups", "playergroups", "group" },
	{ RELOAD_HIGHSCORES, "highscores", "scores", "highscore", "score" },
	{ RELOAD_ITEMS, "items", "item" },
	{ RELOAD_MONSTERS, "monsters", "monster" },
	{ RELOAD_MOVEEVENTS, "moveevents", "move events", "movements", "move", "movement" },
	{ RELOAD_NPCS, "npcs", "npc" },
	{ RELOAD_OUTFITS, "outfits", "outfit" },
	{ RELOAD_QUESTS, "quests", "quest" },
	{ RELOAD_RAIDS, "raids", "raid" },
	{ RELOAD_SPELLS, "spells", "spell" },
	{ RELOAD_STAGES, "stages", "experience" },
	{ RELOAD_TALKACTIONS, "talkactions", "talk actions", "talk", "commands", "talkaction", "talk action" },
	{ RELOAD_VOCATIONS, "vocations", "vocation" },
	{ RELOAD_EQUIPMENT, "equipment", "equip" },
	{ RELOAD_MODS, "mods", "modifications" },
	{ RELOAD_ALL, "all", "everything" },
}

function onSay(cid, words, param, channel)
	if param == "" then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Reload type required. Example: items, monsters, raids.")
		return true
	end

	param = param:lower():trim()

	local reloadId = nil
	local reloadName = nil

	for _, v in ipairs(reloadInfo) do
		for i = 2, #v do
			if param == v[i] then
				reloadId = v[1]
				reloadName = v[2]
				break
			end
		end
		if reloadId then
			break
		end
	end

	if not reloadId then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Reload type '" .. param .. "' not found.")
		return true
	end

	if reloadId == RELOAD_ALL and getPlayerAccess(cid) < 3 then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "You are not allowed to reload everything.")
		return true
	end

	doReloadInfo(reloadId, cid)
	doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, "Reloading " .. reloadName .. "...")
	return true
end
