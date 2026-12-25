/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * TalkActions: Handles command parsing, fast lookup tables, access control,
 * script execution, group restrictions, logging, and exhaustion management.
 */

#include "otpch.h"
#include "talkaction.h"

#include "player.h"

#include "house.h"
#include "town.h"
#include "teleport.h"
#include "status.h"
#include "textlogger.h"

#include "configmanager.h"
#include "game.h"
#include "chat.h"
#include "tools.h"

#include <stdexcept>

extern ConfigManager g_config;
extern Game g_game;
extern Chat g_chat;
extern TalkActions* g_talkActions;

TalkActions::TalkActions() : defaultTalkAction(nullptr), m_interface("TalkAction Interface")
{
	m_interface.initState();
}

TalkActions::~TalkActions()
{
	clear();
}

void TalkActions::clear()
{
	for (auto& it : talksMap)
		delete it.second;

	talksMap.clear();

	for (auto& bucket : m_fastExact)
		bucket.clear();

	for (auto& bucket : m_fastLower)
		bucket.clear();

	m_interface.reInitState();

	delete defaultTalkAction;
	defaultTalkAction = nullptr;
}

Event* TalkActions::getEvent(const std::string& nodeName)
{
	if (asLowerCaseString(nodeName) == "talkaction")
		return new TalkAction(&m_interface);

	return nullptr;
}

bool TalkActions::registerEvent(Event* event, pugi::xml_node p, bool override)
{
	auto* talkAction = dynamic_cast<TalkAction*>(event);
	if (!talkAction)
		return false;

	std::string strValue;

	if (readXMLString(p, "default", strValue) && booleanString(strValue))
	{
		if (!defaultTalkAction)
		{
			defaultTalkAction = talkAction;
		}
		else if (override)
		{
			delete defaultTalkAction;
			defaultTalkAction = talkAction;
		}
		else
		{
			std::clog << "[Warning - TalkAction::registerEvent] You cannot define more than one default talkAction.\n";
			return false;
		}

		return true;
	}

	if (!readXMLString(p, "separator", strValue) || strValue.empty())
		strValue = ";";

	StringVec strVector = explodeString(talkAction->getWords(), strValue);

	for (auto& word : strVector)
	{
		trimString(word);
		talkAction->setWords(word);

		auto it = talksMap.find(word);
		if (it != talksMap.end())
		{
			if (!override)
			{
				std::clog << "[Warning - TalkAction::registerEvent] Duplicate registered talkaction with words: " << word << "\n";
				continue;
			}

			TalkAction* previous = it->second;
			auto& bucket = previous->isSensitive() ? m_fastExact[previous->getFilter()] : m_fastLower[previous->getFilter()];
			const std::string key = previous->isSensitive() ? previous->getWords() : asLowerCaseString(previous->getWords());
			auto cached = bucket.find(key);
			if (cached != bucket.end() && cached->second == previous)
				bucket.erase(cached);

			delete previous;
		}

		talksMap[word] = new TalkAction(talkAction);

		auto* stored = talksMap[word];
		const TalkActionFilter f = stored->getFilter();

		if (stored->isSensitive())
		{
			m_fastExact[f][stored->getWords()] = stored;
		}
		else
		{
			const std::string low = asLowerCaseString(stored->getWords());
			m_fastLower[f][low] = stored;
		}
	}

	delete talkAction;
	return true;
}

bool TalkActions::onPlayerSay(Creature* creature, uint16_t channelId, const std::string& words, bool ignoreAccess)
{
	std::string cmd[TALKFILTER_LAST];
	std::string param[TALKFILTER_LAST];

	for (int i = 0; i < TALKFILTER_LAST; ++i)
		cmd[i] = words;

	auto loc = words.find('"');
	if (loc != std::string::npos)
	{
		cmd[TALKFILTER_QUOTATION] = words.substr(0, loc);
		param[TALKFILTER_QUOTATION] = words.substr(loc + 1);
		trimString(cmd[TALKFILTER_QUOTATION]);
	}

	loc = words.find(' ');
	if (loc != std::string::npos)
	{
		cmd[TALKFILTER_WORD] = words.substr(0, loc);
		param[TALKFILTER_WORD] = words.substr(loc + 1);

		auto spaceLoc = words.find(' ', loc + 1);
		if (spaceLoc != std::string::npos)
		{
			cmd[TALKFILTER_WORD_SPACED] = words.substr(0, spaceLoc);
			param[TALKFILTER_WORD_SPACED] = words.substr(spaceLoc + 1);
		}
	}

	TalkAction* talkAction = nullptr;

	for (int f = 0; f < TALKFILTER_LAST && !talkAction; ++f)
	{
		auto it = m_fastExact[f].find(cmd[f]);
		if (it != m_fastExact[f].end())
			talkAction = it->second;
	}

	if (!talkAction)
	{
		for (int f = 0; f < TALKFILTER_LAST && !talkAction; ++f)
		{
			const std::string lowCmd = asLowerCaseString(cmd[f]);
			auto it = m_fastLower[f].find(lowCmd);
			if (it != m_fastLower[f].end())
				talkAction = it->second;
		}
	}

	if (!talkAction)
	{
		for (const auto& it : talksMap)
		{
			const TalkActionFilter filter = it.second->getFilter();
			const std::string& key = it.first;
			const std::string& compareCmd = cmd[filter];

			if (key == compareCmd || (!it.second->isSensitive() && iequals(key, compareCmd)))
			{
				talkAction = it.second;
				break;
			}
		}
	}

	if (!talkAction && defaultTalkAction)
		talkAction = defaultTalkAction;

	if (!talkAction || (talkAction->getChannel() != -1 && talkAction->getChannel() != channelId))
		return false;

	Player* player = creature->getPlayer();

	if (player)
	{
		if (player->hasCondition(CONDITION_EXHAUST, EXHAUST_TALKACTION))
		{
			player->sendTextMessage(MSG_STATUS_SMALL, "Please wait a few seconds before using this command again.");
			return true;
		}

		if (!player->canDoExAction())
			return false;

		const auto& exceptions = talkAction->getExceptions();
		const std::string playerNameLower = asLowerCaseString(player->getName());

		const bool noAccess =
			(!ignoreAccess && std::find(exceptions.begin(), exceptions.end(), playerNameLower) == exceptions.end() &&
				(talkAction->getAccess() > player->getAccess() || (talkAction->hasGroups() && !talkAction->hasGroup(player->getGroupId())))) ||
			player->isAccountManager();

		if (noAccess)
		{
			if (player->hasCustomFlag(PlayerCustomFlag_GamemasterPrivileges))
			{
				player->sendTextMessage(MSG_STATUS_SMALL, "You cannot execute this talkaction.");
				return true;
			}

			return false;
		}

		if (!player->hasCustomFlag(PlayerCustomFlag_GamemasterPrivileges))
			player->setNextExAction(OTSYS_TIME() + g_config.getNumber(ConfigManager::CUSTOM_ACTIONS_DELAY_INTERVAL) - 10);
	}

	if (talkAction->isLogged())
	{
		if (player)
			player->sendTextMessage(MSG_EVENT_ORANGE, words);

		Logger::getInstance()->eFile("talkactions/" + creature->getName() + ".log", words, true);
	}

	if (player)
	{
		if (auto* condition = Condition::createCondition(CONDITIONID_DEFAULT, CONDITION_EXHAUST, 1000, 0, false, EXHAUST_TALKACTION))
		{
			if (!player->hasFlag(PlayerFlag_HasNoExhaustion))
				player->addCondition(condition);
		}
	}

	if (talkAction->isScripted())
		return talkAction->executeSay(creature, cmd[talkAction->getFilter()], param[talkAction->getFilter()], channelId) != 0;

	if (auto* function = talkAction->getFunction())
		return function(creature, cmd[talkAction->getFilter()], param[talkAction->getFilter()]);

	return false;
}

TalkAction::TalkAction(LuaInterface* _interface)
	: Event(_interface), m_function(nullptr), m_filter(TALKFILTER_WORD), m_access(0), m_channel(-1), m_logged(false), m_hidden(false),
		m_sensitive(true)
{
}

TalkAction::TalkAction(const TalkAction* copy)
	: Event(copy), m_words(copy->m_words), m_function(copy->m_function), m_filter(copy->m_filter), m_access(copy->m_access),
		m_channel(copy->m_channel), m_logged(copy->m_logged), m_hidden(copy->m_hidden), m_sensitive(copy->m_sensitive),
		m_exceptions(copy->m_exceptions), m_groups(copy->m_groups)
{
}

bool TalkAction::configureEvent(pugi::xml_node p)
{
	std::string strValue;

	if (readXMLString(p, "words", strValue))
		m_words = strValue;
	else if (!(readXMLString(p, "default", strValue) && booleanString(strValue)))
	{
		std::clog << "[Error - TalkAction::configureEvent] No words for TalkAction.\n";
		return false;
	}

	if (readXMLString(p, "filter", strValue))
	{
		const std::string tmp = asLowerCaseString(strValue);

		if (tmp == "quotation")
			m_filter = TALKFILTER_QUOTATION;
		else if (tmp == "word")
			m_filter = TALKFILTER_WORD;
		else if (tmp == "word-spaced")
			m_filter = TALKFILTER_WORD_SPACED;
		else
			std::clog << "[Warning - TalkAction::configureEvent] Unknown filter: " << strValue << "\n";
	}

	int32_t intValue = 0;
	if (readXMLInteger(p, "access", intValue))
		m_access = intValue;

	if (readXMLString(p, "group", strValue) || readXMLString(p, "groups", strValue))
	{
		m_groups.clear();

		if (!parseIntegerVec(strValue, m_groups))
			std::clog << "[Warning - TalkAction::configureEvent] Invalid group(s): " << strValue << "\n";
	}

	if (readXMLInteger(p, "channel", intValue))
		m_channel = intValue;

	if (readXMLString(p, "logged", strValue) || readXMLString(p, "log", strValue))
		m_logged = booleanString(strValue);

	if (readXMLString(p, "hidden", strValue) || readXMLString(p, "hide", strValue))
		m_hidden = booleanString(strValue);

	if (readXMLString(p, "case-sensitive", strValue) || readXMLString(p, "casesensitive", strValue) ||
		readXMLString(p, "sensitive", strValue))
	{
		m_sensitive = booleanString(strValue);
	}

	if (readXMLString(p, "exception", strValue))
	{
		trimString(strValue);
		m_exceptions = explodeString(asLowerCaseString(strValue), ";");
	}

	return true;
}

bool TalkAction::loadFunction(const std::string& functionName)
{
	m_functionName = asLowerCaseString(functionName);
	std::clog << "[Warning - TalkAction::loadFunction] Function \"" << m_functionName << "\" does not exist.\n";
	return false;
}

int32_t TalkAction::executeSay(Creature* creature, const std::string& words, std::string param, uint16_t channel)
{
	struct ScriptEnvGuard
	{
		LuaInterface* iface;
		bool released;
		ScriptEnvGuard(LuaInterface* i) : iface(i), released(false) {}
		~ScriptEnvGuard()
		{
			if (iface && !released)
				iface->releaseEnv();
		}
		void release()
		{
			if (iface && !released)
			{
				iface->releaseEnv();
				released = true;
			}
		}
	};

	if (!m_interface->reserveEnv())
	{
		std::clog << "[Error - TalkAction::executeSay] Call stack overflow.\n";
		return 0;
	}

	ScriptEnvGuard guard(m_interface);

	trimString(param);
	ScriptEnviroment* env = m_interface->getEnv();
	env->setRealPos(creature->getPosition());

	if (m_scripted == EVENT_SCRIPT_BUFFER)
	{
		std::string script;
		script.reserve(256);

		script += "local cid = ";
		script += std::to_string(env->addThing(creature));
		script += "\nlocal words = \"";
		script += words;
		script += "\"\nlocal param = \"";
		script += param;
		script += "\"\nlocal channel = ";
		script += std::to_string(channel);
		script += "\n";

		if (m_scriptData)
			script += *m_scriptData;

		bool result = true;

		if (m_interface->loadBuffer(script))
		{
			lua_State* L = m_interface->getState();
			result = m_interface->getGlobalBool(L, "_result", true);
		}

		guard.release();
		return result;
	}

	env->setScriptId(m_scriptId, m_interface);

	lua_State* L = m_interface->getState();
	m_interface->pushFunction(m_scriptId);

	lua_pushinteger(L, env->addThing(creature));
	lua_pushstring(L, words.c_str());
	lua_pushstring(L, param.c_str());
	lua_pushinteger(L, channel);

	bool result = m_interface->callFunction(4);
	guard.release();
	return result;
}
