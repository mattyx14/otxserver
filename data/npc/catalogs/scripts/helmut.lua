local function helmutSpells(cid)
	local spells = getPlayerVocationSpells(cid)
	if type(spells) ~= "table" then
		print("[Error - Helmut] Could not load the player's vocation spells.")
		selfSay("I cannot access my spell catalog. Please contact an administrator.", cid)
		return nil
	end
	table.sort(spells, function(a, b) return a.name:lower() < b.name:lower() end)
	return spells
end

local function helmutFindSpell(spells, query)
	local found
	query = query:lower():match("^%s*(.-)%s*$")
	for _, spell in ipairs(spells) do
		if spell.name:lower() == query or spell.words:lower() == query then
			if found then
				return nil, true
			end
			found = spell
		end
	end
	return found, false
end

local function helmutPrice(spell)
	return math.max(100, math.floor((spell.level * 25 + 25) / 50) * 50)
end

local function helmutCheckRequirements(cid, spell)
	if getPlayerLevel(cid) < spell.level then
		selfSay("You need level " .. spell.level .. " for " .. spell.name .. ".", cid)
		return false
	end
	if spell.premium and not (isPremium(cid) or getPlayerFlagValue(cid, PLAYERFLAG_ISALWAYSPREMIUM)) then
		selfSay(spell.name .. " requires a premium account.", cid)
		return false
	end
	return true
end

function npcHelmutListSpells(cid, text)
	local spells = helmutSpells(cid)
	if not spells then return end
	if #spells == 0 then
		selfSay("There are no spells available for your vocation.", cid)
		return
	end
	local input = text:lower():match("^%s*(.-)%s*$")
	local pageText = input:match("^%a+%s+(%d+)$")
	if not pageText and not (input == "spells" or input == "spell" or input == "list") then
		selfSay("Say {spells} or spells followed by a page number.", cid)
		return
	end
	local page = tonumber(pageText) or 1
	local pages = math.ceil(#spells / 4)
	if page < 1 or page > pages then
		selfSay("Choose a spell page between 1 and " .. pages .. ".", cid)
		return
	end
	local entries = {}
	for i = (page - 1) * 4 + 1, math.min(page * 4, #spells) do
		entries[#entries + 1] = "{" .. spells[i].name .. "} (level " .. spells[i].level .. ")"
	end
	local nextPage = page < pages and " Say {spells " .. (page + 1) .. "} for more." or " Say a name or its words for details."
	selfSay("Spells " .. page .. "/" .. pages .. ": " .. table.concat(entries, ", ") .. "." .. nextPage, cid)
end

function npcHelmutRequestSpell(cid, text, state)
	local spells = helmutSpells(cid)
	if not spells then return end
	local spell, ambiguous = helmutFindSpell(spells, text)
	if ambiguous then
		selfSay("That matches more than one spell. Please use its full name or words.", cid)
		return
	end
	if not spell then
		selfSay("I cannot find that spell for your vocation. Ask for {spells} or use its full name or words.", cid)
		return
	end
	if not helmutCheckRequirements(cid, spell) then return end
	if not spell.needLearn then
		selfSay(spell.name .. " (" .. spell.words .. ") is available without training when you meet its requirements.", cid)
		return
	end
	if getPlayerLearnedInstantSpell(cid, spell.name) then
		selfSay("You already know " .. spell.name .. ".", cid)
		return
	end
	state.s1, state.price, state.topic = spell.name, helmutPrice(spell), 2
	selfSay("Learn " .. spell.name .. " (" .. spell.words .. ") for " .. state.price .. " gold? {yes} or {no}?", cid)
end

function npcHelmutTeachSpell(cid, state)
	local spells = helmutSpells(cid)
	if not spells then return false end
	local spell = helmutFindSpell(spells, state.s1 or "")
	if not spell then
		selfSay("That lesson is no longer available for your vocation. Ask for {spells} again.", cid)
		return false
	end
	if not spell.needLearn then
		selfSay(spell.name .. " no longer requires training.", cid)
		return false
	end
	if helmutPrice(spell) ~= state.price then
		selfSay("The lesson price has changed. Please ask for the spell again.", cid)
		return false
	end
	if not helmutCheckRequirements(cid, spell) then return false end
	if getPlayerLearnedInstantSpell(cid, spell.name) then
		selfSay("You already know this spell.", cid)
		return false
	end
	if getPlayerMoney(cid) < state.price then
		selfSay("You do not have enough gold.", cid)
		return false
	end
	if not doPlayerLearnInstantSpell(cid, spell.name) then
		selfSay("The spell could not be taught. You were not charged.", cid)
		return false
	end
	if not doPlayerRemoveMoney(cid, state.price, true, true) then
		if not doPlayerUnlearnInstantSpell(cid, spell.name) then
			print("[Error - Helmut] Could not undo unpaid training for " .. getPlayerName(cid) .. ".")
		end
		selfSay("The payment failed. Please contact an administrator if your money changed.", cid)
		return false
	end
	selfSay("Use your knowledge wisely.", cid)
	return true
end
