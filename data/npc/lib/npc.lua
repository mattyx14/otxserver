function selfSayChannel(cid, message)
	return selfSay(message, cid, false)
end

function selfMoveToThing(id)
	errors(false)
	local thing = getThing(id)
	errors(true)
	if thing.uid == 0 then
		return
	end
	local pos = getThingPosition(id)
	selfMoveTo(pos)
end

function selfMoveTo(x, y, z)
	local pos
	if type(x) == "table" then
		pos = x
	else
		pos = Position(x, y, z)
	end
	if isValidPosition(pos) then
		doSteerCreature(getNpcId(), pos)
	end
end

function selfMove(direction, flags)
	doMoveCreature(getNpcId(), direction, flags or 0)
end

function selfTurn(direction)
	doCreatureSetLookDirection(getNpcId(), direction)
end

function getNpcDistanceTo(id)
	errors(false)
	local thing = getThing(id)
	errors(true)
	if thing.uid == 0 then
		return nil
	end
	local c = getCreaturePosition(id)
	local s = getCreaturePosition(getNpcId())
	if not isValidPosition(c) or not isValidPosition(s) or s.z ~= c.z then
		return nil
	end
	return math.max(math.abs(s.x - c.x), math.abs(s.y - c.y))
end

function doMessageCheck(message, keyword, exact)
	exact = exact or false
	if type(keyword) == "table" then
		return isInArray(keyword, message, exact)
	end
	if exact then
		return message == keyword
	end
	local a = message:lower()
	local b = keyword:lower()
	return a == b or (a:find(b) and not a:find("(%w+)" .. b))
end

function doNpcSellItem(cid, itemid, amount, subType, ignore, inBackpacks, backpack)
	amount = amount or 1
	subType = subType or 0
	ignore = ignore or false
	inBackpacks = inBackpacks or false
	backpack = backpack or 1988

	local item
	local delivered = 0

	if inBackpacks then
		local stackable = isItemStackable(itemid)

		local container = doCreateItemEx(backpack, 1)
		local containersUsed = 1
		if not container or container <= 0 then
			return 0, 0, "prepare"
		end

		local totalUnits = stackable and math.ceil(amount / 100) or amount
		for i = 1, totalUnits do
			local itemSubType = stackable and math.min(100, amount - ((i - 1) * 100)) or subType
			item = doCreateItemEx(itemid, itemSubType)
			local addResult = item and item > 0 and doAddContainerItemEx(container, item) or -1
			if not item or item <= 0 or addResult ~= RETURNVALUE_NOERROR then
				if item and item > 0 then
					doRemoveItem(item)
				end
				doRemoveItem(container)
				return stackable and math.min(amount, delivered * 100) or delivered, containersUsed - 1, "prepare"
			end

			if itemid == ITEM_PARCEL then
				local label = doCreateItemEx(ITEM_LABEL, 1)
				if not label or label <= 0 or doAddContainerItemEx(item, label) ~= RETURNVALUE_NOERROR then
					if label and label > 0 then
						doRemoveItem(label)
					end
					doRemoveItem(container)
					return stackable and math.min(amount, delivered * 100) or delivered, containersUsed - 1, "prepare"
				end
			end
			if i == totalUnits or i % getContainerCapById(backpack) == 0 then
				local addPlayerResult = doPlayerAddItemEx(cid, container, ignore)
				if addPlayerResult ~= RETURNVALUE_NOERROR then
					doRemoveItem(container)
					containersUsed = containersUsed - 1
					break
				end
				delivered = i
				if totalUnits > i then
					container = doCreateItemEx(backpack, 1)
					if not container or container <= 0 then
						return stackable and math.min(amount, delivered * 100) or delivered, containersUsed, "prepare"
					end
					containersUsed = containersUsed + 1
				end
			end
		end

		if not stackable then
			return delivered, containersUsed
		end

		return math.min(amount, delivered * 100), containersUsed
	end

	if isItemStackable(itemid) then
		local total = amount * math.max(1, subType)
		while total > 0 do
			local tmp = math.min(100, total)
			item = doCreateItemEx(itemid, tmp)
			if doPlayerAddItemEx(cid, item, ignore) ~= RETURNVALUE_NOERROR then
				return 0, 0
			end
			total = total - tmp
		end
		return amount, 0
	end

	for i = 1, amount do
		item = doCreateItemEx(itemid, subType)
		if not item or item <= 0 then
			return delivered, 0, "prepare"
		end
		if itemid == ITEM_PARCEL then
			local label = doCreateItemEx(ITEM_LABEL, 1)
			if not label or label <= 0 or doAddContainerItemEx(item, label) ~= RETURNVALUE_NOERROR then
				if label and label > 0 then
					doRemoveItem(label)
				end
				doRemoveItem(item)
				return delivered, 0, "prepare"
			end
		end
		local addResult = doPlayerAddItemEx(cid, item, ignore)
		if addResult ~= RETURNVALUE_NOERROR then
			doRemoveItem(item)
			break
		end
		delivered = i
	end

	return delivered, 0
end

function doRemoveItemIdFromPosition(id, n, position)
	local thing = getTileItemById(position, id)
	if thing.itemid < 101 then
		return false
	end
	doRemoveItem(thing.uid, n)
	return true
end

function getNpcName()
	return getCreatureName(getNpcId())
end

function getNpcPosition()
	return getThingPosition(getNpcId())
end

function selfGetPosition()
	local t = getThingPosition(getNpcId())
	return t.x, t.y, t.z
end

VoiceModule = {
	voices = nil,
	voiceCount = 0,
	lastVoice = 0,
	timeout = nil,
	chance = nil
}

function VoiceModule:new(voices, timeout, chance)
	local obj = {}
	setmetatable(obj, self)
	self.__index = self

	obj.voices = voices
	for i = 1, #voices do
		local v = voices[i]
		v.talktype = v.yell and TALKTYPE_YELL or TALKTYPE_SAY
		v.yell = nil
	end

	obj.voiceCount = #voices
	obj.timeout = timeout or 10
	obj.chance = chance or 25

	return obj
end

function VoiceModule:init(handler)
	return true
end

function VoiceModule:callbackOnThink()
	if self.lastVoice < os.time() then
		self.lastVoice = os.time() + self.timeout
		if math.random(100) < self.chance then
			local v = self.voices[math.random(self.voiceCount)]
			npc:say(v.text, v.talktype)
		end
	end
	return true
end

msgcontains = doMessageCheck
moveToPosition = selfMoveTo
moveToCreature = selfMoveToThing
selfMoveToCreature = selfMoveToThing
selfMoveToPosition = selfMoveTo
isPlayerPremiumCallback = isPremium
doPosRemoveItem = doRemoveItemIdFromPosition
doRemoveItemIdFromPos = doRemoveItemIdFromPosition
doNpcBuyItem = doPlayerRemoveItem
doNpcSetCreatureFocus = selfFocus
getNpcCid = getNpcId
getDistanceTo = getNpcDistanceTo
getDistanceToCreature = getNpcDistanceTo
getNpcDistanceToCreature = getNpcDistanceTo
getNpcPos = getNpcPosition
