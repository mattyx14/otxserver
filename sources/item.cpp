/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Item system: core logic for item creation, attributes, decay, transformation,
 * containers, and serialization.
 */

#include "otpch.h"

#include "item.h"
#include "container.h"
#include "depot.h"
#include "teleport.h"
#include "trashholder.h"
#include "mailbox.h"
#include "luascript.h"
#include "combat.h"
#include "house.h"
#include "beds.h"
#include "actions.h"
#include "configmanager.h"
#include "game.h"
#include "movement.h"
#include <typeinfo>

extern Game g_game;
extern ConfigManager g_config;
extern MoveEvents* g_moveEvents;

static std::mt19937 itemRng(std::random_device{}());

Items Item::items;

static std::string normalizeAttrKey(const std::string& key)
{
	std::string l;
	l.reserve(key.size());
	for (char c : key)
		l += std::tolower(c);

	if (l == "attackspeed")
		return "attackSpeed";

	if (l == "hitchance")
		return "hitChance";

	if (l == "criticalhitchance")
		return "criticalHitChance";

	if (l == "reduceskillloss")
		return "reduceSkillLoss";

	if (l == "extradefense")
		return "extraDefense";

	if (l == "extraattack")
		return "extraAttack";

	if (l == "pluralname")
		return "pluralName";

	if (l == "scriptprotected")
		return "scriptProtected";

	if (l == "dualwield")
		return "dualWield";

	return key;
}

static const char* getFluidName(uint16_t fluidType)
{
	switch (fluidType)
	{
		case FLUID_WATER:
			return "water";
		case FLUID_BLOOD:
			return "blood";
		case FLUID_BEER:
			return "beer";
		case FLUID_SLIME:
			return "slime";
		case FLUID_LEMONADE:
			return "lemonade";
		case FLUID_MILK:
			return "milk";
		case FLUID_MANA:
			return "manafluid";
		case FLUID_LIFE:
			return "lifefluid";
		case FLUID_OIL:
			return "oil";
		case FLUID_URINE:
			return "urine";
		case FLUID_COCONUTMILK:
			return "coconut milk";
		case FLUID_WINE:
			return "wine";
		case FLUID_MUD:
			return "mud";
		case FLUID_FRUITJUICE:
			return "fruit juice";
		case FLUID_LAVA:
			return "lava";
		case FLUID_RUM:
			return "rum";
		case FLUID_SWAMP:
			return "swamp";
		case FLUID_TEA:
			return "tea";
		case FLUID_MEAD:
			return "mead";
		default:
			return "unknown";
	}
}

Item* Item::CreateItem(uint16_t type, uint16_t amount)
{
	const ItemType& it = Item::items[type];
	if (it.group == ITEM_GROUP_DEPRECATED)
	{
		std::clog << "[Error - Item::CreateItem] Item " << it.id << " has been declared as deprecated" << std::endl;
		return nullptr;
	}

	if (!it.id)
	{
		return nullptr;
	}

	Item* newItem = nullptr;
	if (it.isDepot())
	{
		newItem = new Depot(type);
	}
	else if (it.isContainer())
	{
		newItem = new Container(type);
	}
	else if (it.isTeleport())
	{
		newItem = new Teleport(type);
	}
	else if (it.isMagicField())
	{
		newItem = new MagicField(type);
	}
	else if (it.isDoor())
	{
		newItem = new Door(type);
	}
	else if (it.isTrashHolder())
	{
		newItem = new TrashHolder(type, it.magicEffect);
	}
	else if (it.isMailbox())
	{
		newItem = new Mailbox(type);
	}
	else if (it.isBed())
	{
		newItem = new BedItem(type);
	}
	else if (it.id >= 2210 && it.id <= 2212)
	{
		newItem = new Item(type - 3, amount);
	}
	else if (it.id == 2215 || it.id == 2216)
	{
		newItem = new Item(type - 2, amount);
	}
	else if (it.id >= 2202 && it.id <= 2206)
	{
		newItem = new Item(type - 37, amount);
	}
	else if (it.id == 2640)
	{
		newItem = new Item(6132, amount);
	}
	else if (it.id == 6301)
	{
		newItem = new Item(6300, amount);
	}
	else
	{
		newItem = new Item(type, amount);
	}

	newItem->addRef();
	return newItem;
}

Item* Item::CreateItem(PropStream& propStream)
{
	uint16_t type;
	if (!propStream.getShort(type))
	{
		return nullptr;
	}

	return Item::CreateItem(items.getRandomizedItem(type), 0);
}

bool Item::loadItem(pugi::xml_node node, Container* parent)
{
	if (std::strcmp(node.name(), "item") == 0)
	{
		return false;
	}

	int32_t intValue;
	std::string strValue;

	Item* item = nullptr;
	if (readXMLInteger(node, "id", intValue))
	{
		item = Item::CreateItem(intValue);
	}

	if (!item)
	{
		return false;
	}

	if (readXMLString(node, "attributes", strValue))
	{
		StringVec attr = explodeString(strValue, ";");
		for (auto& entry : attr)
		{
			StringVec v = explodeString(entry, ",");
			if (v.size() < 2)
			{
				continue;
			}

			std::string key = normalizeAttrKey(v[0]);
			if (atoi(v[1].c_str()) || v[1] == "0")
			{
				item->setAttribute(key.c_str(), atoi(v[1].c_str()));
			}
			else
			{
				item->setAttribute(key.c_str(), v[1]);
			}
		}
	}

	if (readXMLInteger(node, "subtype", intValue) || readXMLInteger(node, "subType", intValue))
	{
		item->setSubType(intValue);
	}

	if (readXMLInteger(node, "actionId", intValue) || readXMLInteger(node, "actionid", intValue) || readXMLInteger(node, "aid", intValue))
	{
		item->setActionId(intValue);
	}

	if (readXMLInteger(node, "uniqueId", intValue) || readXMLInteger(node, "uniqueid", intValue) || readXMLInteger(node, "uid", intValue))
	{
		item->setUniqueId(intValue);
	}

	if (readXMLString(node, "text", strValue))
	{
		item->setText(strValue);
	}

	if (item->getContainer())
	{
		loadContainer(node, item->getContainer());
	}

	if (parent)
	{
		parent->addItem(item);
	}

	return true;
}

bool Item::loadContainer(pugi::xml_node parentNode, Container* parent)
{
	for (pugi::xml_node node = parentNode.first_child(); node; node = node.next_sibling())
	{
		if (node.type() != pugi::node_element)
		{
			continue;
		}

		if (std::strcmp(node.name(), "item") == 0 && !loadItem(node, parent))
		{
			return false;
		}
	}

	return true;
}

Item::Item(uint16_t type, uint16_t amount) : ItemAttributes(), id(type)
{
	duration = 0;
	raid = nullptr;
	loadedFromMap = false;

	setItemCount(1);
	setDefaultDuration();
	itemUid = -1;

	const ItemType& it = items[type];
	if (it.isFluidContainer() || it.isSplash())
	{
		setFluidType(amount);
	}
	else if (it.stackable)
	{
		if (amount)
		{
			setItemCount(amount);
		}
		else if (it.charges)
		{
			setItemCount(it.charges);
		}
	}
	else if (it.charges)
	{
		setCharges(amount ? amount : it.charges);
	}

	auto roll = [&](int min, int max)
	{
		std::uniform_int_distribution<int> dist(min, max);
		return dist(itemRng);
	};

	if (it.armorRndMin > 0 && it.armorRndMax > it.armorRndMin)
	{
		setAttribute("armor", roll(it.armorRndMin, it.armorRndMax));
	}

	if (it.defenseRndMin > 0 && it.defenseRndMax > it.defenseRndMin)
	{
		setAttribute("defense", roll(it.defenseRndMin, it.defenseRndMax));
	}

	if (it.extraDefenseRndMin > 0 && it.extraDefenseRndMax > it.extraDefenseRndMin)
	{
		std::uniform_int_distribution<int> chanceDist(0, 100);
		if (it.extraDefenseChance == 0 || (it.extraDefenseChance >= chanceDist(itemRng)))
		{
			setAttribute("extraDefense", roll(it.extraDefenseRndMin, it.extraDefenseRndMax));
		}
	}

	if (it.attackRndMin > 0 && it.attackRndMax > it.attackRndMin)
	{
		setAttribute("attack", roll(it.attackRndMin, it.attackRndMax));
	}

	if (it.extraAttackRndMin > 0 && it.extraAttackRndMax > it.extraAttackRndMin)
	{
		std::uniform_int_distribution<int> chanceDist(0, 100);
		if (it.extraAttackChance == 0 || (it.extraAttackChance >= chanceDist(itemRng)))
		{
			setAttribute("extraAttack", roll(it.extraAttackRndMin, it.extraAttackRndMax));
		}
	}

	if (it.attackSpeedRndMin > 0 && it.attackSpeedRndMax > it.attackSpeedRndMin)
	{
		std::uniform_int_distribution<int> chanceDist(0, 100);
		if (it.attackSpeedChance == 0 || (it.attackSpeedChance >= chanceDist(itemRng)))
		{
			setAttribute("attackSpeed", roll(it.attackSpeedRndMin, it.attackSpeedRndMax));
		}
	}
}

Item* Item::clone() const
{
	Item* tmp = Item::CreateItem(id, count);
	if (!tmp)
	{
		return nullptr;
	}

	if (!attributes || attributes->empty())
	{
		return tmp;
	}

	tmp->createAttributes();
	*tmp->attributes = *attributes;
	tmp->eraseAttribute("uid");
	return tmp;
}

bool Item::hasSafeStackIdentity() const
{
	return typeid(*this) == typeid(Item) && isStackable() && count > 0 && count <= 100 && itemUid == -1 &&
		!raid && hasSafeStackAttributes();
}

bool Item::canStackWith(const Item& other) const
{
	return this != &other && id == other.id && hasSafeStackIdentity() && other.hasSafeStackIdentity() &&
		loadedFromMap == other.loadedFromMap && getDecaying() == DECAYING_FALSE && other.getDecaying() == DECAYING_FALSE &&
		(duration == other.duration || (duration <= 0 && other.duration <= 0)) && hasEqualAttributes(other);
}

Item* Item::cloneStack(uint32_t stackCount) const
{
	if (!hasSafeStackIdentity() || stackCount == 0 || stackCount > count)
		return nullptr;

	std::unique_ptr<Item, HouseDeliveryItemDeleter> copy(Item::CreateItem(id, static_cast<uint16_t>(stackCount)));
	if (!copy || typeid(*copy) != typeid(Item) || copy->getID() != id)
		return nullptr;

	if (attributes)
		copy->attributes = std::make_unique<AttributeMap>(*attributes);
	else
		copy->attributes.reset();

	copy->eraseAttribute("serial");
	copy->count = static_cast<uint8_t>(stackCount);
	copy->duration = duration;
	copy->loadedFromMap = loadedFromMap;
	if (getDecaying() == DECAYING_TRUE)
		copy->setDecaying(DECAYING_PENDING);
	return copy.release();
}

Item* Item::copyForHouseDelivery()
{
	Container* container = getContainer();
	if (!isMovable() || !isPickupable() || isLoadedFromMap() || isScriptProtected() || getUniqueId() || getActionId() || isGroundTile() ||
		getDoor() || getBed() || isTeleport() || isMagicField() || getTrashHolder() || getMailbox() ||
		(container && container->getDepot()) || getRaid() || !canRemove())
		return nullptr;

	std::unique_ptr<Item, HouseDeliveryItemDeleter> copy(Item::CreateItem(id, getPersistenceCount()));
	if (!copy)
		return nullptr;

	if (copy->getID() != id || (copy->getContainer() != nullptr) != (container != nullptr))
		return nullptr;

	if (attributes)
		copy->attributes.reset(new AttributeMap(*attributes));
	else
		copy->attributes.reset();

	copy->count = count;
	copy->duration = duration;
	if (getDecaying() != DECAYING_FALSE)
		copy->setDecaying(DECAYING_PENDING);

	if (container)
		copy->getContainer()->setCapacity(container->configuredCapacity());

	return copy.release();
}

void Item::clearGeneratedAttributesForLoad()
{
	const ItemType& it = items[id];
	if (it.armorRndMin > 0 && it.armorRndMax > it.armorRndMin)
		eraseAttribute("armor");

	if (it.defenseRndMin > 0 && it.defenseRndMax > it.defenseRndMin)
		eraseAttribute("defense");

	if (it.extraDefenseRndMin > 0 && it.extraDefenseRndMax > it.extraDefenseRndMin)
		eraseAttribute("extraDefense");

	if (it.attackRndMin > 0 && it.attackRndMax > it.attackRndMin)
		eraseAttribute("attack");

	if (it.extraAttackRndMin > 0 && it.extraAttackRndMax > it.extraAttackRndMin)
		eraseAttribute("extraAttack");

	if (it.attackSpeedRndMin > 0 && it.attackSpeedRndMax > it.attackSpeedRndMin)
		eraseAttribute("attackSpeed");
}

void Item::copyAttributes(Item* item)
{
	if (item && item->attributes && !item->attributes->empty())
	{
		createAttributes();
		*attributes = *item->attributes;
		eraseAttribute("uid");
	}

	eraseAttribute("decaying");
	duration = 0;
}

void Item::makeUnique(Item* sourceItem)
{
	if (!sourceItem || !sourceItem->getUniqueId())
	{
		return;
	}

	ScriptEnviroment::removeUniqueThing(sourceItem);
	setUniqueId(sourceItem->getUniqueId());
	sourceItem->eraseAttribute("uid");
}

void Item::onRemoved()
{
	if (raid)
	{
		raid->unRef();
		raid = nullptr;
	}

	ScriptEnviroment::removeTempItem(this);
	if (getUniqueId())
	{
		ScriptEnviroment::removeUniqueThing(this);
	}
}

void Item::setDefaultSubtype()
{
	setItemCount(1);
	const ItemType& it = items[id];
	if (it.charges)
	{
		setCharges(it.charges);
	}
}

uint32_t Item::getNewDuration() const
{
	const ItemType& it = items[id];
	if (it.decayTimeMax > it.decayTime)
	{
		std::uniform_int_distribution<uint32_t> distribution(it.decayTime, it.decayTimeMax);
		return distribution(itemRng) * 1000;
	}

	return it.decayTime * 1000;
}

void Item::setDefaultDuration()
{
	const uint32_t defaultDuration = getNewDuration();
	if (defaultDuration)
	{
		setDuration(defaultDuration);
	}
}

void Item::setID(uint16_t newId)
{
	const ItemType& it = Item::items[newId];
	const ItemType& pit = Item::items[id];
	id = newId;

	uint32_t newDuration = getNewDuration();
	if (!newDuration && !it.stopTime && it.decayTo == -1)
	{
		eraseAttribute("decaying");
		duration = NO_DECAY;
	}

	if (!isCorpse())
		eraseAttribute("corpseowner");

	if (newDuration > 0 && (!pit.stopTime || duration == 0))
	{
		setDecaying(DECAYING_FALSE);
		setDuration(newDuration);
	}
}

bool Item::floorChange(FloorChange_t change) const
{
	if (change < CHANGE_NONE)
	{
		return Item::items[id].floorChange[change];
	}

	for (int32_t i = CHANGE_PRE_FIRST; i < CHANGE_LAST; ++i)
	{
		if (Item::items[id].floorChange[i])
		{
			return true;
		}
	}

	return false;
}

Player* Item::getHoldingPlayer()
{
	for (Cylinder* p = getParent(); p; p = p->getParent())
	{
		if (p->getCreature())
		{
			return p->getCreature()->getPlayer();
		}
	}

	return nullptr;
}

const Player* Item::getHoldingPlayer() const
{
	return const_cast<Item*>(this)->getHoldingPlayer();
}

uint16_t Item::getSubType() const
{
	const ItemType& it = items[id];
	if (it.isFluidContainer() || it.isSplash())
	{
		return getFluidType();
	}

	if (it.charges)
	{
		return getCharges();
	}

	return count;
}

void Item::setSubType(uint16_t n)
{
	const ItemType& it = items[id];
	if (it.isFluidContainer() || it.isSplash())
	{
		setFluidType(n);
	}
	else if (it.charges)
	{
		setCharges(n);
	}
	else
	{
		count = n;
	}
}

Attr_ReadValue Item::readAttr(AttrTypes_t attr, PropStream& propStream)
{
	switch (attr)
	{
		case ATTR_COUNT:
		{
			uint8_t _count = 0;
			if (!propStream.getByte(_count))
				return ATTR_READ_ERROR;

			setSubType(static_cast<uint16_t>(_count));
			break;
		}
		case ATTR_ACTION_ID:
		{
			uint16_t aid = 0;
			if (!propStream.getShort(aid))
				return ATTR_READ_ERROR;

			setAttribute("aid", aid);
			break;
		}
		case ATTR_UNIQUE_ID:
		{
			uint16_t uid = 0;
			if (!propStream.getShort(uid))
				return ATTR_READ_ERROR;

			itemUid = uid;
			setUniqueId(uid);
			break;
		}
		case ATTR_NAME:
		{
			std::string name;
			if (!propStream.getString(name))
				return ATTR_READ_ERROR;

			setAttribute("name", name);
			break;
		}
		case ATTR_PLURALNAME:
		{
			std::string pluralName;
			if (!propStream.getString(pluralName))
				return ATTR_READ_ERROR;

			setAttribute("pluralName", pluralName);
			break;
		}
		case ATTR_ARTICLE:
		{
			std::string article;
			if (!propStream.getString(article))
				return ATTR_READ_ERROR;

			setAttribute("article", article);
			break;
		}
		case ATTR_CRITICALHITCHANCE:
		{
			uint32_t tmp = 0;
			if (!propStream.getLong(tmp))
				return ATTR_READ_ERROR;

			setAttribute("criticalHitChance", static_cast<int32_t>(tmp));
			break;
		}
		case ATTR_ATTACK:
		{
			uint32_t tmp = 0;
			if (!propStream.getLong(tmp))
				return ATTR_READ_ERROR;

			setAttribute("attack", static_cast<int32_t>(tmp));
			break;
		}
		case ATTR_REDUCE_SKILL_LOSS:
		{
			uint32_t tmp = 0;
			if (!propStream.getLong(tmp))
				return ATTR_READ_ERROR;

			setAttribute("reduceSkillLoss", static_cast<int32_t>(tmp));
			break;
		}
		case ATTR_EXTRAATTACK:
		{
			uint32_t tmp = 0;
			if (!propStream.getLong(tmp))
				return ATTR_READ_ERROR;

			setAttribute("extraAttack", static_cast<int32_t>(tmp));
			break;
		}
		case ATTR_DEFENSE:
		{
			uint32_t tmp = 0;
			if (!propStream.getLong(tmp))
				return ATTR_READ_ERROR;

			setAttribute("defense", static_cast<int32_t>(tmp));
			break;
		}
		case ATTR_EXTRADEFENSE:
		{
			uint32_t tmp = 0;
			if (!propStream.getLong(tmp))
				return ATTR_READ_ERROR;

			setAttribute("extraDefense", static_cast<int32_t>(tmp));
			break;
		}
		case ATTR_ARMOR:
		{
			uint32_t tmp = 0;
			if (!propStream.getLong(tmp))
				return ATTR_READ_ERROR;

			setAttribute("armor", static_cast<int32_t>(tmp));
			break;
		}
		case ATTR_ATTACKSPEED:
		{
			uint32_t tmp = 0;
			if (!propStream.getLong(tmp))
				return ATTR_READ_ERROR;

			setAttribute("attackSpeed", static_cast<int32_t>(tmp));
			break;
		}
		case ATTR_HITCHANCE:
		{
			uint32_t tmp = 0;
			if (!propStream.getLong(tmp))
				return ATTR_READ_ERROR;

			setAttribute("hitChance", static_cast<int32_t>(tmp));
			break;
		}
		case ATTR_SCRIPTPROTECTED:
		{
			uint8_t protection = 0;
			if (!propStream.getByte(protection))
				return ATTR_READ_ERROR;

			setAttribute("scriptProtected", protection != 0);
			break;
		}
		case ATTR_DUALWIELD:
		{
			uint8_t wield = 0;
			if (!propStream.getByte(wield))
				return ATTR_READ_ERROR;

			setAttribute("dualWield", wield != 0);
			break;
		}
		case ATTR_TEXT:
		{
			std::string text;
			if (!propStream.getString(text))
				return ATTR_READ_ERROR;

			setAttribute("text", text);
			break;
		}
		case ATTR_WRITTENDATE:
		{
			uint32_t date = 0;
			if (!propStream.getLong(date))
				return ATTR_READ_ERROR;

			setAttribute("date", static_cast<int32_t>(date));
			break;
		}
		case ATTR_WRITTENBY:
		{
			std::string writer;
			if (!propStream.getString(writer))
				return ATTR_READ_ERROR;

			setAttribute("writer", writer);
			break;
		}
		case ATTR_DESC:
		{
			std::string description;
			if (!propStream.getString(description))
				return ATTR_READ_ERROR;

			setAttribute("description", description);
			break;
		}
		case ATTR_RUNE_CHARGES:
		{
			uint8_t charges = 0;
			if (!propStream.getByte(charges))
				return ATTR_READ_ERROR;

			setSubType(static_cast<uint16_t>(charges));
			break;
		}
		case ATTR_CHARGES:
		{
			uint16_t charges = 0;
			if (!propStream.getShort(charges))
				return ATTR_READ_ERROR;

			setSubType(charges);
			break;
		}
		case ATTR_DURATION:
		{
			uint32_t tmp = 0;
			if (!propStream.getLong(tmp))
				return ATTR_READ_ERROR;

			duration = static_cast<int32_t>(tmp);
			break;
		}
		case ATTR_DECAYING_STATE:
		{
			uint8_t state = 0;
			if (!propStream.getByte(state))
				return ATTR_READ_ERROR;

			if (static_cast<ItemDecayState_t>(state) != DECAYING_FALSE)
			{
				setAttribute("decaying", static_cast<int32_t>(DECAYING_PENDING));
			}

			break;
		}
		case ATTR_DEPOT_ID:
		{
			uint16_t depot = 0;
			if (!propStream.getShort(depot))
				return ATTR_READ_ERROR;
			break;
		}
		case ATTR_HOUSEDOORID:
		{
			uint8_t door = 0;
			if (!propStream.getByte(door))
				return ATTR_READ_ERROR;
			break;
		}
		case ATTR_TELE_DEST:
		{
			TeleportDest* dest = nullptr;
			if (!propStream.getStruct(dest))
				return ATTR_READ_ERROR;
			break;
		}
		case ATTR_SLEEPERGUID:
		{
			uint32_t sleeper = 0;
			if (!propStream.getLong(sleeper))
				return ATTR_READ_ERROR;
			break;
		}
		case ATTR_SLEEPSTART:
		{
			uint32_t sleepStart = 0;
			if (!propStream.getLong(sleepStart))
				return ATTR_READ_ERROR;
			break;
		}
		case ATTR_CONTAINER_ITEMS:
		{
			uint32_t _count = 0;
			propStream.getLong(_count);
			return ATTR_READ_ERROR;
		}
		case ATTR_ATTRIBUTE_MAP:
		{
			bool unique = hasIntegerAttribute("uid");
			bool ret = unserializeMap(propStream);
			if (!unique && hasIntegerAttribute("uid"))
			{
				ScriptEnviroment::addUniqueThing(this);
			}

			if (getDecaying() != DECAYING_FALSE)
			{
				setDecaying(DECAYING_PENDING);
			}

			if (ret)
				break;

			return ATTR_READ_ERROR;
		}
		default:
			return ATTR_READ_ERROR;
	}

	return ATTR_READ_CONTINUE;
}

bool Item::unserializeAttr(PropStream& propStream)
{
	uint8_t attrType = ATTR_END;
	while (propStream.getByte(attrType) && attrType != ATTR_END)
	{
		switch (readAttr(static_cast<AttrTypes_t>(attrType), propStream))
		{
			case ATTR_READ_ERROR:
				return false;
			case ATTR_READ_END:
				return true;
			default:
				break;
		}
	}

	return true;
}

bool Item::serializeAttr(PropWriteStream& propWriteStream) const
{
	if (isStackable() || isFluidContainer() || isSplash())
	{
		propWriteStream.addByte(ATTR_COUNT);
		propWriteStream.addByte(static_cast<uint8_t>(getSubType()));
	}

	propWriteStream.addByte(ATTR_DURATION);
	propWriteStream.addType(duration);

	if (attributes && !attributes->empty())
	{
		propWriteStream.addByte(ATTR_ATTRIBUTE_MAP);
		serializeMap(propWriteStream);
	}

	return true;
}

bool Item::hasProperty(ITEMPROPERTY prop) const
{
	const ItemType& it = items[id];
	switch (prop)
	{
		case BLOCKSOLID:
			return it.blockSolid;
		case MOVABLE:
			return it.movable && (!loadedFromMap || (!getUniqueId() && (!getActionId() || !getContainer())));
		case HASHEIGHT:
			return it.hasHeight;
		case BLOCKPROJECTILE:
			return it.blockProjectile;
		case BLOCKPATH:
			return it.blockPathFind;
		case ISVERTICAL:
			return it.isVertical;
		case ISHORIZONTAL:
			return it.isHorizontal;
		case IMMOVABLEBLOCKSOLID:
			return it.blockSolid && (!it.movable || (loadedFromMap && (getUniqueId() || (getActionId() && getContainer()))));
		case IMMOVABLEBLOCKPATH:
			return it.blockPathFind && (!it.movable || (loadedFromMap && (getUniqueId() || (getActionId() && getContainer()))));
		case SUPPORTHANGABLE:
			return it.isHorizontal || it.isVertical;
		case IMMOVABLENOFIELDBLOCKPATH:
			return !it.isMagicField() && it.blockPathFind &&
				(!it.movable || (loadedFromMap && (getUniqueId() || (getActionId() && getContainer()))));
		case NOFIELDBLOCKPATH:
			return !it.isMagicField() && it.blockPathFind;
		case FLOORCHANGEDOWN:
			return it.floorChange[CHANGE_DOWN];
		case FLOORCHANGEUP:
			for (uint16_t i = CHANGE_FIRST; i <= CHANGE_PRE_LAST; ++i)
			{
				if (it.floorChange[i])
					return true;
			}

			return false;
		default:
			return false;
	}
}

double Item::getWeight() const
{
	const ItemType& it = items[id];
	uint32_t itemCount = (isStackable() ? std::max<uint32_t>(1, getItemCount()) : 1);

	return static_cast<double>(it.weight) * static_cast<double>(itemCount) / 100.0;
}

static void describeDuration(const ItemType& it, const Item* item, std::ostringstream& s)
{
	if (!it.showDuration)
		return;

	int64_t duration = item ? item->getDuration() : static_cast<int64_t>(it.decayTime) * 1000;
	if (duration == 0 && it.stopTime)
	{
		const uint16_t targetId = it.transformEquipTo ? it.transformEquipTo : it.transformUseTo;
		const ItemType* target = targetId ? Item::items.getElement(targetId) : nullptr;
		if (target && target->decayTime)
			duration = static_cast<int64_t>(target->decayTime) * 1000;
		else
			duration = -1;
	}

	if (duration < 0)
	{
		s << "\nIts remaining duration is unknown.";
		return;
	}

	uint64_t seconds = (static_cast<uint64_t>(duration) + 999) / 1000;
	const uint64_t days = seconds / 86400;
	seconds %= 86400;
	const uint64_t hours = seconds / 3600;
	seconds %= 3600;
	const uint64_t minutes = seconds / 60;
	seconds %= 60;
	s << "\nIt has ";
	bool first = true;
	auto writeUnit = [&](uint64_t value, const char* singular, const char* plural)
	{
		if (!value)
			return;

		if (!first)
			s << ", ";

		s << value << ' ' << (value == 1 ? singular : plural);
		first = false;
	};

	writeUnit(days, "day", "days");
	writeUnit(hours, "hour", "hours");
	writeUnit(minutes, "minute", "minutes");
	writeUnit(seconds, "second", "seconds");

	if (first)
		s << "0 seconds";

	s << " left.";
}

std::string Item::getDescription(const ItemType& it, int32_t lookDistance, const Item* item, int32_t subType, bool addArticle)
{
	std::ostringstream s;
	s << getNameDescription(it, item, subType, addArticle);
	if (item)
		subType = item->getSubType();

	bool dot = true;
	int32_t reduceSkillLoss = 0;

	if (it.isRune())
	{
		describeRune(it, s);
	}
	else if (it.weaponType != WEAPON_NONE)
	{
		describeWeapon(it, item, s, reduceSkillLoss);
	}
	else if (it.isContainer())
	{
		describeContainer(it, item, s, reduceSkillLoss);
	}
	else if (it.armor || (item && item->getArmor()) || it.showAttributes)
	{
		describeArmor(it, item, s, reduceSkillLoss);
	}
	else if (it.isKey())
	{
		describeKey(it, item, s);
	}
	else if (it.isFluidContainer())
	{
		describeFluidContainer(it, subType, s);
	}
	else if (it.isSplash())
	{
		describeSplash(it, subType, s);
	}

	describeReadable(it, item, lookDistance, s, dot);
	describeWieldInfo(it, s);
	describeWeight(it, item, lookDistance, subType, s);
	describeSpecial(it, item, lookDistance, s);
	if (it.showCharges && it.charges)
	{
		s << "\nIt has " << subType << " charges left.";
	}

	describeDuration(it, item, s);

	std::string str = s.str();
	applyDynamicPlaceholders(str, item);

	return str;
}

static void describeAbsorb(const ItemType& it, std::ostringstream& s, bool& begin)
{
	int32_t show = it.abilities->absorb[COMBAT_ALL];
	if (!show)
	{
		bool first = true;
		for (uint32_t i = (COMBAT_FIRST + 1); i <= COMBAT_LAST; i <<= 1)
		{
			if (!it.abilities->absorb[i])
				continue;

			if (first)
			{
				first = false;
				if (begin)
				{
					begin = false;
					s << " (";
				}
				else
				{
					s << ", ";
				}
				s << "protection ";
			}
			else
			{
				s << ", ";
			}
			s << getCombatName(static_cast<CombatType_t>(i)) << " " << std::showpos << it.abilities->absorb[i] << std::noshowpos << "%";
		}
	}
	else
	{
		if (begin)
		{
			begin = false;
			s << " (";
		}
		else
		{
			s << ", ";
		}
		s << "protection all " << std::showpos << show << std::noshowpos << "%";
	}
}

static void describeReflect(const ItemType& it, std::ostringstream& s, bool& begin)
{
	int32_t chanceAll = it.abilities->reflect[REFLECT_CHANCE][COMBAT_ALL];
	if (!chanceAll)
	{
		bool first = true;
		for (uint32_t i = (COMBAT_FIRST + 1); i <= COMBAT_LAST; i <<= 1)
		{
			int32_t chance = it.abilities->reflect[REFLECT_CHANCE][i];
			int32_t percent = it.abilities->reflect[REFLECT_PERCENT][i];
			if (!chance || !percent)
				continue;

			if (first)
			{
				first = false;
				if (begin)
				{
					begin = false;
					s << " (";
				}
				else
				{
					s << ", ";
				}
				s << "reflects ";
			}
			else
			{
				s << ", ";
			}

			s << chance << "% of " << getCombatName(static_cast<CombatType_t>(i)) << " damage";
			if (percent > 99)
				s << " (whole)";
			else if (percent >= 75)
				s << " (huge)";
			else if (percent >= 50)
				s << " (medium)";
			else if (percent >= 25)
				s << " (small)";
			else
				s << " (tiny)";
		}
	}
	else
	{
		if (begin)
		{
			begin = false;
			s << " (";
		}
		else
		{
			s << ", ";
		}
		int32_t percent = it.abilities->reflect[REFLECT_PERCENT][COMBAT_ALL];
		s << "reflects " << chanceAll << "% of all damage";
		if (percent > 99)
			s << " (whole)";
		else if (percent >= 75)
			s << " (huge)";
		else if (percent >= 50)
			s << " (medium)";
		else if (percent >= 25)
			s << " (small)";
		else if (percent > 0)
			s << " (tiny)";
		else
			s << " (mixed)";
	}
}

static void describeFieldAbsorb(const ItemType& it, std::ostringstream& s, bool& begin)
{
	int32_t show = it.abilities->fieldAbsorb[COMBAT_ALL];
	if (!show)
	{
		bool first = true;
		for (uint32_t i = (COMBAT_FIRST + 1); i <= COMBAT_LAST; i <<= 1)
		{
			if (!it.abilities->fieldAbsorb[i])
				continue;

			if (first)
			{
				first = false;
				if (begin)
				{
					begin = false;
					s << " (";
				}
				else
				{
					s << ", ";
				}
				s << "protection ";
			}
			else
			{
				s << ", ";
			}
			s << getCombatName(static_cast<CombatType_t>(i)) << " field " << std::showpos << it.abilities->fieldAbsorb[i] << std::noshowpos
				<< "%";
		}
	}
	else
	{
		if (begin)
		{
			begin = false;
			s << " (";
		}
		else
		{
			s << ", ";
		}
		s << "protection all fields " << std::showpos << show << std::noshowpos << "%";
	}
}

static void describeCommonAbilities(const ItemType& it, const Item* item, std::ostringstream& s, bool& begin, int32_t& reduceSkillLoss)
{
	reduceSkillLoss = item ? item->getReduceSkillLoss() : it.reduceSkillLoss;
	if (reduceSkillLoss != 0)
	{
		if (begin)
		{
			begin = false;
			s << " (";
		}
		else
		{
			s << ", ";
		}
		s << "SkillLoss: -" << reduceSkillLoss << "%";
	}

	if (it.criticalHitChance || (item && item->getCriticalHitChance()))
	{
		if (begin)
		{
			begin = false;
			s << " (";
		}
		else
		{
			s << ", ";
		}
		s << "Crit Chance:" << std::showpos << int32_t(item ? item->getCriticalHitChance() : it.criticalHitChance) << "%" << std::noshowpos;
	}

	if (it.hasAbilities())
	{
		for (uint16_t i = SKILL_FIRST; i <= SKILL_LAST; ++i)
		{
			if (!it.abilities->skills[i])
				continue;
			if (begin)
			{
				begin = false;
				s << " (";
			}
			else
			{
				s << ", ";
			}
			s << getSkillName(i) << " " << std::showpos << static_cast<int32_t>(it.abilities->skills[i]) << std::noshowpos;
		}

		if (it.abilities->stats[STAT_MAGICLEVEL])
		{
			if (begin)
			{
				begin = false;
				s << " (";
			}
			else
			{
				s << ", ";
			}
			s << "magic level " << std::showpos << static_cast<int32_t>(it.abilities->stats[STAT_MAGICLEVEL]) << std::noshowpos;
		}

		describeAbsorb(it, s, begin);
		describeReflect(it, s, begin);
		describeFieldAbsorb(it, s, begin);

		if (it.abilities->speed)
		{
			if (begin)
			{
				begin = false;
				s << " (";
			}
			else
			{
				s << ", ";
			}
			s << "speed " << std::showpos << static_cast<int32_t>(it.abilities->speed / 2) << std::noshowpos;
		}
		if (it.abilities->invisible)
		{
			if (begin)
			{
				begin = false;
				s << " (";
			}
			else
			{
				s << ", ";
			}
			s << "invisibility";
		}
		if (it.abilities->regeneration)
		{
			if (begin)
			{
				begin = false;
				s << " (";
			}
			else
			{
				s << ", ";
			}
			s << "faster regeneration";
		}
		if (it.abilities->manaShield)
		{
			if (begin)
			{
				begin = false;
				s << " (";
			}
			else
			{
				s << ", ";
			}
			s << "mana shield";
		}
		if (hasBitSet(CONDITION_DRUNK, it.abilities->conditionSuppressions))
		{
			if (begin)
			{
				begin = false;
				s << " (";
			}
			else
			{
				s << ", ";
			}
			s << "hard drinking";
		}
	}
}

void Item::describeRune(const ItemType& it, std::ostringstream& s)
{
	if (!it.runeSpellName.empty())
	{
		s << "(\"" << it.runeSpellName << "\")";
	}

	if (it.runeLevel > 0 || it.runeMagLevel > 0 || (!it.vocationString.empty() && it.wieldInfo == 0))
	{
		s << ". It can only be used";
		if (!it.vocationString.empty() && it.wieldInfo == 0)
		{
			s << " by " << it.vocationString;
		}
		if (g_config.getBool(ConfigManager::USE_RUNE_REQUIREMENTS) && it.runeLevel > 0)
		{
			s << " with level " << it.runeLevel;
		}
		if (g_config.getBool(ConfigManager::USE_RUNE_REQUIREMENTS) && it.runeMagLevel > 0)
		{
			s << " and magic level " << it.runeMagLevel;
		}
		if (g_config.getBool(ConfigManager::USE_RUNE_REQUIREMENTS))
		{
			s << " or higher";
		}
	}
}

void Item::describeWeapon(const ItemType& it, const Item* item, std::ostringstream& s, int32_t& reduceSkillLoss)
{
	bool begin = true;

	if (it.weaponType == WEAPON_DIST && it.ammoType != AMMO_NONE)
	{
		begin = false;
		s << " (Range:" << int32_t(item ? item->getShootRange() : it.shootRange);

		if (it.attack || it.extraAttack || (item && (item->getAttack() || item->getExtraAttack())))
		{
			s << ", Atk " << std::showpos << int32_t(item ? item->getAttack() : it.attack);
			if (it.extraAttack || (item && item->getExtraAttack()))
			{
				s << " " << std::showpos << int32_t(item ? item->getExtraAttack() : it.extraAttack) << std::noshowpos;
			}
		}

		if (it.hitChance != -1 || (item && item->getHitChance() != -1))
		{
			s << ", Hit% " << std::showpos << (item ? item->getHitChance() : it.hitChance) << std::noshowpos;
		}

		if (it.attackSpeed || (item && item->getAttackSpeed()))
		{
			s << ", AS: " << (item ? item->getAttackSpeed() : it.attackSpeed);
		}
	}
	else if (it.weaponType != WEAPON_AMMO && it.weaponType != WEAPON_WAND)
	{
		int32_t attack = item ? item->getAttack() : it.attack;
		int32_t defense = item ? item->getDefense() : it.defense;
		int32_t extraDefense = item ? item->getExtraDefense() : it.extraDefense;

		if (attack != 0)
		{
			begin = false;
			s << " (Atk:" << attack;
			const ItemType& type = items[it.id];
			if (type.getElementType() != COMBAT_NONE && type.getElementDamage() != 0)
			{
				s << " physical + " << type.getElementDamage() << ' ' << getCombatName(type.getElementType());
			}
		}

		if (defense != 0 || extraDefense != 0)
		{
			if (begin)
			{
				begin = false;
				s << " (";
			}
			else
			{
				s << ", ";
			}
			s << "Def:" << defense;
			if (extraDefense != 0)
			{
				s << ' ' << std::showpos << extraDefense << std::noshowpos;
			}
		}
	}

	describeCommonAbilities(it, item, s, begin, reduceSkillLoss);

	if (it.dualWield || (item && item->isDualWield()))
	{
		if (begin)
		{
			begin = false;
			s << " (";
		}
		else
		{
			s << ", ";
		}
		s << "dual wielding";
	}

	if (!begin)
	{
		s << ")";
	}
}

void Item::describeArmor(const ItemType& it, const Item* item, std::ostringstream& s, int32_t& reduceSkillLoss)
{
	int32_t tmp = item ? item->getArmor() : it.armor;
	bool begin = true;

	if (tmp)
	{
		s << " (Arm:" << tmp;
		begin = false;
	}

	describeCommonAbilities(it, item, s, begin, reduceSkillLoss);

	if (!begin)
	{
		s << ")";
	}
}

void Item::describeContainer(const ItemType& it, const Item* item, std::ostringstream& s, int32_t& reduceSkillLoss)
{
	bool begin = true;

	if (it.isContainer())
	{
		if (begin)
		{
			begin = false;
			s << " (";
		}
		else
		{
			s << ", ";
		}
		const Container* container = item ? item->getContainer() : nullptr;
		s << "Vol:" << static_cast<int32_t>(container ? container->capacity() : it.maxItems);
	}

	describeCommonAbilities(it, item, s, begin, reduceSkillLoss);

	if (!begin)
	{
		s << ")";
	}
}

void Item::describeKey(const ItemType&, const Item* item, std::ostringstream& s)
{
	int32_t keyId = item ? item->getActionId() : 0;
	if (keyId != 0)
	{
		s << " (Key:" << keyId << ")";
	}
}

void Item::describeFluidContainer(const ItemType&, int32_t subType, std::ostringstream& s)
{
	if (subType <= 0)
	{
		s << " (empty)";
		return;
	}

	s << " of " << getFluidName(static_cast<uint16_t>(subType));
}

void Item::describeSplash(const ItemType&, int32_t subType, std::ostringstream& s)
{
	s << " of " << getFluidName(static_cast<uint16_t>(subType));
}

void Item::describeReadable(const ItemType& it, const Item* item, int32_t lookDistance, std::ostringstream& s, bool& dot)
{
	if (!item)
	{
		return;
	}

	if (it.allowDistRead)
	{
		if (dot)
		{
			s << ".";
			dot = false;
		}
		s << "\n";
		if (!item->getText().empty())
		{
			if (lookDistance <= 4)
			{
				if (!item->getWriter().empty())
				{
					s << item->getWriter() << " wrote";
					time_t date = item->getDate();
					if (date > 0)
					{
						char buffer[30];
						const tm* tm_info = localtime(&date);
						strftime(buffer, sizeof(buffer), "%d %b %Y %H:%M:%S", tm_info);
						s << " on " << buffer;
					}
					s << ": ";
				}
				else
				{
					s << "You read: ";
				}
				std::string text = item->getText();
				s << text;
				char end = *text.rbegin();
				if (end == '?' || end == '!' || end == '.')
				{
					dot = false;
				}
			}
			else
			{
				s << "You are too far away to read it.";
			}
		}
		else
		{
			s << "Nothing is written on it.";
		}
	}
	else if (!item->getText().empty())
	{
		if (lookDistance <= 1)
		{
			if (dot)
			{
				s << ".";
				dot = false;
			}
			s << "\n" << item->getText();
		}
		else
		{
			if (dot)
			{
				s << ".";
				dot = false;
			}
			s << "\nYou are too far away to read it.";
		}
	}
}

void Item::describeWieldInfo(const ItemType& it, std::ostringstream& s)
{
	if (it.wieldInfo == 0)
	{
		return;
	}

	s << ". It can only be wielded";

	if (it.wieldInfo & WIELDINFO_PREMIUM)
	{
		s << " by premium players";
	}

	if (!it.vocationString.empty())
	{
		s << " by " << it.vocationString;
	}

	bool hasLevel = (it.wieldInfo & WIELDINFO_LEVEL);
	bool hasMagLevel = (it.wieldInfo & WIELDINFO_MAGLV);

	if (hasLevel)
	{
		s << " with level " << it.minReqLevel;
	}

	if (hasMagLevel)
	{
		s << (hasLevel ? " and" : " with") << " magic level " << it.minReqMagicLevel;
	}

	if (hasLevel || hasMagLevel)
	{
		s << " or higher";
	}
}

void Item::describeWeight(const ItemType& it, const Item* item, int32_t, int32_t subType, std::ostringstream& s)
{
	double weight = 0.0;

	if (item)
	{
		weight = item->getWeight();
	}
	else
	{
		if (it.stackable)
		{
			weight = static_cast<double>(it.weight) * std::max<int32_t>(1, subType) / 100.0;
		}
		else
		{
			weight = static_cast<double>(it.weight) / 100.0;
		}
	}

	if (weight > 0)
	{
		s << "\n" << getWeightDescription(weight, it.stackable && it.showCount, subType);
	}
}

void Item::describeSpecial(const ItemType& it, const Item* item, int32_t, std::ostringstream& s)
{
	if (!it.description.empty())
	{
		s << "\n" << it.description;
	}

	if (item)
	{
		bool ok;
		std::string desc = item->getStringAttribute("description", ok);
		if (ok && !desc.empty() && desc != it.description)
		{
			s << "\n" << desc;
		}
	}
}

void Item::applyDynamicPlaceholders(std::string& str, const Item* item)
{
	if (!item)
	{
		return;
	}

	if (str.find("|PLAYERNAME|") != std::string::npos)
	{
		const Player* player = item->getHoldingPlayer();
		std::string playerName = player ? player->getName() : "someone";
		size_t pos;
		while ((pos = str.find("|PLAYERNAME|")) != std::string::npos)
		{
			str.replace(pos, 12, playerName);
		}
	}

	if (str.find("|TIME|") != std::string::npos)
	{
		char buffer[10];
		time_t now = time(nullptr);
		tm tm_info;
#if defined(_WIN32)
		localtime_s(&tm_info, &now);
#else
		localtime_r(&now, &tm_info);
#endif
		strftime(buffer, sizeof(buffer), "%H:%M", &tm_info);
		size_t pos;
		while ((pos = str.find("|TIME|")) != std::string::npos)
		{
			str.replace(pos, 6, buffer);
		}
	}

	if (str.find("|DATE|") != std::string::npos)
	{
		char buffer[20];
		time_t now = time(nullptr);
		tm tm_info;
#if defined(_WIN32)
		localtime_s(&tm_info, &now);
#else
		localtime_r(&now, &tm_info);
#endif
		strftime(buffer, sizeof(buffer), "%d %b %Y", &tm_info);
		size_t pos;
		while ((pos = str.find("|DATE|")) != std::string::npos)
		{
			str.replace(pos, 6, buffer);
		}
	}
}

std::string Item::getNameDescription(const ItemType& it, const Item* item, int32_t subType, bool addArticle)
{
	if (item)
		subType = item->getSubType();

	std::ostringstream s;
	if (it.loaded || (item && !item->getName().empty()))
	{
		if (subType > 1 && it.stackable && it.showCount)
		{
			s << subType << " " << (item ? item->getPluralName() : it.pluralName);
		}
		else
		{
			if (addArticle)
			{
				if (item && !item->getArticle().empty())
				{
					s << item->getArticle() << " ";
				}
				else if (!it.article.empty())
				{
					s << it.article << " ";
				}
			}
			s << (item ? item->getName() : it.name);
		}
	}
	else
	{
		s << "unknown item type " << it.id << ", please report to a gamemaster";
	}

	return s.str();
}

std::string Item::getWeightDescription(double weight, bool stackable, uint32_t count)
{
	if (weight <= 0)
		return "";

	std::ostringstream s;
	s << std::fixed << std::setprecision(2);
	if (stackable && count > 1)
	{
		s << "They weigh " << weight << " oz.";
	}
	else
	{
		s << "It weighs " << weight << " oz.";
	}

	s << std::defaultfloat;
	return s.str();
}

void Item::setActionId(int32_t aid, bool callEvent)
{
	Tile* tile = nullptr;
	if (callEvent)
		tile = getTile();

	if (tile && getActionId())
	{
		g_moveEvents->onRemoveTileItem(tile, this);
	}

	setAttribute("aid", aid);
	if (tile)
	{
		g_moveEvents->onAddTileItem(tile, this);
	}
}

void Item::resetActionId(bool callEvent)
{
	if (!getActionId())
		return;

	Tile* tile = nullptr;
	if (callEvent)
		tile = getTile();

	eraseAttribute("aid");
	if (tile)
	{
		g_moveEvents->onAddTileItem(tile, this);
	}
}

void Item::setUniqueId(int32_t uid)
{
	if (getUniqueId())
		return;

	setAttribute("uid", uid);
	ScriptEnviroment::addUniqueThing(this);
}

bool Item::canDecay()
{
	if (isRemoved())
		return false;

	const ItemType& it = Item::items[id];
	if (it.decayTo < 0 || it.decayTime == 0)
		return false;

	if (itemUid != -1)
		return false;

	return true;
}

void Item::getLight(LightInfo& lightInfo)
{
	const ItemType& it = items[id];
	lightInfo.color = it.lightColor;
	lightInfo.level = it.lightLevel;
}

void Item::__startDecaying()
{
	g_game.startDecay(this);
}

void Item::generateSerial()
{
	static thread_local std::random_device entropy;
	static const char digits[] = "0123456789ABCDEF";
	std::uniform_int_distribution<uint32_t> distribution;
	std::string serial = "V2-";
	serial.reserve(35);
	for (int block = 0; block < 4; ++block)
	{
		const uint32_t value = distribution(entropy);
		for (int shift = 28; shift >= 0; shift -= 4)
			serial += digits[(value >> shift) & 0xF];
	}
	setAttribute("serial", serial);
}
