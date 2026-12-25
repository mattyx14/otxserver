local HIDDEN = {
	-- Owner / identity
	"ownername", "owneremail", "location",

	-- SQL / database
	"sql", "mysql", "database", "db", "sqlhost", "sqlport",
	"sqluser", "sqlpass", "sqldatabase", "encryptiontype",

	-- Passwords / secrets
	"password", "pass", "secret", "token",

	-- VPS / IP / network
	"ip", "blockedvps",

	-- Logs / files
	"runfile", "outputlog",

	-- Dangerous patterns
	"^sql", "^db", "^mysql"
}

function onSay(cid, words, param, channel)
	-- Trim spaces
	param = param:trim()

	-- Basic validation
	if param == "" then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
			"Usage: !config <key>")
		return true
	end

	-- Reject invalid characters
	if param:find("[^%w_%-]") then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
			"Invalid characters. Only letters, numbers, underscore and dash are allowed.")
		return true
	end

	-- Lowercase for safe comparison
	local lower = param:lower()

	-- Block sensitive keys
	for _, str in ipairs(HIDDEN) do
		if lower:find(str) ~= nil then
			doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
				'Config value "' .. param .. '" does not exist.')
			return true
		end
	end

	-- Fetch config value
	local value = getConfigValue(param)

	-- If found
	if value ~= nil then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
			param .. " = " .. tostring(value))
		return true
	end

	-- Not found
	doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE,
		'Config value "' .. param .. '" does not exist.')
	return true
end
