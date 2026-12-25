/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Quests: Defines quest structures, mission states, XML mapping,
 * and player quest progression logic.
 */

#ifndef OTX_QUESTS_H
#define OTX_QUESTS_H

#include "otsystem.h"
#include "networkmessage.h"
#include "player.h"

using StateMap = std::map<uint32_t, std::string>;

class Mission final
{
	public:
		Mission(const std::string& _name, const std::string& _state, const std::string& _storageId, int32_t _startValue, int32_t _endValue,
			bool _notify)
			: name(_name), state(_state), notify(_notify), startValue(_startValue), endValue(_endValue), storageId(_storageId)
		{
		}

		// No override no base class
		~Mission() { states.clear(); }

		void newState(uint32_t id, const std::string& description) { states[id] = description; }

		bool isStarted(Player* player);
		bool isCompleted(Player* player);
		bool isNotifying() const { return notify; }

		std::string getName(Player* player) { return isCompleted(player) ? (name + " (completed)") : name; }

		std::string getDescription(Player* player);

		int32_t getStartValue() const { return startValue; }
		int32_t getEndValue() const { return endValue; }

		const std::string& getStorageId() const { return storageId; }

	private:
		std::string parseStorages(std::string state, std::string value, Player* player);

		std::string name;
		std::string state;
		StateMap states;

		bool notify;
		int32_t startValue;
		int32_t endValue;
		std::string storageId;
};

using MissionList = std::list<Mission*>;

class Quest final
{
	public:
		Quest(const std::string& _name, uint16_t _id, const std::string& _storageId, int32_t _storageValue)
			: name(_name), id(_id), storageValue(_storageValue), storageId(_storageId)
		{
		}

		// No override no base class
		~Quest();

		void newMission(Mission* mission) { missions.push_back(mission); }

		bool isStarted(Player* player);
		bool isCompleted(Player* player) const;

		uint16_t getId() const { return id; }
		const std::string& getName() const { return name; }
		const std::string& getStorageId() const { return storageId; }
		int32_t getStorageValue() const { return storageValue; }

		uint16_t getMissionCount(Player* player);

		MissionList::const_iterator getFirstMission() const { return missions.begin(); }
		MissionList::const_iterator getLastMission() const { return missions.end(); }

	private:
		std::string name;
		MissionList missions;

		uint16_t id;
		int32_t storageValue;
		std::string storageId;
};

using QuestList = std::list<Quest*>;

class Quests final
{
	public:
		// No override no base class
		~Quests() { clear(); }

		static Quests* getInstance()
		{
			static Quests instance;
			return &instance;
		}

		void clear();
		bool reload();

		bool loadFromXml();
		bool parseQuestNode(pugi::xml_node p, bool checkDuplicate);

		bool isQuestStorage(const std::string& key, const std::string& value, bool notification) const;

		uint16_t getQuestCount(Player* player);

		QuestList::const_iterator getFirstQuest() const { return quests.begin(); }
		QuestList::const_iterator getLastQuest() const { return quests.end(); }

		Quest* getQuestById(uint16_t id) const;

	private:
		Quests() : m_lastId(1) {}

		QuestList quests;
		uint16_t m_lastId;
};

#endif // OTX_QUESTS_H
