exhaustion = {
	check = function(cid, storage)
		if getPlayerFlagValue(cid, PLAYERFLAG_HASNOEXHAUSTION) then
			return false
		end

		return getCreatureStorage(cid, storage) >= os.time()
	end,

	get = function(cid, storage)
		if getPlayerFlagValue(cid, PLAYERFLAG_HASNOEXHAUSTION) then
			return false
		end

		local exhaust = tonumber(getCreatureStorage(cid, storage))
		if exhaust > 0 then
			local left = exhaust - os.time()
			if left >= 0 then
				return left
			end
		end

		return false
	end,

	format = function(seconds)
		local remaining = math.max(1, math.ceil(seconds))
		local parts = {}
		for _, unit in ipairs({{86400, "day"}, {3600, "hour"}, {60, "minute"}, {1, "second"}}) do
			local count = math.floor(remaining / unit[1])
			if count > 0 then
				parts[#parts + 1] = count .. " " .. unit[2] .. (count == 1 and "" or "s")
				remaining = remaining % unit[1]
			end
		end
		return table.concat(parts, ", ")
	end,

	checkAndNotify = function(cid, storage)
		local remaining = exhaustion.get(cid, storage)
		if remaining == false then return false end
		doPlayerSendCancel(cid, "Please wait " .. exhaustion.format(remaining) .. " before trying this command again.")
		return true
	end,

	commandCooldown = function(cid)
		local seconds = getConfigValue("commandCooldownSeconds")
		if type(seconds) ~= "number" or seconds < 0 or seconds ~= math.floor(seconds)
			or seconds > 9007199254740991 - os.time() then
			print("[Error - command cooldown] commandCooldownSeconds must be a non-negative integer that fits in an exact timestamp.")
			doPlayerSendCancel(cid, "Command cooldown is misconfigured. Please contact an administrator.")
			return false
		end
		return seconds
	end,

	checkCommandAndNotify = function(cid, storage)
		local remaining = exhaustion.get(cid, storage)
		if remaining == false or remaining <= 0 then return false end
		doPlayerSendCancel(cid, "Please wait " .. exhaustion.format(remaining) .. " before trying this command again.")
		return true
	end,

	set = function(cid, storage, time)
		doCreatureSetStorage(cid, storage, math.floor(os.time() + time))
	end,

	make = function(cid, storage, time)
		local exhaust = exhaustion.get(cid, storage)
		if not exhaust then
			exhaustion.set(cid, storage, time)
			return true
		end

		return false
	end,
}
