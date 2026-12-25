/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * TalkActions: Handles command parsing, fast lookup tables, access control,
 * script execution, group restrictions, logging, and exhaustion management.
 */

#ifndef OTX_TALKACTION_H
#define OTX_TALKACTION_H
#include "otsystem.h"

#include "enums.h"
#include "player.h"

#include "tools.h"
#include "luascript.h"
#include "baseevents.h"

#include <unordered_map>
#include <array>

enum TalkActionFilter
{
	TALKFILTER_QUOTATION,
	TALKFILTER_WORD,
	TALKFILTER_WORD_SPACED,
	TALKFILTER_LAST
};

class TalkAction;
typedef std::map<std::string, TalkAction*> TalkActionsMap;

class TalkActions : public BaseEvents
{
	public:
		TalkActions();
		virtual ~TalkActions();

		bool onPlayerSay(Creature* creature, uint16_t channelId, const std::string& words, bool ignoreAccess);

		inline TalkActionsMap::const_iterator getFirstTalk() const { return talksMap.begin(); }
		inline TalkActionsMap::const_iterator getLastTalk() const { return talksMap.end(); }

	protected:
		TalkAction* defaultTalkAction;
		TalkActionsMap talksMap;

		// Fast lookup buckets per filter and case sensitivity
		std::array<std::unordered_map<std::string, TalkAction*>, TALKFILTER_LAST> m_fastExact; // case-sensitive entries
		std::array<std::unordered_map<std::string, TalkAction*>, TALKFILTER_LAST> m_fastLower; // case-insensitive entries (keys lowercased)

		virtual std::string getScriptBaseName() const { return "talkactions"; }
		virtual void clear();

		virtual Event* getEvent(const std::string& nodeName);
		virtual bool registerEvent(Event* event, pugi::xml_node p, bool override);

		virtual LuaInterface& getInterface() { return m_interface; }
		LuaInterface m_interface;
};

typedef bool(TalkFunction)(Creature* creature, const std::string& words, const std::string& param);
class TalkAction : public Event
{
		friend class TalkActions;

	public:
		TalkAction(const TalkAction* copy);
		TalkAction(LuaInterface* _interface);
		virtual ~TalkAction() {}

		virtual bool configureEvent(pugi::xml_node p);
		virtual bool loadFunction(const std::string& functionName);

		int32_t executeSay(Creature* creature, const std::string& words, std::string param, uint16_t channel);

		std::string getFunctionName() const { return m_functionName; }
		std::string getWords() const { return m_words; }
		void setWords(const std::string& words) { m_words = words; }

		TalkActionFilter getFilter() const { return m_filter; }
		uint32_t getAccess() const { return m_access; }
		int32_t getChannel() const { return m_channel; }

		StringVec getExceptions() { return m_exceptions; }
		TalkFunction* getFunction() { return m_function; }

		bool isLogged() const { return m_logged; }
		bool isHidden() const { return m_hidden; }
		bool isSensitive() const { return m_sensitive; }

		bool hasGroups() const { return !m_groups.empty(); }
		bool hasGroup(int32_t value) const { return std::find(m_groups.begin(), m_groups.end(), value) != m_groups.end(); }

		IntegerVec::const_iterator getGroupsBegin() const { return m_groups.begin(); }
		IntegerVec::const_iterator getGroupsEnd() const { return m_groups.end(); }

	protected:
		virtual std::string getScriptEventName() const { return "onSay"; }
		virtual std::string getScriptEventParams() const { return "cid, words, param, channel"; }

		std::string m_words, m_functionName;
		TalkFunction* m_function;
		TalkActionFilter m_filter;
		uint32_t m_access;
		int32_t m_channel;
		bool m_logged, m_hidden, m_sensitive;
		StringVec m_exceptions;
		IntegerVec m_groups;
};
#endif // OTX_TALKACTION_H
