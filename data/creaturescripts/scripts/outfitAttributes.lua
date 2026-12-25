local function getOutfitStatus(cid, outfit)
	local active = hasOutfitAddonAttributes(outfit.lookType, outfit.lookAddons, getPlayerVocation(cid))
	return active
end

function onLogin(cid)
	local outfit = getCreatureOutfit(cid)
	if getOutfitStatus(cid, outfit) then
		local name = getOutfitNameByLooktype(outfit.lookType) or ("lookType " .. outfit.lookType)
		doPlayerSendTextMessage(cid, MESSAGE_INFO_DESCR,
			string.format("Atributos activos: %s (addons %d).", name, outfit.lookAddons))
	end
	return true
end

function onOutfit(cid, old, current)
	if old.lookType == current.lookType and old.lookAddons == current.lookAddons then
		return true
	end

	if not getOutfitStatus(cid, current) then
		return true
	end

	local currentName = getOutfitNameByLooktype(current.lookType) or ("lookType " .. current.lookType)
	doPlayerSendTextMessage(cid, MESSAGE_INFO_DESCR,
		string.format("Atributos activos: %s (addons %d).", currentName, current.lookAddons))
	return true
end
