windowTransforms = {}

local windowPairs = {
	{ 5303, 6448 }, { 5304, 6449 },
	{ 6436, 6438 }, { 6437, 6439 },
	{ 6440, 6442 }, { 6441, 6443 },
	{ 6444, 6446 }, { 6445, 6447 },
	{ 6450, 6452 }, { 6451, 6453 },
	{ 6454, 6456 }, { 6455, 6457 },
	{ 6458, 6460 }, { 6459, 6461 },
	{ 6462, 6464 }, { 6463, 6465 },
	{ 6466, 6468 }, { 6467, 6469 },
	{ 6470, 6472 }, { 6471, 6473 },
	{ 6788, 6790 }, { 6789, 6791 },
	{ 7025, 7027 }, { 7026, 7028 },
	{ 7029, 7031 }, { 7030, 7032 },
	{ 10264, 10266 }, { 10265, 10267 },
	{ 10488, 10490 }, { 10489, 10491 },
}

for _, pair in ipairs(windowPairs) do
	windowTransforms[pair[1]] = pair[2]
	windowTransforms[pair[2]] = pair[1]
end

function isWindow(itemid)
	if windowTransforms[itemid] then
		return true
	end

	local info = getItemInfo(itemid)
	return info and info.primaryType == "windows" or false
end
