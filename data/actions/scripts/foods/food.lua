local FOODS, MAX_FOOD =
	{
		[2328] = { 84, "Gulp." }, -- egg
		[2362] = { 48, "Yum." }, -- carrot of doom
		[2666] = { 180, "Munch." }, -- meat
		[2667] = { 144, "Munch." }, -- fish
		[2668] = { 120, "Mmmm." }, -- salmon
		[2669] = { 204, "Munch." }, -- northern pike
		[2670] = { 48, "Gulp." }, -- shrimp
		[2671] = { 360, "Chomp." }, -- ham
		[2672] = { 720, "Chomp." }, -- dragon ham
		[2673] = { 60, "Yum." }, -- pear
		[2674] = { 72, "Yum." }, -- red apple
		[2675] = { 156, "Yum." }, -- orange
		[2676] = { 96, "Yum." }, -- banana
		[2677] = { 12, "Yum." }, -- blueberry
		[2678] = { 216, "Slurp." }, -- coconut
		[2679] = { 12, "Yum." }, -- cherry
		[2680] = { 24, "Yum." }, -- strawberry
		[2681] = { 108, "Yum." }, -- grapes
		[2682] = { 240, "Yum." }, -- melon
		[2683] = { 204, "Munch." }, -- pumpkin
		[2684] = { 60, "Crunch." }, -- carrot
		[2685] = { 72, "Munch." }, -- tomato
		[2686] = { 108, "Crunch." }, -- corncob
		[2687] = { 24, "Crunch." }, -- cookie
		[2688] = { 24, "Mmmm." }, -- candy cane
		[2689] = { 120, "Crunch." }, -- bread
		[2690] = { 72, "Crunch." }, -- roll
		[2691] = { 96, "Crunch." }, -- brown bread
		[2695] = { 72, "Gulp." }, -- egg
		[2696] = { 108, "Smack." }, -- cheese
		[2787] = { 108, "Crunch." }, -- white mushroom
		[2788] = { 48, "Munch." }, -- red mushroom
		[2789] = { 264, "Munch." }, -- brown mushroom
		[2790] = { 360, "Crunch." }, -- orange mushroom
		[2791] = { 108, "Crunch." }, -- wood mushroom
		[2792] = { 72, "Crunch." }, -- dark mushroom
		[2793] = { 144, "Crunch." }, -- some mushrooms
		[2794] = { 36, "Crunch." }, -- some mushrooms
		[2795] = { 432, "Crunch." }, -- fire mushroom
		[2796] = { 300, "Crunch." }, -- green mushroom
		[5097] = { 48, "Yum." }, -- mango
		[5678] = { 96, "Gulp." }, -- tortoise egg
		[6125] = { 96, "Gulp." }, -- tortoise egg from Nargor
		[6278] = { 120, "Mmmm." }, -- cake
		[6279] = { 180, "Mmmm." }, -- cake
		[6393] = { 144, "Mmmm." }, -- valentine's cake
		[6394] = { 180, "Mmmm." }, -- cream cake
		[6501] = { 240, "Mmmm." }, -- gingerbreadman
		[6541] = { 72, "Gulp." }, -- coloured egg
		[6542] = { 72, "Gulp." }, -- coloured egg
		[6543] = { 72, "Gulp." }, -- coloured egg
		[6544] = { 72, "Gulp." }, -- coloured egg
		[6545] = { 72, "Gulp." }, -- coloured egg
		[6569] = { 12, "Mmmm." }, -- candy
		[6574] = { 60, "Mmmm." }, -- bar of chocolate
		[7158] = { 300, "Munch." }, -- rainbow trout
		[7159] = { 180, "Munch." }, -- green perch
		[7245] = { 84, "Munch." }, -- piece of cactus
		[7372] = { 0, "Slurp." }, -- ice cream cone
		[7373] = { 0, "Slurp." }, -- ice cream cone
		[7374] = { 0, "Slurp." }, -- ice cream cone
		[7375] = { 0, "Slurp." }, -- ice cream cone
		[7376] = { 0, "Slurp." }, -- ice cream cone
		[7377] = { 0, "Slurp." }, -- ice cream cone
		[7909] = { 48, "Crunch." }, -- walnut
		[7910] = { 48, "Crunch." }, -- peanut
		[7963] = { 720, "Munch." }, -- marlin
		[8112] = { 108, "Urgh." }, -- scarab cheese
		[8194] = { 180, "Mmmm." }, -- cream cake
		[8208] = { 24, "Yum." }, -- ice cream cone
		[8368] = { 108, "Smack." }, -- cheese
		[8713] = { 144, "Munch." }, -- fish
		[8838] = { 120, "Gulp." }, -- potato
		[8839] = { 60, "Yum." }, -- plum
		[8840] = { 12, "Yum." }, -- raspberry
		[8841] = { 12, "Urgh." }, -- lemon
		[8842] = { 84, "Munch." }, -- cucumber
		[8843] = { 60, "Crunch." }, -- onion
		[8844] = { 12, "Gulp." }, -- jalapeno pepper
		[8845] = { 60, "Munch." }, -- beetroot
		[8847] = { 132, "Yum." }, -- chocolate cake
		[9005] = { 88, "Slurp." }, -- yummy gummy worm
		[9114] = { 60, "Crunch." }, -- bulb of garlic
		[10454] = { 0, "Your head begins to feel better." }, -- headache pill
		[11136] = { 120, "Mmmm." }, -- salmon
		[11246] = { 310, "Yum." }, -- rice ball
		[11370] = { 36, "Urgh." }, -- terramite eggs
		[11429] = { 150, "Mmmm." }, -- crocodile steak
		[12415] = { 360, "Yum." }, -- pineapple
		[12416] = { 130, "Munch." }, -- aubergine
		[12417] = { 60, "Crunch." }, -- broccoli
		[12418] = { 80, "Crunch." }, -- cauliflower
		[12637] = { 660, "Gulp." }, -- ectoplasmic sushi
		[12638] = { 260, "Yum." }, -- dragonfruit
		[12639] = { 18, "Munch." }, -- peas
		[12641] = { 24, "Crunch." }, -- cheese cookie
	}, 1200

function onUse(cid, item, fromPosition, itemEx, toPosition)
	if item.itemid == 6280 then
		if fromPosition.x == CONTAINER_POSITION then
			fromPosition = getThingPosition(cid)
		end

		doCreatureSay(cid, getPlayerName(cid) .. " blew out the candle.", TALKTYPE_MONSTER)
		doTransformItem(item.uid, item.itemid - 1)

		doSendMagicEffect(fromPosition, CONST_ME_POFF)
		return true
	end

	local food = FOODS[item.itemid]
	if food == nil then
		return false
	end

	local size = food[1]
	if getPlayerFood(cid) + size > MAX_FOOD then
		doPlayerSendCancel(cid, "You are full.")
		return true
	end

	if not doPlayerFeed(cid, size) then
		doPlayerSendCancel(cid, "You cannot eat right now.")
		return true
	end
	doRemoveItem(item.uid, 1)

	doCreatureSay(cid, food[2], TALKTYPE_MONSTER)
	return true
end
