/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * BaseEvents system: core event dispatcher, script registration,
 * and execution framework for game logic hooks.
 */

#ifndef OTX_BASEEVENTS_H
#define OTX_BASEEVENTS_H

#include "otsystem.h"
#include "luascript.h"

#include <memory>
#include <string>
#include <pugixml.hpp>

class Event;

class BaseEvents
{
	public:
		BaseEvents() : m_loaded(false) {}
		virtual ~BaseEvents() = default;

		bool loadFromXml();
		bool reload();
		bool reloadLibs();

		bool parseEventNode(pugi::xml_node node, const std::string& scriptsPath, bool overrideFlag);

		bool isLoaded() const { return m_loaded; }

	protected:
		virtual std::string getScriptBaseName() const = 0;
		std::string getScriptPath(std::string name = "") const;

		virtual void clear() = 0;

		virtual bool registerEvent(Event* event, pugi::xml_node node, bool overrideFlag) = 0;
		virtual Event* getEvent(const std::string& nodeName) = 0;
		virtual LuaInterface& getInterface() = 0;

		bool m_loaded;
};

enum EventScript_t
{
	EVENT_SCRIPT_FALSE,
	EVENT_SCRIPT_BUFFER,
	EVENT_SCRIPT_TRUE
};

class Event
{
	public:
		explicit Event(LuaInterface* interface) : m_interface(interface), m_scripted(EVENT_SCRIPT_FALSE), m_scriptId(0), m_scriptData(nullptr)
		{
		}

		Event(const Event* copy);
		virtual ~Event() = default;

		virtual bool configureEvent(pugi::xml_node node) = 0;
		virtual bool isScripted() const { return m_scripted != EVENT_SCRIPT_FALSE; }

		bool loadBuffer(const std::string& buffer);
		bool checkBuffer(const std::string& base, const std::string& buffer) const;
		bool loadScript(const std::string& script, bool file);
		bool checkScript(const std::string& base, const std::string& script, bool file) const;

		virtual bool loadFunction(const std::string&) { return false; }

	protected:
		virtual std::string getScriptEventName() const = 0;
		virtual std::string getScriptEventParams() const = 0;

		LuaInterface* m_interface;
		EventScript_t m_scripted;
		int32_t m_scriptId;
		std::shared_ptr<std::string> m_scriptData;
};

class CallBack
{
	public:
		CallBack();
		virtual ~CallBack() = default;

		bool loadCallBack(LuaInterface* interface, const std::string& name);

	protected:
		bool isAvailable() const;
		int32_t m_scriptId;
		LuaInterface* m_interface;
		std::weak_ptr<bool> m_stateLifetime;
		bool m_loaded;
		std::string m_callbackName;
};

#endif // OTX_BASEEVENTS_H
