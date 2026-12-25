/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Outfits system: Handles outfit definitions, loading, and management.
 * Responsible for parsing outfit data, mapping lookTypes, genders,
 * addon requirements, and applying outfit-based bonuses and effects.
 */

#ifndef OTX_OUTFIT_H
#define OTX_OUTFIT_H

#include "otsystem.h"
#include "enums.h"
#include "const.h"
#include "tools.h"

#include <unordered_map>
#include <string>
#include <vector>
#include <map>

enum AddonRequirement_t
{
	REQUIREMENT_NONE = 0,
	REQUIREMENT_FIRST,
	REQUIREMENT_SECOND,
	REQUIREMENT_BOTH,
	REQUIREMENT_ANY
};

struct Outfit
{
	Outfit()
		: requirement(REQUIREMENT_BOTH), isDefault(true), unlocked(true), enabled(true), isPremium(false), regeneration(false),
			accessLevel(0), addons(0), speed(0), attackSpeed(0), healthGain(0), healthTicks(0), manaGain(0), manaTicks(0),
			conditionSuppressions(0), outfitId(0), lookType(0)
	{
		memset(skills, 0, sizeof(skills));
		memset(skillsPercent, 0, sizeof(skillsPercent));

		memset(absorb, 0, sizeof(absorb));
		memset(reflect[REFLECT_PERCENT], 0, sizeof(reflect[REFLECT_PERCENT]));
		memset(reflect[REFLECT_CHANCE], 0, sizeof(reflect[REFLECT_CHANCE]));
	}

	AddonRequirement_t requirement;

	bool isDefault;
	bool unlocked;
	bool enabled;
	bool isPremium;
	bool regeneration;

	int16_t absorb[COMBAT_LAST + 1];
	int16_t reflect[REFLECT_LAST + 1][COMBAT_LAST + 1];

	uint16_t accessLevel;
	uint16_t addons;

	int32_t skills[SKILL_LAST + 1];
	int32_t skillsPercent[SKILL_LAST + 1];
	int32_t speed;
	int32_t attackSpeed;
	int32_t healthGain;
	int32_t healthTicks;
	int32_t manaGain;
	int32_t manaTicks;
	int32_t conditionSuppressions;

	uint32_t outfitId;
	uint32_t lookType;

	std::string name;
	std::string storageId;
	std::string storageValue;
	std::string source;

	IntegerVec groups;
	IntegerVec allowedVocations;
};

typedef std::map<uint32_t, Outfit> OutfitMap;

class Outfits
{
	public:
		struct LuaAddonAttributes
		{
			int32_t skills[SKILL_LAST + 1]{};
			int32_t skillsPercent[SKILL_LAST + 1]{};
			int32_t speed{};
			int32_t attackSpeed{};
			int32_t healthGain{};
			int32_t healthTicks{};
			int32_t manaGain{};
			int32_t manaTicks{};
			int32_t conditionSuppressions{};
			int16_t conditionSuppressionChance[32]{};
			int16_t absorb[COMBAT_LAST + 1]{};
			int16_t absorbChance[COMBAT_LAST + 1]{};
			int16_t reflect[REFLECT_LAST + 1][COMBAT_LAST + 1]{};
		};

		struct LuaAddonRegistry
		{
			std::map<uint64_t, LuaAddonAttributes> attributes;
			std::map<uint32_t, IntegerVec> allowedVocations;
		};

		void swapLuaAddonRegistry(LuaAddonRegistry& registry);

		~Outfits() = default;

		static Outfits* getInstance()
		{
			static Outfits instance;
			return &instance;
		}

		bool loadFromXml();
		bool reload();
		bool parseOutfitNode(pugi::xml_node p);

		const OutfitMap& getOutfits(uint16_t sex) { return outfitsMap[sex]; }

		bool getOutfit(uint32_t outfitId, uint16_t sex, Outfit& outfit) noexcept;
		bool getOutfit(uint32_t lookType, Outfit& outfit) noexcept;

		uint32_t getOutfitId(uint32_t lookType) noexcept;

		const Outfit* getOutfitByLookType(uint16_t sex, uint16_t lookType) noexcept;

		int16_t getOutfitAbsorb(uint32_t lookType, uint16_t sex, uint16_t addons, uint32_t vocationId, CombatType_t combat) noexcept;
		int16_t getOutfitReflect(uint32_t lookType, uint16_t sex, uint16_t addons, uint32_t vocationId, CombatType_t combat) noexcept;
		int16_t getOutfitSuppressChance(uint32_t lookType, uint16_t addons, uint32_t vocationId, uint32_t condition) noexcept;
		int32_t getOutfitAttackSpeed(uint32_t lookType, uint16_t sex, uint16_t addons, uint32_t vocationId) const;

		bool addAttributes(uint32_t playerId, uint32_t outfitId, uint16_t sex, uint16_t addons);
		bool removeAttributes(uint32_t playerId, uint32_t outfitId, uint16_t sex, uint16_t addons);
		static bool registerLuaAddonAttributes(uint32_t lookType, uint16_t addons, uint32_t vocationId,
			const LuaAddonAttributes& attributes);
		static bool hasLuaAddonAttributes(uint32_t lookType, uint16_t addons, uint32_t vocationId);
		static bool isLuaVocationAllowed(uint32_t lookType, uint32_t vocationId);

	private:
		Outfits() = default;

		std::vector<Outfit> allOutfits;
		std::map<uint16_t, OutfitMap> outfitsMap;
		std::unordered_map<uint32_t, uint32_t> lookTypeToId;
		std::map<uint64_t, LuaAddonAttributes> luaAddonAttributes;
		std::map<uint32_t, IntegerVec> luaAllowedVocations;
		const LuaAddonAttributes* getLuaAddonAttributes(uint32_t lookType, uint16_t addons, uint32_t vocationId) const;
		bool applyLuaAddonAttributes(Player* player, uint32_t lookType, uint16_t addons);
		bool removeLuaAddonAttributes(Player* player, uint32_t lookType, uint16_t addons);
};

#endif // OTX_OUTFIT_H
