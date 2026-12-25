local outfits = {
	136,
	128,
	137,
	129,
	138,
	130,
	139,
	131,
	140,
	132,
	141,
	133,
	142,
	134,
	147,
	143,
	148,
	144,
	149,
	145,
	150,
	146,
	155,
	151,
	156,
	152,
	157,
	153,
	158,
	154,
	252,
	251,
	269,
	268,
	270,
	273,
	279,
	278,
	288,
	289,
	324,
	325,
	336,
	335,
	366,
	367,
	329,
	328,
	75,
	266,
	302,
}

function onSay(cid, words, param)
	local targetName = param
	if not targetName or targetName == "" then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_SMALL, "Uso: /addonsall <nombre del jugador>")
		return false
	end

	local target = getPlayerByNameWildcard(targetName)
	if not target then
		doPlayerSendTextMessage(cid, MESSAGE_STATUS_SMALL, "El jugador debe estar conectado para recibir los addons.")
		return false
	end

	for _, lookType in ipairs(outfits) do
		doPlayerAddOutfit(target, lookType, 1)
		doPlayerAddOutfit(target, lookType, 2)
	end

	doPlayerSendTextMessage(target, MESSAGE_INFO_DESCR, "Se te han asignado ambos addons de los outfits de prueba.")
	doPlayerSendTextMessage(cid, MESSAGE_INFO_DESCR, "Los addons fueron asignados correctamente.")
	return false
end
