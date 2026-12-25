
-- Outfit addon attributes for the outfits in data/XML/outfits.xml.
-- These attributes apply only when outfitAttributesMode = "lua" in config.lua.
-- Restart the server when changing the selected attribute mode.
--
-- CONFIGURATION
-- registerOutfit({lookType1, lookType2}, vocationGroup, addon1, addon2)
-- List both looktypes for an outfit; their order does not matter.
-- Each addon table contains the effects active when that addon is worn.
-- With both addons, their effects are combined automatically.
-- A character without addons receives none of these Lua addon effects.
--
-- vocation.all applies to every vocation. The other groups include the named
-- vocation and its promotion; vocation.isMage includes Sorcerer and Druid,
-- and vocation.isPaladinKnight includes Paladin and Knight. A different
-- configuration can be registered for each group, as with Demonhunter.
--
-- Example: Hunter gives Paladins distance and shielding with addon 1, and
-- health regeneration and protection against earth and ice with addon 2:
-- registerOutfit({129, 137}, vocation.isPaladin,
--     { distance = 6, shield = 2 },
--     { healthGain = 2, healthTicks = 2000,
--       absorb = { earth = damageAbsorb(7), ice = damageAbsorb(5) } })
--
-- Example: Summoner uses one configuration for both magical vocations:
-- registerOutfit({141, 133}, vocation.isMage,
--     { absorb = { energy = damageAbsorb(5), fire = damageAbsorb(5),
--                  earth = damageAbsorb(5), ice = damageAbsorb(5) } },
--     { manaGain = 4, manaTicks = 2000, reflect = elementalReflect(12, 40) })
--
-- AVAILABLE EFFECTS
-- Skills: fist, club, sword, axe, distance, shield, fishing. For example,
-- { shield = 3 } adds 3 shielding skill levels while the effect is active.
-- Percentage skills: percentFist, percentClub, percentSword, percentAxe,
-- percentDistance, percentShield, percentFishing. These use a final percentage:
-- 100 is unchanged, 110 adds 10%, and 90 subtracts 10%.
--
-- Regeneration: healthGain and manaGain specify points gained; healthTicks and
-- manaTicks specify the interval in milliseconds. For example, manaGain = 3 and
-- manaTicks = 2000 restore 3 mana every 2 seconds outside protection zones, up
-- to the player's maximum mana. Health regeneration follows the same rules.
-- speed changes movement speed. attackSpeed modifies the attack interval;
-- attackSpeed = -1 disables attacks.
--
-- absorb reduces incoming damage; reflect returns part of the damage. Supported
-- types are physical, energy, earth, fire, undefined, lifedrain, manadrain,
-- healing, drown, ice, holy, and death. For example, damageAbsorb(5) gives 5%
-- absorption with 100% chance; damageAbsorb(5, 50) succeeds 50% of the time.
-- elementalReflect(percent, chance) configures energy, fire, earth, and ice.
--
-- suppress can contain poison, fire, energy, bleeding, paralyze, drunk, drown,
-- freeze, freezing, dazzled, cursed, or regeneration. For example,
-- { suppress = { fire = conditionSuppress(100) } } suppresses the fire
-- condition. A chance of 0 never succeeds; 100 always succeeds. Helpers use
-- 100% chance when omitted.
--
-- COMBINING ADDONS
-- Flat skills and compatible numeric bonuses add. Percentage skills combine
-- relative to 100. Suppression masks are combined. If both addons set a health
-- or mana interval, addon 2's interval is used with the combined gain. If both
-- set the same combat type or condition, addon 2's entry takes precedence.
-- Outfits trade protection, skills, regeneration, speed, and reflection; their
-- effects differ by addon and vocation.
--
-- DESIGN REFERENCE
-- The acquisition notes below summarize TibiaWiki BR outfit quest pages:
-- https://www.tibiawiki.com.br/wiki/Outfits
-- Quest effort helps guide the bonuses, but the values are custom to this
-- server. Local quests and addon availability can differ from the wiki.
-- Rarer outfits get modest advantages without making easier options obsolete.

local vocation = {
	all = 0,
	isSorcerer = {1, 5},
	isDruid = {2, 6},
	isPaladin = {3, 7},
	isKnight = {4, 8},
	isMage = {1, 5, 2, 6},
	isPaladinKnight = {3, 7, 4, 8}
}

local function registerOutfitAddon(lookTypes, addonMask, vocationId, attributes)
	local vocationIds = type(vocationId) == "table" and vocationId or {vocationId}
	for _, lookType in ipairs(lookTypes) do
		for _, id in ipairs(vocationIds) do
			if not registerOutfitAddonAttributes(lookType, addonMask, id, attributes) then
				error(string.format("Unable to register outfit %d addon %d vocation %d", lookType, addonMask, id))
			end
		end
	end
end

local function mergeAttributes(first, second)
	local merged = {}

	for key, value in pairs(first) do
		merged[key] = value
	end

	for key, value in pairs(second) do
		if type(value) == "table" and type(merged[key]) == "table" then
			local combined = {}
			for nestedKey, nestedValue in pairs(merged[key]) do
				combined[nestedKey] = nestedValue
			end
			for nestedKey, nestedValue in pairs(value) do
				combined[nestedKey] = nestedValue
			end
			merged[key] = combined
		elseif type(value) == "number" and type(merged[key]) == "number" and key ~= "healthTicks" and key ~= "manaTicks" then
			if key == "conditionSuppressions" then
				merged[key] = bit.bor(merged[key], value)
			elseif key == "attackSpeed" and (merged[key] == -1 or value == -1) then
				merged[key] = -1
			elseif key:match("^percent") then
				merged[key] = merged[key] + value - 100
			else
				merged[key] = merged[key] + value
			end
		else
			merged[key] = value
		end
	end

	return merged
end

local function registerOutfit(lookTypes, vocationId, addon1, addon2)
	registerOutfitAddon(lookTypes, 1, vocationId, addon1)
	registerOutfitAddon(lookTypes, 2, vocationId, addon2)
	registerOutfitAddon(lookTypes, 3, vocationId, mergeAttributes(addon1, addon2))
end

local function damageAbsorb(percent, chance)
	return { percent = percent, chance = chance or 100 }
end

local function conditionSuppress(chance)
	return { chance = chance or 100 }
end

local function elementalReflect(percent, chance)
	return {
		energy = { percent = percent, chance = chance },
		fire = { percent = percent, chance = chance },
		earth = { percent = percent, chance = chance },
		ice = { percent = percent, chance = chance }
	}
end

-- Citizen: common materials (leather, feathers, honeycomb, and a helmet).
-- Addon 1 fire protection and shielding; addon 2 fire reflection and speed.
registerOutfit({128, 136}, vocation.all,
	{ shield = 2, absorb = { fire = damageAbsorb(6) } },
	{ speed = 15, reflect = { fire = { percent = 12, chance = 40 } } })

-- Hunter: a crossbow task and rare materials; the other addon uses sniper gloves.
-- Addon 1 distance and shielding; addon 2 health and earth/ice protection.
registerOutfit({129, 137}, vocation.isPaladin,
	{ distance = 6, shield = 2 },
	{ healthGain = 2, healthTicks = 2000, absorb = { earth = damageAbsorb(7), ice = damageAbsorb(5) } })

-- Mage: magical items and tasks; requirements differ by character sex.
-- Addon 1 elemental reflection and shielding; addon 2 mana and speed.
registerOutfit({130, 138}, vocation.isSorcerer,
	{ shield = 2, reflect = elementalReflect(14, 35) },
	{ manaGain = 5, manaTicks = 2000, speed = 5 })

-- Knight: iron and a more involved equipment and creature-product task.
-- Addon 1 physical and ice protection; addon 2 melee skills and health.
registerOutfit({139, 131}, vocation.isKnight,
	{ absorb = { physical = damageAbsorb(8), ice = damageAbsorb(4) } },
	{ sword = 4, axe = 4, club = 4, shield = 4, healthGain = 2, healthTicks = 2000 })

-- Noblewoman / Nobleman: both addons require substantial gold payments.
-- Addon 1 shielding and mana; addon 2 speed and health.
registerOutfit({140, 132}, vocation.all,
	{ shield = 4, manaGain = 2, manaTicks = 2000 },
	{ speed = 15, healthGain = 4, healthTicks = 2000 })

-- Summoner: magical items and tasks; requirements differ by character sex.
-- Addon 1 elemental absorb; addon 2 elemental reflection and mana.
registerOutfit({141, 133}, vocation.isMage,
	{ absorb = { energy = damageAbsorb(5), fire = damageAbsorb(5), earth = damageAbsorb(5), ice = damageAbsorb(5) } },
	{ manaGain = 4, manaTicks = 2000, reflect = elementalReflect(12, 40) })

-- Warrior: creature products and special items, followed by iron and steel.
-- Addon 1 physical and earth protection; addon 2 sword, shielding, and speed.
registerOutfit({142, 134}, vocation.isKnight,
	{ absorb = { physical = damageAbsorb(7), earth = damageAbsorb(5) } },
	{ sword = 6, shield = 2, speed = 5 })

-- Barbarian: ore, creature products, cloth, and a multi-step NPC task.
-- Addon 1 health and speed; addon 2 axe and shielding.
registerOutfit({147, 143}, vocation.isKnight,
	{ healthGain = 6, healthTicks = 2000, speed = 5 },
	{ axe = 6, shield = 3 })

-- Druid: animal paws and a separate quest involving rare materials.
-- Addon 1 mana and shielding; addon 2 fire suppression and protection.
registerOutfit({148, 144}, vocation.isDruid,
	{ manaGain = 5, manaTicks = 2000, shield = 3 },
	{ suppress = { fire = conditionSuppress(100) }, absorb = { fire = damageAbsorb(4), earth = damageAbsorb(4) } })

-- Wizard: orchids and valuable equipment from separate NPC tasks.
-- Addon 1 elemental reflection and shielding; addon 2 mana and speed.
registerOutfit({149, 145}, vocation.isSorcerer,
	{ shield = 3, reflect = elementalReflect(10, 40) },
	{ manaGain = 6, manaTicks = 2000, speed = 10 })

-- Oriental: exploration and a mermaid comb, plus cloth and creature products.
-- Addon 1 health and shielding; addon 2 speed and mana.
registerOutfit({150, 146}, vocation.all,
	{ healthGain = 4, healthTicks = 2000, shield = 2 },
	{ speed = 10, manaGain = 6, manaTicks = 2000 })

-- Pirate: Shattered Isles access, pirate supplies, and items from pirate bosses.
-- Addon 1 distance and shielding; addon 2 speed and health.
registerOutfit({155, 151}, vocation.isPaladin,
	{ distance = 5, shield = 3 },
	{ speed = 20, healthGain = 4, healthTicks = 2000 })

-- Assassin: separate tasks involving cloth, creature products, and island access.
-- Paladins and Knights share speed, shielding, and health with addon 1;
-- addon 2 adds distance and melee skills.
registerOutfit({156, 152}, vocation.isPaladinKnight,
	{ speed = 15, shield = 2, healthGain = 2, healthTicks = 2000 },
	{ distance = 6, sword = 6, axe = 6, club = 3 })

-- Beggar: materials, a staff quest, and waiting; addon order varies by sex.
-- Shared by Sorcerers and Druids: addon 1 shielding and mana; addon 2 speed
-- and physical and elemental protection.
registerOutfit({157, 153}, vocation.isMage,
	{ shield = 4, manaGain = 4, manaTicks = 2000 },
	{ speed = 5, absorb = { physical = damageAbsorb(5), energy = damageAbsorb(5), fire = damageAbsorb(5),
		earth = damageAbsorb(5), ice = damageAbsorb(5) } })

-- Shaman: Ape City access and Shattered Isles tasks with ritual items.
-- Addon 1 elemental absorb; addon 2 elemental reflection and mana.
registerOutfit({158, 154}, vocation.isDruid,
	{ absorb = { energy = damageAbsorb(5), fire = damageAbsorb(6), earth = damageAbsorb(8), ice = damageAbsorb(3) } },
	{ manaGain = 5, manaTicks = 2000, reflect = elementalReflect(12, 35) })

-- Norsewoman / Norseman: Ice Islands quest access and shards for both addons.
-- Addon 1 physical protection; addon 2 club, ice protection, and health.
registerOutfit({252, 251}, vocation.isKnight,
	{ shield = 3, absorb = { physical = damageAbsorb(6) } },
	{ club = 6, healthGain = 4, healthTicks = 2000, absorb = { ice = damageAbsorb(8) } })

-- Nightmare: Dreamer's Challenge missions and rank documents.
-- Addon 1 death protection and mana; addon 2 death reflection, shielding, and speed.
registerOutfit({269, 268}, vocation.isSorcerer,
	{ manaGain = 4, manaTicks = 2000, absorb = { death = damageAbsorb(7) } },
	{ shield = 2, speed = 5, reflect = { death = { percent = 15, chance = 50 } } })

-- Jester: the outfit and addons are earned through What a Foolish Quest.
-- Addon 1 speed and shielding; addon 2 physical/fire protection and reflection.
registerOutfit({270, 273}, vocation.all,
	{ speed = 15, shield = 3 },
	{ absorb = { physical = damageAbsorb(6), fire = damageAbsorb(4) },
		reflect = { physical = { percent = 8, chance = 30 } } })

-- Brotherhood: Dreamer's Challenge missions and rank documents for the other faction.
-- Sorcerers and Druids: addon 1 death/holy protection and mana; addon 2
-- death/holy reflection, shielding, and speed.
registerOutfit({279, 278}, vocation.isMage,
	{ manaGain = 3, manaTicks = 2000, absorb = { death = damageAbsorb(6), holy = damageAbsorb(5) } },
	{ shield = 3, speed = 10, reflect = { death = { percent = 12, chance = 40 }, holy = { percent = 12, chance = 40 } } })

-- Demonhunter: progresses through The Inquisition Quest and its bosses.
-- Paladins: addon 1 death and ice protection; addon 2 distance and shielding.
registerOutfit({288, 289}, vocation.isPaladin,
	{ absorb = { death = damageAbsorb(8), ice = damageAbsorb(4) } },
	{ distance = 6, shield = 4 })

-- Demonhunter for Knights: addon 1 physical and death protection, addon 2 melee skills.
registerOutfit({288, 289}, vocation.isKnight,
	{ absorb = { physical = damageAbsorb(6), death = damageAbsorb(6) } },
	{ sword = 5, axe = 5, club = 4, shield = 4 })

-- Demonhunter for Sorcerers: addon 1 death protection and mana; addon 2
-- death reflection, shielding, and speed.
registerOutfit({288, 289}, vocation.isSorcerer,
	{ manaGain = 5, manaTicks = 2000, absorb = { death = damageAbsorb(8) } },
	{ shield = 3, speed = 5, reflect = { death = { percent = 12, chance = 45 } } })

-- Demonhunter for Druids: addon 1 death and energy protection; addon 2
-- shielding and mana regeneration.
registerOutfit({288, 289}, vocation.isDruid,
	{ absorb = { death = damageAbsorb(8), energy = damageAbsorb(4) } },
	{ shield = 3, manaGain = 5, manaTicks = 2000 })

-- Yalaharian: In Service of Yalahar and a Vampiric Crest; addons depend on faction.
-- Addon 1 fire and earth protection; addon 2 energy/ice protection and mana.
registerOutfit({324, 325}, vocation.isDruid,
	{ absorb = { fire = damageAbsorb(7), earth = damageAbsorb(6) } },
	{ manaGain = 3, manaTicks = 2000, absorb = { energy = damageAbsorb(8), ice = damageAbsorb(6) } })

-- Warmaster: The New Frontier and two additional quests with crests.
-- Addon 1 physical and energy protection; addon 2 melee skills.
registerOutfit({336, 335}, vocation.isKnight,
	{ absorb = { physical = damageAbsorb(6), energy = damageAbsorb(6) } },
	{ shield = 4, axe = 6, sword = 5, club = 5 })

-- Wayfarer: Wrath of the Emperor and The Spirit Will Get You, plus two items.
-- Addon 1 health and shielding; addon 2 speed and mana.
registerOutfit({366, 367}, vocation.all,
	{ healthGain = 6, healthTicks = 2000, shield = 1 },
	{ speed = 20, manaGain = 4, manaTicks = 2000 })

-- Wedding: obtained through marriage; TibiaWiki lists no official addons.
-- These addon bonuses are custom: addon 1 shielding and mana; addon 2 speed,
-- holy protection, and reflection.
registerOutfit({329, 328}, vocation.all,
	{ shield = 4, manaGain = 2, manaTicks = 2000 },
	{ speed = 10, absorb = { holy = damageAbsorb(6) }, reflect = { holy = { percent = 14, chance = 40 } } })

-- Administrative outfits intentionally have no Lua attributes:
-- Gamemaster (75), Community Manager (266), and God (302).
