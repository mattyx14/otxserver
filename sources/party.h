/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Modernized party system with dynamic vocation detection,
 * optimized icon dispatching, shared experience validation,
 * and extended compatibility for custom vocations and roles.
 */

#ifndef OTX_PARTY_H
#define OTX_PARTY_H

#include "player.h"
#include <map>
#include <vector>
#include <algorithm>     // std::find
#include <unordered_set> // for vocationsPresent

typedef std::vector<Player*> PlayerVector;

class Creature;
class Player;

class Party
{
	public:
		Party(Player* _leader);
		virtual ~Party() {}

		// Leader access
		Player* getLeader() const { return leader; }
		void setLeader(Player* _leader) { leader = _leader; }

		// Members
		PlayerVector getMembers() { return memberList; }

		// Core management
		bool passLeadership(Player* player);
		void disband();
		bool canDisband() { return memberList.empty() && inviteList.empty(); }

		// Invitations
		bool invitePlayer(Player* player);
		void revokeInvitation(Player* player);
		bool removeInvite(Player* player);
		bool join(Player* player);
		bool leave(Player* player);

		// Icons
		void updateAllIcons();
		void updateIcons(Player* player);

		// Messaging
		void broadcastMessage(MessageClasses messageClass, const std::string& text, bool sendToInvitations = false);

		// Shared experience
		void shareExperience(double experience, Creature* target, bool multiplied);
		bool setSharedExperience(Player* player, bool _sharedExpActive);
		bool isSharedExperienceActive() const { return sharedExpActive; }
		bool isSharedExperienceEnabled() const { return sharedExpEnabled; }
		bool canUseSharedExperience(const Player* player, uint32_t highestLevel = 0) const;
		void updateSharedExperience();
		void updateExperienceMult();

		// Points tracking
		void addPlayerHealedMember(Player* player, uint32_t points);
		void addPlayerDamageMonster(Player* player, uint32_t points);
		void clearPlayerPoints(Player* player);

		// Checks
		bool isPlayerMember(const Player* player, bool result = false) const;
		bool isPlayerInvited(const Player* player, bool result = false) const;
		bool canOpenCorpse(uint32_t ownerId);

	protected:
		bool canEnableSharedExperience();

		PlayerVector memberList;
		PlayerVector inviteList;

		Player* leader;
		bool sharedExpActive;
		bool sharedExpEnabled;
		double currentExpMultiplier;

		struct CountBlock_t
		{
			int32_t totalHeal;
			int32_t totalDamage;
			int64_t ticks;

			CountBlock_t(int32_t heal, int32_t damage)
			{
				ticks = OTSYS_TIME();
				totalDamage = damage;
				totalHeal = heal;
			}

			CountBlock_t()
			{
				ticks = 0;
				totalHeal = 0;
				totalDamage = 0;
			}
		};

		typedef std::map<uint32_t, CountBlock_t> CountMap;
		CountMap pointMap;
};

#endif // OTX_PARTY_H
