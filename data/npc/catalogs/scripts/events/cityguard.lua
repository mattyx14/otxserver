-- Optimized Guard NPC (Skull Hunter)

local target = 0
local prevTarget = 0
local maxChaseDistance = 30
local origPos = nil
local lastAttack = 0
local followTimeout = 10

local attacks = { min = -50, max = -100 }

local function isSkulled(cid)
	return isPlayer(cid)
		and getCreatureSkullType(cid) >= SKULL_WHITE
		and isPlayerPzLocked(cid)
end

local function goToOrigPos()
	target = 0
	lastAttack = 0
	selfFollow(0)
	if origPos then
		doTeleportThing(getNpcCid(), origPos)
	end
end

local function updateTarget()
	-- If current target is invalid
	if target ~= 0 then
		if not isPlayer(target) or not isSkulled(target) then
			selfSay("Now, behave in the future.")
			goToOrigPos()
			return
		end
	end

	-- If no target, search for one
	if target == 0 then
		local spectators = getSpectators(getNpcPos(), 9, 9, false) or {}
		for _, pid in ipairs(spectators) do
			if isPlayer(pid) and isSkulled(pid) then
				local pos = getCreaturePosition(pid)
				if not getTilePzInfo(pos) then
					if selfFollow(pid) then
						target = pid
						if target ~= prevTarget then
							selfSay("We do not tolerate people like you here!")
						end
						prevTarget = target
						break
					end
				end
			end
		end
	end
end

function onCreatureAppear(cid)
	if cid == getNpcCid() then
		origPos = getNpcPos()
	end
end

function onCreatureDisappear(cid)
	if cid == target then
		goToOrigPos()
	end
end

function onCreatureMove(creature, oldPos, newPos)
	return true
end

function onThink()
	if not origPos then
		origPos = getNpcPos()
	end
	updateTarget()

	if target == 0 then
		return true
	end

	local playerPos = getCreaturePosition(target)
	local myPos = getNpcPos()

	-- Different floor
	if myPos.z ~= playerPos.z then
		goToOrigPos()
		return true
	end

	-- Too far from original position
	if math.abs(myPos.x - origPos.x) > maxChaseDistance
		or math.abs(myPos.y - origPos.y) > maxChaseDistance then
		selfSay("I'll catch you next time.")
		goToOrigPos()
		return true
	end

	-- Attack timeout
	local now = os.time()
	if lastAttack == 0 then
		lastAttack = now
	elseif now - lastAttack > followTimeout then
		selfSay("You got me this time, but just wait.")
		goToOrigPos()
		return true
	end

	-- Attack if close
	if math.abs(playerPos.x - myPos.x) <= 1
		and math.abs(playerPos.y - myPos.y) <= 1 then
		doTargetCombatHealth(
			getNpcCid(),
			target,
			COMBAT_LIFEDRAIN,
			attacks.min,
			attacks.max,
			CONST_ME_BLOCKHIT
		)
		lastAttack = now
	end

	return true
end
