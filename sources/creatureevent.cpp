/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * CreatureEvent system: manages scripted events
 * bound to creatures, enabling Lua-driven logic
 * for login, logout, combat, movement, and other
 * interactions with the game world.
 */

#include "otpch.h"

#include "creatureevent.h"
#include "tools.h"
#include "monster.h"
#include "player.h"
#include "configmanager.h"

extern ConfigManager g_config;
extern CreatureEvents* g_creatureEvents;

CreatureEvents::CreatureEvents() : m_interface("CreatureScript Interface")
{
	m_interface.initState();
}

CreatureEvents::~CreatureEvents()
{
	for (CreatureEvent* ev : m_creatureEvents)
	{
		delete ev;
	}

	m_creatureEvents.clear();
	m_eventsByName.clear();

	for (auto& bucket : m_eventsByType)
	{
		bucket.clear();
	}
}

void CreatureEvents::clear()
{
	for (CreatureEvent* ev : m_creatureEvents)
	{
		ev->clearEvent();
	}

	m_interface.reInitState();

	for (auto& bucket : m_eventsByType)
	{
		bucket.clear();
	}

	m_eventsByName.clear();
}

Event* CreatureEvents::getEvent(const std::string& nodeName)
{
	const std::string tmpNodeName = asLowerCaseString(nodeName);
	if (tmpNodeName == "event" || tmpNodeName == "creaturevent" || tmpNodeName == "creatureevent" || tmpNodeName == "creaturescript")
	{
		return new CreatureEvent(&m_interface);
	}

	return nullptr;
}

bool CreatureEvents::registerEvent(Event* event, pugi::xml_node, bool override)
{
	auto* creatureEvent = dynamic_cast<CreatureEvent*>(event);
	if (!creatureEvent)
	{
		return false;
	}

	if (creatureEvent->getEventType() == CREATURE_EVENT_NONE)
	{
		std::cerr << "[Error - CreatureEvents::registerEvent] Trying to register event without type!" << std::endl;
		return false;
	}

	auto itName = m_eventsByName.find(creatureEvent->getName());
	if (itName != m_eventsByName.end())
	{
		CreatureEvent* oldEvent = itName->second;

		if (oldEvent && oldEvent->getEventType() == creatureEvent->getEventType())
		{
			if (!oldEvent->isLoaded() || override)
			{
				CreatureEvent* replacement = new CreatureEvent(creatureEvent);

				for (auto& ev : m_creatureEvents)
				{
					if (ev == oldEvent)
					{
						ev = replacement;
						break;
					}
				}

				auto& bucket = m_eventsByType[oldEvent->getEventType()];
				for (auto& ev : bucket)
				{
					if (ev == oldEvent)
					{
						ev = replacement;
						break;
					}
				}

				itName->second = replacement;

				delete oldEvent;
			}

			delete creatureEvent;
			return true;
		}
	}

	CreatureEvent* created = new CreatureEvent(creatureEvent);
	m_creatureEvents.push_back(created);
	m_eventsByType[created->getEventType()].push_back(created);
	m_eventsByName[created->getName()] = created;

	delete creatureEvent;
	return true;
}

CreatureEvent* CreatureEvents::getEventByName(const std::string& name)
{
	auto it = m_eventsByName.find(name);
	return (it != m_eventsByName.end()) ? it->second : nullptr;
}

bool CreatureEvents::accountManager(Player* player, const std::string* text)
{
	CreatureEvent* event = getEventByName("AccountManager");
	if (!event || !event->isLoaded() || event->getEventType() != CREATURE_EVENT_ACCOUNTMANAGER)
	{
		std::clog << "[Error - CreatureEvents::accountManager] AccountManager event is unavailable." << std::endl;
		return false;
	}
	return event->executeAccountManager(player, text);
}

bool CreatureEvents::playerLogin(Player* player)
{
	bool result = true;
	for (CreatureEvent* ev : m_eventsByType[CREATURE_EVENT_LOGIN])
	{
		if (ev->isLoaded() && !ev->executePlayer(player) && result)
		{
			result = false;
		}
	}

	return result;
}

bool CreatureEvents::playerLogout(Player* player, bool forceLogout)
{
	bool result = true;
	for (CreatureEvent* ev : m_eventsByType[CREATURE_EVENT_LOGOUT])
	{
		if (ev->isLoaded() && !ev->executeLogout(player, forceLogout) && result)
		{
			result = false;
		}
	}

	if (forceLogout)
	{
		result = true;
	}

	return result;
}

uint32_t CreatureEvents::executeMoveItems(Creature* actor, Item* item, const Position& frompos, const Position& pos)
{
	for (CreatureEvent* ev : m_eventsByType[CREATURE_EVENT_MOVEITEM])
	{
		if (!ev->executeMoveItem(actor, item, frompos, pos))
		{
			return 0;
		}
	}

	return 1;
}

bool CreatureEvents::monsterSpawn(Monster* monster)
{
	bool result = true;
	for (CreatureEvent* ev : m_eventsByType[CREATURE_EVENT_SPAWN_GLOBAL])
	{
		if (ev->isLoaded() && !ev->executeSpawn(monster) && result)
		{
			result = false;
		}
	}

	return result;
}

CreatureEventType_t CreatureEvents::getType(const std::string& type)
{
	static const std::unordered_map<std::string, CreatureEventType_t> typeMap = {
		{"login", CREATURE_EVENT_LOGIN},
		{"logout", CREATURE_EVENT_LOGOUT},
		{"channeljoin", CREATURE_EVENT_CHANNEL_JOIN},
		{"channelleave", CREATURE_EVENT_CHANNEL_LEAVE},
		{"channelrequest", CREATURE_EVENT_CHANNEL_REQUEST},
		{"advance", CREATURE_EVENT_ADVANCE},
		{"mailsend", CREATURE_EVENT_MAIL_SEND},
		{"mailreceive", CREATURE_EVENT_MAIL_RECEIVE},
		{"traderequest", CREATURE_EVENT_TRADE_REQUEST},
		{"tradeaccept", CREATURE_EVENT_TRADE_ACCEPT},
		{"textedit", CREATURE_EVENT_TEXTEDIT},
		{"houseedit", CREATURE_EVENT_HOUSEEDIT},
		{"reportbug", CREATURE_EVENT_REPORTBUG},
		{"reportviolation", CREATURE_EVENT_REPORTVIOLATION},
		{"look", CREATURE_EVENT_LOOK},
		{"spawn", CREATURE_EVENT_SPAWN_SINGLE},
		{"spawn-single", CREATURE_EVENT_SPAWN_SINGLE},
		{"spawnall", CREATURE_EVENT_SPAWN_GLOBAL},
		{"spawn-global", CREATURE_EVENT_SPAWN_GLOBAL},
		{"think", CREATURE_EVENT_THINK},
		{"direction", CREATURE_EVENT_DIRECTION},
		{"outfit", CREATURE_EVENT_OUTFIT},
		{"statschange", CREATURE_EVENT_STATSCHANGE},
		{"areacombat", CREATURE_EVENT_COMBAT_AREA},
		{"throw", CREATURE_EVENT_THROW},
		{"push", CREATURE_EVENT_PUSH},
		{"target", CREATURE_EVENT_TARGET},
		{"follow", CREATURE_EVENT_FOLLOW},
		{"combat", CREATURE_EVENT_COMBAT},
		{"attack", CREATURE_EVENT_ATTACK},
		{"cast", CREATURE_EVENT_CAST},
		{"kill", CREATURE_EVENT_KILL},
		{"death", CREATURE_EVENT_DEATH},
		{"preparedeath", CREATURE_EVENT_PREPAREDEATH},
		{"extendedopcode", CREATURE_EVENT_EXTENDED_OPCODE},
		{"moveitem", CREATURE_EVENT_MOVEITEM},
		{"nocountfrag", CREATURE_EVENT_NOCOUNTFRAG},
		{"accountmanager", CREATURE_EVENT_ACCOUNTMANAGER}
	};

	auto it = typeMap.find(type);
	return (it != typeMap.end()) ? it->second : CREATURE_EVENT_NONE;
}

CreatureEvent::CreatureEvent(LuaInterface* interface) : Event(interface)
{
	m_type = CREATURE_EVENT_NONE;
	m_loaded = false;
}

CreatureEvent::CreatureEvent(const CreatureEvent* copy) : Event(copy)
{
	m_eventName = copy->m_eventName;
	m_type = copy->m_type;
	m_loaded = copy->m_loaded;
}

bool CreatureEvent::configureEvent(pugi::xml_node p)
{
	std::string strValue;
	if (!readXMLString(p, "name", strValue) || strValue.empty())
	{
		std::cerr << "[Error - CreatureEvent::configureEvent] Missing or empty name for creature event." << std::endl;
		return false;
	}

	m_eventName = strValue;

	if (!readXMLString(p, "type", strValue))
	{
		std::cerr << "[Error - CreatureEvent::configureEvent] No type for creature event: " << m_eventName << std::endl;
		return false;
	}

	m_type = g_creatureEvents->getType(asLowerCaseString(strValue));
	if (m_type == CREATURE_EVENT_NONE)
	{
		std::cerr << "[Error - CreatureEvent::configureEvent] Invalid type '" << strValue << "' for creature event: " << m_eventName
			<< std::endl;
		return false;
	}

	m_loaded = true;
	return true;
}

std::string CreatureEvent::getScriptEventName() const
{
	switch (m_type)
	{
		case CREATURE_EVENT_LOGIN:
			return "onLogin";
		case CREATURE_EVENT_LOGOUT:
			return "onLogout";
		case CREATURE_EVENT_SPAWN_SINGLE:
		case CREATURE_EVENT_SPAWN_GLOBAL:
			return "onSpawn";
		case CREATURE_EVENT_CHANNEL_JOIN:
			return "onChannelJoin";
		case CREATURE_EVENT_CHANNEL_LEAVE:
			return "onChannelLeave";
		case CREATURE_EVENT_CHANNEL_REQUEST:
			return "onChannelRequest";
		case CREATURE_EVENT_THINK:
			return "onThink";
		case CREATURE_EVENT_ADVANCE:
			return "onAdvance";
		case CREATURE_EVENT_LOOK:
			return "onLook";
		case CREATURE_EVENT_DIRECTION:
			return "onDirection";
		case CREATURE_EVENT_OUTFIT:
			return "onOutfit";
		case CREATURE_EVENT_MAIL_SEND:
			return "onMailSend";
		case CREATURE_EVENT_MAIL_RECEIVE:
			return "onMailReceive";
		case CREATURE_EVENT_TRADE_REQUEST:
			return "onTradeRequest";
		case CREATURE_EVENT_TRADE_ACCEPT:
			return "onTradeAccept";
		case CREATURE_EVENT_TEXTEDIT:
			return "onTextEdit";
		case CREATURE_EVENT_HOUSEEDIT:
			return "onHouseEdit";
		case CREATURE_EVENT_REPORTBUG:
			return "onReportBug";
		case CREATURE_EVENT_REPORTVIOLATION:
			return "onReportViolation";
		case CREATURE_EVENT_STATSCHANGE:
			return "onStatsChange";
		case CREATURE_EVENT_COMBAT_AREA:
			return "onAreaCombat";
		case CREATURE_EVENT_THROW:
			return "onThrow";
		case CREATURE_EVENT_PUSH:
			return "onPush";
		case CREATURE_EVENT_TARGET:
			return "onTarget";
		case CREATURE_EVENT_FOLLOW:
			return "onFollow";
		case CREATURE_EVENT_COMBAT:
			return "onCombat";
		case CREATURE_EVENT_ATTACK:
			return "onAttack";
		case CREATURE_EVENT_CAST:
			return "onCast";
		case CREATURE_EVENT_KILL:
			return "onKill";
		case CREATURE_EVENT_DEATH:
			return "onDeath";
		case CREATURE_EVENT_PREPAREDEATH:
			return "onPrepareDeath";
		case CREATURE_EVENT_EXTENDED_OPCODE:
			return "onExtendedOpcode";
		case CREATURE_EVENT_MOVEITEM:
			return "onMoveItem";
		case CREATURE_EVENT_NOCOUNTFRAG:
			return "noCountFragArea";
		case CREATURE_EVENT_ACCOUNTMANAGER:
			return "onAccountManager";
		default:
			std::cerr << "[Warning - CreatureEvent::getScriptEventName] Unknown event type: " << m_type << std::endl;
			return "";
	}
}

std::string CreatureEvent::getScriptEventParams() const
{
	switch (m_type)
	{
		case CREATURE_EVENT_LOGIN:
		case CREATURE_EVENT_SPAWN_SINGLE:
		case CREATURE_EVENT_SPAWN_GLOBAL:
			return "cid";
		case CREATURE_EVENT_LOGOUT:
			return "cid, forceLogout";
		case CREATURE_EVENT_CHANNEL_JOIN:
		case CREATURE_EVENT_CHANNEL_LEAVE:
			return "cid, channel, users";
		case CREATURE_EVENT_CHANNEL_REQUEST:
			return "cid, channel, custom";
		case CREATURE_EVENT_ADVANCE:
			return "cid, skill, oldLevel, newLevel";
		case CREATURE_EVENT_LOOK:
			return "cid, thing, position, lookDistance";
		case CREATURE_EVENT_MAIL_SEND:
		case CREATURE_EVENT_MAIL_RECEIVE:
			return "cid, target, item, openBox";
		case CREATURE_EVENT_TRADE_REQUEST:
			return "cid, target, item";
		case CREATURE_EVENT_TRADE_ACCEPT:
			return "cid, target, item, targetItem";
		case CREATURE_EVENT_TEXTEDIT:
			return "cid, item, newText";
		case CREATURE_EVENT_HOUSEEDIT:
			return "cid, house, list, text";
		case CREATURE_EVENT_REPORTBUG:
			return "cid, comment";
		case CREATURE_EVENT_REPORTVIOLATION:
			return "cid, type, reason, name, comment, translation, statementId";
		case CREATURE_EVENT_THINK:
			return "cid, interval";
		case CREATURE_EVENT_DIRECTION:
		case CREATURE_EVENT_OUTFIT:
			return "cid, old, current";
		case CREATURE_EVENT_STATSCHANGE:
			return "cid, attacker, type, combat, value";
		case CREATURE_EVENT_COMBAT_AREA:
			return "cid, ground, position, aggressive";
		case CREATURE_EVENT_THROW:
			return "cid, item, fromPosition, toPosition";
		case CREATURE_EVENT_PUSH:
			return "cid, target, ground, position";
		case CREATURE_EVENT_COMBAT:
			return "cid, target, aggressive";
		case CREATURE_EVENT_TARGET:
		case CREATURE_EVENT_FOLLOW:
		case CREATURE_EVENT_ATTACK:
		case CREATURE_EVENT_CAST:
			return "cid, target";
		case CREATURE_EVENT_KILL:
			return "cid, target, mostDamage, damage, flags, war";
		case CREATURE_EVENT_DEATH:
			return "cid, corpse, deathList, mostDamage";
		case CREATURE_EVENT_PREPAREDEATH:
			return "cid, deathList, mostDamage";
		case CREATURE_EVENT_EXTENDED_OPCODE:
			return "cid, opcode, buffer";
		case CREATURE_EVENT_MOVEITEM:
			return "moveItem, frompos, topos, cid";
		case CREATURE_EVENT_NOCOUNTFRAG:
			return "cid, target, frompos, topos";
		case CREATURE_EVENT_ACCOUNTMANAGER:
			return "cid, text";
		default:
			return "";
	}
}

void CreatureEvent::clearEvent()
{
	m_scriptId = 0;
	m_scripted = EVENT_SCRIPT_FALSE;
	m_loaded = false;
	// Do not touch m_interface: it is owned/managed by CreatureEvents/Event.
}

uint32_t CreatureEvent::executeAccountManager(Player* player, const std::string* text)
{
	if (!m_interface || m_scriptId == 0 || m_scripted == EVENT_SCRIPT_BUFFER)
	{
		std::clog << "[Error - CreatureEvent::executeAccountManager] Invalid script handler." << std::endl;
		return 0;
	}
	if (!m_interface->reserveEnv())
	{
		std::clog << "[Error - CreatureEvent::executeAccountManager] Call stack overflow." << std::endl;
		return 0;
	}
	ScriptEnviroment* env = m_interface->getEnv();
	env->setScriptId(m_scriptId, m_interface);
	env->setRealPos(player->getPosition());
	lua_State* L = m_interface->getState();
	m_interface->pushFunction(m_scriptId);
	lua_pushinteger(L, env->addThing(player));
	if (text)
		lua_pushlstring(L, text->data(), text->size());
	else
		lua_pushnil(L);
	const bool result = m_interface->callFunction(2);
	m_interface->releaseEnv();
	return result;
}

uint32_t CreatureEvent::executePlayer(Player* player)
{
	// onLogin(cid)
	if (!m_interface)
	{
		return 1;
	}

	if (!m_interface->reserveEnv())
	{
		std::clog << "[Error - CreatureEvent::executePlayer] Call stack overflow." << std::endl;
		return 0;
	}

	ScriptEnviroment* env = m_interface->getEnv();

	if (m_scripted == EVENT_SCRIPT_BUFFER)
	{
		env->setRealPos(player->getPosition());

		std::ostringstream script;
		script << "local cid = " << env->addThing(player) << "\n";
		if (m_scriptData && !m_scriptData->empty())
		{
			script << *m_scriptData;
		}

		bool result = true;
		if (m_interface->loadBuffer(script.str()))
		{
			result = m_interface->getGlobalBool(m_interface->getState(), "_result", true);
		}

		m_interface->releaseEnv();
		return result;
	}

	if (m_scriptId == 0)
	{
		m_interface->releaseEnv();
		return 1;
	}

	env->setScriptId(m_scriptId, m_interface);
	env->setRealPos(player->getPosition());

	lua_State* L = m_interface->getState();
	m_interface->pushFunction(m_scriptId);
	lua_pushinteger(L, env->addThing(player));

	const bool result = m_interface->callFunction(1);
	m_interface->releaseEnv();
	return result;
}

uint32_t CreatureEvent::executeLogout(Player* player, bool forceLogout)
{
	// onLogout(cid, forceLogout)
	if (!m_interface)
	{
		return 1;
	}

	if (!m_interface->reserveEnv())
	{
		std::clog << "[Error - CreatureEvent::executeLogout] Call stack overflow." << std::endl;
		return forceLogout ? 1 : 0;
	}

	ScriptEnviroment* env = m_interface->getEnv();

	if (m_scripted == EVENT_SCRIPT_BUFFER)
	{
		env->setRealPos(player->getPosition());

		std::ostringstream script;
		script << "local cid = " << env->addThing(player) << "\n";
		script << "local forceLogout = " << (forceLogout ? "true" : "false") << "\n";
		if (m_scriptData && !m_scriptData->empty())
		{
			script << *m_scriptData;
		}

		bool result = true;
		if (m_interface->loadBuffer(script.str()))
		{
			result = m_interface->getGlobalBool(m_interface->getState(), "_result", true);
		}

		m_interface->releaseEnv();
		return forceLogout ? 1 : result;
	}

	if (m_scriptId == 0)
	{
		m_interface->releaseEnv();
		return forceLogout ? 1 : 0;
	}

	env->setScriptId(m_scriptId, m_interface);
	env->setRealPos(player->getPosition());

	lua_State* L = m_interface->getState();
	m_interface->pushFunction(m_scriptId);
	lua_pushinteger(L, env->addThing(player));
	lua_pushboolean(L, forceLogout);

	const bool result = m_interface->callFunction(2);
	m_interface->releaseEnv();
	return forceLogout ? 1 : result;
}

uint32_t CreatureEvent::executeSpawn(Monster* monster)
{
	// onSpawn(cid)
	if (!m_interface)
	{
		return 1;
	}

	if (!m_interface->reserveEnv())
	{
		std::clog << "[Error - CreatureEvent::executeSpawn] Call stack overflow." << std::endl;
		return 0;
	}

	ScriptEnviroment* env = m_interface->getEnv();

	if (m_scripted == EVENT_SCRIPT_BUFFER)
	{
		env->setRealPos(monster->getPosition());

		std::ostringstream script;
		script << "local cid = " << env->addThing(monster) << "\n";
		if (m_scriptData && !m_scriptData->empty())
		{
			script << *m_scriptData;
		}

		bool result = true;
		if (m_interface->loadBuffer(script.str()))
		{
			result = m_interface->getGlobalBool(m_interface->getState(), "_result", true);
		}

		m_interface->releaseEnv();
		return result;
	}

	if (m_scriptId == 0)
	{
		m_interface->releaseEnv();
		return 1;
	}

	env->setScriptId(m_scriptId, m_interface);
	env->setRealPos(monster->getPosition());

	lua_State* L = m_interface->getState();
	m_interface->pushFunction(m_scriptId);
	lua_pushinteger(L, env->addThing(monster));

	const bool result = m_interface->callFunction(1);
	m_interface->releaseEnv();
	return result;
}

uint32_t CreatureEvent::executeChannel(Player* player, uint16_t channelId, UsersMap usersMap)
{
	// onChannel[Join/Leave](cid, channel, users)
	if (!m_interface)
	{
		return 1;
	}

	if (!m_interface->reserveEnv())
	{
		std::clog << "[Error - CreatureEvent::executeChannel] Call stack overflow." << std::endl;
		return 0;
	}

	ScriptEnviroment* env = m_interface->getEnv();

	if (m_scripted == EVENT_SCRIPT_BUFFER)
	{
		env->setRealPos(player->getPosition());

		std::ostringstream script;
		script << "local cid = " << env->addThing(player) << "\n";
		script << "local channel = " << channelId << "\n";
		script << "local users = {}\n";

		for (UsersMap::iterator it = usersMap.begin(); it != usersMap.end(); ++it)
		{
			script << "table.insert(users, " << env->addThing(it->second) << ")\n";
		}

		if (m_scriptData && !m_scriptData->empty())
		{
			script << *m_scriptData;
		}

		bool result = true;
		if (m_interface->loadBuffer(script.str()))
		{
			result = m_interface->getGlobalBool(m_interface->getState(), "_result", true);
		}

		m_interface->releaseEnv();
		return result;
	}

	if (m_scriptId == 0)
	{
		m_interface->releaseEnv();
		return 1;
	}

	env->setScriptId(m_scriptId, m_interface);
	env->setRealPos(player->getPosition());

	lua_State* L = m_interface->getState();
	m_interface->pushFunction(m_scriptId);

	lua_pushinteger(L, env->addThing(player));
	lua_pushinteger(L, channelId);

	lua_newtable(L);
	int index = 1;
	for (UsersMap::iterator it = usersMap.begin(); it != usersMap.end(); ++it)
	{
		lua_pushinteger(L, index++);
		lua_pushinteger(L, env->addThing(it->second));
		lua_settable(L, -3);
	}

	const bool result = m_interface->callFunction(3);
	m_interface->releaseEnv();
	return result;
}

uint32_t CreatureEvent::executeAdvance(Player* player, skills_t skill, uint32_t oldLevel, uint32_t newLevel)
{
	// onAdvance(cid, skill, oldLevel, newLevel)
	if (!m_interface)
	{
		return 1;
	}

	if (!m_interface->reserveEnv())
	{
		std::clog << "[Error - CreatureEvent::executeAdvance] Call stack overflow." << std::endl;
		return 0;
	}

	ScriptEnviroment* env = m_interface->getEnv();

	if (m_scripted == EVENT_SCRIPT_BUFFER)
	{
		env->setRealPos(player->getPosition());

		std::ostringstream script;
		script << "local cid = " << env->addThing(player) << "\n";
		script << "local skill = " << skill << "\n";
		script << "local oldLevel = " << oldLevel << "\n";
		script << "local newLevel = " << newLevel << "\n";
		if (m_scriptData && !m_scriptData->empty())
		{
			script << *m_scriptData;
		}

		bool result = true;
		if (m_interface->loadBuffer(script.str()))
		{
			result = m_interface->getGlobalBool(m_interface->getState(), "_result", true);
		}

		m_interface->releaseEnv();
		return result;
	}

	if (m_scriptId == 0)
	{
		m_interface->releaseEnv();
		return 1;
	}

	env->setScriptId(m_scriptId, m_interface);
	env->setRealPos(player->getPosition());

	lua_State* L = m_interface->getState();
	m_interface->pushFunction(m_scriptId);

	lua_pushinteger(L, env->addThing(player));
	lua_pushinteger(L, skill);
	lua_pushinteger(L, oldLevel);
	lua_pushinteger(L, newLevel);

	const bool result = m_interface->callFunction(4);
	m_interface->releaseEnv();
	return result;
}

uint32_t CreatureEvent::executeLook(Player* player, Thing* thing, const Position& position, int16_t stackpos, int32_t lookDistance)
{
	// onLook(cid, thing, position, lookDistance)
	if (!m_interface)
	{
		return 1;
	}

	if (!m_interface->reserveEnv())
	{
		std::clog << "[Error - CreatureEvent::executeLook] Call stack overflow." << std::endl;
		return 0;
	}

	ScriptEnviroment* env = m_interface->getEnv();

	if (m_scripted == EVENT_SCRIPT_BUFFER)
	{
		env->setRealPos(position);

		std::ostringstream script;
		script << "local cid = " << env->addThing(player) << "\n";
		env->streamThing(script, "thing", thing, env->addThing(thing));
		env->streamPosition(script, "position", position, stackpos);
		script << "local lookDistance = " << lookDistance << "\n";

		if (m_scriptData && !m_scriptData->empty())
		{
			script << *m_scriptData;
		}

		bool result = true;
		if (m_interface->loadBuffer(script.str()))
		{
			result = m_interface->getGlobalBool(m_interface->getState(), "_result", true);
		}

		m_interface->releaseEnv();
		return result;
	}

	if (m_scriptId == 0)
	{
		m_interface->releaseEnv();
		return 1;
	}

	env->setScriptId(m_scriptId, m_interface);
	env->setRealPos(position);

	lua_State* L = m_interface->getState();
	m_interface->pushFunction(m_scriptId);

	lua_pushinteger(L, env->addThing(player));
	LuaInterface::pushThing(L, thing, env->addThing(thing));
	LuaInterface::pushPosition(L, position, stackpos);
	lua_pushinteger(L, lookDistance);

	const bool result = m_interface->callFunction(4);
	m_interface->releaseEnv();
	return result;
}

uint32_t CreatureEvent::executeMail(Player* player, Player* target, Item* item, bool openBox)
{
	// onMail[Send/Receive](cid, target, item, openBox)
	if (!m_interface)
	{
		return 1;
	}

	if (!m_interface->reserveEnv())
	{
		std::clog << "[Error - CreatureEvent::executeMail] Call stack overflow." << std::endl;
		return 0;
	}

	ScriptEnviroment* env = m_interface->getEnv();

	if (m_scripted == EVENT_SCRIPT_BUFFER)
	{
		env->setRealPos(player->getPosition());

		std::ostringstream script;
		script << "local cid = " << env->addThing(player) << "\n";
		script << "local target = " << env->addThing(target) << "\n";
		env->streamThing(script, "item", item, env->addThing(item));
		script << "local openBox = " << (openBox ? "true" : "false") << "\n";

		if (m_scriptData && !m_scriptData->empty())
		{
			script << *m_scriptData;
		}

		bool result = true;
		if (m_interface->loadBuffer(script.str()))
		{
			result = m_interface->getGlobalBool(m_interface->getState(), "_result", true);
		}

		m_interface->releaseEnv();
		return result;
	}

	if (m_scriptId == 0)
	{
		m_interface->releaseEnv();
		return 1;
	}

	env->setScriptId(m_scriptId, m_interface);
	env->setRealPos(player->getPosition());

	lua_State* L = m_interface->getState();
	m_interface->pushFunction(m_scriptId);

	lua_pushinteger(L, env->addThing(player));
	lua_pushinteger(L, env->addThing(target));
	LuaInterface::pushThing(L, item, env->addThing(item));
	lua_pushboolean(L, openBox);

	const bool result = m_interface->callFunction(4);
	m_interface->releaseEnv();
	return result;
}

uint32_t CreatureEvent::executeTradeRequest(Player* player, Player* target, Item* item)
{
	// onTradeRequest(cid, target, item)
	if (!m_interface)
	{
		return 1;
	}

	if (!m_interface->reserveEnv())
	{
		std::clog << "[Error - CreatureEvent::executeTradeRequest] Call stack overflow." << std::endl;
		return 0;
	}

	ScriptEnviroment* env = m_interface->getEnv();

	if (m_scripted == EVENT_SCRIPT_BUFFER)
	{
		env->setRealPos(player->getPosition());

		std::ostringstream script;
		script << "local cid = " << env->addThing(player) << "\n";
		script << "local target = " << env->addThing(target) << "\n";
		env->streamThing(script, "item", item, env->addThing(item));

		if (m_scriptData && !m_scriptData->empty())
		{
			script << *m_scriptData;
		}

		bool result = true;
		if (m_interface->loadBuffer(script.str()))
		{
			result = m_interface->getGlobalBool(m_interface->getState(), "_result", true);
		}

		m_interface->releaseEnv();
		return result;
	}

	if (m_scriptId == 0)
	{
		m_interface->releaseEnv();
		return 1;
	}

	env->setScriptId(m_scriptId, m_interface);
	env->setRealPos(player->getPosition());

	lua_State* L = m_interface->getState();
	m_interface->pushFunction(m_scriptId);

	lua_pushinteger(L, env->addThing(player));
	lua_pushinteger(L, env->addThing(target));
	LuaInterface::pushThing(L, item, env->addThing(item));

	const bool result = m_interface->callFunction(3);
	m_interface->releaseEnv();
	return result;
}

uint32_t CreatureEvent::executeTradeAccept(Player* player, Player* target, Item* item, Item* targetItem)
{
	// onTradeAccept(cid, target, item, targetItem)
	if (!m_interface)
	{
		return 1;
	}

	if (!m_interface->reserveEnv())
	{
		std::clog << "[Error - CreatureEvent::executeTradeAccept] Call stack overflow." << std::endl;
		return 0;
	}

	ScriptEnviroment* env = m_interface->getEnv();

	if (m_scripted == EVENT_SCRIPT_BUFFER)
	{
		env->setRealPos(player->getPosition());

		std::ostringstream script;
		script << "local cid = " << env->addThing(player) << "\n";
		script << "local target = " << env->addThing(target) << "\n";
		env->streamThing(script, "item", item, env->addThing(item));
		env->streamThing(script, "targetItem", targetItem, env->addThing(targetItem));

		if (m_scriptData && !m_scriptData->empty())
		{
			script << *m_scriptData;
		}

		bool result = true;
		if (m_interface->loadBuffer(script.str()))
		{
			result = m_interface->getGlobalBool(m_interface->getState(), "_result", true);
		}

		m_interface->releaseEnv();
		return result;
	}

	if (m_scriptId == 0)
	{
		m_interface->releaseEnv();
		return 1;
	}

	env->setScriptId(m_scriptId, m_interface);
	env->setRealPos(player->getPosition());

	lua_State* L = m_interface->getState();
	m_interface->pushFunction(m_scriptId);

	lua_pushinteger(L, env->addThing(player));
	lua_pushinteger(L, env->addThing(target));
	LuaInterface::pushThing(L, item, env->addThing(item));
	LuaInterface::pushThing(L, targetItem, env->addThing(targetItem));

	const bool result = m_interface->callFunction(4);
	m_interface->releaseEnv();
	return result;
}

uint32_t CreatureEvent::executeThink(Creature* creature, uint32_t interval)
{
	// onThink(cid, interval)
	if (!m_interface)
	{
		return 1;
	}

	if (!m_interface->reserveEnv())
	{
		std::clog << "[Error - CreatureEvent::executeThink] Call stack overflow." << std::endl;
		return 0;
	}

	ScriptEnviroment* env = m_interface->getEnv();

	if (m_scripted == EVENT_SCRIPT_BUFFER)
	{
		env->setRealPos(creature->getPosition());

		std::ostringstream script;
		script << "local cid = " << env->addThing(creature) << "\n";
		script << "local interval = " << interval << "\n";

		if (m_scriptData && !m_scriptData->empty())
		{
			script << *m_scriptData;
		}

		bool result = true;
		if (m_interface->loadBuffer(script.str()))
		{
			result = m_interface->getGlobalBool(m_interface->getState(), "_result", true);
		}

		m_interface->releaseEnv();
		return result;
	}

	if (m_scriptId == 0)
	{
		m_interface->releaseEnv();
		return 1;
	}

	env->setScriptId(m_scriptId, m_interface);
	env->setRealPos(creature->getPosition());

	lua_State* L = m_interface->getState();
	m_interface->pushFunction(m_scriptId);

	lua_pushinteger(L, env->addThing(creature));
	lua_pushinteger(L, interval);

	const bool result = m_interface->callFunction(2);
	m_interface->releaseEnv();
	return result;
}

uint32_t CreatureEvent::executeDirection(Creature* creature, Direction old, Direction current)
{
	// onDirection(cid, old, current)
	if (!m_interface)
	{
		return 1;
	}

	if (!m_interface->reserveEnv())
	{
		std::clog << "[Error - CreatureEvent::executeDirection] Call stack overflow." << std::endl;
		return 0;
	}

	ScriptEnviroment* env = m_interface->getEnv();

	if (m_scripted == EVENT_SCRIPT_BUFFER)
	{
		env->setRealPos(creature->getPosition());

		std::ostringstream script;
		script << "local cid = " << env->addThing(creature) << "\n";
		script << "local old = " << static_cast<int>(old) << "\n";
		script << "local current = " << static_cast<int>(current) << "\n";

		if (m_scriptData && !m_scriptData->empty())
		{
			script << *m_scriptData;
		}

		bool result = true;
		if (m_interface->loadBuffer(script.str()))
		{
			result = m_interface->getGlobalBool(m_interface->getState(), "_result", true);
		}

		m_interface->releaseEnv();
		return result;
	}

	if (m_scriptId == 0)
	{
		m_interface->releaseEnv();
		return 1;
	}

	env->setScriptId(m_scriptId, m_interface);
	env->setRealPos(creature->getPosition());

	lua_State* L = m_interface->getState();
	m_interface->pushFunction(m_scriptId);

	lua_pushinteger(L, env->addThing(creature));
	lua_pushinteger(L, old);
	lua_pushinteger(L, current);

	const bool result = m_interface->callFunction(3);
	m_interface->releaseEnv();
	return result;
}

uint32_t CreatureEvent::executeOutfit(Creature* creature, const Outfit_t& old, const Outfit_t& current)
{
	// onOutfit(cid, old, current)
	if (!m_interface)
	{
		return 1;
	}

	if (!m_interface->reserveEnv())
	{
		std::clog << "[Error - CreatureEvent::executeOutfit] Call stack overflow." << std::endl;
		return 0;
	}

	ScriptEnviroment* env = m_interface->getEnv();

	if (m_scripted == EVENT_SCRIPT_BUFFER)
	{
		env->setRealPos(creature->getPosition());

		std::ostringstream script;
		script << "local cid = " << env->addThing(creature) << "\n";
		env->streamOutfit(script, "old", old);
		env->streamOutfit(script, "current", current);

		if (m_scriptData && !m_scriptData->empty())
		{
			script << *m_scriptData;
		}

		bool result = true;
		if (m_interface->loadBuffer(script.str()))
		{
			result = m_interface->getGlobalBool(m_interface->getState(), "_result", true);
		}

		m_interface->releaseEnv();
		return result;
	}

	if (m_scriptId == 0)
	{
		m_interface->releaseEnv();
		return 1;
	}

	env->setScriptId(m_scriptId, m_interface);
	env->setRealPos(creature->getPosition());

	lua_State* L = m_interface->getState();
	m_interface->pushFunction(m_scriptId);

	lua_pushinteger(L, env->addThing(creature));
	LuaInterface::pushOutfit(L, old);
	LuaInterface::pushOutfit(L, current);

	const bool result = m_interface->callFunction(3);
	m_interface->releaseEnv();
	return result;
}

uint32_t CreatureEvent::executeCombat(Creature* creature, Creature* target, bool aggressive)
{
	// onCombat(cid, target, aggressive)
	if (!m_interface)
	{
		return 1;
	}

	if (!m_interface->reserveEnv())
	{
		std::clog << "[Error - CreatureEvent::executeCombat] Call stack overflow." << std::endl;
		return 0;
	}

	ScriptEnviroment* env = m_interface->getEnv();

	if (m_scripted == EVENT_SCRIPT_BUFFER)
	{
		env->setRealPos(creature->getPosition());

		std::ostringstream script;
		script << "local cid = " << env->addThing(creature) << "\n";
		script << "local target = " << env->addThing(target) << "\n";
		script << "local aggressive = " << (aggressive ? "true" : "false") << "\n";

		if (m_scriptData && !m_scriptData->empty())
		{
			script << *m_scriptData;
		}

		bool result = true;
		if (m_interface->loadBuffer(script.str()))
		{
			result = m_interface->getGlobalBool(m_interface->getState(), "_result", true);
		}

		m_interface->releaseEnv();
		return result;
	}

	if (m_scriptId == 0)
	{
		m_interface->releaseEnv();
		return 1;
	}

	env->setScriptId(m_scriptId, m_interface);
	env->setRealPos(creature->getPosition());

	lua_State* L = m_interface->getState();
	m_interface->pushFunction(m_scriptId);

	lua_pushinteger(L, env->addThing(creature));
	lua_pushinteger(L, env->addThing(target));
	lua_pushboolean(L, aggressive);

	const bool result = m_interface->callFunction(3);
	m_interface->releaseEnv();
	return result;
}

uint32_t CreatureEvent::executeCast(Creature* creature, Creature* target)
{
	// onCast(cid[, target])
	if (!m_interface)
	{
		return 1;
	}

	if (!m_interface->reserveEnv())
	{
		std::clog << "[Error - CreatureEvent::executeCast] Call stack overflow." << std::endl;
		return 0;
	}

	ScriptEnviroment* env = m_interface->getEnv();

	if (m_scripted == EVENT_SCRIPT_BUFFER)
	{
		env->setRealPos(creature->getPosition());

		std::ostringstream script;
		script << "local cid = " << env->addThing(creature) << "\n";

		if (target)
		{
			script << "local target = " << env->addThing(target) << "\n";
		}
		else
		{
			script << "local target = nil\n";
		}

		if (m_scriptData && !m_scriptData->empty())
		{
			script << *m_scriptData;
		}

		bool result = true;
		if (m_interface->loadBuffer(script.str()))
		{
			result = m_interface->getGlobalBool(m_interface->getState(), "_result", true);
		}

		m_interface->releaseEnv();
		return result;
	}

	if (m_scriptId == 0)
	{
		m_interface->releaseEnv();
		return 1;
	}

	env->setScriptId(m_scriptId, m_interface);
	env->setRealPos(creature->getPosition());

	lua_State* L = m_interface->getState();
	m_interface->pushFunction(m_scriptId);

	lua_pushinteger(L, env->addThing(creature));

	if (target)
	{
		lua_pushinteger(L, env->addThing(target));
	}
	else
	{
		lua_pushnil(L);
	}

	const bool result = m_interface->callFunction(2);
	m_interface->releaseEnv();
	return result;
}

uint32_t CreatureEvent::executeKill(Creature* creature, Creature* target, const DeathEntry& entry)
{
	// onKill(cid, target, damage, flags, war)
	if (!m_interface)
	{
		return 1;
	}

	if (!m_interface->reserveEnv())
	{
		std::clog << "[Error - CreatureEvent::executeKill] Call stack overflow." << std::endl;
		return 0;
	}

	uint32_t flags = 0;
	if (entry.isLast())
		flags |= 1;

	if (entry.isJustify())
		flags |= 2;

	if (entry.isUnjustified())
		flags |= 4;

	ScriptEnviroment* env = m_interface->getEnv();

	// BUFFER MODE
	if (m_scripted == EVENT_SCRIPT_BUFFER)
	{
		env->setRealPos(creature->getPosition());

		std::ostringstream script;
		script << "local cid = " << env->addThing(creature) << "\n";
		script << "local target = " << env->addThing(target) << "\n";
		script << "local damage = " << entry.getDamage() << "\n";
		script << "local flags = " << flags << "\n";
		script << "local war = " << entry.getWar().war << "\n";

		if (m_scriptData && !m_scriptData->empty())
			script << *m_scriptData;

		bool result = true;
		if (m_interface->loadBuffer(script.str()))
			result = m_interface->getGlobalBool(m_interface->getState(), "_result", true);

		m_interface->releaseEnv();
		return result;
	}

	// SCRIPT ID MODE
	if (m_scriptId == 0)
	{
		m_interface->releaseEnv();
		return 1;
	}

	env->setScriptId(m_scriptId, m_interface);
	env->setRealPos(creature->getPosition());

	lua_State* L = m_interface->getState();
	m_interface->pushFunction(m_scriptId);

	lua_pushinteger(L, env->addThing(creature));
	lua_pushinteger(L, env->addThing(target));
	lua_pushinteger(L, entry.getDamage());
	lua_pushinteger(L, flags);
	lua_pushinteger(L, entry.getWar().war);

	bool result = m_interface->callFunction(5);
	m_interface->releaseEnv();
	return result;
}

uint32_t CreatureEvent::executeDeath(Creature* creature, Item* corpse, DeathList deathList)
{
	// onDeath(cid, corpse, deathList)
	if (!m_interface)
	{
		return 1;
	}

	if (!m_interface->reserveEnv())
	{
		std::clog << "[Error - CreatureEvent::executeDeath] Call stack overflow." << std::endl;
		return 0;
	}

	ScriptEnviroment* env = m_interface->getEnv();

	// BUFFER MODE
	if (m_scripted == EVENT_SCRIPT_BUFFER)
	{
		env->setRealPos(creature->getPosition());

		std::ostringstream script;
		script << "local cid = " << env->addThing(creature) << "\n";
		env->streamThing(script, "corpse", corpse, env->addThing(corpse));

		script << "local deathList = {}\n";
		for (auto& d : deathList)
		{
			script << "table.insert(deathList, ";
			if (d.isCreatureKill())
				script << env->addThing(d.getKillerCreature());
			else
				script << "[[" << d.getKillerName() << "]]";

			script << ")\n";
		}

		if (m_scriptData && !m_scriptData->empty())
			script << *m_scriptData;

		bool result = true;
		if (m_interface->loadBuffer(script.str()))
			result = m_interface->getGlobalBool(m_interface->getState(), "_result", true);

		m_interface->releaseEnv();
		return result;
	}

	// SCRIPT ID MODE
	if (m_scriptId == 0)
	{
		m_interface->releaseEnv();
		return 1;
	}

	env->setScriptId(m_scriptId, m_interface);
	env->setRealPos(creature->getPosition());

	lua_State* L = m_interface->getState();
	m_interface->pushFunction(m_scriptId);

	lua_pushinteger(L, env->addThing(creature));
	LuaInterface::pushThing(L, corpse, env->addThing(corpse));

	lua_newtable(L);
	int index = 1;
	for (auto& d : deathList)
	{
		lua_pushinteger(L, index++);
		if (d.isCreatureKill())
			lua_pushinteger(L, env->addThing(d.getKillerCreature()));
		else
			lua_pushstring(L, d.getKillerName().c_str());

		lua_settable(L, -3);
	}

	bool result = m_interface->callFunction(3);
	m_interface->releaseEnv();
	return result;
}

uint32_t CreatureEvent::executePrepareDeath(Creature* creature, DeathList deathList)
{
	// onPrepareDeath(cid, deathList)
	if (!m_interface)
	{
		return 1;
	}

	if (!m_interface->reserveEnv())
	{
		std::clog << "[Error - CreatureEvent::executePrepareDeath] Call stack overflow." << std::endl;
		return 0;
	}

	ScriptEnviroment* env = m_interface->getEnv();

	// BUFFER MODE
	if (m_scripted == EVENT_SCRIPT_BUFFER)
	{
		env->setRealPos(creature->getPosition());

		std::ostringstream script;
		script << "local cid = " << env->addThing(creature) << "\n";

		script << "local deathList = {}\n";
		for (auto& d : deathList)
		{
			script << "table.insert(deathList, ";
			if (d.isCreatureKill())
				script << env->addThing(d.getKillerCreature());
			else
				script << "[[" << d.getKillerName() << "]]";

			script << ")\n";
		}

		if (m_scriptData && !m_scriptData->empty())
			script << *m_scriptData;

		bool result = true;
		if (m_interface->loadBuffer(script.str()))
			result = m_interface->getGlobalBool(m_interface->getState(), "_result", true);

		m_interface->releaseEnv();
		return result;
	}

	// SCRIPT ID MODE
	if (m_scriptId == 0)
	{
		m_interface->releaseEnv();
		return 1;
	}

	env->setScriptId(m_scriptId, m_interface);
	env->setRealPos(creature->getPosition());

	lua_State* L = m_interface->getState();
	m_interface->pushFunction(m_scriptId);

	lua_pushinteger(L, env->addThing(creature));

	lua_newtable(L);
	int index = 1;
	for (auto& d : deathList)
	{
		lua_pushinteger(L, index++);
		if (d.isCreatureKill())
			lua_pushinteger(L, env->addThing(d.getKillerCreature()));
		else
			lua_pushstring(L, d.getKillerName().c_str());

		lua_settable(L, -3);
	}

	bool result = m_interface->callFunction(2);
	m_interface->releaseEnv();
	return result;
}

uint32_t CreatureEvent::executeTextEdit(Player* player, Item* item, const std::string& newText)
{
	// onTextEdit(cid, item, newText)
	if (!m_interface)
	{
		return 1;
	}

	if (!m_interface->reserveEnv())
	{
		std::clog << "[Error - CreatureEvent::executeTextEdit] Call stack overflow." << std::endl;
		return 0;
	}

	ScriptEnviroment* env = m_interface->getEnv();

	// BUFFER MODE
	if (m_scripted == EVENT_SCRIPT_BUFFER)
	{
		env->setRealPos(player->getPosition());

		std::ostringstream script;
		script << "local cid = " << env->addThing(player) << "\n";
		env->streamThing(script, "item", item, env->addThing(item));
		script << "local newText = [[" << newText << "]]\n";

		if (m_scriptData && !m_scriptData->empty())
			script << *m_scriptData;

		bool result = true;
		if (m_interface->loadBuffer(script.str()))
			result = m_interface->getGlobalBool(m_interface->getState(), "_result", true);

		m_interface->releaseEnv();
		return result;
	}

	// SCRIPT ID MODE
	if (m_scriptId == 0)
	{
		m_interface->releaseEnv();
		return 1;
	}

	env->setScriptId(m_scriptId, m_interface);
	env->setRealPos(player->getPosition());

	lua_State* L = m_interface->getState();
	m_interface->pushFunction(m_scriptId);

	lua_pushinteger(L, env->addThing(player));
	LuaInterface::pushThing(L, item, env->addThing(item));
	lua_pushstring(L, newText.c_str());

	bool result = m_interface->callFunction(3);
	m_interface->releaseEnv();
	return result;
}

uint32_t CreatureEvent::executeHouseEdit(Player* player, uint32_t houseId, uint32_t listId, const std::string& text)
{
	// onHouseEdit(cid, house, list, text)
	if (!m_interface)
	{
		return 1;
	}

	if (!m_interface->reserveEnv())
	{
		std::clog << "[Error - CreatureEvent::executeHouseEdit] Call stack overflow." << std::endl;
		return 0;
	}

	ScriptEnviroment* env = m_interface->getEnv();

	// BUFFER MODE
	if (m_scripted == EVENT_SCRIPT_BUFFER)
	{
		env->setRealPos(player->getPosition());

		std::ostringstream script;
		script << "local cid = " << env->addThing(player) << "\n";
		script << "local house = " << houseId << "\n";
		script << "local list = " << listId << "\n";
		script << "local text = [[" << text << "]]\n";

		if (m_scriptData && !m_scriptData->empty())
			script << *m_scriptData;

		bool result = true;
		if (m_interface->loadBuffer(script.str()))
			result = m_interface->getGlobalBool(m_interface->getState(), "_result", true);

		m_interface->releaseEnv();
		return result;
	}

	// SCRIPT ID MODE
	if (m_scriptId == 0)
	{
		m_interface->releaseEnv();
		return 1;
	}

	env->setScriptId(m_scriptId, m_interface);
	env->setRealPos(player->getPosition());

	lua_State* L = m_interface->getState();
	m_interface->pushFunction(m_scriptId);

	lua_pushinteger(L, env->addThing(player));
	lua_pushinteger(L, houseId);
	lua_pushinteger(L, listId);
	lua_pushstring(L, text.c_str());

	bool result = m_interface->callFunction(4);
	m_interface->releaseEnv();
	return result;
}

uint32_t CreatureEvent::executeReportBug(Player* player, const std::string& comment)
{
	// onReportBug(cid, comment)
	if (!m_interface)
	{
		return 1;
	}

	if (!m_interface->reserveEnv())
	{
		std::clog << "[Error - CreatureEvent::executeReportBug] Call stack overflow." << std::endl;
		return 0;
	}

	ScriptEnviroment* env = m_interface->getEnv();

	// BUFFER MODE
	if (m_scripted == EVENT_SCRIPT_BUFFER)
	{
		env->setRealPos(player->getPosition());

		std::ostringstream script;
		script << "local cid = " << env->addThing(player) << "\n";
		script << "local comment = [[" << comment << "]]\n";

		if (m_scriptData && !m_scriptData->empty())
			script << *m_scriptData;

		bool result = true;
		if (m_interface->loadBuffer(script.str()))
			result = m_interface->getGlobalBool(m_interface->getState(), "_result", true);

		m_interface->releaseEnv();
		return result;
	}

	// SCRIPT ID MODE
	if (m_scriptId == 0)
	{
		m_interface->releaseEnv();
		return 1;
	}

	env->setScriptId(m_scriptId, m_interface);
	env->setRealPos(player->getPosition());

	lua_State* L = m_interface->getState();
	m_interface->pushFunction(m_scriptId);

	lua_pushinteger(L, env->addThing(player));
	lua_pushstring(L, comment.c_str());

	bool result = m_interface->callFunction(2);
	m_interface->releaseEnv();
	return result;
}

uint32_t CreatureEvent::executeReportViolation(Player* player, ReportType_t type, uint8_t reason, const std::string& name,
	const std::string& comment, const std::string& translation, uint32_t statementId)
{
	// onReportViolation(cid, type, reason, name, comment, translation, statementId)
	if (!m_interface)
	{
		return 1;
	}

	if (!m_interface->reserveEnv())
	{
		std::clog << "[Error - CreatureEvent::executeReportViolation] Call stack overflow." << std::endl;
		return 0;
	}

	ScriptEnviroment* env = m_interface->getEnv();

	// BUFFER MODE
	if (m_scripted == EVENT_SCRIPT_BUFFER)
	{
		env->setRealPos(player->getPosition());

		std::ostringstream script;
		script << "local cid = " << env->addThing(player) << "\n";
		script << "local type = " << static_cast<int>(type) << "\n";
		script << "local reason = " << static_cast<int>(reason) << "\n";
		script << "local name = [[" << name << "]]\n";
		script << "local comment = [[" << comment << "]]\n";
		script << "local translation = [[" << translation << "]]\n";
		script << "local statementId = " << statementId << "\n";

		if (m_scriptData && !m_scriptData->empty())
			script << *m_scriptData;

		bool result = true;
		if (m_interface->loadBuffer(script.str()))
			result = m_interface->getGlobalBool(m_interface->getState(), "_result", true);

		m_interface->releaseEnv();
		return result;
	}

	// SCRIPT ID MODE
	if (m_scriptId == 0)
	{
		m_interface->releaseEnv();
		return 1;
	}

	env->setScriptId(m_scriptId, m_interface);
	env->setRealPos(player->getPosition());

	lua_State* L = m_interface->getState();
	m_interface->pushFunction(m_scriptId);

	lua_pushinteger(L, env->addThing(player));
	lua_pushinteger(L, static_cast<int>(type));
	lua_pushinteger(L, static_cast<int>(reason));
	lua_pushstring(L, name.c_str());
	lua_pushstring(L, comment.c_str());
	lua_pushstring(L, translation.c_str());
	lua_pushinteger(L, statementId);

	bool result = m_interface->callFunction(7);
	m_interface->releaseEnv();
	return result;
}

uint32_t CreatureEvent::executeChannelRequest(Player* player, const std::string& channel, bool isPrivate, bool custom)
{
	// onChannelRequest(cid, channel, custom)
	if (!m_interface)
	{
		return 1;
	}

	if (!m_interface->reserveEnv())
	{
		std::clog << "[Error - CreatureEvent::executeChannelRequest] Call stack overflow." << std::endl;
		return 0;
	}

	ScriptEnviroment* env = m_interface->getEnv();

	// BUFFER MODE
	if (m_scripted == EVENT_SCRIPT_BUFFER)
	{
		env->setRealPos(player->getPosition());

		std::ostringstream script;
		script << "local cid = " << env->addThing(player) << "\n";

		if (!isPrivate)
		{
			script << "local channel = " << channel << "\n";
		}
		else
		{
			script << "local channel = [[" << channel << "]]\n";
		}

		script << "local custom = " << (custom ? "true" : "false") << "\n";

		if (m_scriptData && !m_scriptData->empty())
			script << *m_scriptData;

		bool result = true;
		if (m_interface->loadBuffer(script.str()))
			result = m_interface->getGlobalBool(m_interface->getState(), "_result", true);

		m_interface->releaseEnv();
		return result;
	}

	// SCRIPT ID MODE
	if (m_scriptId == 0)
	{
		m_interface->releaseEnv();
		return 1;
	}

	env->setScriptId(m_scriptId, m_interface);
	env->setRealPos(player->getPosition());

	lua_State* L = m_interface->getState();
	m_interface->pushFunction(m_scriptId);

	lua_pushinteger(L, env->addThing(player));

	if (!isPrivate)
	{
		lua_pushinteger(L, std::stoi(channel));
	}
	else
	{
		lua_pushstring(L, channel.c_str());
	}

	lua_pushboolean(L, custom);

	bool result = m_interface->callFunction(3);
	m_interface->releaseEnv();
	return result;
}

uint32_t CreatureEvent::executePush(Player* player, Creature* target, Tile* tile)
{
	// onPush(cid, target, ground, position)
	if (!m_interface)
	{
		return 1;
	}

	if (!m_interface->reserveEnv())
	{
		std::clog << "[Error - CreatureEvent::executePush] Call stack overflow." << std::endl;
		return 0;
	}

	ScriptEnviroment* env = m_interface->getEnv();

	// BUFFER MODE
	if (m_scripted == EVENT_SCRIPT_BUFFER)
	{
		env->setRealPos(player->getPosition());

		std::ostringstream script;
		script << "local cid = " << env->addThing(player) << "\n";
		script << "local target = " << env->addThing(target) << "\n";

		env->streamThing(script, "ground", tile->ground, env->addThing(tile->ground));
		env->streamPosition(script, "position", tile->getPosition(), 0);

		if (m_scriptData && !m_scriptData->empty())
			script << *m_scriptData;

		bool result = true;
		if (m_interface->loadBuffer(script.str()))
			result = m_interface->getGlobalBool(m_interface->getState(), "_result", true);

		m_interface->releaseEnv();
		return result;
	}

	// SCRIPT ID MODE
	if (m_scriptId == 0)
	{
		m_interface->releaseEnv();
		return 1;
	}

	env->setScriptId(m_scriptId, m_interface);
	env->setRealPos(player->getPosition());

	lua_State* L = m_interface->getState();
	m_interface->pushFunction(m_scriptId);

	lua_pushinteger(L, env->addThing(player));
	lua_pushinteger(L, env->addThing(target));
	LuaInterface::pushThing(L, tile->ground, env->addThing(tile->ground));
	LuaInterface::pushPosition(L, tile->getPosition(), 0);

	bool result = m_interface->callFunction(4);
	m_interface->releaseEnv();
	return result;
}

uint32_t CreatureEvent::executeThrow(Player* player, Item* item, const Position& fromPosition, const Position& toPosition)
{
	// onThrow(cid, item, fromPosition, toPosition)
	if (!m_interface)
	{
		return 1;
	}

	if (!m_interface->reserveEnv())
	{
		std::clog << "[Error - CreatureEvent::executeThrow] Call stack overflow." << std::endl;
		return 0;
	}

	ScriptEnviroment* env = m_interface->getEnv();

	// BUFFER MODE
	if (m_scripted == EVENT_SCRIPT_BUFFER)
	{
		env->setRealPos(player->getPosition());

		std::ostringstream script;
		script << "local cid = " << env->addThing(player) << "\n";
		env->streamThing(script, "item", item, env->addThing(item));
		env->streamPosition(script, "fromPosition", fromPosition, 0);
		env->streamPosition(script, "toPosition", toPosition, 0);

		if (m_scriptData && !m_scriptData->empty())
			script << *m_scriptData;

		bool result = true;
		if (m_interface->loadBuffer(script.str()))
			result = m_interface->getGlobalBool(m_interface->getState(), "_result", true);

		m_interface->releaseEnv();
		return result;
	}

	// SCRIPT ID MODE
	if (m_scriptId == 0)
	{
		m_interface->releaseEnv();
		return 1;
	}

	env->setScriptId(m_scriptId, m_interface);
	env->setRealPos(player->getPosition());

	lua_State* L = m_interface->getState();
	m_interface->pushFunction(m_scriptId);

	lua_pushinteger(L, env->addThing(player));
	LuaInterface::pushThing(L, item, env->addThing(item));
	LuaInterface::pushPosition(L, fromPosition, 0);
	LuaInterface::pushPosition(L, toPosition, 0);

	bool result = m_interface->callFunction(4);
	m_interface->releaseEnv();
	return result;
}

uint32_t CreatureEvent::executeAction(Creature* creature, Creature* target)
{
	// onTarget / onFollow / onAttack (cid, target)
	if (!m_interface)
	{
		return 1;
	}

	if (!m_interface->reserveEnv())
	{
		std::clog << "[Error - CreatureEvent::executeAction] Call stack overflow." << std::endl;
		return 0;
	}

	ScriptEnviroment* env = m_interface->getEnv();

	// BUFFER MODE
	if (m_scripted == EVENT_SCRIPT_BUFFER)
	{
		env->setRealPos(creature->getPosition());

		std::ostringstream script;
		script << "local cid = " << env->addThing(creature) << "\n";
		script << "local target = " << env->addThing(target) << "\n";

		if (m_scriptData && !m_scriptData->empty())
			script << *m_scriptData;

		bool result = true;
		if (m_interface->loadBuffer(script.str()))
			result = m_interface->getGlobalBool(m_interface->getState(), "_result", true);

		m_interface->releaseEnv();
		return result;
	}

	// SCRIPT ID MODE
	if (m_scriptId == 0)
	{
		m_interface->releaseEnv();
		return 1;
	}

	env->setScriptId(m_scriptId, m_interface);
	env->setRealPos(creature->getPosition());

	lua_State* L = m_interface->getState();
	m_interface->pushFunction(m_scriptId);

	lua_pushinteger(L, env->addThing(creature));
	lua_pushinteger(L, env->addThing(target));

	bool result = m_interface->callFunction(2);
	m_interface->releaseEnv();
	return result;
}

uint32_t CreatureEvent::executeExtendedOpcode(Creature* creature, uint8_t opcode, const std::string& buffer)
{
	// onExtendedOpcode(cid, opcode, buffer)
	if (!m_interface)
	{
		return 1;
	}

	if (!m_interface->reserveEnv())
	{
		std::clog << "[Error - CreatureEvent::executeExtendedOpcode] Call stack overflow." << std::endl;
		return 0;
	}

	ScriptEnviroment* env = m_interface->getEnv();

	// BUFFER MODE
	if (m_scripted == EVENT_SCRIPT_BUFFER)
	{
		env->setRealPos(creature->getPosition());

		std::ostringstream script;
		script << "local cid = " << env->addThing(creature) << "\n";
		script << "local opcode = " << static_cast<int>(opcode) << "\n";
		script << "local buffer = [[" << buffer << "]]\n";

		if (m_scriptData && !m_scriptData->empty())
			script << *m_scriptData;

		bool result = true;
		if (m_interface->loadBuffer(script.str()))
			result = m_interface->getGlobalBool(m_interface->getState(), "_result", true);

		m_interface->releaseEnv();
		return result;
	}

	// SCRIPT ID MODE
	if (m_scriptId == 0)
	{
		m_interface->releaseEnv();
		return 1;
	}

	env->setScriptId(m_scriptId, m_interface);
	env->setRealPos(creature->getPosition());

	lua_State* L = m_interface->getState();
	m_interface->pushFunction(m_scriptId);

	lua_pushinteger(L, env->addThing(creature));
	lua_pushinteger(L, opcode);
	lua_pushlstring(L, buffer.c_str(), buffer.length());

	bool result = m_interface->callFunction(3);
	m_interface->releaseEnv();
	return result;
}

uint32_t CreatureEvent::executeMoveItem(Creature* actor, Item* item, const Position& frompos, const Position& pos)
{
	// onMoveItem(moveItem, frompos, topos, cid)
	if (!m_interface)
	{
		return 1;
	}

	if (!m_interface->reserveEnv())
	{
		std::clog << "[Error - CreatureEvent::executeMoveItem] Call stack overflow." << std::endl;
		return 0;
	}

	ScriptEnviroment* env = m_interface->getEnv();

	// BUFFER MODE
	if (m_scripted == EVENT_SCRIPT_BUFFER)
	{
		env->setRealPos(pos);

		std::ostringstream script;
		env->streamThing(script, "moveItem", item, env->addThing(item));
		env->streamPosition(script, "frompos", frompos, 0);
		env->streamPosition(script, "topos", pos, 0);
		script << "local cid = " << env->addThing(actor) << "\n";

		if (m_scriptData && !m_scriptData->empty())
			script << *m_scriptData;

		bool result = true;
		if (m_interface->loadBuffer(script.str()))
			result = m_interface->getGlobalBool(m_interface->getState(), "_result", true);

		m_interface->releaseEnv();
		return result;
	}

	// SCRIPT ID MODE
	if (m_scriptId == 0)
	{
		m_interface->releaseEnv();
		return 1;
	}

	env->setScriptId(m_scriptId, m_interface);
	env->setRealPos(pos);

	lua_State* L = m_interface->getState();
	m_interface->pushFunction(m_scriptId);

	LuaInterface::pushThing(L, item, env->addThing(item));
	LuaInterface::pushPosition(L, frompos, 0);
	LuaInterface::pushPosition(L, pos, 0);
	lua_pushinteger(L, env->addThing(actor));

	bool result = m_interface->callFunction(4);
	m_interface->releaseEnv();
	return result;
}

uint32_t CreatureEvent::executeNoCountFragArea(Creature* creature, Creature* target)
{
	// noCountFragArea(cid, target)
	if (!m_interface)
	{
		return 1;
	}

	if (!m_interface->reserveEnv())
	{
		std::clog << "[Error - CreatureEvent::executeNoCountFragArea] Call stack overflow." << std::endl;
		return 0;
	}

	ScriptEnviroment* env = m_interface->getEnv();

	// BUFFER MODE
	if (m_scripted == EVENT_SCRIPT_BUFFER)
	{
		env->setRealPos(creature->getPosition());

		std::ostringstream script;
		script << "local cid = " << env->addThing(creature) << "\n";
		script << "local target = " << env->addThing(target) << "\n";

		if (m_scriptData && !m_scriptData->empty())
			script << *m_scriptData;

		bool result = true;
		if (m_interface->loadBuffer(script.str()))
			result = m_interface->getGlobalBool(m_interface->getState(), "_result", true);

		m_interface->releaseEnv();
		return result;
	}

	// SCRIPT ID MODE
	if (m_scriptId == 0)
	{
		m_interface->releaseEnv();
		return 1;
	}

	env->setScriptId(m_scriptId, m_interface);
	env->setRealPos(creature->getPosition());

	lua_State* L = m_interface->getState();
	m_interface->pushFunction(m_scriptId);

	lua_pushinteger(L, env->addThing(creature));
	lua_pushinteger(L, env->addThing(target));

	bool result = m_interface->callFunction(2);
	m_interface->releaseEnv();
	return result;
}

uint32_t CreatureEvent::executeStatsChange(Creature* creature, Creature* attacker, StatsChange_t type, CombatType_t combat, int32_t value)
{
	// onStatsChange(cid, attacker, type, combat, value)
	if (!m_interface)
	{
		return 1;
	}

	if (!m_interface->reserveEnv())
	{
		std::clog << "[Error - CreatureEvent::executeStatsChange] Call stack overflow." << std::endl;
		return 0;
	}

	ScriptEnviroment* env = m_interface->getEnv();

	// BUFFER MODE
	if (m_scripted == EVENT_SCRIPT_BUFFER)
	{
		env->setRealPos(creature->getPosition());

		std::ostringstream script;
		script << "local cid = " << env->addThing(creature) << "\n";

		if (attacker)
			script << "local attacker = " << env->addThing(attacker) << "\n";
		else
			script << "local attacker = nil\n";

		script << "local type = " << static_cast<int>(type) << "\n";
		script << "local combat = " << static_cast<int>(combat) << "\n";
		script << "local value = " << value << "\n";

		if (m_scriptData && !m_scriptData->empty())
			script << *m_scriptData;

		bool result = true;
		if (m_interface->loadBuffer(script.str()))
			result = m_interface->getGlobalBool(m_interface->getState(), "_result", true);

		m_interface->releaseEnv();
		return result;
	}

	// SCRIPT ID MODE
	if (m_scriptId == 0)
	{
		m_interface->releaseEnv();
		return 1;
	}

	env->setScriptId(m_scriptId, m_interface);
	env->setRealPos(creature->getPosition());

	lua_State* L = m_interface->getState();
	m_interface->pushFunction(m_scriptId);

	lua_pushinteger(L, env->addThing(creature));

	if (attacker)
		lua_pushinteger(L, env->addThing(attacker));
	else
		lua_pushnil(L);

	lua_pushinteger(L, static_cast<int>(type));
	lua_pushinteger(L, static_cast<int>(combat));
	lua_pushinteger(L, value);

	bool result = m_interface->callFunction(5);
	m_interface->releaseEnv();
	return result;
}

uint32_t CreatureEvent::executeCombatArea(Creature* creature, Tile* tile, bool isAggressive)
{
	// onAreaCombat(cid, ground, position, aggressive)
	if (!m_interface)
	{
		return 1;
	}

	if (!m_interface->reserveEnv())
	{
		std::clog << "[Error - CreatureEvent::executeCombatArea] Call stack overflow." << std::endl;
		return 0;
	}

	ScriptEnviroment* env = m_interface->getEnv();

	// BUFFER MODE
	if (m_scripted == EVENT_SCRIPT_BUFFER)
	{
		env->setRealPos(tile->getPosition());

		std::ostringstream script;
		script << "local cid = " << env->addThing(creature) << "\n";
		env->streamThing(script, "ground", tile->ground, env->addThing(tile->ground));
		env->streamPosition(script, "position", tile->getPosition(), 0);
		script << "local aggressive = " << (isAggressive ? "true" : "false") << "\n";

		if (m_scriptData && !m_scriptData->empty())
			script << *m_scriptData;

		bool result = true;
		if (m_interface->loadBuffer(script.str()))
			result = m_interface->getGlobalBool(m_interface->getState(), "_result", true);

		m_interface->releaseEnv();
		return result;
	}

	// SCRIPT ID MODE
	if (m_scriptId == 0)
	{
		m_interface->releaseEnv();
		return 1;
	}

	env->setScriptId(m_scriptId, m_interface);
	env->setRealPos(tile->getPosition());

	lua_State* L = m_interface->getState();
	m_interface->pushFunction(m_scriptId);

	lua_pushinteger(L, env->addThing(creature));
	LuaInterface::pushThing(L, tile->ground, env->addThing(tile->ground));
	LuaInterface::pushPosition(L, tile->getPosition(), 0);
	lua_pushboolean(L, isAggressive);

	bool result = m_interface->callFunction(4);
	m_interface->releaseEnv();
	return result;
}
