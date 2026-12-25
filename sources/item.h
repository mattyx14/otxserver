/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Item system: core logic for item creation, attributes, decay, transformation,
 * containers, and serialization.
 */

#ifndef OTX_ITEM_H
#define OTX_ITEM_H
#include "otsystem.h"

#include "thing.h"
#include "itemattributes.h"
#include "items.h"
#include "raids.h"

class Creature;
class Player;
class Container;
class Depot;
class TrashHolder;
class Mailbox;
class Teleport;
class MagicField;
class Door;
class BedItem;

enum ITEMPROPERTY
{
	BLOCKSOLID = 0,
	HASHEIGHT,
	BLOCKPROJECTILE,
	BLOCKPATH,
	ISVERTICAL,
	ISHORIZONTAL,
	MOVABLE,
	IMMOVABLEBLOCKSOLID,
	IMMOVABLEBLOCKPATH,
	IMMOVABLENOFIELDBLOCKPATH,
	NOFIELDBLOCKPATH,
	SUPPORTHANGABLE,
	FLOORCHANGEDOWN,
	FLOORCHANGEUP
};

enum TradeEvents_t
{
	ON_TRADE_TRANSFER,
	ON_TRADE_CANCEL
};

enum ItemDecayState_t
{
	DECAYING_FALSE = 0,
	DECAYING_TRUE,
	DECAYING_PENDING
};

enum AttrTypes_t
{
	ATTR_END = 0,
	ATTR_TILE_FLAGS = 3,
	ATTR_ACTION_ID = 4,
	ATTR_UNIQUE_ID = 5,
	ATTR_TEXT = 6,
	ATTR_DESC = 7,
	ATTR_TELE_DEST = 8,
	ATTR_ITEM = 9,
	ATTR_DEPOT_ID = 10,
	ATTR_RUNE_CHARGES = 12,
	ATTR_HOUSEDOORID = 14,
	ATTR_COUNT = 15,
	ATTR_DURATION = 16,
	ATTR_DECAYING_STATE = 17,
	ATTR_WRITTENDATE = 18,
	ATTR_WRITTENBY = 19,
	ATTR_SLEEPERGUID = 20,
	ATTR_SLEEPSTART = 21,
	ATTR_CHARGES = 22,
	ATTR_CONTAINER_ITEMS = 23,
	ATTR_NAME = 30,
	ATTR_PLURALNAME = 31,
	ATTR_ATTACK = 33,
	ATTR_EXTRAATTACK = 34,
	ATTR_DEFENSE = 35,
	ATTR_EXTRADEFENSE = 36,
	ATTR_ARMOR = 37,
	ATTR_ATTACKSPEED = 38,
	ATTR_HITCHANCE = 39,
	ATTR_SHOOTRANGE = 40,
	ATTR_ARTICLE = 41,
	ATTR_SCRIPTPROTECTED = 42,
	ATTR_DUALWIELD = 43,
	ATTR_CRITICALHITCHANCE = 44,
	ATTR_REDUCE_SKILL_LOSS = 45,
	ATTR_ATTRIBUTE_MAP = 128
};

enum Attr_ReadValue
{
	ATTR_READ_CONTINUE,
	ATTR_READ_ERROR,
	ATTR_READ_END
};

constexpr int NO_DECAY = -1;

#pragma pack(1)
struct TeleportDest
{
	uint16_t _x, _y;
	uint8_t _z;
};
#pragma pack()

using ItemList = std::list<Item*>;
using ItemVector = std::vector<Item*>;

class Item : virtual public Thing, public ItemAttributes
{
	public:
		static Items items;

		static Item* CreateItem(uint16_t type, uint16_t amount = 0);
		static Item* CreateItem(PropStream& propStream);

		static bool loadItem(pugi::xml_node node, Container* parent);
		static bool loadContainer(pugi::xml_node node, Container* parent);

		Item(uint16_t type, uint16_t amount = 0);
		Item(const Item& i) : Thing(), ItemAttributes(i), id(i.id), count(i.count) {}
		virtual ~Item() = default;

		virtual Item* clone() const;
		// Serial is storage identity; all other attributes must match, and active decay cannot merge.
		// Non-positive durations are equivalent; positive durations must match exactly.
		bool canStackWith(const Item& other) const;
		// Returns a detached copy with one reference, or nullptr if copying is unsafe.
		// The source is unchanged; the caller must transfer the quantity transactionally.
		// The copy has no serial. UID/UUID keys (case-insensitive), raid identity and invalid decay state are rejected.
		// An active decay becomes pending; after insertion the caller must register pending decay.
		// startDecay uses the stored duration but does not preserve the source's decay-bucket phase.
		Item* cloneStack(uint32_t count) const;
		Item* copyForHouseDelivery();
		void clearGeneratedAttributesForLoad();
		virtual void copyAttributes(Item* item);
		void makeUnique(Item* parent);

		virtual Item* getItem() { return this; }
		virtual const Item* getItem() const { return this; }

		virtual Container* getContainer() { return nullptr; }
		virtual const Container* getContainer() const { return nullptr; }

		virtual Teleport* getTeleport() { return nullptr; }
		virtual const Teleport* getTeleport() const { return nullptr; }

		virtual TrashHolder* getTrashHolder() { return nullptr; }
		virtual const TrashHolder* getTrashHolder() const { return nullptr; }

		virtual Mailbox* getMailbox() { return nullptr; }
		virtual const Mailbox* getMailbox() const { return nullptr; }

		virtual Door* getDoor() { return nullptr; }
		virtual const Door* getDoor() const { return nullptr; }

		virtual MagicField* getMagicField() { return nullptr; }
		virtual const MagicField* getMagicField() const { return nullptr; }

		virtual BedItem* getBed() { return nullptr; }
		virtual const BedItem* getBed() const { return nullptr; }

		uint16_t getID() const { return id; }
		void setID(uint16_t newid);
		uint16_t getClientID() const { return items[id].clientId; }

		static std::string getDescription(const ItemType& it, int32_t lookDistance, const Item* item = nullptr, int32_t subType = -1,
			bool addArticle = true);
		static std::string getNameDescription(const ItemType& it, const Item* item = nullptr, int32_t subType = -1, bool addArticle = true);
		static std::string getWeightDescription(double weight, bool stackable, uint32_t count = 1);
		void generateSerial();

		virtual std::string getDescription(int32_t lookDistance) const { return getDescription(items[id], lookDistance, this); }
		std::string getNameDescription() const { return getNameDescription(items[id], this); }
		std::string getWeightDescription() const
		{
			return getWeightDescription(getWeight(), items[id].stackable && items[id].showCount, count);
		}

		Player* getHoldingPlayer();
		const Player* getHoldingPlayer() const;

		virtual Attr_ReadValue readAttr(AttrTypes_t attr, PropStream& propStream);
		virtual bool unserializeAttr(PropStream& propStream);
		virtual bool serializeAttr(PropWriteStream& propWriteStream) const;
		virtual bool unserializeItemNode(FileLoader&, NODE, PropStream& propStream) { return unserializeAttr(propStream); }

		void setDuration(int32_t time) { duration = time; }
		void decreaseDuration(int32_t time);
		int32_t getDuration() const;

		void setSpecialDescription(const std::string& description) { setAttribute("description", description); }
		void resetSpecialDescription() { eraseAttribute("description"); }
		std::string getSpecialDescription() const;

		void setText(const std::string& text) { setAttribute("text", text); }
		void resetText() { eraseAttribute("text"); }
		std::string getText() const;

		void setDate(time_t date) { setAttribute("date", static_cast<int32_t>(date)); }
		void resetDate() { eraseAttribute("date"); }
		time_t getDate() const;

		void setWriter(const std::string& writer) { setAttribute("writer", writer); }
		void resetWriter() { eraseAttribute("writer"); }
		std::string getWriter() const;

		void setActionId(int32_t aid, bool callEvent = true);
		void resetActionId(bool callEvent = true);
		int32_t getActionId() const;

		void setUniqueId(int32_t uid);
		int32_t getUniqueId() const;

		void setCharges(uint16_t charges) { setAttribute("charges", charges); }
		void resetCharges() { eraseAttribute("charges"); }
		uint16_t getCharges() const;

		void setFluidType(uint16_t fluidType) { setAttribute("fluidtype", fluidType); }
		void resetFluidType() { eraseAttribute("fluidtype"); }
		uint16_t getFluidType() const;

		void setOwner(uint32_t owner) { setAttribute("owner", static_cast<int32_t>(owner)); }
		uint32_t getOwner() const;

		void setCorpseOwner(uint32_t corpseOwner) { setAttribute("corpseowner", static_cast<int32_t>(corpseOwner)); }
		uint32_t getCorpseOwner();
		void setCorpse(bool corpse) { setAttribute("corpse", corpse); }
		bool isCorpse() const
		{
			bool corpse = false;
			return getBooleanAttribute("corpse", corpse) && corpse;
		}

		void setDecaying(ItemDecayState_t state) { setAttribute("decaying", static_cast<int32_t>(state)); }
		ItemDecayState_t getDecaying() const;

		std::string getName() const;
		std::string getPluralName() const;
		std::string getArticle() const;

		bool isScriptProtected() const;
		bool isDualWield() const;

		int32_t getAttack() const;
		int32_t getReduceSkillLoss() const;
		int32_t getCriticalHitChance() const;
		int32_t getExtraAttack() const;
		int32_t getDefense() const;
		int32_t getExtraDefense() const;
		int32_t getArmor() const;
		int32_t getAttackSpeed() const;
		int32_t getHitChance() const;
		int32_t getShootRange() const;

		Ammo_t getAmmoType() const { return items[id].ammoType; }
		WeaponType_t getWeaponType() const { return items[id].weaponType; }
		int32_t getSlotPosition() const { return items[id].slotPosition; }
		int32_t getWieldPosition() const { return items[id].wieldPosition; }

		virtual double getWeight() const;
		void getLight(LightInfo& lightInfo);

		int32_t getMaxWriteLength() const { return items[id].maxTextLength; }
		int32_t getWorth() const { return count * items[id].worth; }
		virtual int32_t getThrowRange() const { return (isPickupable() ? 15 : 2); }

		bool floorChange(FloorChange_t change = CHANGE_NONE) const;
		bool forceSerialize() const { return items[id].forceSerialize || canWriteText() || isContainer() || isBed() || isDoor(); }

		bool hasIntegerAttribute(const std::string& key) const
		{
			bool ok;
			getIntegerAttribute(key, ok);
			return ok;
		}
		bool hasStringAttribute(const std::string& key) const
		{
			bool ok;
			getStringAttribute(key, ok);
			return ok;
		}
		bool hasFloatAttribute(const std::string& key) const
		{
			bool ok;
			getFloatAttribute(key, ok);
			return ok;
		}
		bool hasBooleanAttribute(const std::string& key) const
		{
			bool ok;
			getBooleanAttribute(key, ok);
			return ok;
		}

		bool hasProperty(enum ITEMPROPERTY prop) const;
		bool hasSubType() const { return items[id].hasSubType(); }
		bool hasCharges() const { return hasIntegerAttribute("charges"); }

		bool canDecay();
		virtual bool canRemove() const { return true; }
		virtual bool canTransform() const { return true; }
		bool canWriteText() const { return items[id].canWriteText; }

		virtual bool isPushable() const { return isMovable(); }
		virtual bool isBlocking(const Creature*) const { return items[id].blockSolid; }
		bool isGroundTile() const { return items[id].isGroundTile(); }
		bool isContainer() const { return items[id].isContainer(); }
		bool isSplash() const { return items[id].isSplash(); }
		bool isFluidContainer() const { return items[id].isFluidContainer(); }
		bool isDoor() const { return items[id].isDoor(); }
		bool isMagicField() const { return items[id].isMagicField(); }
		bool isTeleport() const { return items[id].isTeleport(); }
		bool isKey() const { return items[id].isKey(); }
		bool isDepot() const { return items[id].isDepot(); }
		bool isMailbox() const { return items[id].isMailbox(); }
		bool isTrashHolder() const { return items[id].isTrashHolder(); }
		bool isBed() const { return items[id].isBed(); }
		bool isRune() const { return items[id].isRune(); }
		bool isStackable() const { return items[id].stackable; }
		bool isAlwaysOnTop() const { return items[id].alwaysOnTop; }
		bool isMovable() const
		{
			bool immovable = false;
			if (getBooleanAttribute("depotbox", immovable) && immovable)
				return false;

			return items[id].movable;
		}
		bool isPickupable() const { return items[id].pickupable; }
		bool isUsable() const { return items[id].usable; }
		bool isHangable() const { return items[id].isHangable; }
		bool isRotatable() const
		{
			const ItemType& it = items[id];
			return it.rotable && it.rotateTo != 0;
		}
		bool isWeapon() const { return items[id].weaponType != WEAPON_NONE; }
		bool isReadable() const { return items[id].canReadText; }
		bool isWare() const { return items[id].wareId != 0; }
		bool isPremiumScroll() const { return items[id].premiumDays > 0; }

		bool isLoadedFromMap() const { return loadedFromMap; }
		void setLoadedFromMap(bool value) { loadedFromMap = value; }

		CombatType_t getElementType() const
		{
			const ItemType& it = items[id];
			return it.hasAbilities() ? it.getAbilities()->elementType : COMBAT_NONE;
		}
		int32_t getElementDamage() const
		{
			const ItemType& it = items[id];
			if (!it.hasAbilities())
			{
				return 0;
			}

			return it.elementDamage[it.getAbilities()->elementType];
		}

		uint16_t getItemCount() const { return count; }
		void setItemCount(uint16_t n) { count = std::max<uint16_t>(1, n); }

		uint16_t getSubType() const;
		void setSubType(uint16_t n);
		uint16_t getPersistenceCount() const { return isStackable() ? getItemCount() : getSubType(); }

		uint32_t getDefaultDuration() const { return items[id].decayTime * 1000; }
		uint32_t getNewDuration() const;
		void setDefaultDuration();

		void setDefaultSubtype();

		Raid* getRaid() { return raid; }
		void setRaid(Raid* _raid) { raid = _raid; }

		virtual void __startDecaying();
		virtual void onRemoved();
		virtual bool onTradeEvent(TradeEvents_t, Player*, Player*) { return true; }

		static uint32_t countByType(const Item* item, int32_t checkType);

		static void describeRune(const ItemType& it, std::ostringstream& s);
		static void describeWeapon(const ItemType& it, const Item* item, std::ostringstream& s, int32_t& reduceSkillLoss);
		static void describeArmor(const ItemType& it, const Item* item, std::ostringstream& s, int32_t& reduceSkillLoss);
		static void describeContainer(const ItemType& it, const Item* item, std::ostringstream& s, int32_t& reduceSkillLoss);
		static void describeKey(const ItemType& it, const Item* item, std::ostringstream& s);
		static void describeFluidContainer(const ItemType& it, int32_t subType, std::ostringstream& s);
		static void describeSplash(const ItemType& it, int32_t subType, std::ostringstream& s);
		static void describeReadable(const ItemType& it, const Item* item, int32_t lookDistance, std::ostringstream& s, bool& dot);
		static void describeWieldInfo(const ItemType& it, std::ostringstream& s);
		static void describeWeight(const ItemType& it, const Item* item, int32_t lookDistance, int32_t subType, std::ostringstream& s);
		static void describeSpecial(const ItemType& it, const Item* item, int32_t lookDistance, std::ostringstream& s);
		static void applyDynamicPlaceholders(std::string& str, const Item* item);

	protected:
		bool hasSafeStackIdentity() const;
		uint16_t id;
		uint8_t count;
		int32_t itemUid;
		int32_t duration;

		Raid* raid;
		bool loadedFromMap;
};

inline std::string Item::getName() const
{
	bool ok;
	std::string v = getStringAttribute("name", ok);
	return ok ? v : items[id].name;
}

inline std::string Item::getPluralName() const
{
	bool ok;
	std::string v = getStringAttribute("pluralname", ok);
	return ok ? v : items[id].pluralName;
}

inline std::string Item::getArticle() const
{
	bool ok;
	std::string v = getStringAttribute("article", ok);
	return ok ? v : items[id].article;
}

inline bool Item::isScriptProtected() const
{
	bool ok;
	bool v = getBooleanAttribute("scriptProtected", ok);
	if (ok)
		return v;

	v = getBooleanAttribute("scriptprotected", ok);
	return ok ? v : false;
}

inline int32_t Item::getCriticalHitChance() const
{
	bool ok;
	int32_t v = getIntegerAttribute("criticalhitchance", ok);
	return ok ? v : items[id].criticalHitChance;
}

inline int32_t Item::getAttack() const
{
	bool ok;
	int32_t v = getIntegerAttribute("attack", ok);
	return ok ? v : items[id].attack;
}

inline int32_t Item::getReduceSkillLoss() const
{
	bool ok;
	int32_t v = getIntegerAttribute("reduceskillloss", ok);
	return ok ? v : items[id].reduceSkillLoss;
}

inline int32_t Item::getExtraAttack() const
{
	bool ok;
	int32_t v = getIntegerAttribute("extraattack", ok);
	return ok ? v : items[id].extraAttack;
}

inline int32_t Item::getDefense() const
{
	bool ok;
	int32_t v = getIntegerAttribute("defense", ok);
	return ok ? v : items[id].defense;
}

inline int32_t Item::getExtraDefense() const
{
	bool ok;
	int32_t v = getIntegerAttribute("extradefense", ok);
	return ok ? v : items[id].extraDefense;
}

inline int32_t Item::getArmor() const
{
	bool ok;
	int32_t v = getIntegerAttribute("armor", ok);
	return ok ? v : items[id].armor;
}

inline int32_t Item::getAttackSpeed() const
{
	bool ok;
	int32_t v = getIntegerAttribute("attackspeed", ok);
	return ok ? v : items[id].attackSpeed;
}

inline int32_t Item::getHitChance() const
{
	bool ok;
	int32_t v = getIntegerAttribute("hitchance", ok);
	return ok ? v : items[id].hitChance;
}

inline int32_t Item::getShootRange() const
{
	bool ok;
	int32_t v = getIntegerAttribute("shootrange", ok);
	return ok ? v : items[id].shootRange;
}

inline bool Item::isDualWield() const
{
	bool ok;
	bool v = getBooleanAttribute("dualwield", ok);
	return ok ? v : items[id].dualWield;
}

inline void Item::decreaseDuration(int32_t time)
{
	duration -= time;
}

inline int32_t Item::getDuration() const
{
	return duration;
}

inline std::string Item::getSpecialDescription() const
{
	bool ok;
	std::string v = getStringAttribute("description", ok);
	return ok ? v : "";
}

inline std::string Item::getText() const
{
	bool ok;
	std::string v = getStringAttribute("text", ok);
	return ok ? v : items[id].text;
}

inline time_t Item::getDate() const
{
	bool ok;
	int32_t v = getIntegerAttribute("date", ok);
	return ok ? static_cast<time_t>(v) : items[id].date;
}

inline std::string Item::getWriter() const
{
	bool ok;
	std::string v = getStringAttribute("writer", ok);
	return ok ? v : items[id].writer;
}

inline int32_t Item::getActionId() const
{
	bool ok;
	int32_t v = getIntegerAttribute("aid", ok);
	return ok ? v : 0;
}

inline int32_t Item::getUniqueId() const
{
	bool ok;
	int32_t v = getIntegerAttribute("uid", ok);
	return ok ? v : 0;
}

inline uint16_t Item::getCharges() const
{
	bool ok;
	int32_t v = getIntegerAttribute("charges", ok);
	return (ok && v >= 0) ? static_cast<uint16_t>(v) : 0;
}

inline uint16_t Item::getFluidType() const
{
	bool ok;
	int32_t v = getIntegerAttribute("fluidtype", ok);
	return (ok && v >= 0) ? static_cast<uint16_t>(v) : 0;
}

inline uint32_t Item::getOwner() const
{
	bool ok;
	int32_t v = getIntegerAttribute("owner", ok);
	return ok ? static_cast<uint32_t>(v) : 0;
}

inline uint32_t Item::getCorpseOwner()
{
	bool ok;
	int32_t v = getIntegerAttribute("corpseowner", ok);
	return ok ? static_cast<uint32_t>(v) : 0;
}

inline ItemDecayState_t Item::getDecaying() const
{
	bool ok;
	int32_t v = getIntegerAttribute("decaying", ok);
	return ok ? static_cast<ItemDecayState_t>(v) : DECAYING_FALSE;
}

inline uint32_t Item::countByType(const Item* item, int32_t checkType)
{
	if (checkType != -1 && checkType != static_cast<int32_t>(item->getSubType()))
	{
		return 0;
	}

	return item->getItemCount();
}

#endif // OTX_ITEM_H
