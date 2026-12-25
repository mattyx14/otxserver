/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Items system: Implementation for item definitions and loading.
 * Provides parsing of OTB files, initialization of ItemType structures, and
 * assignment of attributes and flags. Modularized helpers improve readability
 * and maintainability of the item loading process.
 */

#include "otpch.h"

#include "items.h"
#include "condition.h"
#include "configmanager.h"
#include "movement.h"
#include "equipment.h"
#include "spells.h"

extern Spells* g_spells;
extern ConfigManager g_config;
extern MoveEvents* g_moveEvents;
extern Equipment* g_equipment;

uint32_t Items::dwMajorVersion = 0;
uint32_t Items::dwMinorVersion = 0;
uint32_t Items::dwBuildNumber = 0;

static constexpr uint16_t CUSTOM_SERVER_ID_MIN = 20000;
static constexpr uint16_t CUSTOM_SERVER_ID_MAX = 20100;
static constexpr uint16_t CUSTOM_SERVER_ID_OFFSET = 20000;

ItemType::ItemType()
{
	abilities = nullptr;
	group = ITEM_GROUP_NONE;
	type = ITEM_TYPE_NONE;
	stackable = usable = alwaysOnTop = lookThrough = pickupable = rotable = hasHeight = forceSerialize = false;
	loaded = blockSolid = blockProjectile = blockPathFind = allowPickupable = isAnimation = cache = false;
	movable = walkStack = true;
	alwaysOnTopOrder = 0;
	rotateTo = 0;

	wieldInfo = 0;
	minReqLevel = 0;
	minReqMagicLevel = 0;

	runeMagLevel = runeLevel = 0;

	speed = id = 0;
	clientId = 100;
	maxItems = 8;
	weight = 0;
	showCount = true;
	weaponType = WEAPON_NONE;
	slotPosition = SLOTP_HAND;
	wieldPosition = SLOT_HAND;
	ammoType = AMMO_NONE;
	ammoAction = AMMOACTION_NONE;
	shootType = static_cast<ShootEffect_t>(0);
	magicEffect = MAGIC_EFFECT_NONE;
	attack = extraAttack = reduceSkillLoss = 0;
	defense = extraDefense = 0;
	attackSpeed = criticalHitChance = 0;
	armor = 0;
	decayTo = -1;
	decayTime = 0;
	decayTimeMax = 0;
	stopTime = false;
	corpseType = RACE_NONE;
	armorRndMin = armorRndMax = defenseRndMin = defenseRndMax = extraDefenseRndMin = extraDefenseRndMax = 0;
	attackRndMin = attackRndMax = extraAttackRndMin = extraAttackRndMax = 0;
	attackSpeedRndMin = attackSpeedRndMax = attackSpeedChance = extraAttackChance = extraDefenseChance = 0;
	fluidSource = FLUID_NONE;
	allowDistRead = false;

	isVertical = isHorizontal = isHangable = false;
	lightLevel = lightColor = 0;

	maxTextLength = 0;
	canReadText = canWriteText = false;
	date = 0;
	writeOnceItemId = wareId = premiumDays = 0;

	transformEquipTo = transformDeEquipTo = transformUseTo = 0;
	showDuration = showCharges = showAttributes = dualWield = false;
	charges = 0;
	hitChance = maxHitChance = breakChance = -1;
	shootRange = 1;

	condition = nullptr;
	combatType = COMBAT_NONE;

	replacable = true;
	worth = 0;

	bedPartnerDir = NORTH;
	transformBed[PLAYERSEX_FEMALE] = transformBed[PLAYERSEX_MALE] = 0;

	levelDoor = 0;
	specialDoor = closingDoor = writeable = false;

	memset(floorChange, 0, sizeof(floorChange));
	memset(elementDamage, 0, sizeof(elementDamage));

	bedType = BED_NONE;
	transformSex = transformFemale = transformMale = 0;
}

ItemType::~ItemType()
{
	delete condition;
	condition = nullptr;
}

void Items::clear()
{
	moneyMap.clear();
	randomizationMap.clear();
	reverseItemMap.clear();
	items.clear();
}

bool Items::reload(bool reloadDependencies)
{
	clear();

	items.reload();
	if (loadFromOtb(getFilePath(FILE_TYPE_OTHER, "items/items.otb")) != ERROR_NONE)
		return false;

	if (!loadFromXml())
		return false;

	if (!reloadDependencies)
		return true;

	g_moveEvents->reload();
	return g_equipment->reload() && g_equipment->loadDefaults();
}

int32_t Items::loadFromOtb(std::string file)
{
	FileLoader f;
	if (!f.openFile(file.c_str(), "OTBI", false, true))
		return f.getError();

	uint32_t type;
	NODE node = f.getChildNode(NO_NODE, type);

	PropStream props;
	if (f.getProps(node, props))
	{
		uint32_t flags;
		if (!props.getLong(flags))
			return ERROR_INVALID_FORMAT;

		attribute_t attr;
		if (!props.getType(attr))
			return ERROR_INVALID_FORMAT;

		if (attr == ROOT_ATTR_VERSION)
		{
			datasize_t length = 0;
			if (!props.getType(length) || length != sizeof(VERSIONINFO))
				return ERROR_INVALID_FORMAT;

			VERSIONINFO* vi;
			if (!props.getStruct(vi))
				return ERROR_INVALID_FORMAT;

			dwMajorVersion = vi->dwMajorVersion;
			dwMinorVersion = vi->dwMinorVersion;
			dwBuildNumber = vi->dwBuildNumber;
		}
	}

	if (dwMajorVersion == 0xFFFFFFFF)
	{
		std::clog << "[Warning - Items::loadFromOtb] items.otb using generic client version.\n";
	}
	else if (dwMajorVersion != 3)
	{
		std::clog << "[Error - Items::loadFromOtb] Incorrect version detected.\n";
		return ERROR_INVALID_FORMAT;
	}
	else if (!g_config.getBool(ConfigManager::SKIP_ITEMS_VERSION) && dwMinorVersion != CLIENT_VERSION_ITEMS)
	{
		std::clog << "[Error - Items::loadFromOtb] Wrong client version of items.otb.\n";
		return ERROR_INVALID_FORMAT;
	}

	uint16_t lastId = 99;
	for (node = f.getChildNode(node, type); node != NO_NODE; node = f.getNextNode(node, type))
	{
		PropStream itemProps;
		if (!f.getProps(node, itemProps))
			return f.getError();

		ItemType* iType = new ItemType();
		iType->group = static_cast<itemgroup_t>(type);

		switch (type)
		{
			case ITEM_GROUP_CONTAINER:
				iType->type = ITEM_TYPE_CONTAINER;
				break;
			case ITEM_GROUP_DOOR:
				iType->type = ITEM_TYPE_DOOR;
				break;
			case ITEM_GROUP_MAGICFIELD:
				iType->type = ITEM_TYPE_MAGICFIELD;
				break;
			case ITEM_GROUP_TELEPORT:
				iType->type = ITEM_TYPE_TELEPORT;
				break;
			case ITEM_GROUP_NONE:
			case ITEM_GROUP_GROUND:
			case ITEM_GROUP_SPLASH:
			case ITEM_GROUP_FLUID:
			case ITEM_GROUP_CHARGES:
			case ITEM_GROUP_DEPRECATED:
				break;
			default:
				delete iType;
				return ERROR_INVALID_FORMAT;
		}

		flags_t flags;
		if (!itemProps.getType(flags))
		{
			delete iType;
			return ERROR_INVALID_FORMAT;
		}

		iType->blockSolid = hasBitSet(FLAG_BLOCK_SOLID, flags);
		iType->blockProjectile = hasBitSet(FLAG_BLOCK_PROJECTILE, flags);
		iType->blockPathFind = hasBitSet(FLAG_BLOCK_PATHFIND, flags);
		iType->hasHeight = hasBitSet(FLAG_HAS_HEIGHT, flags);
		iType->usable = hasBitSet(FLAG_USABLE, flags);
		iType->pickupable = hasBitSet(FLAG_PICKUPABLE, flags);
		iType->movable = hasBitSet(FLAG_MOVABLE, flags);
		iType->stackable = hasBitSet(FLAG_STACKABLE, flags);
		iType->alwaysOnTop = hasBitSet(FLAG_ALWAYSONTOP, flags);
		iType->isVertical = hasBitSet(FLAG_VERTICAL, flags);
		iType->isHorizontal = hasBitSet(FLAG_HORIZONTAL, flags);
		iType->isHangable = hasBitSet(FLAG_HANGABLE, flags);
		iType->allowDistRead = hasBitSet(FLAG_ALLOWDISTREAD, flags);
		iType->rotable = hasBitSet(FLAG_ROTABLE, flags);
		iType->canReadText = hasBitSet(FLAG_READABLE, flags);
		iType->lookThrough = hasBitSet(FLAG_LOOKTHROUGH, flags);
		iType->forceUse = hasBitSet(FLAG_FORCEUSE, flags);

		attribute_t attr;
		while (itemProps.getType(attr))
		{
			datasize_t length = 0;
			if (!itemProps.getType(length))
			{
				delete iType;
				return ERROR_INVALID_FORMAT;
			}

			switch (attr)
			{
				case ITEM_ATTR_SERVERID:
				{
					uint16_t serverId;
					if (length != sizeof(uint16_t) || !itemProps.getShort(serverId))
					{
						delete iType;
						return ERROR_INVALID_FORMAT;
					}

					if (serverId > CUSTOM_SERVER_ID_MIN && serverId < CUSTOM_SERVER_ID_MAX)
					{
						serverId -= CUSTOM_SERVER_ID_OFFSET;
					}
					else if (lastId > 99 && lastId != serverId - 1)
					{
						static ItemType dummyItemType;
						while (lastId != serverId - 1)
						{
							dummyItemType.id = ++lastId;
							items.addElement(&dummyItemType, lastId);
						}
					}

					iType->id = serverId;
					lastId = serverId;
					break;
				}
				case ITEM_ATTR_CLIENTID:
				{
					uint16_t clientId;
					if (length != sizeof(uint16_t) || !itemProps.getShort(clientId))
					{
						delete iType;
						return ERROR_INVALID_FORMAT;
					}
					iType->clientId = clientId;
					break;
				}
				case ITEM_ATTR_SPEED:
				{
					uint16_t speed;
					if (length != sizeof(uint16_t) || !itemProps.getShort(speed))
					{
						delete iType;
						return ERROR_INVALID_FORMAT;
					}

					iType->speed = speed;
					break;
				}
				case ITEM_ATTR_LIGHT2:
				{
					if (length != sizeof(lightBlock2))
					{
						delete iType;
						return ERROR_INVALID_FORMAT;
					}

					lightBlock2* block;
					if (!itemProps.getStruct(block))
					{
						delete iType;
						return ERROR_INVALID_FORMAT;
					}

					iType->lightLevel = block->lightLevel;
					iType->lightColor = block->lightColor;
					break;
				}
				case ITEM_ATTR_TOPORDER:
				{
					uint8_t topOrder;
					if (length != sizeof(uint8_t) || !itemProps.getByte(topOrder))
					{
						delete iType;
						return ERROR_INVALID_FORMAT;
					}

					iType->alwaysOnTopOrder = topOrder;
					break;
				}
				case ITEM_ATTR_WAREID:
				{
					uint16_t wareId;
					if (length != sizeof(uint16_t) || !itemProps.getShort(wareId))
					{
						delete iType;
						return ERROR_INVALID_FORMAT;
					}

					iType->wareId = wareId;
					break;
				}
				case ITEM_ATTR_NAME:
				{
					std::string name;
					if (!itemProps.getString(name, length))
					{
						delete iType;
						return ERROR_INVALID_FORMAT;
					}

					iType->name = name;
					break;
				}
				default:
				{
					if (!itemProps.skip(length))
					{
						delete iType;
						return ERROR_INVALID_FORMAT;
					}
					break;
				}
			}
		}

		items.addElement(iType, iType->id);
		if (iType->clientId)
		{
			reverseItemMap.emplace(iType->clientId, iType->id);
		}
	}
	return ERROR_NONE;
}

bool Items::loadFromXml()
{
	pugi::xml_document doc;
	pugi::xml_parse_result parseResult = doc.load_file(getFilePath(FILE_TYPE_OTHER, "items/items.xml").c_str());
	if (!parseResult)
	{
		std::clog << "[Warning - Items::loadFromXml] Cannot load items file.\n" << parseResult.description() << "\n";
		return false;
	}

	pugi::xml_node root = doc.child("items");
	if (!root)
	{
		std::clog << "[Warning - Items::loadFromXml] Malformed items file.\n";
		return false;
	}

	IntegerVec intVector, endVector;
	std::string strValue, endValue;
	StringVec strVector;

	int32_t intValue, id = 0, endId = 0, fromId = 0, toId = 0;
	for (pugi::xml_node node = root.first_child(); node; node = node.next_sibling())
	{
		if (node.type() != pugi::node_element || std::strcmp(node.name(), "item") != 0)
			continue;

		if (readXMLString(node, "id", strValue))
		{
			strVector = explodeString(strValue, ";");
			for (auto& entry : strVector)
			{
				intVector = vectorAtoi(explodeString(entry, "-"));
				if (intVector.size() > 1)
				{
					int32_t i = intVector[0];
					while (i <= intVector[1])
						parseItemNode(node, i++);
				}
				else
				{
					parseItemNode(node, atoi(entry.c_str()));
				}
			}
		}
		else if (readXMLString(node, "fromid", strValue) && readXMLString(node, "toid", endValue))
		{
			intVector = vectorAtoi(explodeString(strValue, ";"));
			endVector = vectorAtoi(explodeString(endValue, ";"));
			if (!intVector.empty() && intVector.size() == endVector.size())
			{
				size_t size = intVector.size();
				for (size_t i = 0; i < size; ++i)
				{
					while (intVector[i] <= endVector[i])
						parseItemNode(node, intVector[i]++);
				}
			}
			else
			{
				std::clog << "[Warning - Items::loadFromXml] Malformed entry (from: \"" << strValue << "\", to: \"" << endValue << "\")\n";
			}
		}
		else
		{
			std::clog << "[Warning - Items::loadFromXml] No itemid found at line " << node.offset_debug() << "\n";
		}
	}

	const ItemType* it;
	for (uint32_t i = 0; i < Item::items.size(); ++i)
	{
		if (!(it = Item::items.getElement(i)))
			continue;

		if ((it->transformBed[PLAYERSEX_FEMALE] || it->transformBed[PLAYERSEX_MALE]) && it->type != ITEM_TYPE_BED)
			std::clog << "[Warning - Items::loadFromXml] Item " << it->id << " is not set as a bed-type.\n";
	}

	parseResult = doc.load_file(getFilePath(FILE_TYPE_OTHER, "items/randomization.xml").c_str());
	if (!parseResult)
	{
		std::clog << "[Warning - Items::loadFromXml] Cannot load randomization file.\n" << parseResult.description() << "\n";
		return false;
	}

	root = doc.child("randomization");
	if (!root)
	{
		std::clog << "[Warning - Items::loadFromXml] Malformed randomization file.\n";
		return false;
	}

	for (pugi::xml_node node = root.first_child(); node; node = node.next_sibling())
	{
		if (node.type() != pugi::node_element)
			continue;

		if (std::strcmp(node.name(), "config") == 0)
		{
			if (readXMLInteger(node, "chance", intValue) || readXMLInteger(node, "defaultChance", intValue))
			{
				if (intValue > 100)
				{
					intValue = 100;
					std::clog << "[Warning - Items::loadFromXml] Randomize chance cannot be higher than 100.\n";
				}
				m_randomizationChance = intValue;
			}
		}
		else if (std::strcmp(node.name(), "palette") == 0)
		{
			if (!readXMLString(node, "randomize", strValue))
				continue;

			IntegerVec itemList = vectorAtoi(explodeString(strValue, ";"));
			if (itemList.size() < 2)
				itemList = vectorAtoi(explodeString(strValue, "-"));

			if (itemList.size() > 1)
			{
				if (itemList[0] < itemList[1])
				{
					fromId = itemList[0];
					toId = itemList[1];
				}
				else
				{
					std::clog << "[Warning - Items::loadFromXml] Randomize min cannot be higher than max.\n";
				}
			}

			int32_t chance = getRandomizationChance();
			if (readXMLInteger(node, "chance", intValue))
			{
				if (intValue > 100)
				{
					intValue = 100;
					std::clog << "[Warning - Items::loadFromXml] Randomize chance cannot be higher than 100.\n";
				}
				chance = intValue;
			}

			if (readXMLInteger(node, "itemid", id))
			{
				parseRandomizationBlock(id, fromId, toId, chance);
			}
			else if (readXMLInteger(node, "fromid", id) && readXMLInteger(node, "toid", endId))
			{
				while (id <= endId)
					parseRandomizationBlock(id++, fromId, toId, chance);
			}
		}
	}

	return true;
}

void Items::parseItemNode(pugi::xml_node itemNode, uint32_t id)
{
	std::string strValue;
	if (id > CUSTOM_SERVER_ID_MIN && id < CUSTOM_SERVER_ID_MAX)
	{
		id -= CUSTOM_SERVER_ID_OFFSET;
		ItemType* iType = new ItemType();
		iType->id = id;
		items.addElement(iType, iType->id);
	}

	bool override = readXMLString(itemNode, "override", strValue) && booleanString(strValue);
	ItemType& it = Item::items.getItemType(id);
	if (it.loaded)
	{
		if (override)
		{
			if (it.hasAbilities())
			{
				memset(it.getAbilities()->fieldAbsorb, 0, sizeof(it.getAbilities()->fieldAbsorb));
				memset(it.getAbilities()->absorb, 0, sizeof(it.getAbilities()->absorb));
				for (uint32_t j = REFLECT_FIRST; j <= REFLECT_LAST; ++j)
				{
					memset(it.getAbilities()->reflect[j], 0, sizeof(it.getAbilities()->reflect[j]));
				}
			}
		}
		else
		{
			std::clog << "[Warning - Items::parseItemNode] Duplicate registered item with id " << id << "\n";
		}
	}
	else
	{
		it.loaded = true;
	}

	if (readXMLString(itemNode, "name", strValue))
		it.name = strValue;

	if (readXMLString(itemNode, "article", strValue))
		it.article = strValue;

	if (readXMLString(itemNode, "plural", strValue))
		it.pluralName = strValue;

	if (readXMLString(itemNode, "primarytype", strValue))
		it.primaryType = strValue;

	for (pugi::xml_node itemAttributesNode = itemNode.first_child(); itemAttributesNode;
		itemAttributesNode = itemAttributesNode.next_sibling())
	{
		if (!readXMLString(itemAttributesNode, "key", strValue))
			continue;

		std::string tmpStrValue = asLowerCaseString(strValue);
		std::string value;
		readXMLString(itemAttributesNode, "value", value);

		if (applyBasicInfo(it, itemAttributesNode, tmpStrValue, value))
			continue;
		if (applyCombatStats(it, itemAttributesNode, tmpStrValue, value))
			continue;
		if (applyWeaponData(it, itemAttributesNode, tmpStrValue, value))
			continue;
		if (applyFlags(it, itemAttributesNode, tmpStrValue, value))
			continue;
		if (applyTextData(it, itemAttributesNode, tmpStrValue, value))
			continue;
		if (applySpecial(it, itemAttributesNode, tmpStrValue, value))
			continue;
		if (applyEconomy(it, itemAttributesNode, tmpStrValue, value))
			continue;
		if (applyVisualsAndRange(it, itemAttributesNode, tmpStrValue, value))
			continue;
		if (applyDecayAndTransforms(it, itemAttributesNode, tmpStrValue, value))
			continue;
		if (applyChargesAndDisplay(it, itemAttributesNode, tmpStrValue, value))
			continue;
		if (applyAmmoAndAccuracy(it, itemAttributesNode, tmpStrValue, value))
			continue;
		if (applyAbilitiesCore(it, itemAttributesNode, tmpStrValue, value))
			continue;
		if (applySkillAndStatBonuses(it, itemAttributesNode, tmpStrValue, value))
			continue;
		if (applyResistancesAndAbsorb(it, itemAttributesNode, tmpStrValue, value))
			continue;
		if (applyReflects(it, itemAttributesNode, tmpStrValue, value))
			continue;
		if (applyConditionSuppressions(it, itemAttributesNode, tmpStrValue, value))
			continue;
		if (applyFieldDefinition(it, itemAttributesNode, tmpStrValue, value))
			continue;
		if (applyElementalDamage(it, itemAttributesNode, tmpStrValue, value))
			continue;
		if (applyBedAndSexTransforms(it, itemAttributesNode, tmpStrValue, value))
			continue;
		if (applyMiscCompat(it, itemAttributesNode, tmpStrValue, value))
			continue;
		if (applyCustomAttributes(it, itemAttributesNode, tmpStrValue, value))
			continue;

		std::clog << "[Warning - Items::parseItemNode] Unknown attribute " << tmpStrValue << "\n";
	}

	if (it.pluralName.empty() && !it.name.empty())
	{
		it.pluralName = it.name;
		if (it.showCount)
		{
			it.pluralName += "s";
		}
	}

	if (it.hasAbilities())
	{
		normalizeAbilities(it.getAbilities());
	}
}

constexpr uint32_t strHash(const char* s)
{
	uint32_t h = 0;

	while (*s)
		h = 31 * h + static_cast<unsigned char>(*s++);

	return h;
}

bool Items::applyBasicInfo(ItemType& it, pugi::xml_node node, const std::string& key, const std::string& value)
{
	switch (strHash(key.c_str()))
	{
		case strHash("type"):
		{
			std::string v = asLowerCaseString(value);
			static const std::unordered_map<std::string, ItemTypes_t> typeMap = {
				{"container", ITEM_TYPE_CONTAINER},
				{"key", ITEM_TYPE_KEY},
				{"magicfield", ITEM_TYPE_MAGICFIELD},
				{"depot", ITEM_TYPE_DEPOT},
				{"mailbox", ITEM_TYPE_MAILBOX},
				{"trashholder", ITEM_TYPE_TRASHHOLDER},
				{"teleport", ITEM_TYPE_TELEPORT},
				{"door", ITEM_TYPE_DOOR},
				{"bed", ITEM_TYPE_BED},
				{"rune", ITEM_TYPE_RUNE}
			};

			auto itType = typeMap.find(v);

			if (itType != typeMap.end())
			{
				it.type = itType->second;

				if (it.type == ITEM_TYPE_CONTAINER)
				{
					it.group = ITEM_GROUP_CONTAINER;
				}
			}
			else
			{
				std::clog << "[Warning - Items::applyBasicInfo] Item " << it.id << " unknown type " << value << "\n";
			}

			return true;
		}
		case strHash("description"):
			it.description = value;
			return true;
		case strHash("runespellname"):
			it.runeSpellName = value;
			return true;
		case strHash("weight"):
		{
			int32_t val;
			if (readXMLInteger(node, "value", val))
			{
				it.weight = (val < 0 ? 0 : val);
			}
			return true;
		}
		default:
			return false;
	}
}

bool Items::applyCombatStats(ItemType& it, pugi::xml_node node, const std::string& key, const std::string&)
{
	int32_t intValue = 0;

	auto setWithChance = [&](int32_t& chanceField, int32_t& base, int32_t& rndMin, int32_t& rndMax)
	{
		if (readXMLInteger(node, "chance", intValue))
			chanceField = clamp14(intValue, 0, 100);

		return setStatField<int32_t>(node, intValue, base, rndMin, rndMax);
	};

	switch (strHash(key.c_str()))
	{
		case strHash("armor"):
			return setStatField<int32_t>(node, intValue, it.armor, it.armorRndMin, it.armorRndMax);

		case strHash("defense"):
			return setStatField<int32_t>(node, intValue, it.defense, it.defenseRndMin, it.defenseRndMax);

		case strHash("attack"):
			return setStatField<int32_t>(node, intValue, it.attack, it.attackRndMin, it.attackRndMax);

		case strHash("extradefense"):
		case strHash("extradef"):
			return setWithChance(it.extraDefenseChance, it.extraDefense, it.extraDefenseRndMin, it.extraDefenseRndMax);

		case strHash("extraattack"):
		case strHash("extraatk"):
			return setWithChance(it.extraAttackChance, it.extraAttack, it.extraAttackRndMin, it.extraAttackRndMax);

		case strHash("attackspeed"):
			if (readXMLInteger(node, "chance", intValue))
				it.attackSpeedChance = clamp14(intValue, 0, 100);
			if (readXMLInteger(node, "value", intValue))
				it.attackSpeed = static_cast<uint32_t>(intValue < 0 ? 0 : intValue);
			if (readXMLInteger(node, "random_min", intValue))
				it.attackSpeedRndMin = intValue;
			if (readXMLInteger(node, "random_max", intValue))
				it.attackSpeedRndMax = intValue;
			return true;

		case strHash("criticalhitchance"):
			if (readXMLInteger(node, "value", intValue))
				it.criticalHitChance = clamp14(intValue, 0, 100);
			return true;

		case strHash("reduceskillloss"):
			if (readXMLInteger(node, "value", intValue))
				it.reduceSkillLoss = intValue < 0 ? 0 : intValue;
			return true;

		case strHash("breakchance"):
			if (readXMLInteger(node, "value", intValue))
				it.breakChance = clamp14(intValue, 0, 100);
			return true;

		default:
			return false;
	}
}

bool Items::applyWeaponData(ItemType& it, pugi::xml_node node, const std::string& key, const std::string& value)
{
	std::string v = asLowerCaseString(value);
	int32_t intValue = 0;

	switch (strHash(key.c_str()))
	{
		case strHash("weapontype"):
		{
			static const std::unordered_map<std::string, WeaponType_t> weaponMap = {
				{"sword", WEAPON_SWORD},
				{"club", WEAPON_CLUB},
				{"axe", WEAPON_AXE},
				{"shield", WEAPON_SHIELD},
				{"distance", WEAPON_DIST},
				{"dist", WEAPON_DIST},
				{"wand", WEAPON_WAND},
				{"rod", WEAPON_WAND},
				{"ammunition", WEAPON_AMMO},
				{"ammo", WEAPON_AMMO},
				{"fist", WEAPON_FIST}};
			auto itWeapon = weaponMap.find(v);
			if (itWeapon != weaponMap.end())
			{
				it.weaponType = itWeapon->second;
			}
			return true;
		}

		case strHash("slot"):
		case strHash("slottype"):
		{
			struct SlotInfo
			{
				uint32_t slotFlag;
				int wield;
				bool clearOther;
				uint32_t clearMask;
			};

			static const std::unordered_map<std::string, SlotInfo> slotMap = {
				{"head", {SLOTP_HEAD, SLOT_HEAD, false, 0}},
				{"body", {SLOTP_ARMOR, SLOT_ARMOR, false, 0}},
				{"legs", {SLOTP_LEGS, SLOT_LEGS, false, 0}},
				{"feet", {SLOTP_FEET, SLOT_FEET, false, 0}},
				{"backpack", {SLOTP_BACKPACK, SLOT_BACKPACK, false, 0}},
				{"two-handed", {SLOTP_TWO_HAND, SLOT_TWO_HAND, false, 0}},
				{"right-hand", {0, SLOT_RIGHT, true, SLOTP_LEFT}},
				{"left-hand", {0, SLOT_LEFT, true, SLOTP_RIGHT}},
				{"necklace", {SLOTP_NECKLACE, SLOT_NECKLACE, false, 0}},
				{"ring", {SLOTP_RING, SLOT_RING, false, 0}},
				{"ammo", {SLOTP_AMMO, SLOT_AMMO, false, 0}},
				{"hand", {0, SLOT_HAND, false, 0}}
			};
			auto itSlot = slotMap.find(v);
			if (itSlot != slotMap.end())
			{
				if (itSlot->second.clearOther)
				{
					it.slotPosition &= ~itSlot->second.clearMask;
				}
				else
				{
					it.slotPosition |= itSlot->second.slotFlag;
				}
				it.wieldPosition = itSlot->second.wield;
			}
			return true;
		}

		case strHash("ammotype"):
		{
			Ammo_t ammo = getAmmoType(value);
			if (ammo != AMMO_NONE)
			{
				it.ammoType = ammo;
			}
			return true;
		}

		case strHash("shoottype"):
		{
			ShootEffect_t shoot = getShootType(value);
			if (shoot != SHOOT_EFFECT_UNKNOWN)
			{
				it.shootType = shoot;
			}
			return true;
		}

		case strHash("effect"):
		{
			MagicEffect_t effect = getMagicEffect(value);
			if (effect != MAGIC_EFFECT_UNKNOWN)
			{
				it.magicEffect = effect;
			}
			return true;
		}

		case strHash("range"):
		{
			if (readXMLInteger(node, "value", intValue))
			{
				it.shootRange = static_cast<uint32_t>(intValue < 0 ? 0 : intValue);
			}
			return true;
		}

		default:
			return false;
	}
}

bool Items::applyFlags(ItemType& it, pugi::xml_node node, const std::string& key, const std::string&)
{
	int32_t intValue = 0;

	switch (strHash(key.c_str()))
	{
		case strHash("clientid"):
			if (readXMLInteger(node, "value", intValue))
			{
				it.clientId = static_cast<uint16_t>(intValue);
				if (it.group == ITEM_GROUP_DEPRECATED)
				{
					it.group = ITEM_GROUP_NONE;
				}
			}
			return true;

		case strHash("cache"):
			return setBoolFlag(node, "value", it.cache);

		case strHash("blocksolid"):
		case strHash("blocking"):
			return setBoolFlag(node, "value", it.blockSolid);

		case strHash("blockprojectile"):
			return setBoolFlag(node, "value", it.blockProjectile);

		case strHash("blockpathfind"):
		case strHash("blockpathing"):
		case strHash("blockpath"):
			return setBoolFlag(node, "value", it.blockPathFind);

		case strHash("showcount"):
			return setBoolFlag(node, "value", it.showCount);

		case strHash("movable"):
		case strHash("moveable"):
			return setBoolFlag(node, "value", it.movable);

		case strHash("vertical"):
		case strHash("isvertical"):
			return setBoolFlag(node, "value", it.isVertical);

		case strHash("horizontal"):
		case strHash("ishorizontal"):
			return setBoolFlag(node, "value", it.isHorizontal);

		case strHash("pickupable"):
			return setBoolFlag(node, "value", it.pickupable);

		case strHash("allowdistread"):
			return setBoolFlag(node, "value", it.allowDistRead);

		case strHash("allowpickupable"):
			return setBoolFlag(node, "value", it.allowPickupable);

		case strHash("forceserialize"):
		case strHash("forceserialization"):
		case strHash("forcesave"):
			return setBoolFlag(node, "value", it.forceSerialize);

		case strHash("specialdoor"):
			return setBoolFlag(node, "value", it.specialDoor);

		case strHash("closingdoor"):
			return setBoolFlag(node, "value", it.closingDoor);

		case strHash("lightlevel"):
			return setIntField(node, "value", it.lightLevel);

		case strHash("lightcolor"):
			return setIntField(node, "value", it.lightColor);

		case strHash("rotateto"):
			return setIntField(node, "value", it.rotateTo);

		case strHash("leveldoor"):
			return setIntField(node, "value", it.levelDoor);

		default:
			return false;
	}
}

bool Items::applyTextData(ItemType& it, pugi::xml_node node, const std::string& key, const std::string& value)
{
	int32_t intValue = 0;

	switch (strHash(key.c_str()))
	{
		case strHash("writeable"):
		case strHash("writable"):
		{
			std::string textValue;
			if (readXMLString(node, "value", textValue))
			{
				it.canWriteText = booleanString(textValue) || (parseInteger32(textValue, intValue) && intValue != 0);
				it.canReadText = it.canWriteText;
			}
			return true;
		}

		case strHash("readable"):
			return setBoolFlag(node, "value", it.canReadText);

		case strHash("maxtextlen"):
		case strHash("maxtextlength"):
			return setIntField(node, "value", it.maxTextLength);

		case strHash("date"):
			return setIntField(node, "value", it.date);

		case strHash("writeonceitemid"):
			return setIntField(node, "value", it.writeOnceItemId);

		case strHash("text"):
			it.text = value;
			return true;

		case strHash("author"):
		case strHash("writer"):
			it.writer = value;
			return true;

		default:
			return false;
	}
}

bool Items::applySpecial(ItemType& it, pugi::xml_node node, const std::string& key, const std::string& value)
{
	int32_t intValue = 0;

	switch (strHash(key.c_str()))
	{
		case strHash("floorchange"):
		{
			static const std::unordered_map<std::string, FloorChange_t> floorMap = {
				{"down", CHANGE_DOWN},
				{"0", CHANGE_DOWN},
				{"north", CHANGE_NORTH},
				{"1", CHANGE_NORTH},
				{"south", CHANGE_SOUTH},
				{"2", CHANGE_SOUTH},
				{"west", CHANGE_WEST},
				{"3", CHANGE_WEST},
				{"east", CHANGE_EAST},
				{"4", CHANGE_EAST},
				{"northex", CHANGE_NORTH_EX},
				{"northalt", CHANGE_NORTH_EX},
				{"5", CHANGE_NORTH_EX},
				{"southex", CHANGE_SOUTH_EX},
				{"southalt", CHANGE_SOUTH_EX},
				{"6", CHANGE_SOUTH_EX},
				{"westex", CHANGE_WEST_EX},
				{"westalt", CHANGE_WEST_EX},
				{"7", CHANGE_WEST_EX},
				{"eastex", CHANGE_EAST_EX},
				{"eastalt", CHANGE_EAST_EX},
				{"8", CHANGE_EAST_EX}};
			std::string v = asLowerCaseString(value);
			auto itFloor = floorMap.find(v);
			if (itFloor != floorMap.end())
			{
				it.floorChange[itFloor->second] = true;
			}
			else
			{
				std::clog << "[Warning - Items::applySpecial] Item " << it.id << " unknown floorchange " << value << "\n";
			}
			return true;
		}

		case strHash("corpsetype"):
		{
			static const std::unordered_map<std::string, RaceType_t> corpseMap = {
				{"venom", RACE_VENOM},
				{"blood", RACE_BLOOD},
				{"undead", RACE_UNDEAD},
				{"fire", RACE_FIRE},
				{"energy", RACE_ENERGY}};
			std::string v = asLowerCaseString(value);
			auto itCorpse = corpseMap.find(v);
			if (itCorpse != corpseMap.end())
			{
				it.corpseType = itCorpse->second;
			}
			else
			{
				std::clog << "[Warning - Items::applySpecial] Item " << it.id << " unknown corpseType " << value << "\n";
			}
			return true;
		}

		case strHash("containersize"):
			if (readXMLInteger(node, "value", intValue))
			{
				it.maxItems = (intValue < 0 ? 0 : intValue);
				if (it.group == ITEM_GROUP_NONE)
				{
					it.group = ITEM_GROUP_CONTAINER;
					it.type = ITEM_TYPE_CONTAINER;
				}
			}
			return true;

		case strHash("fluidsource"):
		{
			std::string v = asLowerCaseString(value);
			FluidTypes_t fluid = getFluidType(v);
			if (fluid != FLUID_NONE)
			{
				it.fluidSource = fluid;
			}
			else
			{
				std::clog << "[Warning - Items::applySpecial] Item " << it.id << " unknown fluidSource " << value << "\n";
			}
			return true;
		}

		default:
			return false;
	}
}

bool Items::applyEconomy(ItemType& it, pugi::xml_node node, const std::string& key, const std::string&)
{
	int32_t intValue = 0;

	switch (strHash(key.c_str()))
	{
		case strHash("wareid"):
			return setIntField(node, "value", it.wareId);

		case strHash("worth"):
			if (readXMLInteger(node, "value", intValue))
			{
				if (intValue < 0)
				{
					intValue = 0;
				}
				auto itMoney = moneyMap.find(intValue);
				if (itMoney != moneyMap.end())
				{
					std::clog << "[Warning - Items::applyEconomy] Item " << it.id << " duplicated money item with worth " << intValue << "\n";
				}
				else
				{
					moneyMap.emplace(intValue, it.id);
					it.worth = static_cast<uint32_t>(intValue);
				}
			}
			return true;

		default:
			return false;
	}
}

bool Items::applyVisualsAndRange(ItemType& it, pugi::xml_node node, const std::string& key, const std::string& value)
{
	int32_t intValue = 0;

	switch (strHash(key.c_str()))
	{
		case strHash("lightlevel"):
			return setIntField(node, "value", it.lightLevel);

		case strHash("lightcolor"):
			return setIntField(node, "value", it.lightColor);

		case strHash("rotateto"):
			return setIntField(node, "value", it.rotateTo);

		case strHash("range"):
			if (readXMLInteger(node, "value", intValue))
			{
				it.shootRange = static_cast<uint32_t>(intValue < 0 ? 0 : intValue);
			}
			return true;

		case strHash("effect"):
		{
			MagicEffect_t effect = getMagicEffect(value);
			if (effect != MAGIC_EFFECT_UNKNOWN)
			{
				it.magicEffect = effect;
			}
			else
			{
				std::clog << "[Warning - Items::applyVisualsAndRange] Item " << it.id << " unknown effect " << value << "\n";
			}
			return true;
		}

		default:
			return false;
	}
}

bool Items::applyDecayAndTransforms(ItemType& it, pugi::xml_node node, const std::string& key, const std::string&)
{
	int32_t intValue = 0;

	switch (strHash(key.c_str()))
	{
		case strHash("stopduration"):
			return setBoolFlag(node, "value", it.stopTime);

		case strHash("decayto"):
		case strHash("destroyto"):
			return setIntField(node, "value", it.decayTo);

		case strHash("transformequipto"):
		case strHash("onequipto"):
			return setIntField(node, "value", it.transformEquipTo);

		case strHash("transformdeequipto"):
		case strHash("ondeequipto"):
			return setIntField(node, "value", it.transformDeEquipTo);

		case strHash("transformto"):
		case strHash("transformuseto"):
		case strHash("onuseto"):
			return setIntField(node, "value", it.transformUseTo);

		case strHash("duration"):
			if (readXMLInteger(node, "value", intValue))
			{
				it.decayTime = (intValue < 0 ? 0 : intValue);
				it.decayTimeMax = 0;
			}
			else
			{
				int32_t minDuration = 0, maxDuration = 0;
				if (!readXMLInteger(node, "minvalue", minDuration) || !readXMLInteger(node, "maxvalue", maxDuration) || minDuration <= 0 ||
					maxDuration < minDuration || maxDuration > std::numeric_limits<int32_t>::max() / 1000)
				{
					std::clog << "[Error - Items::applyDecayAndTransforms] Invalid duration for item " << it.id << ".\n";
					return true;
				}

				it.decayTime = static_cast<uint32_t>(minDuration);
				it.decayTimeMax = static_cast<uint32_t>(maxDuration);
			}
			return true;

		case strHash("showduration"):
			return setBoolFlag(node, "value", it.showDuration);

		case strHash("charges"):
			return setIntField(node, "value", it.charges);

		case strHash("showcharges"):
			return setBoolFlag(node, "value", it.showCharges);

		case strHash("showattributes"):
			return setBoolFlag(node, "value", it.showAttributes);

		default:
			return false;
	}
}

bool Items::applyChargesAndDisplay(ItemType& it, pugi::xml_node node, const std::string& key, const std::string&)
{
	switch (strHash(key.c_str()))
	{
		case strHash("charges"):
			return setIntField(node, "value", it.charges);

		case strHash("showcharges"):
			return setBoolFlag(node, "value", it.showCharges);

		case strHash("showattributes"):
			return setBoolFlag(node, "value", it.showAttributes);

		case strHash("showduration"):
			return setBoolFlag(node, "value", it.showDuration);

		default:
			return false;
	}
}

bool Items::applyAmmoAndAccuracy(ItemType& it, pugi::xml_node node, const std::string& key, const std::string& value)
{
	int32_t intValue = 0;

	auto setClamped = [&](int minVal, int maxVal, int32_t& field)
	{
		if (readXMLInteger(node, "value", intValue))
		{
			field = clamp14(intValue, minVal, maxVal);
			return true;
		}
		return false;
	};

	switch (strHash(key.c_str()))
	{
		case strHash("breakchance"):
			return setClamped(0, 100, it.breakChance);

		case strHash("hitchance"):
			return setClamped(-100, 100, it.hitChance);

		case strHash("maxhitchance"):
			return setClamped(0, 100, it.maxHitChance);

		case strHash("dualwield"):
			return setBoolFlag(node, "value", it.dualWield);

		case strHash("ammoaction"):
		{
			AmmoAction_t ammo = getAmmoAction(value);
			if (ammo != AMMOACTION_NONE)
			{
				it.ammoAction = ammo;
			}
			else
			{
				std::clog << "[Warning - Items::applyAmmoAndAccuracy] Item " << it.id << " unknown ammoAction " << value << "\n";
			}
			return true;
		}

		default:
			return false;
	}
}

bool Items::applyAbilitiesCore(ItemType& it, pugi::xml_node node, const std::string& key, const std::string&)
{
	int32_t intValue = 0;
	Abilities* ab = it.getAbilities();

	auto setBoolAbility = [&](bool& field)
	{
		return setBoolFlag(node, "value", field);
	};

	auto setIntAbility = [&](int32_t& field, bool regen = false)
	{
		if (readXMLInteger(node, "value", intValue))
		{
			field = (intValue < 0 ? 0 : intValue);
			if (regen)
			{
				ab->regeneration = true;
			}
			return true;
		}
		return false;
	};

	switch (strHash(key.c_str()))
	{
		case strHash("preventloss"):
			return setBoolAbility(ab->preventLoss);

		case strHash("preventdrop"):
			return setBoolAbility(ab->preventDrop);

		case strHash("invisible"):
			return setBoolAbility(ab->invisible);

		case strHash("manashield"):
			return setBoolAbility(ab->manaShield);

		case strHash("speed"):
			return setIntAbility(ab->speed);

		case strHash("healthgain"):
			return setIntAbility(ab->healthGain, true);

		case strHash("healthticks"):
			return setIntAbility(ab->healthTicks, true);

		case strHash("managain"):
			return setIntAbility(ab->manaGain, true);

		case strHash("manaticks"):
			return setIntAbility(ab->manaTicks, true);

		default:
			return false;
	}
}

bool Items::applySkillAndStatBonuses(ItemType& it, pugi::xml_node node, const std::string& key, const std::string&)
{
	int32_t intValue = 0;
	Abilities* ab = it.getAbilities();

	switch (strHash(key.c_str()))
	{
		case strHash("skillsword"):
			if (readXMLInteger(node, "value", intValue))
			{
				ab->skills[SKILL_SWORD] = (intValue < 0 ? 0 : intValue);
			}
			return true;

		case strHash("skillaxe"):
			if (readXMLInteger(node, "value", intValue))
			{
				ab->skills[SKILL_AXE] = (intValue < 0 ? 0 : intValue);
			}
			return true;

		case strHash("skillclub"):
			if (readXMLInteger(node, "value", intValue))
			{
				ab->skills[SKILL_CLUB] = (intValue < 0 ? 0 : intValue);
			}
			return true;

		case strHash("skilldist"):
			if (readXMLInteger(node, "value", intValue))
			{
				ab->skills[SKILL_DIST] = (intValue < 0 ? 0 : intValue);
			}
			return true;

		case strHash("skillfish"):
			if (readXMLInteger(node, "value", intValue))
			{
				ab->skills[SKILL_FISH] = (intValue < 0 ? 0 : intValue);
			}
			return true;

		case strHash("skillshield"):
			if (readXMLInteger(node, "value", intValue))
			{
				ab->skills[SKILL_SHIELD] = (intValue < 0 ? 0 : intValue);
			}
			return true;

		case strHash("skillfist"):
			if (readXMLInteger(node, "value", intValue))
			{
				ab->skills[SKILL_FIST] = (intValue < 0 ? 0 : intValue);
			}
			return true;

		case strHash("maxhealthpoints"):
		case strHash("maxhitpoints"):
			if (readXMLInteger(node, "value", intValue))
			{
				ab->stats[STAT_MAXHEALTH] = (intValue < 0 ? 0 : intValue);
			}
			return true;

		case strHash("maxmanapoints"):
			if (readXMLInteger(node, "value", intValue))
			{
				ab->stats[STAT_MAXMANA] = (intValue < 0 ? 0 : intValue);
			}
			return true;

		case strHash("soulpoints"):
			if (readXMLInteger(node, "value", intValue))
			{
				ab->stats[STAT_SOUL] = (intValue < 0 ? 0 : intValue);
			}
			return true;

		case strHash("magiclevelpoints"):
		case strHash("magicpoints"):
			if (readXMLInteger(node, "value", intValue))
			{
				ab->stats[STAT_MAGICLEVEL] = (intValue < 0 ? 0 : intValue);
			}
			return true;

		case strHash("maxhealthpercent"):
		case strHash("maxhitpointspercent"):
			if (readXMLInteger(node, "value", intValue))
			{
				ab->statsPercent[STAT_MAXHEALTH] = clamp14(intValue, -100, 100);
			}
			return true;

		case strHash("maxmanapercent"):
		case strHash("maxmanapointspercent"):
			if (readXMLInteger(node, "value", intValue))
			{
				ab->statsPercent[STAT_MAXMANA] = clamp14(intValue, -100, 100);
			}
			return true;

		case strHash("soulpercent"):
		case strHash("soulpointspercent"):
			if (readXMLInteger(node, "value", intValue))
			{
				ab->statsPercent[STAT_SOUL] = clamp14(intValue, -100, 100);
			}
			return true;

		case strHash("magiclevelpercent"):
		case strHash("magicpointspercent"):
			if (readXMLInteger(node, "value", intValue))
			{
				ab->statsPercent[STAT_MAGICLEVEL] = clamp14(intValue, -100, 100);
			}
			return true;

		case strHash("increasemagicvalue"):
			if (readXMLInteger(node, "value", intValue))
			{
				ab->increment[MAGIC_VALUE] = (intValue < 0 ? 0 : intValue);
			}
			return true;

		case strHash("increasemagicpercent"):
			if (readXMLInteger(node, "value", intValue))
			{
				ab->increment[MAGIC_PERCENT] = (intValue < 0 ? 0 : intValue);
			}
			return true;

		case strHash("increasehealingvalue"):
			if (readXMLInteger(node, "value", intValue))
			{
				ab->increment[HEALING_VALUE] = (intValue < 0 ? 0 : intValue);
			}
			return true;

		case strHash("increasehealingpercent"):
			if (readXMLInteger(node, "value", intValue))
			{
				ab->increment[HEALING_PERCENT] = (intValue < 0 ? 0 : intValue);
			}
			return true;

		default:
			return false;
	}
}

bool Items::applyResistancesAndAbsorb(ItemType& it, pugi::xml_node node, const std::string& key, const std::string&)
{
	int32_t intValue = 0;
	Abilities* ab = it.getAbilities();

	auto addAbsorb = [&](CombatType_t type)
	{
		if (readXMLInteger(node, "value", intValue))
		{
			ab->absorb[type] += clamp14(intValue, -100, 100);
			return true;
		}
		return false;
	};

	auto addFieldAbsorb = [&](CombatType_t type)
	{
		if (readXMLInteger(node, "value", intValue))
		{
			ab->fieldAbsorb[type] += clamp14(intValue, -100, 100);
			return true;
		}
		return false;
	};

	switch (strHash(key.c_str()))
	{
		case strHash("fieldabsorbpercentenergy"):
			return addFieldAbsorb(COMBAT_ENERGYDAMAGE);

		case strHash("fieldabsorbpercentfire"):
			return addFieldAbsorb(COMBAT_FIREDAMAGE);

		case strHash("fieldabsorbpercentpoison"):
		case strHash("fieldabsorbpercentearth"):
			return addFieldAbsorb(COMBAT_EARTHDAMAGE);

		case strHash("absorbpercentall"):
			if (readXMLInteger(node, "value", intValue))
			{
				intValue = clamp14(intValue, -100, 100);
				for (uint32_t i = (COMBAT_FIRST + 1); i <= COMBAT_LAST; i <<= 1)
				{
					ab->absorb[i] += intValue;
				}
			}
			return true;

		case strHash("absorbpercentelements"):
			if (readXMLInteger(node, "value", intValue))
			{
				intValue = clamp14(intValue, -100, 100);
				ab->absorb[COMBAT_ENERGYDAMAGE] += intValue;
				ab->absorb[COMBAT_FIREDAMAGE] += intValue;
				ab->absorb[COMBAT_EARTHDAMAGE] += intValue;
				ab->absorb[COMBAT_ICEDAMAGE] += intValue;
			}
			return true;

		case strHash("absorbpercentmagic"):
			if (readXMLInteger(node, "value", intValue))
			{
				intValue = clamp14(intValue, -100, 100);
				ab->absorb[COMBAT_ENERGYDAMAGE] += intValue;
				ab->absorb[COMBAT_FIREDAMAGE] += intValue;
				ab->absorb[COMBAT_EARTHDAMAGE] += intValue;
				ab->absorb[COMBAT_ICEDAMAGE] += intValue;
				ab->absorb[COMBAT_HOLYDAMAGE] += intValue;
				ab->absorb[COMBAT_DEATHDAMAGE] += intValue;
			}
			return true;

		case strHash("absorbpercentenergy"):
			return addAbsorb(COMBAT_ENERGYDAMAGE);

		case strHash("absorbpercentfire"):
			return addAbsorb(COMBAT_FIREDAMAGE);

		case strHash("absorbpercentpoison"):
		case strHash("absorbpercentearth"):
			return addAbsorb(COMBAT_EARTHDAMAGE);

		case strHash("absorbpercentice"):
			return addAbsorb(COMBAT_ICEDAMAGE);

		case strHash("absorbpercentholy"):
			return addAbsorb(COMBAT_HOLYDAMAGE);

		case strHash("absorbpercentdeath"):
			return addAbsorb(COMBAT_DEATHDAMAGE);

		case strHash("absorbpercentlifedrain"):
			return addAbsorb(COMBAT_LIFEDRAIN);

		case strHash("absorbpercentmanadrain"):
			return addAbsorb(COMBAT_MANADRAIN);

		case strHash("absorbpercentdrown"):
			return addAbsorb(COMBAT_DROWNDAMAGE);

		case strHash("absorbpercentphysical"):
			return addAbsorb(COMBAT_PHYSICALDAMAGE);

		case strHash("absorbpercenthealing"):
			return addAbsorb(COMBAT_HEALING);

		case strHash("absorbpercentundefined"):
			return addAbsorb(COMBAT_UNDEFINEDDAMAGE);

		default:
			return false;
	}
}

bool Items::applyReflects(ItemType& it, pugi::xml_node node, const std::string& key, const std::string&)
{
	int32_t intValue = 0;
	Abilities* ab = it.getAbilities();

	auto addReflect = [&](int reflectType, CombatType_t combat)
	{
		if (readXMLInteger(node, "value", intValue))
		{
			ab->reflect[reflectType][combat] += clamp14(intValue, -100, 100);
			return true;
		}
		return false;
	};

	auto addReflectGroup = [&](int reflectType, std::initializer_list<CombatType_t> combats)
	{
		if (readXMLInteger(node, "value", intValue))
		{
			intValue = clamp14(intValue, -100, 100);
			for (CombatType_t c : combats)
			{
				ab->reflect[reflectType][c] += intValue;
			}
			return true;
		}
		return false;
	};

	switch (strHash(key.c_str()))
	{
		case strHash("reflectpercentall"):
			if (readXMLInteger(node, "value", intValue))
			{
				intValue = clamp14(intValue, -100, 100);
				for (uint32_t i = (COMBAT_FIRST + 1); i <= COMBAT_LAST; i <<= 1)
				{
					ab->reflect[REFLECT_PERCENT][i] += intValue;
				}
			}
			return true;

		case strHash("reflectpercentelements"):
			return addReflectGroup(REFLECT_PERCENT, {COMBAT_ENERGYDAMAGE, COMBAT_FIREDAMAGE, COMBAT_EARTHDAMAGE, COMBAT_ICEDAMAGE});

		case strHash("reflectpercentmagic"):
			return addReflectGroup(REFLECT_PERCENT, {COMBAT_ENERGYDAMAGE, COMBAT_FIREDAMAGE, COMBAT_EARTHDAMAGE, COMBAT_ICEDAMAGE,
				COMBAT_HOLYDAMAGE, COMBAT_DEATHDAMAGE});

		case strHash("reflectpercentenergy"):
			return addReflect(REFLECT_PERCENT, COMBAT_ENERGYDAMAGE);

		case strHash("reflectpercentfire"):
			return addReflect(REFLECT_PERCENT, COMBAT_FIREDAMAGE);

		case strHash("reflectpercentpoison"):
		case strHash("reflectpercentearth"):
			return addReflect(REFLECT_PERCENT, COMBAT_EARTHDAMAGE);

		case strHash("reflectpercentice"):
			return addReflect(REFLECT_PERCENT, COMBAT_ICEDAMAGE);

		case strHash("reflectpercentholy"):
			return addReflect(REFLECT_PERCENT, COMBAT_HOLYDAMAGE);

		case strHash("reflectpercentdeath"):
			return addReflect(REFLECT_PERCENT, COMBAT_DEATHDAMAGE);

		case strHash("reflectchanceall"):
			if (readXMLInteger(node, "value", intValue))
			{
				intValue = clamp14(intValue, -100, 100);
				for (uint32_t i = (COMBAT_FIRST + 1); i <= COMBAT_LAST; i <<= 1)
				{
					ab->reflect[REFLECT_CHANCE][i] += intValue;
				}
			}
			return true;

		case strHash("reflectchanceelements"):
			return addReflectGroup(REFLECT_CHANCE, {COMBAT_ENERGYDAMAGE, COMBAT_FIREDAMAGE, COMBAT_EARTHDAMAGE, COMBAT_ICEDAMAGE});

		case strHash("reflectchancemagic"):
			return addReflectGroup(REFLECT_CHANCE, {COMBAT_ENERGYDAMAGE, COMBAT_FIREDAMAGE, COMBAT_EARTHDAMAGE, COMBAT_ICEDAMAGE,
				COMBAT_HOLYDAMAGE, COMBAT_DEATHDAMAGE});

		case strHash("reflectchanceenergy"):
			return addReflect(REFLECT_CHANCE, COMBAT_ENERGYDAMAGE);

		case strHash("reflectchancefire"):
			return addReflect(REFLECT_CHANCE, COMBAT_FIREDAMAGE);

		case strHash("reflectchancepoison"):
		case strHash("reflectchanceearth"):
			return addReflect(REFLECT_CHANCE, COMBAT_EARTHDAMAGE);

		case strHash("reflectchanceice"):
			return addReflect(REFLECT_CHANCE, COMBAT_ICEDAMAGE);

		case strHash("reflectchanceholy"):
			return addReflect(REFLECT_CHANCE, COMBAT_HOLYDAMAGE);

		case strHash("reflectchancedeath"):
			return addReflect(REFLECT_CHANCE, COMBAT_DEATHDAMAGE);

		default:
			return false;
	}
}

bool Items::applyConditionSuppressions(ItemType& it, pugi::xml_node node, const std::string& key, const std::string&)
{
	auto setSuppression = [&](uint32_t flag)
	{
		bool enabled = false;
		if (setBoolFlag(node, "value", enabled))
		{
			if (enabled)
			{
				it.getAbilities()->conditionSuppressions |= flag;
			}
			else
			{
				it.getAbilities()->conditionSuppressions &= ~flag;
			}
			return true;
		}
		return false;
	};

	switch (strHash(key.c_str()))
	{
		case strHash("suppressshock"):
			return setSuppression(CONDITION_ENERGY);

		case strHash("suppressburn"):
			return setSuppression(CONDITION_FIRE);

		case strHash("suppresspoison"):
			return setSuppression(CONDITION_POISON);

		case strHash("suppressdrown"):
			return setSuppression(CONDITION_DROWN);

		case strHash("suppressfreeze"):
			return setSuppression(CONDITION_FREEZE);

		case strHash("suppressdazzle"):
			return setSuppression(CONDITION_DAZZLED);

		case strHash("suppresscurse"):
			return setSuppression(CONDITION_CURSED);

		case strHash("suppressparalyze"):
			return setSuppression(CONDITION_PARALYZE);

		case strHash("suppressdrunk"):
			return setSuppression(CONDITION_DRUNK);

		case strHash("suppressregeneration"):
			return setSuppression(CONDITION_REGENERATION);

		case strHash("suppresshaste"):
			return setSuppression(CONDITION_HASTE);

		case strHash("suppressinvisible"):
			return setSuppression(CONDITION_INVISIBLE);

		case strHash("suppressoutfit"):
			return setSuppression(CONDITION_OUTFIT);

		case strHash("suppresslight"):
			return setSuppression(CONDITION_LIGHT);

		default:
			return false;
	}
}

bool Items::applyFieldDefinition(ItemType& it, pugi::xml_node node, const std::string& key, const std::string& value)
{
	switch (strHash(key.c_str()))
	{
		case strHash("field"):
		{
			it.group = ITEM_GROUP_MAGICFIELD;
			it.type = ITEM_TYPE_MAGICFIELD;

			std::string v;
			if (!readXMLString(node, "value", v))
			{
				std::clog << "[Warning - Items::applyFieldDefinition] Item " << it.id << " field without value\n";
				return true;
			}

			v = asLowerCaseString(v);

			static const std::unordered_map<std::string, std::pair<CombatType_t, ConditionType_t>> fieldMap = {
				{"fire", {COMBAT_FIREDAMAGE, CONDITION_FIRE}},
				{"energy", {COMBAT_ENERGYDAMAGE, CONDITION_ENERGY}},
				{"earth", {COMBAT_EARTHDAMAGE, CONDITION_POISON}},
				{"poison", {COMBAT_EARTHDAMAGE, CONDITION_POISON}},
				{"ice", {COMBAT_ICEDAMAGE, CONDITION_FREEZING}},
				{"freezing", {COMBAT_ICEDAMAGE, CONDITION_FREEZING}},
				{"holy", {COMBAT_HOLYDAMAGE, CONDITION_DAZZLED}},
				{"dazzled", {COMBAT_HOLYDAMAGE, CONDITION_DAZZLED}},
				{"death", {COMBAT_DEATHDAMAGE, CONDITION_CURSED}},
				{"cursed", {COMBAT_DEATHDAMAGE, CONDITION_CURSED}},
				{"drown", {COMBAT_DROWNDAMAGE, CONDITION_DROWN}},
				{"physical", {COMBAT_PHYSICALDAMAGE, CONDITION_BLEEDING}},
				{"bleed", {COMBAT_PHYSICALDAMAGE, CONDITION_BLEEDING}}};

			auto itField = fieldMap.find(v);
			if (itField == fieldMap.end())
			{
				std::clog << "[Warning - Items::applyFieldDefinition] Item " << it.id << " unknown field value " << v << "\n";
				return true;
			}

			CombatType_t combatType = itField->second.first;
			ConditionType_t cond = itField->second.second;

			auto conditionDamage = std::make_unique<ConditionDamage>(CONDITIONID_COMBAT, cond, false, 0);

			uint32_t ticks = 0;
			int32_t damage = 0, start = 0, count = 1;

			for (pugi::xml_node fieldAttr = node.first_child(); fieldAttr; fieldAttr = fieldAttr.next_sibling())
			{
				std::string k;
				if (!readXMLString(fieldAttr, "key", k))
					continue;

				k = asLowerCaseString(k);

				int32_t iv;
				if (k == "ticks")
				{
					if (readXMLInteger(fieldAttr, "value", iv))
						ticks = std::max(0, iv);
				}
				else if (k == "count")
				{
					if (readXMLInteger(fieldAttr, "value", iv))
						count = std::max(1, iv);
				}
				else if (k == "start")
				{
					if (readXMLInteger(fieldAttr, "value", iv))
						start = std::max(0, iv);
				}
				else if (k == "damage")
				{
					if (readXMLInteger(fieldAttr, "value", iv))
					{
						damage = std::max(0, iv);
					}
				}
			}

			if (damage > 0)
			{
				if (start > 0)
				{
					std::list<int32_t> damageList;
					ConditionDamage::generateDamageList(damage, start, damageList);
					for (const auto& d : damageList)
					{
						conditionDamage->addDamage(1, ticks, -d);
					}
				}
				else
				{
					conditionDamage->addDamage(count, ticks, -damage);
				}
			}

			conditionDamage->setParam(CONDITIONPARAM_FIELD, true);
			if (conditionDamage->getTotalDamage() > 0)
			{
				conditionDamage->setParam(CONDITIONPARAM_FORCEUPDATE, true);
			}

			it.combatType = combatType;
			it.condition = conditionDamage.release();

			return true;
		}

		case strHash("shoottype"):
		{
			ShootEffect_t shoot = getShootType(value);
			if (shoot != SHOOT_EFFECT_UNKNOWN)
			{
				it.shootType = shoot;
			}
			else
			{
				std::clog << "[Warning - Items::applyFieldDefinition] Item " << it.id << " unknown shootType " << value << "\n";
			}
			return true;
		}

		case strHash("weapontype"):
		{
			static const std::unordered_map<std::string, WeaponType_t> weaponMap = {
				{"sword", WEAPON_SWORD},
				{"club", WEAPON_CLUB},
				{"axe", WEAPON_AXE},
				{"shield", WEAPON_SHIELD},
				{"distance", WEAPON_DIST},
				{"dist", WEAPON_DIST},
				{"wand", WEAPON_WAND},
				{"rod", WEAPON_WAND},
				{"ammunition", WEAPON_AMMO},
				{"ammo", WEAPON_AMMO},
				{"fist", WEAPON_FIST}};

			std::string v2 = asLowerCaseString(value);
			auto itWeapon = weaponMap.find(v2);
			if (itWeapon != weaponMap.end())
			{
				it.weaponType = itWeapon->second;
			}
			else
			{
				std::clog << "[Warning - Items::applyFieldDefinition] Item " << it.id << " unknown weaponType " << value << "\n";
			}
			return true;
		}

		case strHash("ammotype"):
		{
			Ammo_t ammo = getAmmoType(value);
			if (ammo != AMMO_NONE)
			{
				it.ammoType = ammo;
			}
			else
			{
				std::clog << "[Warning - Items::applyFieldDefinition] Item " << it.id << " unknown ammoType " << value << "\n";
			}
			return true;
		}

		default:
			return false;
	}
}

bool Items::applyElementalDamage(ItemType& it, pugi::xml_node node, const std::string& key, const std::string&)
{
	int32_t intValue = 0;
	CombatType_t elementType = COMBAT_NONE;

	switch (strHash(key.c_str()))
	{
		case strHash("elementenergy"):
			elementType = COMBAT_ENERGYDAMAGE;
			break;

		case strHash("elementfire"):
			elementType = COMBAT_FIREDAMAGE;
			break;

		case strHash("elementearth"):
		case strHash("elementpoison"):
			elementType = COMBAT_EARTHDAMAGE;
			break;

		case strHash("elementice"):
			elementType = COMBAT_ICEDAMAGE;
			break;

		case strHash("elementholy"):
			elementType = COMBAT_HOLYDAMAGE;
			break;

		case strHash("elementdeath"):
			elementType = COMBAT_DEATHDAMAGE;
			break;

		case strHash("elementlifedrain"):
			elementType = COMBAT_LIFEDRAIN;
			break;

		case strHash("elementmanadrain"):
			elementType = COMBAT_MANADRAIN;
			break;

		case strHash("elementdrown"):
			elementType = COMBAT_DROWNDAMAGE;
			break;

		case strHash("elementphysical"):
			elementType = COMBAT_PHYSICALDAMAGE;
			break;

		case strHash("elementhealing"):
			elementType = COMBAT_HEALING;
			break;

		case strHash("elementundefined"):
			elementType = COMBAT_UNDEFINEDDAMAGE;
			break;

		default:
			return false;
	}

	if (readXMLInteger(node, "value", intValue))
	{
		it.elementDamage[elementType] = clamp14(intValue, 0, 65535);
		it.getAbilities()->elementType = elementType;
	}

	return true;
}

bool Items::applyBedAndSexTransforms(ItemType& it, pugi::xml_node node, const std::string& key, const std::string& value)
{
	int32_t intValue = 0;

	switch (strHash(key.c_str()))
	{
		case strHash("bedtype"):
		{
			static const std::unordered_map<std::string, BedType_t> bedMap = {{"male", BED_MALE}, {"female", BED_FEMALE}, {"child", BED_CHILD}};

			std::string v = asLowerCaseString(value);
			auto itBed = bedMap.find(v);
			if (itBed != bedMap.end())
			{
				it.bedType = itBed->second;
			}
			else
			{
				std::clog << "[Warning - Items::applyBedAndSexTransforms] Item " << it.id << " unknown bedType " << value << "\n";
			}
			return true;
		}

		case strHash("transformsex"):
			return setIntField(node, "value", it.transformSex);

		case strHash("transformfemale"):
			return setIntField(node, "value", it.transformFemale);

		case strHash("transformmale"):
			return setIntField(node, "value", it.transformMale);

		case strHash("partnerdirection"):
		{
			std::string v;
			if (readXMLString(node, "value", v))
			{
				it.bedPartnerDir = getDirection(v);
			}
			return true;
		}

		case strHash("maletransformto"):
		case strHash("malesleeper"):
		{
			if (readXMLInteger(node, "value", intValue))
			{
				intValue = (intValue < 0 ? 0 : intValue);
				it.transformBed[PLAYERSEX_MALE] = intValue;

				ItemType& ot = Items::getItemType(intValue);
				if (ot.id != 0)
				{
					if (!ot.transformUseTo)
					{
						ot.transformUseTo = it.id;
					}
					if (!it.transformBed[PLAYERSEX_FEMALE])
					{
						it.transformBed[PLAYERSEX_FEMALE] = intValue;
					}
				}
				else
				{
					std::clog << "[Warning - Items::applyBedAndSexTransforms] Item " << it.id << " bed transform target " << intValue
						<< " invalid\n";
				}
			}
			return true;
		}

		case strHash("femaletransformto"):
		case strHash("femalesleeper"):
		{
			if (readXMLInteger(node, "value", intValue))
			{
				intValue = (intValue < 0 ? 0 : intValue);
				it.transformBed[PLAYERSEX_FEMALE] = intValue;

				ItemType& ot = Items::getItemType(intValue);
				if (ot.id != 0)
				{
					if (!ot.transformUseTo)
					{
						ot.transformUseTo = it.id;
					}
					if (!it.transformBed[PLAYERSEX_MALE])
					{
						it.transformBed[PLAYERSEX_MALE] = intValue;
					}
				}
				else
				{
					std::clog << "[Warning - Items::applyBedAndSexTransforms] Item " << it.id << " bed transform target " << intValue
						<< " invalid\n";
				}
			}
			return true;
		}

		default:
			return false;
	}
}

bool Items::applyMiscCompat(ItemType& it, pugi::xml_node node, const std::string& key, const std::string&)
{
	int32_t intValue = 0;

	switch (strHash(key.c_str()))
	{
		case strHash("forceserialize"):
		case strHash("forceserialization"):
		case strHash("forcesave"):
			return setBoolFlag(node, "value", it.forceSerialize);

		case strHash("cache"):
			return setBoolFlag(node, "value", it.cache);

		case strHash("specialdoor"):
			return setBoolFlag(node, "value", it.specialDoor);

		case strHash("closingdoor"):
			return setBoolFlag(node, "value", it.closingDoor);

		case strHash("replacable"):
		case strHash("replaceable"):
			return setBoolFlag(node, "value", it.replacable);

		case strHash("walkstack"):
			return setBoolFlag(node, "value", it.walkStack);

		case strHash("wareid"):
			return setIntField(node, "value", it.wareId);

		case strHash("leveldoor"):
			return setIntField(node, "value", it.levelDoor);

		case strHash("premiumdays"):
			if (readXMLInteger(node, "value", intValue))
			{
				it.premiumDays = (intValue < 0 ? 0 : intValue);
				return true;
			}
			return false;

		case strHash("worth"):
			if (readXMLInteger(node, "value", intValue))
			{
				intValue = (intValue < 0 ? 0 : intValue);
				if (moneyMap.find(intValue) != moneyMap.end())
				{
					std::clog << "[Warning - Items::applyMiscCompat] Item " << it.id << " duplicated money item with worth " << intValue
						<< "\n";
				}
				else
				{
					moneyMap[intValue] = it.id;
					it.worth = static_cast<uint32_t>(intValue);
				}
			}
			return true;

		default:
			return false;
	}
}

void Items::normalizeAbilities(Abilities* ab)
{
	if (!ab)
		return;

	ab->absorb[COMBAT_ALL] = ab->absorb[COMBAT_FIRST + 1];
	ab->reflect[REFLECT_PERCENT][COMBAT_ALL] = ab->reflect[REFLECT_PERCENT][COMBAT_FIRST + 1];
	ab->reflect[REFLECT_CHANCE][COMBAT_ALL] = ab->reflect[REFLECT_CHANCE][COMBAT_FIRST + 1];

	for (uint32_t i = (COMBAT_FIRST + 1) << 1; i <= COMBAT_LAST; i <<= 1)
	{
		if (ab->absorb[COMBAT_ALL] != ab->absorb[i])
		{
			ab->absorb[COMBAT_ALL] = 0;
		}
		if (ab->reflect[REFLECT_PERCENT][COMBAT_ALL] != ab->reflect[REFLECT_PERCENT][i])
		{
			ab->reflect[REFLECT_PERCENT][COMBAT_ALL] = 0;
		}
		if (ab->reflect[REFLECT_CHANCE][COMBAT_ALL] != ab->reflect[REFLECT_CHANCE][i])
		{
			ab->reflect[REFLECT_CHANCE][COMBAT_ALL] = 0;
		}
	}
}

bool Items::applyCustomAttributes(ItemType& it, pugi::xml_node, const std::string& key, const std::string& value)
{
	if (key == "primarytype")
	{
		it.primaryType = value;
		return true;
	}

	if (key == "equipment")
	{
		return true;
	}

	// Canary metadata retained for compatibility and future migration.
	if (key == "script")
	{
		return true;
	}

	return false;
}

void Items::parseRandomizationBlock(int32_t id, int32_t fromId, int32_t toId, int32_t chance)
{
	auto it = randomizationMap.find(id);
	if (it != randomizationMap.end())
	{
		std::clog << "[Warning - Items::parseRandomizationBlock] Duplicated item with id: " << id << "\n";
		return;
	}

	RandomizationBlock rand;
	rand.fromRange = fromId;
	rand.toRange = toId;
	rand.chance = chance;

	randomizationMap[id] = rand;
}

uint16_t Items::getRandomizedItem(uint16_t id)
{
	if (!g_config.getBool(ConfigManager::RANDOMIZE_TILES))
		return id;

	RandomizationBlock randomize = getRandomization(id);
	if (randomize.chance >= random_range(1, 100))
		id = random_range(randomize.fromRange, randomize.toRange);

	return id;
}

ItemType& Items::getItemType(int32_t id)
{
	ItemType* iType = items.getElement(id);
	if (iType)
		return *iType;

	static ItemType dummyItemType;
	return dummyItemType;
}

const ItemType& Items::getItemType(int32_t id) const
{
	if (ItemType* iType = items.getElement(id))
		return *iType;

	static ItemType dummyItemType;
	return dummyItemType;
}

const ItemType& Items::getItemIdByClientId(int32_t spriteId) const
{
	auto it = reverseItemMap.find(spriteId);
	if (it != reverseItemMap.end())
	{
		return getItemType(it->second);
	}

	static ItemType dummyItemType;
	return dummyItemType;
}

int32_t Items::getItemIdByName(const std::string& name, bool* ambiguous)
{
	if (ambiguous)
		*ambiguous = false;
	if (name.empty())
		return -1;

	int32_t match = -1;
	for (uint32_t i = 100; i < items.size(); ++i)
	{
		ItemType* iType = items.getElement(i);
		if (!iType || !iequals(name, iType->name))
			continue;
		if (!ambiguous)
			return static_cast<int32_t>(i);
		if (match != -1)
		{
			*ambiguous = true;
			return -1;
		}
		match = static_cast<int32_t>(i);
	}
	return match;
}
