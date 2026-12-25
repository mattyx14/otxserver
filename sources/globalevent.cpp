/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * GlobalEvent system: scheduled and server lifecycle events
 */

#include "otpch.h"
#include <algorithm>
#include <ctime>
#include <cstring>

#include "globalevent.h"
#include "tools.h"
#include "player.h"

static inline uint32_t pack_time_key(uint32_t h, uint32_t m, uint32_t s)
{
	return h * 3600 + m * 60 + s;
}

static inline uint32_t pack_time_key_from_interval(uint32_t packed)
{
	const uint32_t h = (packed >> 16) & 0xFF;
	const uint32_t m = (packed >> 8) & 0xFF;
	const uint32_t s = packed & 0xFF;
	return pack_time_key(h, m, s);
}

static inline void log_event_fail(const char* ctx, const GlobalEvent* ev)
{
	std::clog << "[Error - " << ctx << "] Couldn't execute event: " << ev->getName() << std::endl;
}

GlobalEvents::GlobalEvents() : m_interface("GlobalEvent Interface")
{
	m_interface.initState();
}

GlobalEvents::~GlobalEvents()
{
	clear();
}

void GlobalEvents::clearMap(GlobalEventMap& map)
{
	map.clear();
}

void GlobalEvents::clear()
{
	clearMap(thinkMap);
	clearMap(serverMap);
	clearMap(timerMap);
	timerBuckets.clear();
	timerIndex.clear();

	m_interface.reInitState();
}

Event* GlobalEvents::getEvent(const std::string& nodeName)
{
	if (asLowerCaseString(nodeName) == "globalevent")
		return new GlobalEvent(&m_interface);

	return nullptr;
}

bool GlobalEvents::registerEvent(Event* event, pugi::xml_node, bool override)
{
	auto* globalEvent = dynamic_cast<GlobalEvent*>(event);
	if (!globalEvent)
		return false;

	GlobalEventMap* map = &thinkMap;
	switch (globalEvent->getEventType())
	{
		case GLOBALEVENT_TIMER:
			map = &timerMap;
			break;
		case GLOBALEVENT_NONE:
			map = &thinkMap;
			break;
		default:
			map = &serverMap;
			break;
	}

	const std::string& name = globalEvent->getName();
	auto it = map->find(name);
	if (it == map->end())
	{
		map->emplace(name, std::unique_ptr<GlobalEvent>(globalEvent));

		if (globalEvent->getEventType() == GLOBALEVENT_TIMER)
		{
			const uint32_t key = pack_time_key_from_interval(globalEvent->getInterval());
			timerBuckets[key].push_back(globalEvent);
			timerIndex[name] = key;
		}

		return true;
	}

	if (override)
	{
		auto bi = timerIndex.find(it->second->getName());
		if (bi != timerIndex.end())
		{
			const uint32_t oldKey = bi->second;
			auto& vec = timerBuckets[oldKey];
			vec.erase(std::remove(vec.begin(), vec.end(), it->second.get()), vec.end());
			if (vec.empty())
				timerBuckets.erase(oldKey);

			timerIndex.erase(bi);
		}

		it->second.reset(globalEvent);

		if (globalEvent->getEventType() == GLOBALEVENT_TIMER)
		{
			const uint32_t key = pack_time_key_from_interval(globalEvent->getInterval());
			timerBuckets[key].push_back(globalEvent);
			timerIndex[name] = key;
		}

		return true;
	}

	std::clog << "[Warning - GlobalEvents::configureEvent] Duplicate registered globalevent with name: " << name << std::endl;
	return false;
}

void GlobalEvents::startup()
{
	execute(GLOBALEVENT_STARTUP);
	auto runTimer = [this]()
	{
		timer();
	};
	g_scheduler.addEvent(createSchedulerTask(TIMER_INTERVAL, std::move(runTimer)));
	auto runThink = [this]()
	{
		think();
	};
	g_scheduler.addEvent(createSchedulerTask(SCHEDULER_MINTICKS, std::move(runThink)));
}

void GlobalEvents::timer()
{
	time_t now = time(nullptr);
	tm ts{};
#if defined(_WIN32)
	localtime_s(&ts, &now);
#else
	if (auto* pts = localtime(&now))
		ts = *pts;
	else
		std::memset(&ts, 0, sizeof(ts));
#endif

	const uint32_t key =
		pack_time_key(static_cast<uint32_t>(ts.tm_hour), static_cast<uint32_t>(ts.tm_min), static_cast<uint32_t>(ts.tm_sec));
	auto it = timerBuckets.find(key);
	if (it != timerBuckets.end())
	{
		auto& vec = it->second;
		for (auto* ev : vec)
		{
			if (!ev->executeEvent())
				log_event_fail("GlobalEvents::timer", ev);
		}
	}

	auto runTimer = [this]()
	{
		timer();
	};
	g_scheduler.addEvent(createSchedulerTask(TIMER_INTERVAL, std::move(runTimer)));
}

void GlobalEvents::think()
{
	int64_t now = OTSYS_TIME();
	for (auto& kv : thinkMap)
	{
		auto& ev = kv.second;
		if ((ev->getLastExecution() + ev->getInterval()) > now)
			continue;

		ev->setLastExecution(now);
		if (!ev->executeEvent())
			log_event_fail("GlobalEvents::think", ev.get());
	}

	auto runThink = [this]()
	{
		think();
	};
	g_scheduler.addEvent(createSchedulerTask(SCHEDULER_MINTICKS, std::move(runThink)));
}

bool GlobalEvents::execute(GlobalEvent_t type)
{
	bool success = true;
	for (auto& kv : serverMap)
	{
		auto& ev = kv.second;
		if (ev->getEventType() == type)
		{
			if (!ev->executeEvent())
			{
				log_event_fail("GlobalEvents::execute", ev.get());
				success = false;
			}
		}
	}

	return success;
}

GlobalEventMap GlobalEvents::getEventMap(GlobalEvent_t type)
{
	switch (type)
	{
		case GLOBALEVENT_NONE:
		{
			GlobalEventMap retMap;
			for (auto& kv : thinkMap)
			{
				retMap.emplace(kv.first, std::unique_ptr<GlobalEvent>(new GlobalEvent(*kv.second)));
			}

			return retMap;
		}
		case GLOBALEVENT_TIMER:
		{
			GlobalEventMap retMap;
			for (auto& kv : timerMap)
			{
				retMap.emplace(kv.first, std::unique_ptr<GlobalEvent>(new GlobalEvent(*kv.second)));
			}

			return retMap;
		}
		case GLOBALEVENT_STARTUP:
		case GLOBALEVENT_SHUTDOWN:
		case GLOBALEVENT_GLOBALSAVE:
		case GLOBALEVENT_RECORD:
		{
			GlobalEventMap retMap;
			for (auto& kv : serverMap)
			{
				if (kv.second->getEventType() == type)
					retMap.emplace(kv.first, std::unique_ptr<GlobalEvent>(new GlobalEvent(*kv.second)));
			}

			return retMap;
		}
		default:
			break;
	}

	return {};
}

GlobalEvent::GlobalEvent(LuaInterface* _interface) : Event(_interface), m_lastExecution(OTSYS_TIME()), m_interval(0) {}

bool GlobalEvent::configureEvent(pugi::xml_node p)
{
	std::string strValue;
	if (!readXMLString(p, "name", strValue))
	{
		std::clog << "[Error - GlobalEvent::configureEvent] No name for a globalevent." << std::endl;
		return false;
	}

	m_name = strValue;
	m_eventType = GLOBALEVENT_NONE;
	if (readXMLString(p, "type", strValue))
	{
		std::string tmpStrValue = asLowerCaseString(strValue);
		if (tmpStrValue == "startup" || tmpStrValue == "start" || tmpStrValue == "load")
			m_eventType = GLOBALEVENT_STARTUP;
		else if (tmpStrValue == "shutdown" || tmpStrValue == "quit" || tmpStrValue == "exit")
			m_eventType = GLOBALEVENT_SHUTDOWN;
		else if (tmpStrValue == "globalsave" || tmpStrValue == "global")
			m_eventType = GLOBALEVENT_GLOBALSAVE;
		else if (tmpStrValue == "record" || tmpStrValue == "playersrecord")
			m_eventType = GLOBALEVENT_RECORD;
		else
		{
			std::clog << "[Error - GlobalEvent::configureEvent] No valid type \"" << strValue << "\" for globalevent with name " << m_name
				<< std::endl;
			return false;
		}

		return true;
	}
	else if (readXMLString(p, "time", strValue) || readXMLString(p, "at", strValue))
	{
		IntegerVec params = vectorAtoi(explodeString(strValue, ":"));
		if (params.empty())
		{
			std::clog << "[Error - GlobalEvent::configureEvent] No valid time \"" << strValue << "\" for globalevent with name " << m_name
				<< std::endl;
			return false;
		}

		if (params[0] < 0 || params[0] > 23)
		{
			std::clog << "[Error - GlobalEvent::configureEvent] No valid hour \"" << strValue << "\" for globalevent with name " << m_name
				<< std::endl;
			return false;
		}

		m_interval |= params[0] << 16;
		if (params.size() > 1)
		{
			if (params[1] < 0 || params[1] > 59)
			{
				std::clog << "[Error - GlobalEvent::configureEvent] No valid minute \"" << strValue << "\" for globalevent with name "
					<< m_name << std::endl;
				return false;
			}

			m_interval |= params[1] << 8;
			if (params.size() > 2)
			{
				if (params[2] < 0 || params[2] > 59)
				{
					std::clog << "[Error - GlobalEvent::configureEvent] No valid second \"" << strValue << "\" for globalevent with name "
						<< m_name << std::endl;
					return false;
				}

				m_interval |= params[2];
			}
		}

		m_eventType = GLOBALEVENT_TIMER;
		return true;
	}

	int32_t intValue{};
	if (readXMLInteger(p, "interval", intValue))
	{
		m_interval = std::max<int32_t>(SCHEDULER_MINTICKS, intValue);
		return true;
	}

	std::clog << "[Error - GlobalEvent::configureEvent] No interval for globalevent with name " << m_name << std::endl;
	return false;
}

std::string GlobalEvent::getScriptEventName() const
{
	switch (m_eventType)
	{
		case GLOBALEVENT_STARTUP:
			return "onStartup";
		case GLOBALEVENT_SHUTDOWN:
			return "onShutdown";
		case GLOBALEVENT_GLOBALSAVE:
			return "onGlobalSave";
		case GLOBALEVENT_RECORD:
			return "onRecord";
		case GLOBALEVENT_TIMER:
			return "onTime";
		default:
			return "onThink";
	}
}

std::string GlobalEvent::getScriptEventParams() const
{
	switch (m_eventType)
	{
		case GLOBALEVENT_RECORD:
			return "current, old, cid";
		case GLOBALEVENT_NONE:
			return "interval";
		case GLOBALEVENT_TIMER:
			return "time";
		default:
			return "";
	}
}

int32_t GlobalEvent::executeRecord(uint32_t current, uint32_t old, Player* player)
{
	if (m_interface->reserveEnv())
	{
		ScriptEnviroment* env = m_interface->getEnv();
		if (m_scripted == EVENT_SCRIPT_BUFFER)
		{
			std::ostringstream scriptstream;
			scriptstream << "local current = " << current << '\n';
			scriptstream << "local old = " << old << '\n';
			scriptstream << "local cid = " << env->addThing(player) << '\n';

			if (m_scriptData)
				scriptstream << *m_scriptData;

			bool result = true;
			if (m_interface->loadBuffer(scriptstream.str()))
			{
				lua_State* L = m_interface->getState();
				result = m_interface->getGlobalBool(L, "_result", true);
			}

			m_interface->releaseEnv();
			return result;
		}
		else
		{
			env->setScriptId(m_scriptId, m_interface);
			lua_State* L = m_interface->getState();

			m_interface->pushFunction(m_scriptId);
			lua_pushinteger(L, current);
			lua_pushinteger(L, old);
			lua_pushinteger(L, env->addThing(player));

			bool result = m_interface->callFunction(3);
			m_interface->releaseEnv();
			return result;
		}
	}
	else
	{
		std::clog << "[Error - GlobalEvent::executeRecord] Call stack overflow." << std::endl;
		return 0;
	}
}

int32_t GlobalEvent::executeEvent()
{
	if (m_interface->reserveEnv())
	{
		ScriptEnviroment* env = m_interface->getEnv();
		if (m_scripted == EVENT_SCRIPT_BUFFER)
		{
			std::ostringstream scriptstream;
			if (m_eventType == GLOBALEVENT_NONE)
				scriptstream << "local interval = " << m_interval << '\n';
			else if (m_eventType == GLOBALEVENT_TIMER)
				scriptstream << "local time = " << m_interval << '\n';

			if (m_scriptData)
				scriptstream << *m_scriptData;

			bool result = true;
			if (m_interface->loadBuffer(scriptstream.str()))
			{
				lua_State* L = m_interface->getState();
				result = m_interface->getGlobalBool(L, "_result", true);
			}

			m_interface->releaseEnv();
			return result;
		}
		else
		{
			env->setScriptId(m_scriptId, m_interface);
			lua_State* L = m_interface->getState();
			m_interface->pushFunction(m_scriptId);

			int32_t params = 0;
			if (m_eventType == GLOBALEVENT_NONE || m_eventType == GLOBALEVENT_TIMER)
			{
				lua_pushinteger(L, m_interval);
				params = 1;
			}

			bool result = m_interface->callFunction(params);
			m_interface->releaseEnv();
			return result;
		}
	}
	else
	{
		std::clog << "[Error - GlobalEvent::executeEvent] Call stack overflow." << std::endl;
		return 0;
	}
}
