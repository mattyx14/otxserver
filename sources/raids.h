/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Raids: Handles timed raid scheduling, monster spawns,
 * announcements, raid events, and XML raid configuration.
 */

#ifndef OTX_RAIDS_H
#define OTX_RAIDS_H

#include "otsystem.h"
#include "const.h"

#include "baseevents.h"
#include "position.h"
#include "tools.h"
#include <memory>

// Reference behavior for raid termination
enum RefType_t
{
	REF_NONE = 0, // No reference tracking
	REF_SINGLE,   // Raid ends when referenced entity is removed
	REF_BLOCK     // Raid stays running until all references are cleared
};

// Monster spawn definition for area spawns
struct MonsterSpawn
{
	std::string name;
	uint32_t min, max;
};

class Raid;
class RaidEvent;

typedef std::list<Raid*> RaidList;
typedef std::vector<RaidEvent*> RaidEventVector;
typedef std::list<MonsterSpawn*> MonsterSpawnList;

// Constants
#define MAXIMUM_TRIES_PER_MONSTER 10
#define CHECK_RAIDS_INTERVAL 60
#ifndef MAX_RAND_RANGE
#define MAX_RAND_RANGE 10000000
#endif
#define MAX_ITEM_CHANCE 100000
#define RAID_MINTICKS 100

// Main raid manager
class Raids
{
	public:
		virtual ~Raids() { clear(); }

		static Raids* getInstance()
		{
			static Raids instance;
			return &instance;
		}

		bool loadFromXml();
		bool parseRaidNode(pugi::xml_node raidNode, bool checkDuplicate, FileType_t pathing);
		bool parseRaidFile(const std::string& filename);

		bool startup();
		void checkRaids();

		void clear();
		bool reload();

		Raid* getRunning() const { return running; }
		void setRunning(Raid* newRunning) { running = newRunning; }

		uint64_t getLastRaidEnd() const { return lastRaidEnd; }
		void setLastRaidEnd(uint64_t newLastRaidEnd) { lastRaidEnd = newLastRaidEnd; }

		bool isLoaded() const { return loaded; }
		bool isStarted() const { return started; }

		std::string getScriptBaseName() const { return "raids"; }
		Raid* getRaidByName(const std::string& name);

	private:
		Raids();

		bool loaded;
		bool started;

		RaidList raidList;
		Raid* running;

		uint32_t checkRaidsEvent;
		uint64_t lastRaidEnd;
		std::shared_ptr<uint8_t> lifetime;
};

// Individual raid definition
class Raid
{
	public:
		Raid(const std::string& _name, uint32_t _interval, uint64_t _margin, RefType_t _refType, bool _ref, bool _enabled);
		virtual ~Raid();

		bool loadFromXml(const std::string& _filename);

		bool startRaid();
		bool resetRaid(bool checkExecution);

		bool executeRaidEvent(RaidEvent* raidEvent);
		void stopEvents();

		RaidEvent* getNextRaidEvent();
		std::string getName() const { return name; }

		uint64_t getMargin() const { return margin; }
		uint32_t getInterval() const { return interval; }

		bool isLoaded() const { return loaded; }
		bool isEnabled() const { return enabled; }

		bool usesRef() const { return refType != REF_NONE; }
		bool hasRef() const { return refCount > 0; }

		void addRef() { ++refCount; }
		void unRef()
		{
			if (refCount > 0)
				--refCount;

			if (refCount <= 0)
				resetRaid(true);
		}

	private:
		std::string name;
		uint32_t interval;
		uint64_t margin;

		RefType_t refType;
		bool ref;
		bool enabled;

		bool loaded;
		uint32_t refCount;
		uint32_t eventCount;
		uint32_t nextEvent;
		std::shared_ptr<uint8_t> lifetime;

		RaidEventVector raidEvents;
};

// Base class for all raid events
class RaidEvent
{
	public:
		RaidEvent(Raid* raid, bool ref) : m_ref(ref), m_raid(raid), m_delay(RAID_MINTICKS) {}

		virtual ~RaidEvent() {}

		virtual bool configureRaidEvent(pugi::xml_node eventNode);
		virtual bool executeEvent(const std::string&) const { return false; }

		uint32_t getDelay() const { return m_delay; }

		static bool compareEvents(const RaidEvent* lhs, const RaidEvent* rhs) { return lhs->getDelay() < rhs->getDelay(); }

	protected:
		bool m_ref;
		Raid* m_raid;

	private:
		uint32_t m_delay;
};

// Broadcast message event
class AnnounceEvent : public RaidEvent
{
	public:
		AnnounceEvent(Raid* raid, bool ref) : RaidEvent(raid, ref), m_messageType(MSG_EVENT_ADVANCE) {}

		virtual ~AnnounceEvent() {}

		virtual bool configureRaidEvent(pugi::xml_node eventNode);
		virtual bool executeEvent(const std::string& name) const;

	private:
		std::string m_message;
		MessageClasses m_messageType;
};

// Magic effect event
class EffectEvent : public RaidEvent
{
	public:
		EffectEvent(Raid* raid, bool ref) : RaidEvent(raid, ref), m_effect(MAGIC_EFFECT_NONE) {}

		virtual ~EffectEvent() {}

		virtual bool configureRaidEvent(pugi::xml_node eventNode);
		virtual bool executeEvent(const std::string& name) const;

	private:
		MagicEffect_t m_effect;
		Position m_position;
};

// Item spawn event
class ItemSpawnEvent : public RaidEvent
{
	public:
		ItemSpawnEvent(Raid* raid, bool ref) : RaidEvent(raid, ref), m_itemId(0), m_subType(-1), m_chance(MAX_ITEM_CHANCE) {}

		virtual ~ItemSpawnEvent() {}

		virtual bool configureRaidEvent(pugi::xml_node eventNode);
		virtual bool executeEvent(const std::string& name) const;

	private:
		int16_t m_itemId;
		int32_t m_subType;

		uint32_t m_chance;
		Position m_position;
};

// Single monster spawn event
class SingleSpawnEvent : public RaidEvent
{
	public:
		SingleSpawnEvent(Raid* raid, bool ref) : RaidEvent(raid, ref) {}

		virtual ~SingleSpawnEvent() {}

		virtual bool configureRaidEvent(pugi::xml_node eventNode);
		virtual bool executeEvent(const std::string& name) const;

	private:
		std::string m_monsterName;
		Position m_position;
};

// Area monster spawn event
class AreaSpawnEvent : public RaidEvent
{
	public:
		AreaSpawnEvent(Raid* raid, bool ref) : RaidEvent(raid, ref) {}

		virtual ~AreaSpawnEvent();

		virtual bool configureRaidEvent(pugi::xml_node eventNode);
		virtual bool executeEvent(const std::string& name) const;

		void addMonster(MonsterSpawn* _spawn);
		void addMonster(const std::string& name, uint32_t min, uint32_t max);

	private:
		MonsterSpawnList m_spawnList;
		Position m_fromPos;
		Position m_toPos;
};

// Scripted raid event
class ScriptEvent : public RaidEvent, public Event
{
	public:
		ScriptEvent(Raid* raid, bool ref) : RaidEvent(raid, ref), Event(&m_interface) {}

		virtual ~ScriptEvent() {}

		virtual bool configureRaidEvent(pugi::xml_node eventNode);
		virtual bool executeEvent(const std::string& name) const;

		virtual bool configureEvent(pugi::xml_node) { return false; }

		static LuaInterface m_interface;

	protected:
		virtual std::string getScriptEventName() const { return "onRaid"; }
		virtual std::string getScriptEventParams() const { return ""; }
};

#endif // OTX_RAIDS_H
