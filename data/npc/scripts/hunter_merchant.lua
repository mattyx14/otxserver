local keywordHandler = KeywordHandler:new()
local npcHandler = NpcHandler:new(keywordHandler)

NpcSystem.parseParameters(npcHandler)

local onAppear = npcHandler.onCreatureAppear
local onDisappear = npcHandler.onCreatureDisappear
local onSay = npcHandler.onCreatureSay
local onThinkHandler = npcHandler.onThink
local onEndTrade = npcHandler.onPlayerEndTrade
local onCloseChannel = npcHandler.onPlayerCloseChannel

function onCreatureAppear(cid)
	onAppear(npcHandler, cid)
end

function onCreatureDisappear(cid)
	onDisappear(npcHandler, cid)
end

function onCreatureSay(cid, type, msg)
	onSay(npcHandler, cid, type, msg)
end

function onThink()
	onThinkHandler(npcHandler)
end

function onPlayerEndTrade(cid)
	onEndTrade(npcHandler, cid)
end

function onPlayerCloseChannel(cid)
	onCloseChannel(npcHandler, cid)
end

local shopModule = ShopModule:new()
npcHandler:addModule(shopModule)

local function registerBuyOffer(ids)
	for _, item in ipairs(ids) do
		local itemName, itemId, price = item[1], item[2], item[3]
		shopModule:addSellableItem({ itemName }, itemId, price, itemName)
	end
end

local creatureProducts = {
	-- Every entry uses { "item name", item ID, fixed price }.
	-- Keep the existing named creature-product entries and add an explicit fixed price to each one.
	{ "small oil lamp", 2063, 25 },
	{ "strange symbol", 2174, 50 },
	{ "stone herb", 2799, 150 },
	{ "star herb", 2800, 100 },
	{ "badger fur", 3860, 150 },
	{ "tusk", 3956, 250 },
	{ "worm", 3976, 100 },
	{ "grappling hook", 5800, 1500 },
	{ "sniper gloves", 5875, 300 },
	{ "lizard leather", 5876, 150 },
	{ "green dragon leather", 5877, 150 },
	{ "minotaur leather", 5878, 300 },
	{ "spider silk", 5879, 100 },
	{ "iron ore", 5880, 50 },
	{ "lizard scale", 5881, 75 },
	{ "red dragon scale", 5882, 200 },
	{ "ape fur", 5883, 100 },
	{ "chicken feather", 5890, 25 },
	{ "enchanted chicken wing", 5891, 150 },
	{ "perfect behemoth fang", 5893, 1000 },
	{ "bat wing", 5894, 50 },
	{ "fish fin", 5895, 50 },
	{ "bear paw", 5896, 100 },
	{ "wolf paw", 5897, 75 },
	{ "bonelord eye", 5898, 300 },
	{ "turtle shell", 5899, 150 },
	{ "dwarven beard", 5900, 100 },
	{ "wood", 5901, 25 },
	{ "honeycomb", 5902, 50 },
	{ "magic sulphur", 5904, 100 },
	{ "vampire dust", 5905, 200 },
	{ "demon dust", 5906, 300 },
	{ "green dragon scale", 5920, 150 },
	{ "heaven blossom", 5921, 250 },
	{ "holy orchid", 5922, 250 },
	{ "hardened bone", 5925, 100 },
	{ "behemoth claw", 5930, 500 },
	{ "red dragon leather", 5948, 200 },
	{ "demon horn", 5954, 300 },
	{ "hook", 6097, 150 },
	{ "eye patch", 6098, 75 },
	{ "peg leg", 6126, 150 },
	{ "demonic essence", 6500, 1000 },
	{ "shard", 7290, 1500 },
	{ "technomancer beard", 7699, 300 },
	{ "seeds", 7732, 10 },
	{ "natural soil", 8298, 5 },
	{ "glimmering soil", 8299, 5 },
	{ "flawless ice crystal", 8300, 500 },
	{ "iced soil", 8302, 5 },
	{ "energy soil", 8303, 10 },
	{ "eternal flames", 8304, 150 },
	{ "mother soil", 8305, 10 },
	{ "neutral matter", 8310, 75 },
	{ "orc tusk", 8614, 100 },
	{ "cockroach leg", 8710, 2 },
	{ "spider fangs", 8859, 50 },
	{ "gland", 8971, 100 },
	{ "gear wheel", 9690, 150 },
	{ "scarab pincers", 10548, 200 },
	{ "ancient stone", 10549, 150 },
	{ "bloody pincers", 10550, 250 },
	{ "cobra tongue", 10551, 150 },
	{ "elvish talisman", 10552, 300 },
	{ "fiery heart", 10553, 250 },
	{ "hellhound slobber", 10554, 100 },
	{ "cultish mask", 10555, 300 },
	{ "cultish robe", 10556, 300 },
	{ "poisonous slime", 10557, 150 },
	{ "spooky blue eye", 10559, 75 },
	{ "thorn", 10560, 50 },
	{ "wyvern talisman", 10561, 300 },
	{ "black hood", 10562, 100 },
	{ "demonic skeletal hand", 10564, 75 },
	{ "gauze bandage", 10566, 10 },
	{ "polar bear paw", 10567, 100 },
	{ "scorpion tail", 10568, 50 },
	{ "witch broom", 10569, 150 },
	{ "war crystal", 10571, 300 },
	{ "gear crystal", 10572, 300 },
	{ "broken gladiator shield", 10573, 250 },
	{ "cyclops toe", 10574, 75 },
	{ "frost giant pelt", 10575, 150 },
	{ "half-eaten brain", 10576, 100 },
	{ "mystical hourglass", 10577, 150 },
	{ "frosty heart", 10578, 75 },
	{ "mutated bat ear", 10579, 100 },
	{ "wyrm scale", 10582, 150 },
	{ "sea serpent scale", 10583, 150 },
	{ "boggy dreads", 10584, 150 },
	{ "mutated rat tail", 10585, 75 },
	{ "vampire teeth", 10602, 250 },
	{ "swamp grass", 10603, 10 },
	{ "ghostly tissue", 10607, 75 },
	{ "pig foot", 10610, 50 },
	{ "snake skin", 10611, 75 },
	{ "orc tooth", 11113, 100 },
	{ "crab pincers", 11189, 50 },
	{ "terrorbird beak", 11190, 150 },
	{ "skunk tail", 11191, 50 },
	{ "carrion worm fang", 11192, 75 },
	{ "elder bonelord tentacle", 11193, 100 },
	{ "bony tail", 11194, 75 },
	{ "stone wing", 11195, 50 },
	{ "giant eye", 11197, 100 },
	{ "tarantula egg", 11198, 150 },
	{ "hydra head", 11199, 250 },
	{ "red lantern", 11206, 10 },
	{ "silky fur", 11209, 100 },
	{ "striped fur", 11210, 100 },
	{ "winter wolf fur", 11212, 100 },
	{ "acorn", 11213, 10 },
	{ "antlers", 11214, 50 },
	{ "metal spike", 11215, 150 },
	{ "carniphila seeds", 11217, 10 },
	{ "centipede leg", 11218, 2 },
	{ "compass", 11219, 100 },
	{ "dark rosary", 11220, 250 },
	{ "hellspawn tail", 11221, 75 },
	{ "thick fur", 11224, 100 },
	{ "mutated flesh", 11225, 100 },
	{ "shiny stone", 11227, 75 },
	{ "sabretooth", 11228, 150 },
	{ "scythe leg", 11229, 150 },
	{ "winged tail", 11230, 150 },
	{ "nettle blossom", 11231, 50 },
	{ "sulphurous stone", 11232, 100 },
	{ "unholy bone", 11233, 75 },
	{ "werewolf fur", 11234, 100 },
	{ "warwolf fur", 11235, 100 },
	{ "wool", 11236, 25 },
	{ "mammoth tusk", 11238, 200 },
	{ "bone shoulderplate", 11321, 150 },
	{ "shaggy tail", 11324, 75 },
	{ "spiked iron ball", 11325, 150 },
	{ "corrupted flag", 11326, 250 },
	{ "cursed shoulder spikes", 11327, 250 },
	{ "zaogun flag", 11330, 75 },
	{ "zaogun shoulderplates", 11331, 150 },
	{ "high guard flag", 11332, 75 },
	{ "high guard shoulderplates", 11333, 150 },
	{ "legionnaire flags", 11334, 75 },
	{ "broken halberd", 11335, 500 },
	{ "petrified scream", 11337, 100 },
	{ "ghastly dragon head", 11366, 1000 },
	{ "undead heart", 11367, 100 },
	{ "terramite shell", 11369, 150 },
	{ "terramite legs", 11371, 150 },
	{ "lancer beetle shell", 11372, 150 },
	{ "sandcrawler shell", 11373, 150 },
	{ "girlish hair decoration", 12399, 100 },
	{ "protective charm", 12400, 150 },
	{ "bamboo stick", 12401, 10 },
	{ "battle stone", 12403, 50 },
	{ "black wool", 12404, 25 },
	{ "blood preservation", 12405, 100 },
	{ "small notebook", 12406, 25 },
	{ "broken crossbow", 12407, 150 },
	{ "broken shamanic staff", 12408, 75 },
	{ "broken helmet", 12409, 100 },
	{ "luminous orb", 12410, 300 },
	{ "cultish symbol", 12411, 250 },
	{ "dirty turban", 12412, 100 },
	{ "elven scouting glass", 12420, 300 },
	{ "elven astral observer", 12421, 300 },
	{ "ghoul snack", 12423, 10 },
	{ "jewelled belt", 12426, 150 },
	{ "minotaur horn", 12428, 75 },
	{ "purple robe", 12429, 200 },
	{ "miraculum", 12430, 150 },
	{ "necromantic robe", 12431, 300 },
	{ "nettle spit", 12432, 10 },
	{ "orcish gear", 12433, 75 },
	{ "shamanic hood", 12434, 100 },
	{ "orc leather", 12435, 100 },
	{ "skull belt", 12436, 50 },
	{ "pelvis bone", 12437, 25 },
	{ "poison spider shell", 12441, 100 },
	{ "noble turban", 12442, 100 },
	{ "quara tentacle", 12443, 75 },
	{ "quara eye", 12444, 50 },
	{ "mantassin tail", 12445, 75 },
	{ "quara pincers", 12446, 100 },
	{ "quara bone", 12447, 75 },
	{ "rope belt", 12448, 10 },
	{ "safety pin", 12449, 2 },
	{ "banana sash", 12467, 50 },
	{ "small pitchfork", 12469, 10 },
	{ "colourful feather", 12470, 5 },
	{ "trollroot", 12471, 10 },
	{ "goblin ear", 12495, 2 },
	{ "broken key ring", 12608, 10 },
	{ "draken sulphur", 12614, 75 },
	{ "draken wristbands", 12615, 150 },
	{ "broken draken mail", 12616, 500 },
	{ "broken slicer", 12617, 100 },
	{ "tentacle piece", 12622, 75 },
	{ "lizard essence", 12636, 50 },
	{ "downy feather", 12640, 25 },
	{ "brimstone fangs", 12658, 100 },
	{ "brimstone shell", 12659, 100 },
}

registerBuyOffer(creatureProducts)
