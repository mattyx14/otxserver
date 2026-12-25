local bundleRewards = {
	{ 6569, 15 }, -- candy
	{ 2674, 5 }, -- red apple
	{ 2675, 10 }, -- orange
	{ 2687, 20 }, -- cookie; the local client ID differs from Canary
	{ 2688, 10 }, -- candy cane
	{ 6501, 1 }, -- gingerbreadman
	{ 6502, 1 }, -- christmas wreath
	{ 6490, 1 }, -- christmas branch
	{ 6388, 1 }, -- christmas card
}
local decorations = { [6507] = { 6504, 1 }, [6508] = { 6506, 1 }, [6509] = { 6503, 1 } }
local progressAttribute = "christmasBundleRewards"

local function saveProgress(uid, rewards)
	local values = {}
	for _, index in ipairs(rewards) do
		values[#values + 1] = tostring(index)
	end
	return doItemSetAttribute(uid, progressAttribute, "r:" .. table.concat(values, ","))
end

local function loadProgress(uid)
	local value = getItemAttribute(uid, progressAttribute)
	if value == nil then
		return nil
	end
	if type(value) ~= "string" or value:sub(1, 2) ~= "r:" then
		return false
	end
	value = value:sub(3)
	if value ~= "" and not value:match("^%d+[,%d]*%d$") and not value:match("^%d+$") then
		return false
	end

	local rewards, seen = {}, {}
	for part in value:gmatch("[^,]+") do
		local index = tonumber(part)
		if not index or index < 1 or index > #bundleRewards + 1 or seen[index] then
			return false
		end
		seen[index] = true
		rewards[#rewards + 1] = index
	end
	if #rewards > 7 then
		return false
	end
	if table.concat(rewards, ",") ~= value then
		return false
	end
	return rewards
end

local function fail(cid, uid, message)
	print("[Error - christmasbundle] " .. message .. " (item " .. uid .. ").")
	doPlayerSendDefaultCancel(cid, RETURNVALUE_NOTPOSSIBLE)
end

function onUse(cid, item, fromPosition, itemEx, toPosition)
	local decoration = decorations[item.itemid]
	if not decoration then
		return false
	end

	local pending = loadProgress(item.uid)
	if pending == false then
		fail(cid, item.uid, "Invalid reward progress")
		return true
	end
	if pending == nil then
		local available = {}
		for index = 1, #bundleRewards + 1 do
			available[index] = index
		end
		pending = {}
		for index = 1, 7 do
			pending[index] = table.remove(available, math.random(#available))
		end
		if not saveProgress(item.uid, pending) then
			fail(cid, item.uid, "Could not save reward selection")
			return true
		end
	end

	while #pending > 0 do
		local reward = pending[1] == #bundleRewards + 1 and decoration or bundleRewards[pending[1]]
		local created = doCreateItemEx(reward[1], reward[2])
		if not created then
			fail(cid, item.uid, "Could not create a reward")
			return true
		end

		local current = table.remove(pending, 1)
		if not saveProgress(item.uid, pending) then
			doRemoveItem(created)
			fail(cid, item.uid, "Could not save reward progress")
			return true
		end

		if doPlayerAddItemEx(cid, created, true) ~= RETURNVALUE_NOERROR then
			doRemoveItem(created)
			table.insert(pending, 1, current)
			if not saveProgress(item.uid, pending) then
				fail(cid, item.uid, "Could not restore an undelivered reward")
			else
				doPlayerSendTextMessage(cid, MESSAGE_STATUS_DEFAULT, "Some gifts could not be delivered. Use the bundle again to receive the remaining gifts.")
			end
			return true
		end
	end

	if not doRemoveItem(item.uid, 1) then
		fail(cid, item.uid, "Could not remove the completed bundle")
		return true
	end

	doSendMagicEffect(getThingPosition(cid), CONST_ME_GIFT_WRAPS)
	return true
end