-- Advanced NPC System (Created by Jiddo),
-- Modified by TheForgottenServer Team,
-- Modified by The OTX Server Team.

if KeywordHandler == nil then
	BEHAVIOR_SIMPLE = 1
	BEHAVIOR_NORMAL = 2
	BEHAVIOR_NORMAL_EXTENDED = 3
	BEHAVIOR_COMPLEX = 4

	KEYWORD_BEHAVIOR = BEHAVIOR_NORMAL_EXTENDED

	KeywordNode = {
		keywords = nil,
		callback = nil,
		parameters = nil,
		children = nil,
		parent = nil,
	}

	function KeywordNode:new(keys, func, param)
		local obj = {}
		obj.keywords = keys
		obj.callback = func
		obj.parameters = param
		obj.children = {}

		setmetatable(obj, self)
		self.__index = self
		return obj
	end

	function KeywordNode:processMessage(cid, message)
		return (self.callback == nil or self.callback(cid, message, self.keywords, self.parameters, self))
	end

	function KeywordNode:checkMessage(message)
		if self.keywords.callback ~= nil then
			return self.keywords.callback(self.keywords, message)
		end

		for i, v in ipairs(self.keywords) do
			if type(v) == "string" then
				local a, b = string.find(message, v)
				if a == nil or b == nil then
					return false
				end
			end
		end

		return true
	end

	function KeywordNode:getParent()
		return self.parent
	end

	function KeywordNode:getParameters()
		return self.parameters
	end

	function KeywordNode:getKeywords()
		return self.keywords
	end

	function KeywordNode:addChildKeyword(keywords, callback, parameters)
		local new = KeywordNode:new(keywords, callback, parameters)
		return self:addChildKeywordNode(new)
	end

	function KeywordNode:addChildKeywordNode(childNode)
		table.insert(self.children, childNode)
		childNode.parent = self
		return childNode
	end

	KeywordHandler = {
		root = nil,
		lastNode = {},
	}

	function KeywordHandler:new()
		local obj = {}
		obj.root = KeywordNode:new(nil, nil, nil)

		setmetatable(obj, self)
		self.__index = self
		return obj
	end

	function KeywordHandler:reset(cid)
		if self.lastNode[cid] then
			self.lastNode[cid] = nil
		end
	end

	function KeywordHandler:processMessage(cid, message)
		local node = self:getLastNode(cid)
		if node == nil then
			error("No root node found.")
			return false
		end

		if KEYWORD_BEHAVIOR == BEHAVIOR_SIMPLE then
			local ret = self:processNodeMessage(node, cid, message)
			if ret then return true end

		elseif KEYWORD_BEHAVIOR == BEHAVIOR_NORMAL or KEYWORD_BEHAVIOR == BEHAVIOR_NORMAL_EXTENDED then
			local ret = self:processNodeMessage(node, cid, message)
			if ret then return true end

			if KEYWORD_BEHAVIOR == BEHAVIOR_NORMAL_EXTENDED and node:getParent() then
				node = node:getParent()
				local ret = self:processNodeMessage(node, cid, message)
				if ret then return true end
			end

			if node ~= self:getRoot() then
				node = self:getRoot()
				local ret = self:processNodeMessage(node, cid, message)
				if ret then return true end
			end

		elseif KEYWORD_BEHAVIOR == BEHAVIOR_COMPLEX then
			while node ~= nil do
				local ret = self:processNodeMessage(node, cid, message)
				if ret then return true end
				node = node:getParent()
			end

		else
			error("Unknown keyword behavior.")
		end

		return false
	end

	function KeywordHandler:processNodeMessage(node, cid, message)
		local messageLower = string.lower(message)

		for _, childNode in pairs(node.children) do
			if childNode:checkMessage(messageLower) then
				local oldLast = self.lastNode[cid]
				self.lastNode[cid] = childNode

				childNode.parent = node
				if childNode:processMessage(cid, message) then
					return true
				end

				self.lastNode[cid] = oldLast
			end
		end

		return false
	end

	function KeywordHandler:getRoot()
		return self.root
	end

	function KeywordHandler:getLastNode(cid)
		if KEYWORD_BEHAVIOR == BEHAVIOR_SIMPLE then
			return self:getRoot()
		end

		return self.lastNode[cid] or self:getRoot()
	end

	function KeywordHandler:addKeyword(keys, callback, parameters)
		return self:getRoot():addChildKeyword(keys, callback, parameters)
	end

	function KeywordHandler:moveUp(cid, count)
		local steps = count or 1

		for i = 1, steps do
			if self.lastNode[cid] == nil then
				break
			end

			self.lastNode[cid] = self.lastNode[cid]:getParent() or self:getRoot()
		end

		return self.lastNode[cid]
	end
end
