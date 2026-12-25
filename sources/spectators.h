/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Spectators: Handles spectator management, stream viewers, authentication,
 * private chat interaction, and forwarding of gameplay events.
 */

#ifndef OTX_SPECTATORS_H
#define OTX_SPECTATORS_H

#include <map>
#include <string>
#include <vector>
#include <unordered_map>

#include "otsystem.h"
#include "enums.h"
#include "protocolgame.h"

class Creature;
class Player;
class House;
class Container;
class Tile;
class Quest;

using SpectatorList = std::map<ProtocolGame*, std::pair<std::string, bool>>;
using DataList = std::map<std::string, uint32_t>;

enum CastBonusMode
{
	CAST_BONUS_EXPERIENCE,
	CAST_BONUS_LOOT
};

struct CastRewardsConfig
{
	bool enabled = true;
	uint32_t viewerBlockSize = 10;
	uint32_t bonusPercentPerBlock = 10;
	uint32_t maxBonusBlocks = 5;
	uint32_t accountMinimumPlayerLevel = 20;
};

struct CastViewerRewardState
{
	uint32_t accountId = 0;
	uint32_t ip = 0;
	uint32_t level = 0;
	bool eligible = false;
};

class Spectators
{
	public:
		static CastRewardsConfig rewardsConfig;
		static bool parseRewardsConfig(pugi::xml_node node);

		explicit Spectators(ProtocolGame_ptr client)
			: owner(client), id(0), password(""), broadcast(false), auth(false), broadcast_time(OTSYS_TIME())
		{
			registerSpectators(this);
		}

		~Spectators();

		static Spectators* findBySpectator(ProtocolGame* spectator);
		static void registerSpectators(Spectators* spec);
		static void unregisterSpectators(Spectators* spec);

		void clear(bool full)
		{
			while (!spectators.empty())
			{
				auto it = spectators.begin();
				ProtocolGame* client = it->first;

				if (!client)
				{
					spectators.erase(it);
					continue;
				}

				if (!client->twatchername.empty())
					client->parseTelescopeBack(true);
				else
					client->disconnect();

				it = spectators.find(client);
				if (it != spectators.end())
					spectators.erase(it);
			}

			mutes.clear();
			rewardStates.clear();

			id = 0;

			if (!full)
				return;

			bans.clear();
			password.clear();
			broadcast = false;
			auth = false;
			broadcast_time = 0;
		}

		bool check(const std::string& _password);
		void handle(ProtocolGame* client, const std::string& text, uint16_t channelId);
		void sendLook(ProtocolGame* client, const Position& pos, uint16_t spriteId, int16_t stackpos);
		void chat(uint16_t channelId);

		StringVec list() const
		{
			StringVec t;
			for (auto it = spectators.begin(); it != spectators.end(); ++it)
				t.push_back(it->second.first);

			return t;
		}

		void kick(StringVec list);
		StringVec muteList() const { return mutes; }
		void mute(StringVec _mutes) { mutes = _mutes; }
		DataList banList() const { return bans; }
		void ban(StringVec _bans);

		bool banned(uint32_t ip) const
		{
			for (auto it = bans.begin(); it != bans.end(); ++it)
			{
				if (it->second == ip)
					return true;
			}

			return false;
		}

		ProtocolGame_ptr getOwner() const { return owner; }
		void setOwner(ProtocolGame_ptr client) { owner = client; }
		void resetOwner() { owner.reset(); }

		std::string getPassword() const { return password; }
		void setPassword(const std::string& value) { password = value; }

		bool isBroadcasting() const { return broadcast; }
		void setBroadcast(bool value) { broadcast = value; }

		bool isAuth() const { return auth; }
		void setAuth(bool value) { auth = value; }

		CastBonusMode getBonusMode() const { return bonusMode; }
		void setBonusMode(CastBonusMode value) { bonusMode = value; }
		const char* getBonusModeName() const;
		static bool parseBonusMode(const std::string& value, CastBonusMode& mode);
		bool setBonusMode(const std::string& value);

		void addSpectator(ProtocolGame* client, std::string name = "", bool spy = false);
		void removeSpectator(ProtocolGame* client, bool spy = false);
		void updateViewerCount();
		uint32_t getValidViewerCount() const;
		double getOwnerExperienceMultiplier() const;
		double getOwnerLootMultiplier() const;

		int64_t getBroadcastTime() const { return OTSYS_TIME() - broadcast_time; }

		uint32_t getIP() const
		{
			if (!owner)
				return 0;

			return owner->getIP();
		}

		bool logout(bool displayEffect, bool forceLogout)
		{
			if (!owner)
				return true;

			return owner->logout(displayEffect, forceLogout);
		}

		void disconnect()
		{
			if (owner)
				owner->disconnect();
		}

	private:
		friend class Player;

		SpectatorList spectators;
		StringVec mutes;
		DataList bans;
		std::unordered_map<ProtocolGame*, CastViewerRewardState> rewardStates;

		ProtocolGame_ptr owner;
		uint32_t id;
		std::string password;
		bool broadcast;
		bool auth;
		CastBonusMode bonusMode = CAST_BONUS_EXPERIENCE;
		int64_t broadcast_time;

		bool canSee(const Position& pos) const
		{
			if (!owner)
				return false;

			return owner->canSee(pos);
		}

		void sendChannelMessage(std::string author, std::string text, MessageClasses type, uint16_t channel, bool fakeChat = false,
			uint32_t ip = 0);

		void sendClosePrivate(uint16_t channelId);
		void sendCreatePrivateChannel(uint16_t channelId, const std::string& channelName);

		void sendChannelsDialog(const ChannelsList& channels)
		{
			if (!owner)
				return;

			owner->sendChannelsDialog(channels);
		}

		void sendChannel(uint16_t channelId, const std::string& channelName)
		{
			if (!owner)
				return;

			owner->sendChannel(channelId, channelName);
			for (auto it = spectators.begin(); it != spectators.end(); ++it)
				it->first->sendChannel(channelId, channelName);
		}

		void sendOpenPrivateChannel(const std::string& receiver)
		{
			if (!owner)
				return;

			owner->sendOpenPrivateChannel(receiver);
			for (auto it = spectators.begin(); it != spectators.end(); ++it)
				it->first->sendOpenPrivateChannel(receiver);
		}

		void sendIcons(int32_t icons)
		{
			if (!owner)
				return;

			owner->sendIcons(icons);
			for (auto it = spectators.begin(); it != spectators.end(); ++it)
				it->first->sendIcons(icons);
		}

		void sendFYIBox(const std::string& message)
		{
			if (!owner)
				return;

			owner->sendFYIBox(message);
		}
#ifdef __EXTENDED_DISTANCE_SHOOT__
		void sendDistanceShoot(const Position& from, const Position& to, uint16_t type)
		{
			if (!owner)
				return;

			owner->sendDistanceShoot(from, to, type);
			for (auto it = spectators.begin(); it != spectators.end(); ++it)
				it->first->sendDistanceShoot(from, to, type);
		}
#else
		void sendDistanceShoot(const Position& from, const Position& to, uint8_t type)
		{
			if (!owner)
				return;

			owner->sendDistanceShoot(from, to, type);
			for (auto it = spectators.begin(); it != spectators.end(); ++it)
				it->first->sendDistanceShoot(from, to, type);
		}
#endif

#ifdef __EXTENDED_MAGIC_EFFECTS__
		void sendMagicEffect(const Position& pos, uint16_t type)
		{
			if (!owner)
				return;

			owner->sendMagicEffect(pos, type);
			for (auto it = spectators.begin(); it != spectators.end(); ++it)
				it->first->sendMagicEffect(pos, type);
		}
#else
		void sendMagicEffect(const Position& pos, uint8_t type)
		{
			if (!owner)
				return;

			owner->sendMagicEffect(pos, type);
			for (auto it = spectators.begin(); it != spectators.end(); ++it)
				it->first->sendMagicEffect(pos, type);
		}
#endif

		void sendAnimatedText(const Position& pos, uint8_t color, const std::string& text)
		{
			if (!owner)
				return;

			owner->sendAnimatedText(pos, color, text);
			for (auto it = spectators.begin(); it != spectators.end(); ++it)
				it->first->sendAnimatedText(pos, color, text);
		}

		void sendCreatureHealth(const Creature* creature)
		{
			if (!owner)
				return;

			owner->sendCreatureHealth(creature);
			for (auto it = spectators.begin(); it != spectators.end(); ++it)
				it->first->sendCreatureHealth(creature);
		}

		void sendSkills()
		{
			if (!owner)
				return;

			owner->sendSkills();
			for (auto it = spectators.begin(); it != spectators.end(); ++it)
				it->first->sendSkills();
		}

		void sendPing()
		{
			if (!owner)
				return;

			owner->sendPing();
			for (auto it = spectators.begin(); it != spectators.end(); ++it)
				it->first->sendPing();
		}

		void sendCreatureTurn(const Creature* creature, int16_t stackpos)
		{
			if (!owner)
				return;

			owner->sendCreatureTurn(creature, stackpos);
			for (auto it = spectators.begin(); it != spectators.end(); ++it)
				it->first->sendCreatureTurn(creature, stackpos);
		}

		void sendCreatureSay(const Creature* creature, MessageClasses type, const std::string& text, Position* pos, uint32_t statementId,
			bool fakeChat = false);

		void sendCreatureChannelSay(const Creature* creature, MessageClasses type, const std::string& text, uint16_t channelId,
			uint32_t statementId, bool fakeChat = false);

		void sendCancel(const std::string& message)
		{
			if (!owner)
				return;

			owner->sendCancel(message);
			for (auto it = spectators.begin(); it != spectators.end(); ++it)
				it->first->sendCancel(message);
		}

		void sendCancelWalk()
		{
			if (!owner)
				return;

			owner->sendCancelWalk();
			for (auto it = spectators.begin(); it != spectators.end(); ++it)
				it->first->sendCancelWalk();
		}

		void sendChangeSpeed(const Creature* creature, uint32_t speed)
		{
			if (!owner)
				return;

			owner->sendChangeSpeed(creature, speed);
			for (auto it = spectators.begin(); it != spectators.end(); ++it)
				it->first->sendChangeSpeed(creature, speed);
		}

		void sendProgressbar(const Creature* creature, uint32_t duration, bool ltr = true)
		{
			if (!owner)
				return;

			owner->sendProgressbar(creature, duration, ltr);
			for (auto it = spectators.begin(); it != spectators.end(); ++it)
				it->first->sendProgressbar(creature, duration, ltr);
		}

		void sendCancelTarget()
		{
			if (!owner)
				return;

			owner->sendCancelTarget();
			for (auto it = spectators.begin(); it != spectators.end(); ++it)
				it->first->sendCancelTarget();
		}

		void sendCreatureOutfit(const Creature* creature, const Outfit_t& outfit)
		{
			if (!owner)
				return;

			owner->sendCreatureOutfit(creature, outfit);
			for (auto it = spectators.begin(); it != spectators.end(); ++it)
				it->first->sendCreatureOutfit(creature, outfit);
		}

		void sendStats()
		{
			if (!owner)
				return;

			owner->sendStats();
			for (auto it = spectators.begin(); it != spectators.end(); ++it)
				it->first->sendStats();
		}

		void sendTextMessage(MessageClasses mclass, const std::string& message)
		{
			if (!owner)
				return;

			owner->sendTextMessage(mclass, message);
			for (auto it = spectators.begin(); it != spectators.end(); ++it)
				it->first->sendTextMessage(mclass, message);
		}

		void sendStatsMessage(MessageClasses mclass, const std::string& message, Position pos, MessageDetails* details = nullptr)
		{
			if (!owner)
				return;

			owner->sendStatsMessage(mclass, message, pos, details);
			for (auto it = spectators.begin(); it != spectators.end(); ++it)
				it->first->sendStatsMessage(mclass, message, pos, details);
		}

		void sendReLoginWindow()
		{
			if (!owner)
				return;

			owner->sendReLoginWindow();
			clear(true); // smooth disconnect
		}

		void sendTutorial(uint8_t tutorialId)
		{
			if (!owner)
				return;

			owner->sendTutorial(tutorialId);
		}

		void sendAddMarker(const Position& pos, MapMarks_t markType, const std::string& desc)
		{
			if (!owner)
				return;

			owner->sendAddMarker(pos, markType, desc);
		}

		void sendExtendedOpcode(uint8_t opcode, const std::string& buffer)
		{
			if (!owner)
				return;

			owner->sendExtendedOpcode(opcode, buffer);
		}

		void sendRuleViolationsChannel(uint16_t channelId)
		{
			if (!owner)
				return;

			owner->sendRuleViolationsChannel(channelId);
		}

		void sendRemoveReport(const std::string& name)
		{
			if (!owner)
				return;

			owner->sendRemoveReport(name);
		}

		void sendLockRuleViolation()
		{
			if (!owner)
				return;

			owner->sendLockRuleViolation();
		}

		void sendRuleViolationCancel(const std::string& name)
		{
			if (!owner)
				return;

			owner->sendRuleViolationCancel(name);
		}

		void sendCreatureSkull(const Creature* creature)
		{
			if (!owner)
				return;

			owner->sendCreatureSkull(creature);
			for (auto it = spectators.begin(); it != spectators.end(); ++it)
				it->first->sendCreatureSkull(creature);
		}

		void sendCreatureShield(const Creature* creature)
		{
			if (!owner)
				return;

			owner->sendCreatureShield(creature);
			for (auto it = spectators.begin(); it != spectators.end(); ++it)
				it->first->sendCreatureShield(creature);
		}

		void sendCreatureEmblem(const Creature* creature)
		{
			if (!owner)
				return;

			owner->sendCreatureEmblem(creature);
			for (auto it = spectators.begin(); it != spectators.end(); ++it)
				it->first->sendCreatureEmblem(creature);
		}

		void sendCreatureWalkthrough(const Creature* creature, bool walkthrough)
		{
			if (!owner)
				return;

			owner->sendCreatureWalkthrough(creature, walkthrough);
			for (auto it = spectators.begin(); it != spectators.end(); ++it)
				it->first->sendCreatureWalkthrough(creature, walkthrough);
		}

		void sendShop(Npc* npc, const ShopInfoList& shop)
		{
			if (!owner)
				return;

			owner->sendShop(npc, shop);
		}

		void sendCloseShop()
		{
			if (!owner)
				return;

			owner->sendCloseShop();
		}

		void sendGoods(const ShopInfoList& shop)
		{
			if (!owner)
				return;

			owner->sendGoods(shop);
		}

		void sendTradeItemRequest(const Player* player, const Item* item, bool ack)
		{
			if (!owner)
				return;

			owner->sendTradeItemRequest(player, item, ack);
		}

		void sendCloseTrade()
		{
			if (!owner)
				return;

			owner->sendCloseTrade();
		}

		void sendTextWindow(uint32_t windowTextId, Item* item, uint16_t maxLen, bool canWrite)
		{
			if (!owner)
				return;

			owner->sendTextWindow(windowTextId, item, maxLen, canWrite);
		}

		void sendHouseWindow(uint32_t windowTextId, House* house, uint32_t listId, const std::string& text)
		{
			if (!owner)
				return;

			owner->sendHouseWindow(windowTextId, house, listId, text);
		}

		void sendOutfitWindow()
		{
			if (!owner)
				return;

			owner->sendOutfitWindow();
		}

		void sendQuests()
		{
			if (!owner)
				return;

			owner->sendQuests();
		}

		void sendQuestInfo(Quest* quest)
		{
			if (!owner)
				return;

			owner->sendQuestInfo(quest);
		}

		void sendVIPLogIn(uint32_t guid)
		{
			if (owner)
				owner->sendVIPLogIn(guid);
		}

		void sendVIPLogOut(uint32_t guid)
		{
			if (owner)
				owner->sendVIPLogOut(guid);
		}

		void sendVIP(uint32_t guid, const std::string& name, bool isOnline)
		{
			if (owner)
				owner->sendVIP(guid, name, isOnline);
		}

		void sendCreatureLight(const Creature* creature)
		{
			if (!owner)
				return;

			owner->sendCreatureLight(creature);
			for (auto it = spectators.begin(); it != spectators.end(); ++it)
				it->first->sendCreatureLight(creature);
		}

		void sendWorldLight(const LightInfo& lightInfo)
		{
			if (!owner)
				return;

			owner->sendWorldLight(lightInfo);
			for (auto it = spectators.begin(); it != spectators.end(); ++it)
				it->first->sendWorldLight(lightInfo);
		}

		void sendCreatureSquare(const Creature* creature, uint8_t color)
		{
			if (!owner)
				return;

			owner->sendCreatureSquare(creature, color);
			for (auto it = spectators.begin(); it != spectators.end(); ++it)
				it->first->sendCreatureSquare(creature, color);
		}

		void sendAddTileItem(const Tile* tile, const Position& pos, uint32_t stackpos, const Item* item)
		{
			if (!owner)
				return;

			owner->sendAddTileItem(tile, pos, stackpos, item);
			for (auto it = spectators.begin(); it != spectators.end(); ++it)
				it->first->sendAddTileItem(tile, pos, stackpos, item);
		}

		void sendUpdateTileItem(const Tile* tile, const Position& pos, uint32_t stackpos, const Item* item)
		{
			if (!owner)
				return;

			owner->sendUpdateTileItem(tile, pos, stackpos, item);
			for (auto it = spectators.begin(); it != spectators.end(); ++it)
				it->first->sendUpdateTileItem(tile, pos, stackpos, item);
		}

		void sendRemoveTileItem(const Tile* tile, const Position& pos, uint32_t stackpos)
		{
			if (!owner)
				return;

			owner->sendRemoveTileItem(tile, pos, stackpos);
			for (auto it = spectators.begin(); it != spectators.end(); ++it)
				it->first->sendRemoveTileItem(tile, pos, stackpos);
		}

		void sendUpdateTile(const Tile* tile, const Position& pos)
		{
			if (!owner)
				return;

			owner->sendUpdateTile(tile, pos);
			for (auto it = spectators.begin(); it != spectators.end(); ++it)
				it->first->sendUpdateTile(tile, pos);
		}

		void sendAddCreature(const Creature* creature, const Position& pos, uint32_t stackpos)
		{
			if (!owner)
				return;

			owner->sendAddCreature(creature, pos, stackpos);
			for (auto it = spectators.begin(); it != spectators.end(); ++it)
				it->first->sendAddCreature(creature, pos, stackpos);
		}

		void sendRemoveCreature(const Creature* creature, const Position& pos, uint32_t stackpos)
		{
			if (!owner)
				return;

			owner->sendRemoveCreature(creature, pos, stackpos);
			for (auto it = spectators.begin(); it != spectators.end(); ++it)
				it->first->sendRemoveCreature(creature, pos, stackpos);
		}

		void sendMoveCreature(const Creature* creature, const Tile* newTile, const Position& newPos, uint32_t newStackPos,
			const Tile* oldTile, const Position& oldPos, uint32_t oldStackpos, bool teleport)
		{
			if (!owner)
				return;

			owner->sendMoveCreature(creature, newTile, newPos, newStackPos, oldTile, oldPos, oldStackpos, teleport);
			for (auto it = spectators.begin(); it != spectators.end(); ++it)
				it->first->sendMoveCreature(creature, newTile, newPos, newStackPos, oldTile, oldPos, oldStackpos, teleport);
		}

		void sendAddContainerItem(uint8_t cid, const Item* item)
		{
			if (!owner)
				return;

			owner->sendAddContainerItem(cid, item);
			for (auto it = spectators.begin(); it != spectators.end(); ++it)
				it->first->sendAddContainerItem(cid, item);
		}

		void sendUpdateContainerItem(uint8_t cid, uint8_t slot, const Item* item)
		{
			if (!owner)
				return;

			owner->sendUpdateContainerItem(cid, slot, item);
			for (auto it = spectators.begin(); it != spectators.end(); ++it)
				it->first->sendUpdateContainerItem(cid, slot, item);
		}

		void sendRemoveContainerItem(uint8_t cid, uint8_t slot)
		{
			if (!owner)
				return;

			owner->sendRemoveContainerItem(cid, slot);
			for (auto it = spectators.begin(); it != spectators.end(); ++it)
				it->first->sendRemoveContainerItem(cid, slot);
		}

		void sendContainer(uint32_t cid, const Container* container, bool hasParent)
		{
			if (!owner)
				return;

			owner->sendContainer(cid, container, hasParent);
			for (auto it = spectators.begin(); it != spectators.end(); ++it)
				it->first->sendContainer(cid, container, hasParent);
		}

		void sendCloseContainer(uint32_t cid)
		{
			if (!owner)
				return;

			owner->sendCloseContainer(cid);
			for (auto it = spectators.begin(); it != spectators.end(); ++it)
				it->first->sendCloseContainer(cid);
		}

		void sendAddInventoryItem(slots_t slot, const Item* item)
		{
			if (!owner)
				return;

			owner->sendAddInventoryItem(slot, item);
			for (auto it = spectators.begin(); it != spectators.end(); ++it)
				it->first->sendAddInventoryItem(slot, item);
		}

		void sendUpdateInventoryItem(slots_t slot, const Item* item)
		{
			if (!owner)
				return;

			owner->sendUpdateInventoryItem(slot, item);
			for (auto it = spectators.begin(); it != spectators.end(); ++it)
				it->first->sendUpdateInventoryItem(slot, item);
		}

		void sendRemoveInventoryItem(slots_t slot)
		{
			if (!owner)
				return;

			owner->sendRemoveInventoryItem(slot);
			for (auto it = spectators.begin(); it != spectators.end(); ++it)
				it->first->sendRemoveInventoryItem(slot);
		}

		void sendCastList()
		{
			if (owner)
				owner->sendCastList();
		}

		static std::map<ProtocolGame*, Spectators*> s_registry;
};
#endif // OTX_SPECTATORS_H
