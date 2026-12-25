local rustedItems = {
	[9808] = { { 2464, 6994 }, { 2483, 3952 }, { 2465, 1502 }, { 2463, 197 } },
	[9809] = { { 2483, 6437 }, { 2464, 4606 }, { 2465, 3029 }, { 2463, 1559 },
		{ 2476, 595 }, { 8891, 283 }, { 2487, 49 } },
	[9810] = { { 2465, 6681 }, { 2463, 3767 }, { 2476, 1832 }, { 2487, 177 }, { 8891, 31 }, { 2466, 10 } },
	[9811] = { { 2648, 6949 }, { 2468, 3692 }, { 2478, 1307 }, { 2647, 133 } },
	[9812] = { { 2468, 5962 }, { 2648, 4037 }, { 2478, 2174 }, { 2647, 1242 }, { 2477, 186 } },
	[9813] = { { 2478, 6500 }, { 2647, 3800 }, { 2477, 200 }, { 2488, 52 }, { 2470, 30 } },
	[9816] = { { 2510, 3137 }, { 2532, 2887 }, { 7460, 929 }, { 2519, 23 }, { 2534, 10 } },
	[9821] = { { 2460, 2200 }, { 2482, 1870 }, { 2459, 1490 }, { 2457, 1010 }, { 2491, 190 }, { 2497, 10 } },
	[9822] = { { 2459, 3156 }, { 2457, 2976 }, { 2491, 963 }, { 2497, 210 }, { 2498, 7 } },
}

function onUse(cid, item, fromPosition, itemEx, toPosition)
	local options = rustedItems[itemEx.itemid]
	if not options then
		return false
	end

	local roll = math.random(10000)
	local eligible = {}
	for _, option in ipairs(options) do
		if roll <= option[2] then
			eligible[#eligible + 1] = option[1]
		end
	end

	local effect = CONST_ME_BLOCKHIT
	if #eligible == 0 then
		if not doRemoveItem(itemEx.uid) then
			doPlayerSendDefaultCancel(cid, RETURNVALUE_NOTPOSSIBLE)
			return true
		end
		doCreatureSay(cid, "The rusted item crumbles during cleaning.", TALKTYPE_MONSTER)
	else
		if not doTransformItem(itemEx.uid, eligible[math.random(#eligible)]) then
			doPlayerSendDefaultCancel(cid, RETURNVALUE_NOTPOSSIBLE)
			return true
		end
		effect = CONST_ME_MAGIC_GREEN
	end

	if not doRemoveItem(item.uid, 1) then
		print("[Error - rustremover] Could not consume rust remover " .. item.uid .. ".")
		doPlayerSendDefaultCancel(cid, RETURNVALUE_NOTPOSSIBLE)
		return true
	end

	local position = toPosition.x == CONTAINER_POSITION and getThingPosition(cid) or toPosition
	doSendMagicEffect(position, effect)
	return true
end