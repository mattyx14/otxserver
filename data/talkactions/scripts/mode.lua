local config = {
	optional = { "1", "optional", "optionalpvp", "opt", "o" },
	open = { "2", "open", "openpvp", "op" },
	hardcore = { "3", "hardcore", "hardcorepvp", "hc", "h" }
}

function onSay(cid, words, param, channel)
	-- Basic validation
	if param == "" then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
			"You must specify a world type: optional, open or hardcore.")
		return true
	end

	-- Normalize input
	param = param:lower():trim()

	-- Current world type (for feedback)
	local worldName = ""

	-- Match input with config lists
	if table.isStrIn(param, config.optional) then
		setWorldType(WORLDTYPE_OPTIONAL)
		worldName = "Optional PvP"

	elseif table.isStrIn(param, config.open) then
		setWorldType(WORLDTYPE_OPEN)
		worldName = "Open PvP"

	elseif table.isStrIn(param, config.hardcore) then
		setWorldType(WORLDTYPE_HARDCORE)
		worldName = "Hardcore PvP"

	else
		doPlayerSendCancel(cid, "Invalid world type. Use: optional, open or hardcore.")
		return true
	end

	-- Broadcast change
	doBroadcastMessage("Gameworld type set to: " .. worldName .. ".", MESSAGE_EVENT_ADVANCE)
	return true
end
