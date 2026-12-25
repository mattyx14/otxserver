local ICE_SCULPTURES = { [7441] = 7442, [7442] = 7444, [7444] = 7445, [7445] = 7446 }
local MARBLE_SCULPTURES = {
	{ 10000, 11346, "This little figurine of Tibiasula was masterfully sculpted by %s." },
	{ 26764, 11345, "This little figurine made by %s has some room for improvement." },
	{ 60000, 11344, "This shoddy work was made by %s." },
}

local SKINS = {
	[5908] = {
		-- Minotaurs
		[2830] = { 25000, 5878 },
		[2871] = { 25000, 5878 },
		[2866] = { 25000, 5878 },
		[2876] = { 25000, 5878 },
		[3090] = { 25000, 5878 },
		[5969] = { 25000, 5878, 3091 },
		[5981] = { 25000, 5878, 2867 },
		[5982] = { 25000, 5878, 2872 },
		[5983] = { 25000, 5878, 2877 },

		-- Low Class Lizards
		[4259] = { 25000, 5876 },
		[4262] = { 25000, 5876 },
		[4256] = { 25000, 5876 },
		[6040] = { 25000, 5876, 4260 },
		[6041] = { 25000, 5876, 4263 },
		[4251] = { 25000, 5876, 4257 },

		-- High Class Lizards
		[11288] = { 25000, 5876, 11286 },
		[11285] = { 25000, 5876, 11286 },
		[11280] = { 25000, 5876, 11278 },
		[11277] = { 25000, 5876, 11278 },
		[11272] = { 25000, 5876, 11270 },
		[11269] = { 25000, 5876, 11270 },
		[11284] = { 25000, 5876, 11282 },
		[11281] = { 25000, 5876, 11282 },
		[11276] = { 25000, 5876, 11274 },
		[11273] = { 25000, 5876, 11274 },

		-- Dragons
		[3104] = { 25000, 5877 },
		[2844] = { 25000, 5877 },
		[5973] = { 25000, 5877, 3105 },

		-- Dragon Lords
		[2881] = { 25000, 5948 },
		[5984] = { 25000, 5948, 2882 },

		-- Behemoths
		[2931] = { 15000, 5930 },
		[5999] = { 15000, 5930, 2932 },

		-- Bone Beasts
		[3031] = { 25000, 5925 },
		[6030] = { 25000, 5925, 3032 },

		-- The Mutated Pumpkin
		[8961] = {
			{ 5000, 7487 },
			{ 10000, 7737 },
			{ 20000, 6492 },
			{ 30000, 8860 },
			{ 45000, 2683 },
			{ 60000, 2096 },
			{ 90000, 9005, 50 },
		},
	},
	[5942] = {
		-- Demon
		[2916] = { 25000, 5906 },
		[5995] = { 25000, 5906, 2917 },

		-- Vampire
		[2956] = { 25000, 5905 },
		[6006] = { 25000, 5905, 2957 },
		[9660] = { 25000, 5905, 9658 },
		[9654] = { 25000, 5905, 9658 },
		[8937] = { 25000, 5905, 8939 },
		[8938] = { 25000, 5905, 8939 },
	},
}

local function sculpturePosition(cid, position)
	return position.x == CONTAINER_POSITION and getThingPosition(cid) or position
end

local function sculpt(cid, item, position)
	local roll = math.random(1, 100000)
	local ice = ICE_SCULPTURES[item.itemid]
	if ice then
		if roll <= 22344 then
			if not doTransformItem(item.uid, ice) or getThing(item.uid).itemid ~= ice then
				doPlayerSendDefaultCancel(cid, RETURNVALUE_NOTPOSSIBLE)
				return true
			end
		else
			if not doRemoveItem(item.uid, 1) then
				doPlayerSendDefaultCancel(cid, RETURNVALUE_NOTPOSSIBLE)
				return true
			end
			doCreatureSay(cid, "The attempt of sculpting failed miserably.", TALKTYPE_MONSTER)
		end
	else
		local statue
		for _, entry in ipairs(MARBLE_SCULPTURES) do
			if roll <= entry[1] then
				statue = entry
				break
			end
		end
		if statue then
			local reward = doCreateItemEx(statue[2], 1)
			if not reward then
				doPlayerSendDefaultCancel(cid, RETURNVALUE_NOTPOSSIBLE)
				return true
			end
			if not doItemSetAttribute(reward, "description", statue[3]:format(getCreatureName(cid))) or
				doPlayerAddItemEx(cid, reward, true) ~= RETURNVALUE_NOERROR then
				if not doRemoveItem(reward) then
					print("[Error - skinning] Could not remove undelivered marble statue " .. reward .. ".")
				end
				doPlayerSendDefaultCancel(cid, RETURNVALUE_NOTPOSSIBLE)
				return true
			end
			if not doRemoveItem(item.uid, 1) then
				if not doRemoveItem(reward, 1) then
					print("[Error - skinning] Could not remove marble statue " .. reward .. " after material removal failed.")
				end
				doPlayerSendDefaultCancel(cid, RETURNVALUE_NOTPOSSIBLE)
				return true
			end
		else
			if not doRemoveItem(item.uid, 1) then
				doPlayerSendDefaultCancel(cid, RETURNVALUE_NOTPOSSIBLE)
				return true
			end
			doCreatureSay(cid, "Your attempt at shaping that marble rock failed miserably.", TALKTYPE_MONSTER)
		end
	end

	doSendMagicEffect(sculpturePosition(cid, position), CONST_ME_HITAREA)
	return true
end

function onUse(cid, item, fromPosition, itemEx, toPosition)
	if item.itemid == 5908 and (ICE_SCULPTURES[itemEx.itemid] or itemEx.itemid == 11343) then
		return sculpt(cid, itemEx, toPosition)
	end

	local toolSkins = SKINS[item.itemid]
	local skin = toolSkins and toolSkins[itemEx.itemid]
	if skin == nil or getItemAttribute(itemEx.uid, "summon") ~= nil then
		doPlayerSendDefaultCancel(cid, RETURNVALUE_NOTPOSSIBLE)
		return true
	end

	local random = math.random(1, 100000)
	local rewardId, rewardCount
	if type(skin[1]) == "table" then
		for _, entry in ipairs(skin) do
			if random <= entry[1] then
				rewardId, rewardCount = entry[2], entry[3] or 1
				break
			end
		end

		if not rewardId then
			doSendMagicEffect(toPosition, CONST_ME_POFF)
			return true
		end
	elseif random <= skin[1] then
		rewardId, rewardCount = skin[2], 1
	end

	local reward
	if rewardId then
		reward = doCreateItemEx(rewardId, rewardCount)
		if not reward then
			doPlayerSendDefaultCancel(cid, RETURNVALUE_NOTPOSSIBLE)
			return true
		end
	end

	local transformedId = type(skin[1]) == "table" and itemEx.itemid + 1 or skin[3] or itemEx.itemid + 1
	if not doTransformItem(itemEx.uid, transformedId) or getThing(itemEx.uid).itemid ~= transformedId then
		if reward and not doRemoveItem(reward) then
			print("[Error - skinning] Could not remove undelivered reward " .. reward .. ".")
		end
		doPlayerSendDefaultCancel(cid, RETURNVALUE_NOTPOSSIBLE)
		return true
	end

	if reward and doPlayerAddItemEx(cid, reward, true) ~= RETURNVALUE_NOERROR then
		if not doRemoveItem(reward) then
			print("[Error - skinning] Could not remove undelivered reward " .. reward .. ".")
		end
		if not doTransformItem(itemEx.uid, itemEx.itemid) or getThing(itemEx.uid).itemid ~= itemEx.itemid then
			print("[Error - skinning] Could not restore corpse " .. itemEx.uid .. " after reward delivery failed.")
		end
		doPlayerSendDefaultCancel(cid, RETURNVALUE_NOTPOSSIBLE)
		return true
	end

	doSendMagicEffect(toPosition, reward and CONST_ME_MAGIC_GREEN or CONST_ME_POFF)
	return true
end
