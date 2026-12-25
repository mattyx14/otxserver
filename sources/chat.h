/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Chat system: channels (public/private), user management, guild commands.
 */

#ifndef OTX_CHAT_H
#define OTX_CHAT_H

#include "otsystem.h"
#include <fstream>
#include "const.h"
#include "party.h"

class Player;

class ChatRelay
{
	public:
		virtual ~ChatRelay() {}
		virtual void onUserJoin(uint32_t playerId, uint16_t channelId) = 0;
		virtual void onUserLeave(uint32_t playerId, uint16_t channelId) = 0;
		virtual void onTalk(uint32_t playerId, uint16_t channelId, MessageClasses type, const std::string& text) = 0;
};

enum ChannelFlags_t
{
	CHANNELFLAG_NONE = 0,
	CHANNELFLAG_ENABLED = 1 << 0,
	CHANNELFLAG_ACTIVE = 1 << 1,
	CHANNELFLAG_LOGGED = 1 << 2,
};

typedef std::map<uint32_t, Player*> UsersMap;
typedef std::list<uint32_t> InviteList;

class ChatChannel
{
	public:
		ChatChannel(uint16_t id, const std::string& name, uint16_t flags, uint32_t access = 0, uint32_t level = 1,
			Condition* condition = nullptr, int32_t conditionId = -1, const std::string& conditionMessage = "",
			VocationMap* vocationMap = nullptr);
		virtual ~ChatChannel()
		{
			delete m_condition;
			delete m_vocationMap;
		}

		static uint16_t staticFlags;

		uint16_t getId() const { return m_id; }
		const std::string& getName() const { return m_name; }
		uint16_t getFlags() const { return m_flags; }

		int32_t getConditionId() const { return m_conditionId; }
		const std::string& getConditionMessage() const { return m_conditionMessage; }
		const UsersMap& getUsers() const { return m_users; }

		uint32_t getLevel() const { return m_level; }
		uint32_t getAccess() const { return m_access; }
		virtual uint32_t getOwner() { return 0; }

		bool hasFlag(uint16_t value) const { return (m_flags & value) == value; }
		bool checkVocation(uint32_t vocationId) const
		{
			return !m_vocationMap || m_vocationMap->empty() || m_vocationMap->find(vocationId) != m_vocationMap->end();
		}

		bool addUser(Player* player, bool openChannel = false);
		bool removeUser(Player* player, bool exclude = false);
		void closeChannel();
		bool hasUser(Player* player) const { return player && m_users.find(player->getID()) != m_users.end(); }

		bool talk(Player* player, MessageClasses type, const std::string& text, uint32_t statementId, bool fakeChat = false);
		bool talk(std::string nick, MessageClasses type, const std::string& text, bool fakeChat = false, uint32_t ip = 0);

	protected:
		uint16_t m_id, m_flags;
		int32_t m_conditionId;
		uint32_t m_access, m_level;
		std::string m_name, m_conditionMessage;

		Condition* m_condition;
		VocationMap* m_vocationMap;

		UsersMap m_users;
		std::shared_ptr<std::ofstream> m_file;
};

class PrivateChatChannel : public ChatChannel
{
	public:
		PrivateChatChannel(uint16_t id, std::string name, uint16_t flags);
		virtual ~PrivateChatChannel() {}

		uint32_t getOwner() override { return m_owner; }
		void setOwner(uint32_t id) { m_owner = id; }

		bool isInvited(const Player* player);
		void invitePlayer(Player* player, Player* invitePlayer);
		void excludePlayer(Player* player, Player* excludePlayer);

		bool addInvited(Player* player);
		bool removeInvited(Player* player);

		const InviteList& getInvitedUsers() { return m_invites; }

	protected:
		InviteList m_invites;
		uint32_t m_owner;
};

typedef std::list<ChatChannel*> ChannelList;
typedef std::list<std::pair<uint16_t, std::string>> ChannelsList;
typedef std::map<uint32_t, std::string> StatementMap;

class Chat
{
	public:
		Chat() : statement(0), dummyPrivate(nullptr), partyName("Party"), lootName("Loot") {}
		virtual ~Chat();

		bool reload();
		bool loadFromXml();
		bool parseChannelNode(pugi::xml_node p);

		ChatChannel* createChannel(Player* player, uint16_t channelId);
		bool deleteChannel(Player* player, uint16_t channelId);
		void deletePartyChannel(Party* party);

		ChatChannel* addUserToChannel(Player* player, uint16_t channelId);
		void reOpenChannels(Player* player);
		bool removeUserFromChannel(Player* player, uint16_t channelId);
		void removeUserFromChannels(Player* player);

		bool talk(Player* player, MessageClasses type, const std::string& text, uint16_t channelId, uint32_t statementId,
			bool anonymous = false, bool fakeChat = false);

		ChatChannel* getChannel(Player* player, uint16_t channelId);
		ChatChannel* getChannelById(uint16_t channelId);

		std::string getChannelName(Player* player, uint16_t channelId);
		ChannelsList getChannelList(Player* player);

		PrivateChatChannel* getPrivateChannel(Player* player);
		bool isPrivateChannel(uint16_t cid) const { return m_privateChannels.find(cid) != m_privateChannels.end(); }

		ChannelList getPublicChannels() const;
		bool isPublicChannel(uint16_t cid) const
		{
			return cid != CHANNEL_GUILD && cid != CHANNEL_RVR && cid != CHANNEL_PARTY && !isPrivateChannel(cid);
		}

		void addRelay(ChatRelay* relay);
		void removeRelay(ChatRelay* relay);

		void relayJoin(uint32_t playerId, uint16_t channelId);
		void relayLeave(uint32_t playerId, uint16_t channelId);
		void relayTalk(uint32_t playerId, uint16_t channelId, MessageClasses type, const std::string& text);

		uint32_t statement;
		StatementMap statementMap;

	private:
		void clear();

		typedef std::map<uint16_t, ChatChannel*> NormalChannelMap;
		typedef std::map<uint32_t, ChatChannel*> LootChannelMap;
		typedef std::map<uint16_t, PrivateChatChannel*> PrivateChannelMap;
		typedef std::map<Party*, ChatChannel*> PartyChannelMap;
		typedef std::map<uint32_t, ChatChannel*> GuildChannelMap;

		NormalChannelMap m_normalChannels;
		LootChannelMap m_lootChannels;
		PrivateChannelMap m_privateChannels;
		PartyChannelMap m_partyChannels;
		GuildChannelMap m_guildChannels;

		ChatChannel* dummyPrivate;
		std::string partyName, lootName;

		std::vector<ChatRelay*> m_relays;
};

#endif // OTX_CHAT_H
