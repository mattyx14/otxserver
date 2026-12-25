local common = { "orc warrior", "dworc voodoomaster", "dwarf guard", "minotaur mage", "rat" }
local standard = { "frost giant", "pig" }
local deluxe = { "juggernaut", "black sheep" }
local costumes = {
	[7737] = common,
	[7739] = deluxe,
	[9075] = common,
	[9076] = standard,
	[9077] = deluxe,
}
local duration = 50 * 60 * 1000

function onUse(cid, item, fromPosition, itemEx, toPosition)
	local options = costumes[item.itemid]
	if not options then
		return false
	end

	if not doSetMonsterOutfit(cid, options[math.random(#options)], duration) then
		doPlayerSendDefaultCancel(cid, RETURNVALUE_NOTPOSSIBLE)
		return true
	end

	if not doRemoveItem(item.uid, 1) then
		print("[Error - costumebag] Could not consume costume bag " .. item.uid .. ".")
		doPlayerSendDefaultCancel(cid, RETURNVALUE_NOTPOSSIBLE)
		return true
	end

	doSendMagicEffect(getThingPosition(cid), CONST_ME_MAGIC_RED)
	return true
end