/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Group system: defines access levels, flags, and permissions
 */

#include "otpch.h"

#include "group.h"
#include "tools.h"
#include "configmanager.h"

extern ConfigManager g_config;

Group Groups::defGroup;

void Groups::clear()
{
	for (auto& it : groupsMap)
	{
		delete it.second;
		it.second = nullptr;
	}

	groupsMap.clear();
}

bool Groups::reload()
{
	clear();
	return loadFromXml();
}

bool Groups::loadFromXml()
{
	pugi::xml_document doc;
	pugi::xml_parse_result parseResult = doc.load_file(getFilePath(FILE_TYPE_XML, "groups.xml").c_str());
	if (!parseResult)
	{
		std::clog << "[Warning - Groups::loadFromXml] Cannot load groups file." << std::endl;
		std::clog << parseResult.description() << std::endl;
		return false;
	}

	pugi::xml_node root = doc.child("groups");
	if (!root)
	{
		std::clog << "[Error - Groups::loadFromXml] Malformed groups file." << std::endl;
		return false;
	}

	uint32_t loadedCount = 0;
	for (pugi::xml_node p = root.first_child(); p; p = p.next_sibling())
	{
		if (p.type() != pugi::node_element)
			continue;

		if (parseGroupNode(p))
			++loadedCount;
	}

	return loadedCount > 0;
}

bool Groups::parseGroupNode(pugi::xml_node p)
{
	if (!p || std::strcmp(p.name(), "group") != 0)
		return false;

	int32_t idValue = 0;
	int64_t flagValue = 0;
	std::string strValue;

	if (!readXMLInteger(p, "id", idValue))
	{
		std::clog << "[Warning - Groups::parseGroupNode] Missing group id, node ignored." << std::endl;
		return false;
	}

	if (groupsMap.find(static_cast<uint32_t>(idValue)) != groupsMap.end())
	{
		std::clog << "[Warning - Groups::parseGroupNode] Duplicate group id " << idValue << " ignored." << std::endl;
		return false;
	}

	std::unique_ptr<Group> group(new Group(static_cast<uint32_t>(idValue)));

	if (readXMLString(p, "name", strValue))
	{
		group->setFullName(strValue);
		group->setName(asLowerCaseString(strValue));
	}
	else
	{
		group->setFullName("unnamed");
		group->setName("unnamed");
		std::clog << "[Warning - Groups::parseGroupNode] Group id " << idValue << " missing name, set to 'unnamed'." << std::endl;
	}

	if (readXMLInteger64(p, "flags", flagValue))
		group->setFlags(static_cast<uint64_t>(flagValue));

	if (readXMLInteger64(p, "customFlags", flagValue))
		group->setCustomFlags(static_cast<uint64_t>(flagValue));

	int32_t intValue = 0;
	if (readXMLInteger(p, "access", intValue))
		group->setAccess(static_cast<uint16_t>(intValue));

	if (readXMLInteger(p, "ghostAccess", intValue))
		group->setGhostAccess(static_cast<uint16_t>(intValue));
	else
		group->setGhostAccess(group->getAccess());

	if (readXMLInteger(p, "violationReasons", intValue))
		group->setViolationReasons(static_cast<uint8_t>(intValue));

	if (readXMLInteger(p, "nameViolationFlags", intValue))
		group->setNameViolationFlags(static_cast<uint16_t>(intValue));

	if (readXMLInteger(p, "statementViolationFlags", intValue))
		group->setStatementViolationFlags(static_cast<uint16_t>(intValue));

	if (readXMLInteger(p, "depotLimit", intValue))
		group->setDepotLimit(static_cast<uint32_t>(intValue));

	if (readXMLInteger(p, "maxVips", intValue))
		group->setMaxVips(static_cast<uint32_t>(intValue));

	if (readXMLInteger(p, "outfit", intValue))
		group->setOutfit(static_cast<uint16_t>(intValue));

	groupsMap[group->getId()] = group.release();

	return true;
}

Group* Groups::getGroup(uint32_t groupId)
{
	auto it = groupsMap.find(groupId);
	if (it != groupsMap.end())
	{
		return it->second;
	}

	std::clog << "[Warning - Groups::getGroup] Group " << groupId << " not found." << std::endl;
	return &defGroup;
}

bool Groups::hasGroup(uint32_t groupId) const
{
	return groupsMap.find(groupId) != groupsMap.end();
}

int32_t Groups::getGroupId(const std::string& name)
{
	const std::string lname = asLowerCaseString(name);
	for (const auto& kv : groupsMap)
	{
		if (kv.second->getName() == lname)
		{
			return static_cast<int32_t>(kv.first);
		}
	}

	std::clog << "[Warning - Groups::getGroupId] Group name '" << name << "' not found." << std::endl;
	return -1;
}

uint32_t Group::getDepotLimit(bool premium) const
{
	if (m_depotLimit > 0)
		return m_depotLimit;

	return premium ? g_config.getNumber(ConfigManager::DEFAULT_DEPOT_SIZE_PREMIUM) : g_config.getNumber(ConfigManager::DEFAULT_DEPOT_SIZE);
}

uint32_t Group::getMaxVips(bool premium) const
{
	if (m_maxVips > 0)
		return m_maxVips;

	return premium ? g_config.getNumber(ConfigManager::VIPLIST_DEFAULT_PREMIUM_LIMIT)
		: g_config.getNumber(ConfigManager::VIPLIST_DEFAULT_LIMIT);
}
