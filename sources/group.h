/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Group system: defines access levels, flags, and permissions
 */

#ifndef OTX_GROUP_H
#define OTX_GROUP_H

#include "otsystem.h"
#include <map>
#include <string>

class Group
{
	public:
		Group() = default;
		explicit Group(uint32_t id) : m_id(id) {}
		~Group() = default;

		uint32_t getId() const { return m_id; }
		const std::string& getName() const { return m_name; }
		const std::string& getFullName() const { return m_fullName; }
		uint16_t getAccess() const { return m_access; }
		uint16_t getGhostAccess() const { return m_ghostAccess; }
		uint8_t getViolationReasons() const { return m_violationReasons; }
		uint16_t getNameViolationFlags() const { return m_nameViolationFlags; }
		uint16_t getStatementViolationFlags() const { return m_statementViolationFlags; }
		uint16_t getOutfit() const { return m_outfit; }
		uint32_t getDepotLimit(bool premium = false) const;
		uint32_t getMaxVips(bool premium = false) const;
		uint64_t getFlags() const { return m_flags; }
		uint64_t getCustomFlags() const { return m_customFlags; }

		void setId(uint32_t v) { m_id = v; }
		void setName(const std::string& v) { m_name = v; }
		void setFullName(const std::string& v) { m_fullName = v; }
		void setAccess(uint16_t v) { m_access = v; }
		void setGhostAccess(uint16_t v) { m_ghostAccess = v; }
		void setViolationReasons(uint8_t v) { m_violationReasons = v; }
		void setNameViolationFlags(uint16_t v) { m_nameViolationFlags = v; }
		void setStatementViolationFlags(uint16_t v) { m_statementViolationFlags = v; }
		void setOutfit(uint16_t v) { m_outfit = v; }
		void setDepotLimit(uint32_t v) { m_depotLimit = v; }
		void setMaxVips(uint32_t v) { m_maxVips = v; }
		void setFlags(uint64_t v) { m_flags = v; }
		void setCustomFlags(uint64_t v) { m_customFlags = v; }

		bool hasFlag(uint64_t value) const { return (m_flags & (1ULL << value)) != 0; }
		bool hasCustomFlag(uint64_t value) const { return (m_customFlags & (1ULL << value)) != 0; }

	private:
		uint32_t m_id{0};
		std::string m_name{};
		std::string m_fullName{};
		uint16_t m_access{0};
		uint16_t m_ghostAccess{0};
		uint16_t m_outfit{0};
		uint32_t m_depotLimit{0};
		uint32_t m_maxVips{0};
		uint8_t m_violationReasons{0};
		uint16_t m_nameViolationFlags{0};
		uint16_t m_statementViolationFlags{0};
		uint64_t m_flags{0};
		uint64_t m_customFlags{0};
};

typedef std::map<uint32_t, Group*> GroupsMap;

class Groups
{
	public:
		~Groups() { clear(); }

		static Groups* getInstance()
		{
			static Groups instance;
			return &instance;
		}

		void clear();
		bool reload();
		bool loadFromXml();
		bool parseGroupNode(pugi::xml_node p);

		Group* getGroup(uint32_t groupId);
		bool hasGroup(uint32_t groupId) const;
		int32_t getGroupId(const std::string& name);

		GroupsMap::iterator getFirstGroup() { return groupsMap.begin(); }
		GroupsMap::iterator getLastGroup() { return groupsMap.end(); }

		static Group defGroup;

	private:
		Groups() = default;
		GroupsMap groupsMap;
};

#endif // OTX_GROUP_H
