/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Raids: Handles timed raid scheduling, monster spawns,
 * announcements, raid events, and XML raid configuration.
 */

#include "otpch.h"
#include "raids.h"

#include "player.h"
#include "game.h"
#include "configmanager.h"
#include "platform.h"

extern Game g_game;
extern ConfigManager g_config;

LuaInterface ScriptEvent::m_interface("Raid Interface");

Raids::Raids()
{
	running = nullptr;
	loaded = false;
	started = false;
	lastRaidEnd = 0;
	checkRaidsEvent = 0;
}

bool Raids::parseRaidNode(pugi::xml_node raidNode, bool checkDuplicate, FileType_t pathing)
{
	if (!raidNode || std::strcmp(raidNode.name(), "raid") != 0)
		return false;

	int32_t intValue = 0;
	std::string strValue;

	if (!readXMLString(raidNode, "name", strValue))
	{
		std::clog << "[Error - Raids::parseRaidNode] name tag missing for raid." << std::endl;
		return false;
	}

	std::string name = strValue;

	// Read interval (in minutes). Supports multiple tag names for flexibility.
	// Priority: interval2 (legacy OTX/TFS), interval (common), intervalMinutes (explicit).
	int32_t intervalMinutes = 0;

	// Legacy tag used in older OTX/TFS distributions
	if (readXMLInteger(raidNode, "interval2", intValue))
	{
		intervalMinutes = intValue;
	}
	// More intuitive and commonly used tag
	else if (readXMLInteger(raidNode, "interval", intValue))
	{
		intervalMinutes = intValue;
	}
	// Explicit tag name for clarity
	else if (readXMLInteger(raidNode, "intervalMinutes", intValue))
	{
		intervalMinutes = intValue;
	}
	else
	{
		std::clog << "[Error - Raids::parseRaidNode] Missing interval tag for raid " << name << std::endl;
		return false;
	}

	// Validate interval value
	if (intervalMinutes <= 0)
	{
		std::clog << "[Error - Raids::parseRaidNode] Interval must be greater than 0 for raid " << name << std::endl;
		return false;
	}

	// Convert minutes to seconds (internal raid system uses seconds)
	uint32_t interval = intervalMinutes * 60;

	std::string file;
	if (!readXMLString(raidNode, "file", strValue))
	{
		file = name + ".xml";
		std::clog << "[Warning - Raids::parseRaidNode] file tag missing for raid " << name << ", using default: " << file << std::endl;
	}
	else
		file = strValue;

	file = getFilePath(pathing, "raids/" + file);

	uint64_t margin = 0;
	if (!readXMLInteger(raidNode, "margin", intValue))
	{
		std::clog << "[Warning - Raids::parseRaidNode] margin tag missing for raid " << name << ", using default: 0" << std::endl;
	}
	else
		margin = intValue * 60 * 1000;

	RefType_t refType = REF_NONE;
	if (readXMLString(raidNode, "reftype", strValue) || readXMLString(raidNode, "refType", strValue))
	{
		std::string tmp = asLowerCaseString(strValue);
		if (tmp == "single")
			refType = REF_SINGLE;
		else if (tmp == "block")
			refType = REF_BLOCK;
		else if (tmp != "none")
			std::clog << "[Warning - Raids::parseRaidNode] Unknown reftype \"" << strValue << "\" for raid " << name << std::endl;
	}

	bool ref = false;
	if (readXMLString(raidNode, "ref", strValue))
		ref = booleanString(strValue);

	bool enabled = true;
	if (readXMLString(raidNode, "enabled", strValue))
		enabled = booleanString(strValue);

	Raid* raid = new Raid(name, interval, margin, refType, ref, enabled);
	if (!raid || !raid->loadFromXml(file))
	{
		delete raid;
		std::clog << "[Fatal - Raids::parseRaidNode] failed to load raid " << name << std::endl;
		return false;
	}

	// FIX: safely remove duplicates
	if (checkDuplicate)
	{
		for (auto it = raidList.begin(); it != raidList.end();)
		{
			if ((*it)->getName() == name)
			{
				delete *it;
				it = raidList.erase(it);
			}
			else
			{
				++it;
			}
		}
	}

	raidList.push_back(raid);
	return true;
}

bool Raids::loadFromXml()
{
	if (isLoaded())
		return true;

	const std::string raidsPath = getFilePath(FILE_TYPE_OTHER, "raids");
	std::vector<otx::platform::DirectoryEntry> entries;
	if (!otx::platform::listDirectory(raidsPath, entries))
	{
		std::clog << "[Warning - Raids::loadFromXml] Could not enumerate raids directory: " << raidsPath << std::endl;
		return false;
	}

	bool loadOk = true;
	for (const auto& entry : entries)
	{
		if (entry.directory)
			continue;

		const std::string lowerName = asLowerCaseString(entry.name);
		if (lowerName.size() < 4 || lowerName.substr(lowerName.size() - 4) != ".xml")
			continue;

		if (!parseRaidFile(entry.path))
			loadOk = false;
	}

	loaded = loadOk;
	return loaded;
}

bool Raids::parseRaidFile(const std::string& filename)
{
	pugi::xml_document doc;
	const pugi::xml_parse_result parseResult = doc.load_file(filename.c_str());
	if (!parseResult)
	{
		std::clog << "[Warning - Raids::parseRaidFile] Could not load raid file " << filename << "." << std::endl
			<< parseResult.description() << std::endl;
		return false;
	}

	pugi::xml_node root = doc.child("raid");
	if (!root)
	{
		std::clog << "[Error - Raids::parseRaidFile] Malformed raid file " << filename << "." << std::endl;
		return false;
	}

	std::string name;
	if (!readXMLString(root, "name", name) || name.empty())
	{
		std::clog << "[Error - Raids::parseRaidFile] Missing name in raid file " << filename << "." << std::endl;
		return false;
	}

	int32_t intValue = 0;
	int32_t intervalMinutes = 0;
	if (readXMLInteger(root, "interval2", intValue) || readXMLInteger(root, "interval", intValue) ||
		readXMLInteger(root, "intervalMinutes", intValue))
	{
		intervalMinutes = intValue;
	}

	if (intervalMinutes <= 0)
	{
		std::clog << "[Error - Raids::parseRaidFile] Invalid interval for raid " << name << "." << std::endl;
		return false;
	}

	uint64_t margin = 0;
	if (readXMLInteger(root, "margin", intValue))
		margin = static_cast<uint64_t>(intValue) * 60 * 1000;

	RefType_t refType = REF_NONE;
	std::string strValue;
	if (readXMLString(root, "reftype", strValue) || readXMLString(root, "refType", strValue))
	{
		const std::string type = asLowerCaseString(strValue);
		if (type == "single")
			refType = REF_SINGLE;
		else if (type == "block")
			refType = REF_BLOCK;
	}

	bool ref = false;
	if (readXMLString(root, "ref", strValue))
		ref = booleanString(strValue);

	bool enabled = true;
	if (readXMLString(root, "enabled", strValue))
		enabled = booleanString(strValue);

	Raid* raid = new Raid(name, static_cast<uint32_t>(intervalMinutes) * 60, margin, refType, ref, enabled);
	if (!raid->loadFromXml(filename))
	{
		delete raid;
		return false;
	}

	for (auto it = raidList.begin(); it != raidList.end();)
	{
		if (iequals((*it)->getName(), name))
		{
			delete *it;
			it = raidList.erase(it);
		}
		else
		{
			++it;
		}
	}

	raidList.push_back(raid);
	return true;
}

bool Raids::startup()
{
	if (!isLoaded() || isStarted())
		return false;

	setLastRaidEnd(OTSYS_TIME());
	lifetime = std::make_shared<uint8_t>(0);

	auto check = [this, weak = std::weak_ptr<uint8_t>(lifetime)]()
	{
		if (!weak.expired())
			checkRaids();
	};
	checkRaidsEvent = g_scheduler.addEvent(createSchedulerTask(CHECK_RAIDS_INTERVAL * 1000, std::move(check)));

	started = true;
	return true;
}

void Raids::checkRaids()
{
	auto check = [this, weak = std::weak_ptr<uint8_t>(lifetime)]()
	{
		if (!weak.expired())
			checkRaids();
	};
	checkRaidsEvent = g_scheduler.addEvent(createSchedulerTask(CHECK_RAIDS_INTERVAL * 1000, std::move(check)));

	if (running)
		return;

	uint64_t now = OTSYS_TIME();

	for (auto raid : raidList)
	{
		if (raid->isEnabled() && !raid->hasRef() && now > (lastRaidEnd + raid->getMargin()) &&
			(MAX_RAND_RANGE * CHECK_RAIDS_INTERVAL / raid->getInterval()) >= (uint32_t)random_range(0, MAX_RAND_RANGE) && raid->startRaid())
		{
			break;
		}
	}
}

void Raids::clear()
{
	lifetime.reset();
	g_scheduler.stopEvent(checkRaidsEvent);

	checkRaidsEvent = 0;
	lastRaidEnd = 0;
	loaded = false;
	started = false;
	running = nullptr;

	for (auto raid : raidList)
		delete raid;

	raidList.clear();
	ScriptEvent::m_interface.reInitState();
}

bool Raids::reload()
{
	clear();
	return loadFromXml();
}

Raid* Raids::getRaidByName(const std::string& name)
{
	for (auto raid : raidList)
	{
		if (iequals(raid->getName(), name))
			return raid;
	}

	return nullptr;
}

Raid::Raid(const std::string& _name, uint32_t _interval, uint64_t _margin, RefType_t _refType, bool _ref, bool _enabled)
{
	name = _name;
	interval = _interval;
	margin = _margin;
	refType = _refType;
	ref = _ref;
	enabled = _enabled;

	loaded = false;
	refCount = 0;
	eventCount = 0;
	nextEvent = 0;
}

Raid::~Raid()
{
	stopEvents();

	for (auto event : raidEvents)
		delete event;

	raidEvents.clear();
}

bool Raid::loadFromXml(const std::string& _filename)
{
	if (isLoaded())
		return true;

	pugi::xml_document doc;
	pugi::xml_parse_result parseResult = doc.load_file(_filename.c_str());
	if (!parseResult)
	{
		std::clog << "[Error - Raid::loadFromXml] Could not load raid file " << _filename << std::endl;
		std::clog << parseResult.description() << std::endl;
		return false;
	}

	pugi::xml_node root = doc.child("raid");
	if (!root)
	{
		std::clog << "[Error - Raid::loadFromXml] Malformed raid file " << _filename << std::endl;
		return false;
	}

	std::string strValue;

	for (pugi::xml_node eventNode = root.first_child(); eventNode; eventNode = eventNode.next_sibling())
	{
		RaidEvent* event = nullptr;

		if (std::strcmp(eventNode.name(), "announce") == 0)
			event = new AnnounceEvent(this, ref);
		else if (std::strcmp(eventNode.name(), "effect") == 0)
			event = new EffectEvent(this, ref);
		else if (std::strcmp(eventNode.name(), "itemspawn") == 0)
			event = new ItemSpawnEvent(this, ref);
		else if (std::strcmp(eventNode.name(), "singlespawn") == 0)
			event = new SingleSpawnEvent(this, ref);
		else if (std::strcmp(eventNode.name(), "areaspawn") == 0)
			event = new AreaSpawnEvent(this, ref);
		else if (std::strcmp(eventNode.name(), "script") == 0)
			event = new ScriptEvent(this, ref);
		else
			continue;

		if (!event->configureRaidEvent(eventNode))
		{
			std::clog << "[Error - Raid::loadFromXml] Could not configure raid in file: " << _filename
				<< ", eventNode: " << eventNode.name() << std::endl;
			delete event;
		}
		else
		{
			raidEvents.push_back(event);
		}
	}

	// Sort events by delay
	std::sort(raidEvents.begin(), raidEvents.end(), RaidEvent::compareEvents);

	loaded = true;
	return true;
}

bool Raid::startRaid()
{
	if (refCount > 0)
		return true;

	auto raidEvent = getNextRaidEvent();
	if (!raidEvent)
		return false;

	lifetime = std::make_shared<uint8_t>(0);
	auto runEvent = [this, weak = std::weak_ptr<uint8_t>(lifetime), raidEvent]()
	{
		if (!weak.expired())
			executeRaidEvent(raidEvent);
	};
	nextEvent = g_scheduler.addEvent(createSchedulerTask(raidEvent->getDelay(), std::move(runEvent)));

	Raids::getInstance()->setRunning(this);
	return true;
}

bool Raid::executeRaidEvent(RaidEvent* raidEvent)
{
	if (!raidEvent->executeEvent(name))
		return !resetRaid(false);

	RaidEvent* newRaidEvent = getNextRaidEvent();
	if (!newRaidEvent)
		return !resetRaid(false);

	auto runEvent = [this, weak = std::weak_ptr<uint8_t>(lifetime), newRaidEvent]()
	{
		if (!weak.expired())
			executeRaidEvent(newRaidEvent);
	};
	nextEvent = g_scheduler.addEvent(createSchedulerTask(std::max<int32_t>(RAID_MINTICKS, newRaidEvent->getDelay() - raidEvent->getDelay()),
		std::move(runEvent)));

	return true;
}

bool Raid::resetRaid(bool checkExecution)
{
	if (checkExecution && nextEvent)
		return true;

	stopEvents();

	if (refType == REF_BLOCK && refCount > 0)
		return false;

	if (refType != REF_SINGLE || refCount <= 0)
		eventCount = 0;

	if (Raids::getInstance()->getRunning() == this)
	{
		Raids::getInstance()->setRunning(nullptr);
		Raids::getInstance()->setLastRaidEnd(OTSYS_TIME());
	}

	return true;
}

void Raid::stopEvents()
{
	lifetime.reset();
	if (nextEvent != 0)
	{
		g_scheduler.stopEvent(nextEvent);
		nextEvent = 0;
	}
}

RaidEvent* Raid::getNextRaidEvent()
{
	return (eventCount < raidEvents.size()) ? raidEvents[eventCount++] : nullptr;
}

bool RaidEvent::configureRaidEvent(pugi::xml_node eventNode)
{
	std::string strValue;

	if (readXMLString(eventNode, "ref", strValue))
		m_ref = booleanString(strValue);

	int32_t intValue = 0;
	if (readXMLInteger(eventNode, "delay", intValue))
		m_delay = std::max((int32_t)m_delay, intValue);

	return true;
}

bool AnnounceEvent::configureRaidEvent(pugi::xml_node eventNode)
{
	if (!RaidEvent::configureRaidEvent(eventNode))
		return false;

	std::string strValue;

	if (!readXMLString(eventNode, "message", strValue))
	{
		std::clog << "[Error - AnnounceEvent::configureRaidEvent] Message tag missing." << std::endl;
		return false;
	}

	m_message = strValue;

	if (readXMLString(eventNode, "type", strValue))
	{
		std::string tmp = asLowerCaseString(strValue);

		if (tmp == "warning")
			m_messageType = MSG_STATUS_WARNING;
		else if (tmp == "event")
			m_messageType = MSG_EVENT_ADVANCE;
		else if (tmp == "default")
			m_messageType = MSG_EVENT_DEFAULT;
		else if (tmp == "description")
			m_messageType = MSG_INFO_DESCR;
		else if (tmp == "status")
			m_messageType = MSG_STATUS_SMALL;
		else if (tmp == "blue")
			m_messageType = MSG_STATUS_CONSOLE_BLUE;
		else if (tmp == "red")
			m_messageType = MSG_STATUS_CONSOLE_RED;
		else
			std::clog << "[Notice - AnnounceEvent::configureRaidEvent] Unknown type tag, using default." << std::endl;
	}
	else
	{
		std::clog << "[Notice - AnnounceEvent::configureRaidEvent] Missing type tag, using default." << std::endl;
	}

	return true;
}

bool AnnounceEvent::executeEvent(const std::string&) const
{
	g_game.broadcastMessage(m_message, m_messageType);
	return true;
}

bool EffectEvent::configureRaidEvent(pugi::xml_node eventNode)
{
	if (!RaidEvent::configureRaidEvent(eventNode))
		return false;

	int32_t intValue = 0;
	std::string strValue;

	if (!readXMLInteger(eventNode, "id", intValue))
	{
		if (!readXMLString(eventNode, "name", strValue))
		{
			std::clog << "[Error - EffectEvent::configureRaidEvent] id/name tag missing." << std::endl;
			return false;
		}

		m_effect = getMagicEffect(strValue);
	}
	else
	{
		m_effect = (MagicEffect_t)intValue;
	}

	if (!readXMLString(eventNode, "pos", strValue))
	{
		if (!readXMLInteger(eventNode, "x", intValue))
		{
			std::clog << "[Error - EffectEvent::configureRaidEvent] x tag missing." << std::endl;
			return false;
		}

		m_position.x = intValue;

		if (!readXMLInteger(eventNode, "y", intValue))
		{
			std::clog << "[Error - EffectEvent::configureRaidEvent] y tag missing." << std::endl;
			return false;
		}

		m_position.y = intValue;

		if (!readXMLInteger(eventNode, "z", intValue))
		{
			std::clog << "[Error - EffectEvent::configureRaidEvent] z tag missing." << std::endl;
			return false;
		}

		m_position.z = intValue;
	}
	else
	{
		IntegerVec posList = vectorAtoi(explodeString(strValue, ";"));
		if (posList.size() < 3)
		{
			std::clog << "[Error - EffectEvent::configureRaidEvent] Malformed pos tag." << std::endl;
			return false;
		}

		m_position = Position(posList[0], posList[1], posList[2]);
	}

	return true;
}

bool EffectEvent::executeEvent(const std::string&) const
{
	g_game.addMagicEffect(m_position, m_effect);
	return true;
}

bool ItemSpawnEvent::configureRaidEvent(pugi::xml_node eventNode)
{
	if (!RaidEvent::configureRaidEvent(eventNode))
		return false;

	int32_t intValue = 0;
	std::string strValue;

	// id / name
	if (!readXMLInteger(eventNode, "id", intValue))
	{
		if (!readXMLString(eventNode, "name", strValue))
		{
			std::clog << "[Error - ItemSpawnEvent::configureRaidEvent] id (or name) tag missing for itemspawn event." << std::endl;
			return false;
		}

		m_itemId = Item::items.getItemIdByName(strValue);
	}
	else
	{
		m_itemId = intValue;
	}

	// chance
	if (readXMLInteger(eventNode, "chance", intValue))
		m_chance = intValue;

	// subtype
	if (readXMLInteger(eventNode, "subType", intValue))
		m_subType = intValue;

	// position
	if (!readXMLString(eventNode, "pos", strValue))
	{
		if (!readXMLInteger(eventNode, "x", intValue))
		{
			std::clog << "[Error - ItemSpawnEvent::configureRaidEvent] x tag missing for itemspawn event." << std::endl;
			return false;
		}

		m_position.x = intValue;

		if (!readXMLInteger(eventNode, "y", intValue))
		{
			std::clog << "[Error - ItemSpawnEvent::configureRaidEvent] y tag missing for itemspawn event." << std::endl;
			return false;
		}

		m_position.y = intValue;

		if (!readXMLInteger(eventNode, "z", intValue))
		{
			std::clog << "[Error - ItemSpawnEvent::configureRaidEvent] z tag missing for itemspawn event." << std::endl;
			return false;
		}

		m_position.z = intValue;
	}
	else
	{
		IntegerVec posList = vectorAtoi(explodeString(strValue, ";"));
		if (posList.size() < 3)
		{
			std::clog << "[Error - ItemSpawnEvent::configureRaidEvent] Malformed pos tag for itemspawn event." << std::endl;
			return false;
		}

		m_position = Position(posList[0], posList[1], posList[2]);
	}

	return true;
}

bool ItemSpawnEvent::executeEvent(const std::string&) const
{
	if (m_chance < (uint32_t)random_range(0, (int32_t)MAX_ITEM_CHANCE))
		return true;

	Tile* tile = g_game.getTile(m_position);
	if (!tile)
	{
		std::clog << "[Fatal - ItemSpawnEvent::executeEvent] Missing tile at position " << m_position << std::endl;
		return false;
	}

	const ItemType& it = Item::items[m_itemId];

	if (it.stackable && m_subType > 100)
	{
		int32_t subCount = m_subType;

		while (subCount > 0)
		{
			int32_t stackCount = std::min(100, subCount);
			subCount -= stackCount;

			Item* newItem = Item::CreateItem(m_itemId, stackCount);
			if (!newItem)
			{
				std::clog << "[Error - ItemSpawnEvent::executeEvent] Cannot create item with id " << m_itemId << std::endl;
				return false;
			}

			ReturnValue ret = g_game.internalAddItem(nullptr, tile, newItem, INDEX_WHEREEVER, FLAG_NOLIMIT);
			if (ret != RET_NOERROR)
			{
				std::clog << "[Error - ItemSpawnEvent::executeEvent] Cannot spawn item with id " << m_itemId << std::endl;
				return false;
			}

			if (m_raid->usesRef() && m_ref)
			{
				newItem->setRaid(m_raid);
				m_raid->addRef();
			}
		}
	}
	else
	{
		Item* newItem = Item::CreateItem(m_itemId, m_subType);
		if (!newItem)
		{
			std::clog << "[Error - ItemSpawnEvent::executeEvent] Cannot create item with id " << m_itemId << std::endl;
			return false;
		}

		ReturnValue ret = g_game.internalAddItem(nullptr, tile, newItem, INDEX_WHEREEVER, FLAG_NOLIMIT);
		if (ret != RET_NOERROR)
		{
			std::clog << "[Error - ItemSpawnEvent::executeEvent] Cannot spawn item with id " << m_itemId << std::endl;
			return false;
		}

		if (m_raid->usesRef() && m_ref)
		{
			newItem->setRaid(m_raid);
			m_raid->addRef();
		}
	}

	return true;
}

bool SingleSpawnEvent::configureRaidEvent(pugi::xml_node eventNode)
{
	if (!RaidEvent::configureRaidEvent(eventNode))
		return false;

	std::string strValue;

	if (!readXMLString(eventNode, "name", strValue))
	{
		std::clog << "[Error - SingleSpawnEvent::configureRaidEvent] name tag missing for singlespawn event." << std::endl;
		return false;
	}

	m_monsterName = strValue;

	if (!readXMLString(eventNode, "pos", strValue))
	{
		int32_t intValue = 0;

		if (!readXMLInteger(eventNode, "x", intValue))
		{
			std::clog << "[Error - SingleSpawnEvent::configureRaidEvent] x tag missing for singlespawn event." << std::endl;
			return false;
		}

		m_position.x = intValue;

		if (!readXMLInteger(eventNode, "y", intValue))
		{
			std::clog << "[Error - SingleSpawnEvent::configureRaidEvent] y tag missing for singlespawn event." << std::endl;
			return false;
		}

		m_position.y = intValue;

		if (!readXMLInteger(eventNode, "z", intValue))
		{
			std::clog << "[Error - SingleSpawnEvent::configureRaidEvent] z tag missing for singlespawn event." << std::endl;
			return false;
		}

		m_position.z = intValue;
	}
	else
	{
		IntegerVec posList = vectorAtoi(explodeString(strValue, ";"));
		if (posList.size() < 3)
		{
			std::clog << "[Error - SingleSpawnEvent::configureRaidEvent] Malformed pos tag for singlespawn event." << std::endl;
			return false;
		}

		m_position = Position(posList[0], posList[1], posList[2]);
	}

	return true;
}

bool SingleSpawnEvent::executeEvent(const std::string&) const
{
	Monster* monster = Monster::createMonster(m_monsterName);
	if (!monster)
	{
		std::clog << "[Error - SingleSpawnEvent::executeEvent] Cannot create monster " << m_monsterName << std::endl;
		return false;
	}

	if (!g_game.placeCreature(monster, m_position, false, true))
	{
		delete monster;
		std::clog << "[Error - SingleSpawnEvent::executeEvent] Cannot spawn monster " << m_monsterName << std::endl;
		return false;
	}

	if (m_raid->usesRef() && m_ref)
	{
		monster->setRaid(m_raid);
		m_raid->addRef();
	}

	return true;
}

bool AreaSpawnEvent::configureRaidEvent(pugi::xml_node eventNode)
{
	if (!RaidEvent::configureRaidEvent(eventNode))
		return false;

	int32_t intValue = 0;
	std::string strValue;

	// radius / center
	if (readXMLInteger(eventNode, "radius", intValue))
	{
		int32_t radius = intValue;
		Position centerPos;

		if (readXMLString(eventNode, "centerPosition", strValue) || readXMLString(eventNode, "centerpos", strValue))
		{
			IntegerVec posList = vectorAtoi(explodeString(strValue, ";"));
			if (posList.size() < 3)
			{
				std::clog << "[Error - AreaSpawnEvent::configureRaidEvent] Malformed centerPosition tag for areaspawn event." << std::endl;
				return false;
			}

			centerPos = Position(posList[0], posList[1], posList[2]);
		}
		else
		{
			if (!readXMLInteger(eventNode, "centerx", intValue))
			{
				std::clog << "[Error - AreaSpawnEvent::configureRaidEvent] centerx tag missing for areaspawn event." << std::endl;
				return false;
			}

			centerPos.x = intValue;

			if (!readXMLInteger(eventNode, "centery", intValue))
			{
				std::clog << "[Error - AreaSpawnEvent::configureRaidEvent] centery tag missing for areaspawn event." << std::endl;
				return false;
			}

			centerPos.y = intValue;

			if (!readXMLInteger(eventNode, "centerz", intValue))
			{
				std::clog << "[Error - AreaSpawnEvent::configureRaidEvent] centerz tag missing for areaspawn event." << std::endl;
				return false;
			}

			centerPos.z = intValue;
		}

		m_fromPos.x = centerPos.x - radius;
		m_fromPos.y = centerPos.y - radius;
		m_fromPos.z = centerPos.z;

		m_toPos.x = centerPos.x + radius;
		m_toPos.y = centerPos.y + radius;
		m_toPos.z = centerPos.z;
	}
	else
	{
		// from position
		if (readXMLString(eventNode, "fromPosition", strValue) || readXMLString(eventNode, "frompos", strValue))
		{
			IntegerVec posList = vectorAtoi(explodeString(strValue, ";"));
			if (posList.size() < 3)
			{
				std::clog << "[Error - AreaSpawnEvent::configureRaidEvent] Malformed fromPosition tag for areaspawn event." << std::endl;
				return false;
			}

			m_fromPos = Position(posList[0], posList[1], posList[2]);
		}
		else
		{
			if (!readXMLInteger(eventNode, "fromx", intValue))
			{
				std::clog << "[Error - AreaSpawnEvent::configureRaidEvent] fromx tag missing for areaspawn event." << std::endl;
				return false;
			}

			m_fromPos.x = intValue;

			if (!readXMLInteger(eventNode, "fromy", intValue))
			{
				std::clog << "[Error - AreaSpawnEvent::configureRaidEvent] fromy tag missing for areaspawn event." << std::endl;
				return false;
			}

			m_fromPos.y = intValue;

			if (!readXMLInteger(eventNode, "fromz", intValue))
			{
				std::clog << "[Error - AreaSpawnEvent::configureRaidEvent] fromz tag missing for areaspawn event." << std::endl;
				return false;
			}

			m_fromPos.z = intValue;
		}

		// to position
		if (readXMLString(eventNode, "toPosition", strValue) || readXMLString(eventNode, "topos", strValue))
		{
			IntegerVec posList = vectorAtoi(explodeString(strValue, ";"));
			if (posList.size() < 3)
			{
				std::clog << "[Error - AreaSpawnEvent::configureRaidEvent] Malformed toPosition tag for areaspawn event." << std::endl;
				return false;
			}

			m_toPos = Position(posList[0], posList[1], posList[2]);
		}
		else
		{
			if (!readXMLInteger(eventNode, "tox", intValue))
			{
				std::clog << "[Error - AreaSpawnEvent::configureRaidEvent] tox tag missing for areaspawn event." << std::endl;
				return false;
			}

			m_toPos.x = intValue;

			if (!readXMLInteger(eventNode, "toy", intValue))
			{
				std::clog << "[Error - AreaSpawnEvent::configureRaidEvent] toy tag missing for areaspawn event." << std::endl;
				return false;
			}

			m_toPos.y = intValue;

			if (!readXMLInteger(eventNode, "toz", intValue))
			{
				std::clog << "[Error - AreaSpawnEvent::configureRaidEvent] toz tag missing for areaspawn event." << std::endl;
				return false;
			}

			m_toPos.z = intValue;
		}
	}

	// monsters
	for (pugi::xml_node monsterNode = eventNode.first_child(); monsterNode; monsterNode = monsterNode.next_sibling())
	{
		if (std::strcmp(monsterNode.name(), "monster") != 0)
			continue;

		if (!readXMLString(monsterNode, "name", strValue))
		{
			std::clog << "[Error - AreaSpawnEvent::configureRaidEvent] name tag missing for monster node." << std::endl;
			return false;
		}

		std::string name = strValue;
		int32_t min = 0, max = 0;

		if (readXMLInteger(monsterNode, "min", intValue) || readXMLInteger(monsterNode, "minamount", intValue))
			min = intValue;

		if (readXMLInteger(monsterNode, "max", intValue) || readXMLInteger(monsterNode, "maxamount", intValue))
			max = intValue;

		if (!min && !max)
		{
			if (!readXMLInteger(monsterNode, "amount", intValue))
			{
				std::clog << "[Error - AreaSpawnEvent::configureRaidEvent] amount tag missing for monster node." << std::endl;
				return false;
			}

			min = max = intValue;
		}

		addMonster(name, min, max);
	}

	return true;
}

AreaSpawnEvent::~AreaSpawnEvent()
{
	for (auto spawn : m_spawnList)
		delete spawn;

	m_spawnList.clear();
}

void AreaSpawnEvent::addMonster(MonsterSpawn* _spawn)
{
	m_spawnList.push_back(_spawn);
}

void AreaSpawnEvent::addMonster(const std::string& name, uint32_t min, uint32_t max)
{
	MonsterSpawn* monsterSpawn = new MonsterSpawn();
	monsterSpawn->min = min;
	monsterSpawn->max = max;
	monsterSpawn->name = name;

	addMonster(monsterSpawn);
}

bool AreaSpawnEvent::executeEvent(const std::string&) const
{
	for (auto spawn : m_spawnList)
	{
		if (!spawn)
			continue;

		uint32_t amount = (uint32_t)random_range(spawn->min, spawn->max);

		for (uint32_t i = 0; i < amount; ++i)
		{
			Monster* monster = Monster::createMonster(spawn->name);
			if (!monster)
			{
				std::clog << "[Error - AreaSpawnEvent::executeEvent] Cannot create monster " << spawn->name << std::endl;
				return false;
			}

			bool success = false;

			for (int32_t t = 0; t < MAXIMUM_TRIES_PER_MONSTER; ++t)
			{
				Position pos(random_range(m_fromPos.x, m_toPos.x), random_range(m_fromPos.y, m_toPos.y),
					random_range(m_fromPos.z, m_toPos.z));

				if (!g_game.placeCreature(monster, pos, true))
					continue;

				if (m_raid->usesRef() && m_ref)
				{
					monster->setRaid(m_raid);
					m_raid->addRef();
				}

				success = true;
				break;
			}

			if (!success)
				delete monster;
		}
	}

	return true;
}

bool ScriptEvent::configureRaidEvent(pugi::xml_node eventNode)
{
	if (!RaidEvent::configureRaidEvent(eventNode))
		return false;

	std::string scriptsName = Raids::getInstance()->getScriptBaseName();

	if (!m_interface.getState())
	{
		m_interface.initState();

		std::string path = getFilePath(FILE_TYPE_OTHER, scriptsName + "/lib/");
		if (!m_interface.loadDirectory(path, false, true))
			std::clog << "[Warning - ScriptEvent::configureRaidEvent] Cannot load " << path << std::endl;
	}

	std::string strValue;

	if (readXMLString(eventNode, "file", strValue))
	{
		std::string path = getFilePath(FILE_TYPE_OTHER, scriptsName + "/scripts/" + strValue);
		if (!fileExists(path.c_str()))
			path = getFilePath(FILE_TYPE_MOD, "/scripts/" + strValue);

		if (!fileExists(path.c_str()))
		{
			std::clog << "[Error - ScriptEvent::configureRaidEvent] Cannot find script file " << strValue << std::endl;
			return false;
		}

		if (checkScript(scriptsName, path, true) && loadScript(path, true))
			return true;

		std::clog << "[Error - ScriptEvent::configureRaidEvent] Cannot load script file " << path << std::endl;
		return false;
	}
	else if (parseXMLContentString(eventNode.first_child(), strValue) && checkBuffer(scriptsName, strValue) && loadBuffer(strValue))
	{
		return true;
	}

	std::clog << "[Error - ScriptEvent::configureRaidEvent] Cannot load script buffer." << std::endl;
	return false;
}

bool ScriptEvent::executeEvent(const std::string& name) const
{
	if (!m_interface.reserveEnv())
	{
		std::clog << "[Error - ScriptEvent::executeEvent] Call stack overflow." << std::endl;
		return false;
	}

	auto env = m_interface.getEnv();

	if (m_scripted == EVENT_SCRIPT_BUFFER)
	{
		bool result = true;

		if (m_scriptData && m_interface.loadBuffer(*m_scriptData))
		{
			lua_State* L = m_interface.getState();
			result = m_interface.getGlobalBool(L, "_result", true);
		}

		m_interface.releaseEnv();
		return result;
	}

	env->setScriptId(m_scriptId, &m_interface);

	lua_State* L = m_interface.getState();
	m_interface.pushFunction(m_scriptId);
	lua_pushstring(L, name.c_str());

	bool result = m_interface.callFunction(1);
	m_interface.releaseEnv();
	return result;
}
