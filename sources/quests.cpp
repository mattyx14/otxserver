/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Quests: Handles quest definitions, mission states, XML loading,
 * quest storage mapping, and player quest progression checks.
 */

#include "otpch.h"

#include "quests.h"
#include "tools.h"

bool Mission::isStarted(Player* player)
{
	if (!player)
		return false;

	std::string value;
	player->getStorage(storageId, value);
	return std::atoi(value.c_str()) >= startValue;
}

bool Mission::isCompleted(Player* player)
{
	if (!player)
		return false;

	std::string value;
	player->getStorage(storageId, value);
	return std::atoi(value.c_str()) >= endValue;
}

std::string Mission::parseStorages(std::string missionState, std::string value, Player* player)
{
	if (!player)
		return missionState;

	std::string::size_type start = 0, end = 0;
	while ((start = missionState.find("|STORAGE:", end)) != std::string::npos)
	{
		auto nStart = start + 9;
		end = missionState.find("|", nStart);
		if (end == std::string::npos)
			break;

		auto length = end - nStart;
		std::string storageKey = missionState.substr(nStart, length);

		std::string storageValue;
		player->getStorage(storageKey, storageValue);

		missionState.replace(start, (end - start + 1), storageValue);
	}

	replaceString(missionState, "|STATE|", value);
	replaceString(missionState, "\\n", "\n");
	return missionState;
}

std::string Mission::getDescription(Player* player)
{
	if (!player)
		return "Couldn't retrieve any mission description, please report to a gamemaster.";

	std::string value;
	player->getStorage(storageId, value);

	if (!states.empty())
	{
		int32_t cmp = std::atoi(value.c_str());
		if (cmp >= endValue)
			return parseStorages(states.rbegin()->second, value, player);

		for (int32_t i = endValue - 1; i >= startValue; --i)
		{
			if (cmp != i)
				continue;

			auto it = states.find(i);
			if (it != states.end() && !it->second.empty())
				return parseStorages(it->second, value, player);
		}
	}

	if (!state.empty())
		return parseStorages(state, value, player);

	return "Couldn't retrieve any mission description, please report to a gamemaster.";
}

Quest::~Quest()
{
	for (auto mission : missions)
		delete mission;

	missions.clear();
}

bool Quest::isStarted(Player* player)
{
	if (!player)
		return false;

	for (auto mission : missions)
	{
		if (mission->isStarted(player))
			return true;
	}

	std::string value;
	player->getStorage(storageId, value);
	return std::atoi(value.c_str()) >= storageValue;
}

bool Quest::isCompleted(Player* player) const
{
	if (!player)
		return false;

	for (auto mission : missions)
	{
		if (!mission->isCompleted(player))
			return false;
	}

	return true;
}

uint16_t Quest::getMissionCount(Player* player)
{
	if (!player)
		return 0;

	uint16_t count = 0;
	for (auto mission : missions)
	{
		if (mission->isStarted(player))
			++count;
	}

	return count;
}

void Quests::clear()
{
	for (auto quest : quests)
		delete quest;

	quests.clear();
}

bool Quests::reload()
{
	clear();
	return loadFromXml();
}

bool Quests::loadFromXml()
{
	pugi::xml_document doc;
	pugi::xml_parse_result parseResult = doc.load_file(getFilePath(FILE_TYPE_XML, "quests.xml").c_str());
	if (!parseResult)
	{
		std::clog << "[Warning - Quests::loadFromXml] Cannot load quests file." << std::endl;
		std::clog << parseResult.description() << std::endl;
		return false;
	}

	pugi::xml_node root = doc.child("quests");
	if (!root)
	{
		std::clog << "[Error - Quests::loadFromXml] Malformed quests file." << std::endl;
		return false;
	}

	for (pugi::xml_node p = root.first_child(); p; p = p.next_sibling())
		parseQuestNode(p, false);

	return true;
}

bool Quests::parseQuestNode(pugi::xml_node p, bool checkDuplicate)
{
	if (!p || std::strcmp(p.name(), "quest") != 0)
		return false;

	int32_t intValue = 0;
	std::string strValue;

	uint32_t id = m_lastId;
	if (readXMLInteger(p, "id", intValue) && intValue > 0)
	{
		id = static_cast<uint32_t>(intValue);
		if (id > m_lastId)
			m_lastId = id;
	}

	std::string name;
	if (readXMLString(p, "name", strValue))
		name = strValue;

	std::string startStorageId;
	if (readXMLString(p, "startstorageid", strValue) || readXMLString(p, "storageId", strValue))
		startStorageId = strValue;

	int32_t startStorageValue = 0;
	if (readXMLInteger(p, "startstoragevalue", intValue) || readXMLInteger(p, "storageValue", intValue))
		startStorageValue = intValue;

	Quest* quest = new Quest(name, id, startStorageId, startStorageValue);
	if (!quest)
		return false;

	for (pugi::xml_node missionNode = p.first_child(); missionNode; missionNode = missionNode.next_sibling())
	{
		if (std::strcmp(missionNode.name(), "mission") != 0)
			continue;

		std::string missionName, missionState, storageId;
		if (readXMLString(missionNode, "name", strValue))
			missionName = strValue;

		if (readXMLString(missionNode, "state", strValue) || readXMLString(missionNode, "description", strValue))
			missionState = strValue;

		if (readXMLString(missionNode, "storageid", strValue) || readXMLString(missionNode, "storageId", strValue))
			storageId = strValue;

		int32_t startValue = 0, endValue = 0;
		if (readXMLInteger(missionNode, "startvalue", intValue) || readXMLInteger(missionNode, "startValue", intValue))
			startValue = intValue;

		if (readXMLInteger(missionNode, "endvalue", intValue) || readXMLInteger(missionNode, "endValue", intValue))
			endValue = intValue;

		bool notify = true;
		if (readXMLString(missionNode, "notify", strValue))
			notify = booleanString(strValue);

		Mission* mission = new Mission(missionName, missionState, storageId, startValue, endValue, notify);
		if (!mission)
			continue;

		for (pugi::xml_node stateNode = missionNode.first_child(); stateNode; stateNode = stateNode.next_sibling())
		{
			if (std::strcmp(stateNode.name(), "missionstate") != 0)
				continue;

			if (!readXMLString(stateNode, "id", strValue))
			{
				std::clog << "[Warning - Quests::parseQuestNode] Missing missionId for mission state" << std::endl;
				continue;
			}

			std::string description;
			if (readXMLString(stateNode, "description", description))
			{
				StringVec strVector = explodeString(strValue, "-");
				if (strVector.size() > 1)
				{
					IntegerVec intVector = vectorAtoi(strVector);
					if (intVector.size() >= 2 && intVector[0] && intVector[1])
					{
						for (int32_t i = intVector[0]; i <= intVector[1]; ++i)
							mission->newState(i, description);
					}
					else
					{
						std::clog << "Invalid mission state id '" << strValue << "' for mission '" << mission->getName(nullptr) << "'"
							<< std::endl;
					}
				}
				else
				{
					mission->newState(std::atoi(strValue.c_str()), description);
				}
			}
		}

		quest->newMission(mission);
	}

	// FIX: remove duplicates safely
	if (checkDuplicate)
	{
		for (auto it = quests.begin(); it != quests.end();)
		{
			if ((*it)->getName() == name)
			{
				delete *it;
				it = quests.erase(it);
			}
			else
			{
				++it;
			}
		}
	}

	++m_lastId;
	quests.push_back(quest);
	return true;
}

bool Quests::isQuestStorage(const std::string& key, const std::string& value, bool notification) const
{
	int32_t _value = std::atoi(value.c_str());

	for (auto quest : quests)
	{
		if (value.empty())
		{
			if (quest->getStorageId() == key)
				return true;
		}
		else if (quest->getStorageId() == key && (_value && _value == quest->getStorageValue()))
		{
			return true;
		}

		for (auto mit = quest->getFirstMission(); mit != quest->getLastMission(); ++mit)
		{
			if (notification && !(*mit)->isNotifying())
				continue;

			if (value.empty())
			{
				if ((*mit)->getStorageId() == key)
					return true;
			}
			else if ((*mit)->getStorageId() == key && (_value && _value >= (*mit)->getStartValue() && _value <= (*mit)->getEndValue()))
			{
				return true;
			}
		}
	}

	return false;
}

uint16_t Quests::getQuestCount(Player* player)
{
	if (!player)
		return 0;

	uint16_t count = 0;
	for (auto quest : quests)
	{
		if (quest->isStarted(player))
			++count;
	}

	return count;
}

Quest* Quests::getQuestById(uint16_t id) const
{
	for (auto quest : quests)
	{
		if (quest->getId() == id)
			return quest;
	}

	return nullptr;
}
