local config = {
	creationTime = 7 * 86400,
	checkTime = 7 * 86400,
	viceCount = 4,
	memberCount = 10,
}

function onStartup()
	local data, time, result =
		{},
		os.time(),
		db.getResult(
			"SELECT `id`, `ownerid`, `creationdata`, `checkdata` FROM `guilds` WHERE `world_id` = "
				.. getWorldId()
				.. ";"
		)
	if result:getID() ~= -1 then
		repeat
			data[result:getDataInt("id")] =
				{ result:getDataInt("ownerid"), result:getDataInt("creationdata"), result:getDataInt("checkdata") }
		until not (result:next())
		result:free()
	end

	for id, v in ipairs(data) do
		local owner, created, check = v[1], v[2], v[3]
		if created < (time - config.creationTime) then
			result = db.getResult("SELECT `id`, `level` FROM `guild_ranks` WHERE `guild_id` = " .. id .. " ORDER BY `is_default` DESC, `id` ASC;")
			if result:getID() ~= -1 then
				local rank, ranks = 0, {}
				repeat
					ranks[result:getDataInt("id")] = result:getDataInt("level")
					if result:getDataInt("level") == 1 and rank == 0 then
						rank = result:getDataInt("id")
					end
				until not (result:next())
				result:free()

				local members = { 0, 0, 0, 0 }
				for k, v in pairs(ranks) do
					result = db.getResult(
						"SELECT COUNT(`p`.`id`) AS `count` FROM `players` p INNER JOIN `guild_ranks` gr ON `p`.`rank_id` = `gr`.`id` INNER JOIN `guilds` g ON `gr`.`guild_id` = `g`.`id` WHERE `p`.`rank_id` = "
							.. k
							.. " AND `p`.`world_id` = "
							.. getWorldId()
							.. " AND `g`.`world_id` = "
							.. getWorldId()
							.. ";"
					)
					if result:getID() ~= -1 then
						members[v] = members[v] + result:getDataInt("count")
						result:free()
					end

					if v == 2 then
						result = db.getResult(
							"SELECT `p`.`id` FROM `players` p INNER JOIN `guild_ranks` gr ON `p`.`rank_id` = `gr`.`id` INNER JOIN `guilds` g ON `gr`.`guild_id` = `g`.`id` LEFT JOIN `accounts` a ON `p`.`account_id` = `a`.`id` WHERE `p`.`rank_id` = "
								.. k
								.. " AND `p`.`world_id` = "
								.. getWorldId()
								.. " AND `g`.`world_id` = "
								.. getWorldId()
								.. " AND (`a`.`premdays` = 0 OR (`a`.`lastday` + (`a`.`premdays` * 86400) <= 0));"
						)
						if result:getID() ~= -1 then
							local demote = ""
							repeat
								demote = demote .. result:getDataInt("id") .. ","
								members[2] = members[2] - 1
								members[1] = members[1] + 1
							until not (result:next())
							result:free()

							if demote ~= "" and rank ~= 0 then
							db.executeQuery(
									"UPDATE `players` SET `rank_id` = "
										.. rank
										.. " WHERE `id` IN ("
										.. demote:sub(1, -2)
										.. ") AND `world_id` = "
										.. getWorldId()
										.. ";"
								)
							end
						end
					end
				end

				for i = 1, 3 do
					members[4] = members[4] + members[i]
				end

				if members[2] < config.viceCount or members[4] < config.memberCount then
					if check == 0 then
						db.executeQuery(
							"UPDATE `guilds` SET `checkdata` = "
								.. (time + config.checkTime)
								.. " WHERE `id` = "
								.. id
								.. ";"
						)
					elseif check < time then
						local tmp = ""
						for rank, _ in pairs(ranks) do
							tmp = tmp .. rank .. ","
						end

						db.executeQuery(
							"UPDATE `players` SET `rank_id` = 0, `guildnick` = '' WHERE `rank_id` IN ("
								.. tmp:sub(1, -2)
								.. ") AND `world_id` = "
								.. getWorldId()
								.. ");"
						)
						db.executeQuery(
							"DELETE FROM `guilds` WHERE `id` = "
								.. id
								.. " AND `world_id` = "
								.. getWorldId()
								.. ";"
						)
					end
				end
			end
		end
	end

	db.executeQuery(
		"UPDATE `players` SET `online` = 0 WHERE `world_id` = " .. getWorldId() .. " AND `online` > 0;"
	)
	db.executeQuery(
		"UPDATE `bans` SET `active` = 0 WHERE `expires` <= " .. time .. " AND `expires` >= 0 AND `active` = 1"
	)
						db.executeQuery(
							"DELETE gw FROM `guild_wars` gw INNER JOIN `guilds` g ON `gw`.`guild_id` = `g`.`id` WHERE `g`.`world_id` = "
								.. getWorldId()
								.. " AND `gw`.`status` = 0 AND `gw`.`begin` < "
								.. (time - 2 * 86400)
								.. ";"
						)
	db.executeQuery("UPDATE `players` SET `broadcasting` = 0 WHERE `world_id` = " .. getWorldId())

	doSetGameState(GAMESTATE_NORMAL)

	return true
end

function onGlobalSave()
	if getGameState() ~= GAMESTATE_CLOSING then
		return onStartup()
	end

	return true
end
