/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * GlobalEvent system: scheduled and server lifecycle events
 */

#ifndef OTX_GLOBALEVENT_H
#define OTX_GLOBALEVENT_H

#include "baseevents.h"
#include "const.h"
#include "scheduler.h"

#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

constexpr int TIMER_INTERVAL = 1000;

enum GlobalEvent_t
{
	GLOBALEVENT_NONE,
	GLOBALEVENT_TIMER,
	GLOBALEVENT_STARTUP,
	GLOBALEVENT_SHUTDOWN,
	GLOBALEVENT_GLOBALSAVE,
	GLOBALEVENT_RECORD
};

class GlobalEvent;
using GlobalEventPtr = std::unique_ptr<GlobalEvent>;
using GlobalEventMap = std::map<std::string, GlobalEventPtr>;

class GlobalEvents final : public BaseEvents
{
	public:
		GlobalEvents();
		~GlobalEvents() override;

		void startup();
		void timer();
		void think();
		bool execute(GlobalEvent_t type);

		GlobalEventMap getEventMap(GlobalEvent_t type);

	protected:
		std::string getScriptBaseName() const override { return "globalevents"; }
		void clear() override;

		Event* getEvent(const std::string& nodeName) override;
		bool registerEvent(Event* event, pugi::xml_node p, bool override) override;

		LuaInterface& getInterface() override { return m_interface; }

	private:
		void clearMap(GlobalEventMap& map);

		LuaInterface m_interface;

		GlobalEventMap thinkMap;
		GlobalEventMap serverMap;
		GlobalEventMap timerMap;

		std::unordered_map<uint32_t, std::vector<GlobalEvent*>> timerBuckets;
		std::unordered_map<std::string, uint32_t> timerIndex;
};

class GlobalEvent : public Event
{
	public:
		explicit GlobalEvent(LuaInterface* _interface);
		~GlobalEvent() override = default;

		bool configureEvent(pugi::xml_node p) override;

		int32_t executeRecord(uint32_t current, uint32_t old, Player* player);

		int32_t executeEvent();

		GlobalEvent_t getEventType() const { return m_eventType; }
		std::string getName() const { return m_name; }

		uint32_t getInterval() const { return m_interval; }

		int64_t getLastExecution() const { return m_lastExecution; }
		void setLastExecution(int64_t time) { m_lastExecution = time; }

	protected:
		std::string getScriptEventName() const override;
		std::string getScriptEventParams() const override;

	private:
		GlobalEvent_t m_eventType{GLOBALEVENT_NONE};
		std::string m_name;
		int64_t m_lastExecution{0};
		uint32_t m_interval{0};
};

#endif // OTX_GLOBALEVENT_H
