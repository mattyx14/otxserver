local sessions = {}

local menu = "Do you want to change your {password}, add or change your {email}, generate a {recovery key}, create a {character}, or {delete} an existing character?"
local unknown = "Sorry, but I can't understand you, please try to repeat."
local nameErrors = {
	short = "That name is too short, please select a longer one.",
	long = "That name is too long, please select a shorter one.",
	digits = "Character names cannot contain numbers, please choose another name.",
	invalid = "Your name contains invalid symbols, please choose another one.",
	exists = "Player with that name already exists, please choose another one.",
	forbidden = "Your character is not a staff member, please choose another name."
}
local accountNameErrors = {
	short = "That account name is too short, please select a longer one.",
	long = "That account name is too long, please select a shorter one.",
	invalid = "Your account name contains invalid symbols, please choose another one.",
	same = "Your account name cannot be the same as your password, please choose another one.",
	exists = "Account with that name already exists, please choose another one."
}
local deleteResults = {
	[0] = "An error occurred while deleting your character. Either the character does not belong to you or it doesn't exist.",
	[1] = "Your character is leader of a guild. You have to disband the guild or pass the leadership to someone else to complete.",
	[2] = "Your character owns a house. You have to login and leave the house or pass it to someone else to complete.",
	[3] = "Character with that name is currently online, to delete a character it has to be offline.",
	[4] = "Your character has been deleted."
}

local function trim(text)
	return text:match("^%s*(.-)%s*$")
end

local function decodeCredential(text)
	if text:sub(1, 7) == "encode " then
		return (text:sub(8):gsub("!one!", "1"))
	end
	return text
end

local function validEmail(email)
	if #email > 254 then return false end
	local localPart, domain = email:match("^([^@]+)@([^@]+)$")
	if not localPart or #localPart > 64 or not localPart:match("^[%w.!#$%%&'*+/=?^_`{|}~-]+$") or
		localPart:match("^%.") or localPart:match("%.$") or localPart:find("..", 1, true) then
		return false
	end
	if #domain > 253 or not domain:find(".", 1, true) or domain:match("^%.") or domain:match("%.$") or
		domain:find("..", 1, true) then
		return false
	end
	for label in domain:gmatch("[^.]+") do
		if #label > 63 or not label:match("^[%w-]+$") or label:match("^%-") or label:match("%-$") then
			return false
		end
	end
	return true
end

local function reset(cid, mode, state)
	local session = {mode = mode, state = state}
	sessions[cid] = session
	return session
end

local function passwordError(cid, password)
	if #password < 6 then
		return "That password is too short, please select a longer one."
	end
	if not accountManagerCheckPassword(cid, password) then
		return "Your password contains invalid symbols, please choose another one."
	end
end

local function worldPrompt(context)
	local entries = {}
	for _, world in ipairs(context.worlds or {}) do
		entries[#entries + 1] = "{" .. world.id .. "} - {" .. world.name .. "}"
	end
	return "Which world would you like to join? Type its id or name: " .. table.concat(entries, ", ")
end

local function vocationPrompt(context)
	local entries = {}
	for _, vocation in ipairs(context.vocations or {}) do
		entries[#entries + 1] = "{" .. vocation.name:lower() .. "}"
	end
	return "What would you like to be... " .. table.concat(entries, ", ") .. "."
end

local function createCharacter(cid, session, worldId, worldName, multiWorld)
	local result = accountManagerCreateCharacter(cid, session.name, session.vocation or 0, session.sex, worldId)
	local name = session.name
	if result == "exists" or result == "invalid" then
		reset(cid, MANAGER_ACCOUNT, "character_name")
		return nameErrors[result]
	end
	reset(cid, MANAGER_ACCOUNT, "menu")
	if result == "limit" then
		return "Your account has reached the limit of 15 characters, you should {delete} a character if you want to create a new one."
	elseif result ~= "success" then
		return "Your character couldn't be created, please contact staff."
	end
	return "Your character {" .. name .. "} has been created in {" .. worldName .. "}." ..
		" Please close this login window and log in again to see your new character" .. (multiWorld and " in that world." or ".") ..
		" You can now change your {password}, add or change your {email}, generate a {recovery key}, create another {character}, or {delete} a character."
end

local function finishCharacter(cid, session, context)
	if context.multiWorld then
		session.state = "world"
		return worldPrompt(context)
	end
	return createCharacter(cid, session, context.worldId, context.worldName, false)
end

local function createAccount(cid, session, name)
	local password = session.password
	local created = accountManagerCreateAccount(cid, name, password)
	if not created then
		reset(cid, MANAGER_NEW, "start")
		return "Your account could not be created, please contact staff."
	end
	reset(cid, MANAGER_ACCOUNT, "character_name")
	return "Your account has been created, you may manage it now, but please remember your account name {" .. created ..
		"} and password {" .. password .. "}! Let's create your first character now. What would you like as your character name?"
end

local function newDialogue(cid, session, context, text, command)
	local state = session.state
	if command == "cancel" then
		reset(cid, MANAGER_NEW, "start")
		return "Ok, then not. Type {account} to create an account or {recover} to recover one."
	elseif state == "start" then
		if command == "account" then
			session.state = "new_password"
			return "What would you like your password to be?"
		elseif command == "recover" then
			session.state = "recover_account"
			return "What was your account name?"
		end
	elseif state == "new_password" then
		text = decodeCredential(text)
		local errorMessage = passwordError(cid, text)
		if errorMessage then return errorMessage end
		session.password, session.state = text, "confirm_new_password"
		return "{" .. text .. "} is it? {yes} or {no}?"
	elseif state == "confirm_new_password" then
		if command == "no" then
			session.password, session.state = nil, "new_password"
			return "What would you like your password to be then?"
		elseif command == "yes" then
			if context.generateAccountNumber then return createAccount(cid, session, "") end
			session.state = "account_name"
			return "What would you like your account name to be?"
		end
	elseif state == "account_name" then
		text = decodeCredential(text)
		local result = accountManagerCheckAccountName(cid, text, session.password)
		if result ~= "ok" then return accountNameErrors[result] or accountNameErrors.invalid end
		session.name, session.state = text, "confirm_account_name"
		return "{" .. text .. "}, is it? {yes} or {no}?"
	elseif state == "confirm_account_name" then
		if command == "no" then
			session.name, session.state = nil, "account_name"
			return "What would you like your account name to be then?"
		elseif command == "yes" then
			local result = accountManagerCheckAccountName(cid, session.name, session.password)
			if result ~= "ok" then
				session.name, session.state = nil, "account_name"
				return accountNameErrors[result] or accountNameErrors.invalid
			end
			return createAccount(cid, session, session.name)
		end
	elseif state == "recover_account" then
		text = decodeCredential(text)
		if not accountManagerAccountExists(cid, text) then
			reset(cid, MANAGER_NEW, "start")
			return "Sorry, but account with name {" .. text .. "} does not exist."
		end
		session.name, session.state = text, "recover_key"
		return "What was your recovery key?"
	elseif state == "recover_key" then
		text = decodeCredential(text)
		local password, reason = accountManagerRecover(cid, session.name, text)
		reset(cid, MANAGER_NEW, "start")
		if password then return "Correct! Your new password is {" .. password .. "}." end
		if reason == "write_error" then return "The password could not be reset, please contact staff." end
		return "Sorry, but this key does not match the specified account."
	end
	return unknown
end

local function accountDialogue(cid, session, context, text, command)
	local state = session.state
	if state == "start" then
		session.state = "menu"
		return (command == "account" and "" or "Welcome to the Account Manager. ") .. menu
	elseif command == "cancel" or (command == "account" and state ~= "menu") then
		reset(cid, MANAGER_ACCOUNT, "menu")
		return menu
	elseif state == "menu" then
		if command == "account" then return menu end
		if command == "delete" then
			session.state = "delete_name"
			return "Which character would you like to delete?"
		elseif command == "password" then
			session.state = "password"
			return "What would you like your password to be?"
		elseif command == "email" then
			session.state = "email"
			return "What email address would you like to add or change to?"
		elseif command == "recovery key" then
			session.state = "recovery_confirm"
			return "Would you like to generate a recovery key? {yes} or {no}"
		elseif command == "character" then
			if context.characterCount >= 15 then
				return "Your account has reached the limit of 15 characters, you should {delete} a character if you want to create a new one."
			end
			session.state = "character_name"
			return "What would you like as your character name?"
		end
	elseif state == "delete_name" then
		if not std.checkName(text, false) then return "That name contains invalid symbols, please try again." end
		session.name, session.state = text, "delete_confirm"
		return "Do you really want to delete the character {" .. text .. "}? {yes} or {no}"
	elseif state == "delete_confirm" then
		if command == "no" then
			session.name, session.state = nil, "delete_name"
			return "Which character would you like to delete then?"
		elseif command == "yes" then
			local result = accountManagerDeleteCharacter(cid, session.name)
			reset(cid, MANAGER_ACCOUNT, "menu")
			return deleteResults[result] or deleteResults[0]
		end
	elseif state == "password" then
		text = decodeCredential(text)
		local errorMessage = passwordError(cid, text)
		if errorMessage then return errorMessage end
		session.password, session.state = text, "password_confirm"
		return "{" .. text .. "} is it? {yes} or {no}?"
	elseif state == "password_confirm" then
		if command == "no" then
			reset(cid, MANAGER_ACCOUNT, "menu")
			return "Ok, then not."
		elseif command == "yes" then
			local success = accountManagerSetPassword(cid, session.password)
			reset(cid, MANAGER_ACCOUNT, "menu")
			return success and "Your password has been changed." or "Your password could not be changed, please contact staff."
		end
	elseif state == "email" then
		text = decodeCredential(text)
		if not validEmail(text) then
			return "Please enter a valid email address, for example name@example.com."
		end
		session.email, session.state = text, "email_confirm"
		return "Set your email address to {" .. text .. "}? {yes} or {no}?"
	elseif state == "email_confirm" then
		if command == "no" then
			session.email, session.state = nil, "email"
			return "What email address would you like to use then?"
		elseif command == "yes" then
			local success = accountManagerSetEmail(cid, session.email)
			reset(cid, MANAGER_ACCOUNT, "menu")
			return success and "Your email address has been saved." or "Your email address could not be saved, please contact staff."
		end
	elseif state == "recovery_confirm" then
		if command == "no" then
			reset(cid, MANAGER_ACCOUNT, "menu")
			return "Ok, then not."
		elseif command == "yes" then
			reset(cid, MANAGER_ACCOUNT, "menu")
			if context.hasRecoveryKey then return "Sorry, but you already have a recovery key. For security reasons I may not generate a new one." end
			local key = accountManagerGenerateRecoveryKey(cid)
			return key and "Your recovery key is {" .. key .. "}." or "Your recovery key could not be generated, please contact staff."
		end
	elseif state == "character_name" then
		local result = accountManagerValidateName(cid, text)
		if result ~= "ok" then return nameErrors[result] or nameErrors.invalid end
		session.name, session.state = text, "character_confirm"
		return "{" .. text .. "}, are you sure? {yes} or {no}"
	elseif state == "character_confirm" then
		if command == "no" then
			session.name, session.state = nil, "character_name"
			return "What would you like your character name to be then?"
		elseif command == "yes" then
			session.state = "sex"
			return "Would you like to be a {male} or a {female}."
		end
	elseif state == "sex" then
		if command == "male" or command == "female" then
			session.sex, session.state = command == "female" and 0 or 1, "sex_confirm"
			return "A " .. command .. ", are you sure? {yes} or {no}"
		end
	elseif state == "sex_confirm" then
		if command == "no" then
			session.sex, session.state = nil, "sex"
			return "Tell me then, would you like to be a {male} or a {female}?"
		elseif command == "yes" then
			if context.chooseVocation then
				session.state = "vocation"
				return vocationPrompt(context)
			end
			return finishCharacter(cid, session, context)
		end
	elseif state == "vocation" then
		for _, vocation in ipairs(context.vocations or {}) do
			if command == vocation.name:lower() then
				session.vocation, session.state = vocation.id, "vocation_confirm"
				return "So you would like to be " .. vocation.description .. ", {yes} or {no}?"
			end
		end
	elseif state == "vocation_confirm" then
		if command == "no" then
			session.vocation, session.state = nil, "vocation"
			return "What would you like to be then?"
		elseif command == "yes" then
			return finishCharacter(cid, session, context)
		end
	elseif state == "world" then
		for _, world in ipairs(context.worlds or {}) do
			if text == tostring(world.id) or command == world.name:lower() then
				return createCharacter(cid, session, world.id, world.name, true)
			end
		end
		return "Invalid world. Please type one of the listed world ids or names."
	end
	return unknown
end

local function namelockDialogue(cid, session, context, text, command)
	if session.state == "start" then
		session.state = "name"
		return "Your name has been reported and locked. You must choose a new name to continue. Please type the new name you would like to have."
	elseif command == "cancel" then
		reset(cid, MANAGER_NAMELOCK, "name")
		return "Please type the new name you would like to have."
	elseif session.state == "name" then
		if text == "" then return "Please type the new name you would like to have." end
		local result = accountManagerValidateName(cid, text)
		if result ~= "ok" then
			if result == "short" then return "The name is too short, please select a longer one." end
			if result == "long" then return "The name is too long, please select a shorter one." end
			return nameErrors[result] or nameErrors.invalid
		end
		session.name, session.state = text, "confirm"
		return "{" .. text .. "}, are you sure? {yes} or {no}?"
	elseif session.state == "confirm" then
		if command == "no" then
			session.name, session.state = nil, "name"
			return "What new name would you like to have then?"
		elseif command == "yes" then
			local name = session.name
			local result = accountManagerRenameCharacter(cid, name)
			if result == "success" then
				reset(cid, MANAGER_NAMELOCK, "done")
				return "Your character {" .. context.lockedName .. "} has been successfully renamed to {" .. name .. "}, you should be able to login now."
			end
			reset(cid, MANAGER_NAMELOCK, "name")
			if result == "exists" then return nameErrors.exists end
			if result == "invalid" then return nameErrors.invalid end
			return "Failed to change your name, please contact staff."
		end
	end
	return unknown
end

function onAccountManager(cid, text)
	if text == nil then
		sessions[cid] = nil
		return true
	end
	local context = accountManagerGetContext(cid)
	if not context then
		sessions[cid] = nil
		return false
	end
	local mode = context.mode
	if mode ~= MANAGER_NEW and mode ~= MANAGER_ACCOUNT and mode ~= MANAGER_NAMELOCK then
		sessions[cid] = nil
		return false
	end
	local session = sessions[cid]
	if not session or session.mode ~= mode then
		session = reset(cid, mode, "start")
	end
	text = trim(text)
	local command = text:lower()
	local reply
	if mode == MANAGER_NEW then
		reply = newDialogue(cid, session, context, text, command)
	elseif mode == MANAGER_ACCOUNT then
		reply = accountDialogue(cid, session, context, text, command)
	else
		reply = namelockDialogue(cid, session, context, text, command)
	end
	return doAccountManagerSay(cid, reply)
end
