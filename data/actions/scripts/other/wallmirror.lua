local COOLDOWN_SECONDS = 20 * 60 * 60
local messages = {
	"You look fine today.",
	"You look tired.",
	"You look ready for an adventure.",
	"You take a moment to inspect your appearance.",
}

function onUse(cid, item, fromPosition, itemEx, toPosition)
	if exhaustion.check(cid, SYSTEM_STORAGE.MIRROR_COOLDOWN) then
		doCreatureSay(cid, "You have already checked your appearance recently.", TALKTYPE_MONSTER)
		return true
	end

	if not doCreatureSetStorage(cid, SYSTEM_STORAGE.MIRROR_COOLDOWN, os.time() + COOLDOWN_SECONDS) then
		doPlayerSendDefaultCancel(cid, RETURNVALUE_NOTPOSSIBLE)
		return true
	end

	doCreatureSay(cid, messages[math.random(#messages)], TALKTYPE_MONSTER)
	return true
end