local coins = {
	[ITEM_GOLD_COIN] = {
		to = ITEM_PLATINUM_COIN,
		effect = COLOR_YELLOW,
	},
	[ITEM_PLATINUM_COIN] = {
		from = ITEM_GOLD_COIN,
		to = ITEM_CRYSTAL_COIN,
		effect = COLOR_LIGHTBLUE,
	},
	[ITEM_CRYSTAL_COIN] = {
		from = ITEM_PLATINUM_COIN,
		effect = COLOR_TEAL,
	},
}

local function changeCoins(item, fromId, fromCount, toId, toCount)
	if item.itemid ~= fromId or item.type < fromCount then
		return false
	end

	return doTransformItem(item.uid, toId, toCount)
end

function onUse(cid, item, fromPosition, itemEx, toPosition)
	if getPlayerFlagValue(cid, PLAYERFLAG_CANNOTPICKUPITEM) then
		return false
	end

	local coin = coins[item.itemid]
	if not coin then
		return false
	end

	if coin.to ~= nil and item.type == ITEMCOUNT_MAX then
		if changeCoins(item, item.itemid, item.type, coin.to, 1) then
			doSendAnimatedText(fromPosition, "$$$", coins[coin.to].effect)
		end
	elseif coin.from ~= nil then
		if item.type == 1 then
			if changeCoins(item, item.itemid, 1, coin.from, ITEMCOUNT_MAX) then
				doSendAnimatedText(fromPosition, "$$$", coins[coin.from].effect)
			end
		else
			local change = doCreateItemEx(coin.from, ITEMCOUNT_MAX)
			if change then
				local added
				if fromPosition.x ~= 0xFFFF then
					added = doTileAddItemEx(fromPosition, change) == RETURNVALUE_NOERROR
				else
					added = doAddItemToParentEx(item.uid, change) == RETURNVALUE_NOERROR
				end
				if not added then
					doRemoveItem(change)
					doPlayerSendDefaultCancel(cid, RETURNVALUE_NOTPOSSIBLE)
				elseif doRemoveItem(item.uid, 1) then
					doSendAnimatedText(fromPosition, "$$$", coins[coin.from].effect)
				else
					print("[Error - changegold] Could not consume coin " .. item.uid .. " after delivering change.")
					doPlayerSendDefaultCancel(cid, RETURNVALUE_NOTPOSSIBLE)
				end
			else
				doPlayerSendDefaultCancel(cid, RETURNVALUE_NOTPOSSIBLE)
			end
		end
	end

	return true
end
