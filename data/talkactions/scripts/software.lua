function onSay(cid, words, param, channel)
	if not checkExhausted(cid, SYSTEM_STORAGE.SOFTWARE_COOLDOWN) then
		return true
	end

	local msg = ""

	msg = msg .. "The " .. getServerName() .. " Version: (" .. getServerVersion() .. ")\n"
	msg = msg .. "Codename: (" .. getServerCodename() .. ")\n"
	msg = msg .. "Server Developers: " .. getServerDevelopers() .. ".\n\n"

	msg = msg .. "System Information:\n"
	msg = msg .. "--------------------\n"
	msg = msg .. "Architecture: " .. getServerArchitecture() .. "\n"
	msg = msg .. "Operating System: " .. getServerOS() .. "\n"
	msg = msg .. "Build Date: " .. getServerBuildDate() .. "\n"
	msg = msg .. "Compiler: " .. getCompiler() .. "\n\n"

	msg = msg .. "Libraries:\n"
	msg = msg .. "--------------------\n"
	msg = msg .. "Network headers: " .. getNetworkVersion() .. "\n"
	msg = msg .. "XML headers: " .. getXMLVersion() .. "\n"
	msg = msg .. "Lua runtime: " .. getLuaVersion() .. "\n"
	msg = msg .. getAdditionalLibraryVersions() .. "\n"

	doPlayerSendTextMessage(cid, MESSAGE_STATUS_CONSOLE_BLUE, msg)
	return true
end
