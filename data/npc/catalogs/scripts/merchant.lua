function npcOpenMerchantShop(cid, itemlist)
	return openShopWindow(cid, itemlist, -1, -1, true)
end

function npcCloseMerchantShop(cid)
	if getShopOwner(cid) == getNpcId() then
		return closeShopWindow(cid)
	end
	return false
end

function npcConfirmMerchantTrade(cid, state, operation)
	local item = state.listname
	if state.amount > 1 then
		item = state.amount .. " " .. state.listpname
	end
	return selfSay("Do you want to " .. operation .. " " .. item .. " for " .. state.price * state.amount .. " gold? {yes} or {no}?", cid)
end
