local config = {
	loginMessage = getConfigValue("loginMessage"),
	useFragHandler = getBooleanFromString(getConfigValue("useFragHandler")),
}

function onLogin(cid)
	if getBooleanFromString(getConfigValue("accountManager")) == false then
		if getCreatureName(cid) == "Account Manager" then
			return doRemoveCreature(cid, true)
		end
	end

	local accountManager = getPlayerAccountManager(cid)
	if accountManager ~= MANAGER_NONE then
		local outfits = accountManagerGetOutfits(cid)
		if outfits and #outfits > 0 then
			local outfit = {
				lookType = outfits[math.random(1, #outfits)],
				lookTypeEx = 0,
				lookHead = math.random(0, 132),
				lookBody = math.random(0, 132),
				lookLegs = math.random(0, 132),
				lookFeet = math.random(0, 132),
				lookAddons = 0
			}
			if not doAccountManagerSetOutfit(cid, outfit) then
				print("[Warning - Account Manager] Could not apply the random outfit.")
			end
		else
			print("[Warning - Account Manager] No enabled player outfits are available.")
		end
		local message
		if accountManager == MANAGER_NAMELOCK then
			message = "Your character has been locked for violating the naming rules. Please choose a new name to continue."
		elseif accountManager == MANAGER_NEW then
			message = "Welcome. You do not have an account yet. To begin, type {account}. " ..
				"This will start the account creation process. You will first be asked to choose a password, " ..
				"then an account name, and after that you will be able to create your first character."
		else
			message = "Welcome back to the Account Manager. To manage your account, type {account}. " ..
				"From there you can change your password, add or change your email, create or delete characters, or manage other account options."
		end
		if not doAccountManagerSay(cid, message) then
			return false
		end
	end
	if accountManager == MANAGER_NONE then
		local lastLogin, str = getPlayerLastLoginSaved(cid), config.loginMessage
		local deathExperienceLoss = getPlayerStorageValue(cid, "death.experience.loss")
		local deathLevelBefore = getPlayerStorageValue(cid, "death.level.before")
		local deathLevelAfter = getPlayerStorageValue(cid, "death.level.after")
		local deathItemsLost = getPlayerStorageValue(cid, "death.items.lost")
		local deathKillers = getPlayerStorageValue(cid, "death.killers")
		local experienceLoss = tonumber(deathExperienceLoss)
		local levelBefore = tonumber(deathLevelBefore)
		local levelAfter = tonumber(deathLevelAfter)
		local hasDeathSummary = experienceLoss and experienceLoss > 0
		if hasDeathSummary then
			addEvent(doPlayerSendTextMessage, 500, cid, MESSAGE_STATUS_DEFAULT,
				"You lost " .. string.format("%.0f", experienceLoss) .. " experience in your last death.")
			if levelBefore and levelAfter and levelBefore ~= levelAfter then
				addEvent(doPlayerSendTextMessage, 550, cid, MESSAGE_STATUS_DEFAULT,
					"Your level changed from " .. string.format("%.0f", levelBefore) .. " to " .. string.format("%.0f", levelAfter) .. ".")
			end
			if deathItemsLost ~= -1 and deathItemsLost ~= "none" and deathItemsLost ~= "" then
				addEvent(doPlayerSendTextMessage, 600, cid, MESSAGE_STATUS_DEFAULT,
					"Items lost: " .. tostring(deathItemsLost) .. ".")
			end
			if deathKillers ~= -1 and deathKillers ~= "" then
				addEvent(doPlayerSendTextMessage, 650, cid, MESSAGE_STATUS_DEFAULT,
					"Death damage log: " .. tostring(deathKillers) .. ".")
			end
			doPlayerSetStorageValue(cid, "death.experience.loss", "-1")
			doPlayerSetStorageValue(cid, "death.level.before", "-1")
			doPlayerSetStorageValue(cid, "death.level.after", "-1")
			doPlayerSetStorageValue(cid, "death.items.lost", "")
			doPlayerSetStorageValue(cid, "death.killers", "")
		end
		if lastLogin > 0 then
			addEvent(doPlayerSendTextMessage, 500, cid, MESSAGE_INFO_DESCR, str)
			str = "Your last visit was on " .. os.date("%a %b %d %X %Y", lastLogin) .. "."
		else
			str = str .. " Please choose your outfit."
			doPlayerSendOutfitWindow(cid)
		end

		addEvent(doPlayerSendTextMessage, 500, cid, MESSAGE_INFO_DESCR, str)
	end

	if not isPlayerGhost(cid) then
		doSendMagicEffect(getCreaturePosition(cid), CONST_ME_TELEPORT)
	end

	-- Server Events
	registerCreatureEvent(cid, "Idle")
	registerCreatureEvent(cid, "Mail")
	if getPlayerOperatingSystem(cid) >= CLIENTOS_OTCLIENT_LINUX then
		registerCreatureEvent(cid, "ExtendedOpcode")
	end

	registerCreatureEvent(cid, "ReportBug")
	if config.useFragHandler then
		registerCreatureEvent(cid, "SkullCheck")
	end

	-- Player Events
	registerCreatureEvent(cid, "DecayOnDepotThrow")
	registerCreatureEvent(cid, "DecayOnDepotTrade")
	registerCreatureEvent(cid, "FragArea")
	registerCreatureEvent(cid, "HouseProtectTrash")
	registerCreatureEvent(cid, "GuildEvents")
	registerCreatureEvent(cid, "RecordIP")
	registerCreatureEvent(cid, "PartyAndGuildProtection")
	registerCreatureEvent(cid, "PlayerTrade")
	registerCreatureEvent(cid, "DeathChannel")
	registerCreatureEvent(cid, "PlayerLogout")
	registerCreatureEvent(cid, "OutfitAttributes")

	doPlayerOpenChannel(cid, CHANNEL_DEATH)
	doPlayerOpenChannel(cid, CHANNEL_LOOT)
	return true
end
