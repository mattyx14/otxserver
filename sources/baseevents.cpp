/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * BaseEvents system: core event dispatcher, script registration,
 * and execution framework for game logic hooks.
 */

#include "otpch.h"
#include "baseevents.h"
#include "configmanager.h"
#include "tools.h"

extern ConfigManager g_config;

bool BaseEvents::loadFromXml()
{
	const std::string scriptsName = getScriptBaseName();

	if (m_loaded)
	{
		std::clog << "[Error - BaseEvents::loadFromXml] " << scriptsName << " interface already loaded!" << std::endl;
		return false;
	}

	const std::string scriptsPath = getScriptPath(scriptsName);
	std::string path = getFilePath(FILE_TYPE_OTHER, scriptsPath + "/lib/");

	if (!fileExists(path) || !getInterface().loadDirectory(path, false, true))
	{
		std::clog << "[Warning - BaseEvents::loadFromXml] Cannot load " << path << std::endl;
	}

	path = getFilePath(FILE_TYPE_OTHER, scriptsPath + "/" + scriptsName + ".xml");

	pugi::xml_document doc;
	pugi::xml_parse_result result = doc.load_file(path.c_str());
	if (!result)
	{
		std::clog << "[Warning - BaseEvents::loadFromXml] Cannot open " << path << " file." << std::endl;
		std::clog << result.description() << " (offset " << result.offset << ")" << std::endl;
		return false;
	}

	pugi::xml_node root = doc.child(scriptsName.c_str());
	if (!root)
	{
		std::clog << "[Error - BaseEvents::loadFromXml] Malformed " << path << " file." << std::endl;

		return false;
	}

	const std::string scriptsDir = getFilePath(FILE_TYPE_OTHER, scriptsPath + "/scripts/");

	for (pugi::xml_node node = root.first_child(); node; node = node.next_sibling())
	{
		if (node.type() != pugi::node_element)
			continue;

		parseEventNode(node, scriptsDir, false);
	}

	m_loaded = true;
	return true;
}

std::string BaseEvents::getScriptPath(std::string path) const
{
	if (path.empty())
		path = getScriptBaseName();

	const std::string worldFile =
		getFilePath(FILE_TYPE_OTHER, path + "." + asString(g_config.getNumber(ConfigManager::WORLD_ID)) + "/" + path + ".xml");

	if (fileExists(worldFile))
		path += "." + asString(g_config.getNumber(ConfigManager::WORLD_ID));

	return path;
}

bool BaseEvents::parseEventNode(pugi::xml_node node, const std::string& scriptsPath, bool overrideFlag)
{
	if (!node)
		return false;

	Event* event = getEvent(reinterpret_cast<const char*>(node.name()));
	if (!event)
		return false;

	if (!event->configureEvent(node))
	{
		std::clog << "[Warning - BaseEvents::loadFromXml] "
			<< "Cannot configure an event." << std::endl;

		delete event;
		return false;
	}

	bool success = true;
	bool skip = false;

	std::string strValue;
	std::string tmpStrValue;

	if (readXMLString(node, "event", strValue))
	{
		skip = true;
		tmpStrValue = asLowerCaseString(strValue);

		if (tmpStrValue == "script")
		{
			const bool file = readXMLString(node, "value", strValue);

			if (!file)
				success = parseXMLContentString(node.first_child(), strValue);
			else
				strValue = scriptsPath + strValue;

			if (success)
			{
				success = event->checkScript(getScriptPath(), strValue, file) && event->loadScript(strValue, file);
			}
		}
		else if (tmpStrValue == "buffer")
		{
			if (!readXMLString(node, "value", strValue))
				success = parseXMLContentString(node.first_child(), strValue);

			if (success)
			{
				success = event->checkBuffer(getScriptPath(), strValue) && event->loadBuffer(strValue);
			}
		}
		else if (tmpStrValue == "function")
		{
			if (readXMLString(node, "value", strValue))
				success = event->loadFunction(strValue);
			else
				success = false;
		}
		else
		{
			skip = false;
		}
	}

	if (!skip)
	{
		if (readXMLString(node, "script", strValue))
		{
			const bool file = asLowerCaseString(strValue) != "cdata";

			if (!file)
				success = parseXMLContentString(node.first_child(), strValue);
			else
				strValue = scriptsPath + strValue;

			if (success)
			{
				success = event->checkScript(getScriptPath(), strValue, file) && event->loadScript(strValue, file);
			}
		}
		else if (readXMLString(node, "buffer", strValue))
		{
			if (asLowerCaseString(strValue) == "cdata")
				success = parseXMLContentString(node.first_child(), strValue);

			if (success)
			{
				success = event->checkBuffer(getScriptPath(), strValue) && event->loadBuffer(strValue);
			}
		}
		else if ((readXMLString(node, "function", strValue) && event->loadFunction(strValue)) ||
			(parseXMLContentString(node.first_child(), strValue) && event->checkBuffer(getScriptPath(), strValue) &&
				event->loadBuffer(strValue)))
		{
			success = true;
		}
		else
		{
			success = false;
		}
	}

	if (!success)
	{
		delete event;
		return false;
	}

	if (!overrideFlag && readXMLString(node, "override", strValue) && booleanString(strValue))
	{
		overrideFlag = true;
	}

	if (registerEvent(event, node, overrideFlag))
		return true;

	delete event;
	return false;
}

bool BaseEvents::reload()
{
	m_loaded = false;
	clear();

	return loadFromXml();
}

bool BaseEvents::reloadLibs()
{
	const std::string globalPath = getFilePath(FILE_TYPE_OTHER, "lib/");
	return fileExists(globalPath) && getInterface().loadDirectory(globalPath, false, true);
}

Event::Event(const Event* copy) : m_interface(nullptr), m_scripted(EVENT_SCRIPT_FALSE), m_scriptId(0), m_scriptData(nullptr)
{
	if (!copy)
		return;

	m_interface = copy->m_interface;
	m_scripted = copy->m_scripted;
	m_scriptId = copy->m_scriptId;
	m_scriptData = copy->m_scriptData;
}

bool Event::loadBuffer(const std::string& buffer)
{
	if (!m_interface)
	{
		std::clog << "[Error - Event::loadBuffer] "
			<< "m_interface = nullptr" << std::endl;
		return false;
	}

	if (m_scriptData)
	{
		std::clog << "[Error - Event::loadBuffer] "
			<< "m_scriptData != nullptr" << std::endl;
		return false;
	}

	m_scripted = EVENT_SCRIPT_BUFFER;
	m_scriptData = std::make_shared<std::string>(buffer);

	return true;
}

bool Event::checkBuffer(const std::string& base, const std::string& script) const
{
	LuaInterface testInterface("Test Interface");
	if (!testInterface.initState())
	{
		std::clog << "[Error - Event::checkBuffer] Cannot initialize Lua state." << std::endl;
		return false;
	}

	std::string path = getFilePath(FILE_TYPE_OTHER, base + "/lib/");

	if (!fileExists(path) || !testInterface.loadDirectory(path, false, true))
	{
		std::clog << "[Warning - Event::checkBuffer] Cannot load " << path << std::endl;
	}

	if (m_scriptData)
	{
		std::clog << "[Error - Event::checkBuffer] "
			<< "m_scriptData != nullptr" << std::endl;
		return false;
	}

	std::string buffer = script;
	trimString(buffer);

	std::ostringstream scriptstream;

	scriptstream << "function " << getScriptEventName() << "(" << getScriptEventParams() << ")" << std::endl
		<< buffer << std::endl
		<< "end";

	buffer = scriptstream.str();

	if (testInterface.loadBuffer(buffer))
		return true;

	std::clog << "[Error - Event::checkBuffer] Cannot load buffer (" << script << ")" << std::endl
		<< testInterface.getLastError() << std::endl;

	return false;
}

bool Event::loadScript(const std::string& script, bool file)
{
	if (!m_interface)
	{
		std::clog << "[Error - Event::loadScript] "
			<< "m_interface = nullptr" << std::endl;
		return false;
	}

	if (m_scriptId)
	{
		std::clog << "[Error - Event::loadScript] scriptId = " << m_scriptId << std::endl;
		return false;
	}

	bool result = false;

	if (!file)
	{
		std::string buffer = script;
		const std::string function = "function " + getScriptEventName();

		trimString(buffer);

		if (buffer.find(function) == std::string::npos)
		{
			std::ostringstream scriptstream;

			scriptstream << function << "(" << getScriptEventParams() << ")" << std::endl << buffer << std::endl << "end";

			buffer = scriptstream.str();
		}

		result = m_interface->loadBuffer(buffer);
	}
	else
	{
		result = m_interface->loadFile(script);
	}

	if (!result)
	{
		std::clog << "[Warning - Event::loadScript] Cannot load script (" << script << ")" << std::endl
			<< m_interface->getLastError() << std::endl;

		return false;
	}

	const int32_t id = m_interface->getEvent(getScriptEventName());

	if (id == -1)
	{
		std::clog << "[Warning - Event::loadScript] Event " << getScriptEventName() << " not found (" << script << ")" << std::endl;

		return false;
	}

	m_scripted = EVENT_SCRIPT_TRUE;
	m_scriptId = id;

	return true;
}

bool Event::checkScript(const std::string& base, const std::string& script, bool file) const
{
	LuaInterface testInterface("Test Interface");
	if (!testInterface.initState())
	{
		std::clog << "[Error - Event::checkScript] Cannot initialize Lua state." << std::endl;
		return false;
	}

	std::string path = getFilePath(FILE_TYPE_OTHER, base + "/lib/");

	if (!fileExists(path) || !testInterface.loadDirectory(path, false, true))
	{
		std::clog << "[Warning - Event::checkScript] Cannot load " << path << std::endl;
	}

	if (m_scriptId)
	{
		std::clog << "[Error - Event::checkScript] scriptId = " << m_scriptId << std::endl;
		return false;
	}

	bool result = false;

	if (!file)
	{
		std::string buffer = script;
		const std::string function = "function " + getScriptEventName();

		trimString(buffer);

		if (buffer.find(function) == std::string::npos)
		{
			std::ostringstream scriptstream;

			scriptstream << function << "(" << getScriptEventParams() << ")" << std::endl << buffer << std::endl << "end";

			buffer = scriptstream.str();
		}

		result = testInterface.loadBuffer(buffer);
	}
	else
	{
		result = testInterface.loadFile(script);
	}

	if (!result)
	{
		std::clog << "[Error - Event::checkScript] Cannot load script (" << script << ")" << std::endl
			<< testInterface.getLastError() << std::endl;

		return false;
	}

	if (testInterface.getEvent(getScriptEventName()) != -1)
		return true;

	std::clog << "[Error - Event::checkScript] Event " << getScriptEventName() << " not found (" << script << ")" << std::endl;

	return false;
}

CallBack::CallBack() : m_scriptId(0), m_interface(nullptr), m_loaded(false) {}

bool CallBack::loadCallBack(LuaInterface* interface, const std::string& name)
{
	if (!interface)
	{
		std::clog << "[Error - CallBack::loadCallBack] "
			<< "m_interface = nullptr" << std::endl;
		return false;
	}

	const int32_t id = interface->getEvent(name);

	if (id == -1)
	{
		std::clog << "[Warning - CallBack::loadCallBack] Event " << name << " not found." << std::endl;
		return false;
	}

	m_callbackName = name;
	m_scriptId = id;
	m_interface = interface;
	m_stateLifetime = interface->getStateLifetime();
	m_loaded = true;

	return true;
}

bool CallBack::isAvailable() const
{
	const auto stateLifetime = m_stateLifetime.lock();
	if (!m_loaded || !m_interface || !stateLifetime || !*stateLifetime)
	{
		std::clog << "[Error - CallBack] Combat callback is unavailable because its Lua state is closed or was not loaded."
			<< std::endl;
		return false;
	}
	return true;
}
