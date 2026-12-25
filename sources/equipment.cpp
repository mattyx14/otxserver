/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Equipment: Core weapon subsystem.
 * Handles melee, distance and ammunition combat,
 * damage formulas, hit chance calculation, vocation
 * requirements, weapon attributes and Lua weapon scripts.
 */

#include "otpch.h"
#include "equipment.h"
#include "movement.h"

#include "game.h"
#include "configmanager.h"
#include "tools.h"
#include <set>

extern Game g_game;
extern ConfigManager g_config;
extern Equipment* g_equipment;

namespace {
	inline double clampDouble(double value, double minValue, double maxValue)
	{
		return std::max(minValue, std::min(value, maxValue));
	}

	inline bool computeCritical(const Player* player, double& maxValue)
	{
		if (!player)
			return false;

		const int32_t chance = std::max<int32_t>(
			0, std::min<int32_t>(100, player->getCriticalHitChance() + g_config.getNumber(ConfigManager::CRITICAL_HIT_CHANCE)));

		if (random_range(1, 100) > chance)
			return false;

		maxValue *= g_config.getDouble(ConfigManager::CRITICAL_HIT_MUL);

		return true;
	}

	inline double getVocationMultiplier(const Player* player, multiplier_t type)
	{
		if (!player)
			return 1.0;

		const Vocation* vocation = player->getVocation();

		if (vocation)
			return vocation->getMultiplier(type);

		return 1.0;
	}

	struct DamageRange
	{
		int32_t minDmg;
		int32_t maxDmg;
	};

	inline DamageRange computeDamageRange(int32_t level, int32_t maxValue)
	{
		const int32_t minDamage = std::max<int32_t>(0, level / 5);
		const int32_t maxDamage = std::max<int32_t>(minDamage, maxValue);

		return {minDamage, maxDamage};
	}

	inline int32_t computeHitChanceOneHanded(uint32_t distance, uint32_t skill)
	{
		switch (distance)
		{
			case 1:
				return static_cast<int32_t>(std::min(skill, 74u) + 1);

			case 2:
				return static_cast<int32_t>(2.4f * std::min(skill, 28u)) + 8;

			case 3:
				return static_cast<int32_t>(1.55f * std::min(skill, 45u)) + 6;

			case 4:
				return static_cast<int32_t>(1.25f * std::min(skill, 58u)) + 3;

			case 5:
				return static_cast<int32_t>(std::min(skill, 74u) + 1);

			case 6:
				return static_cast<int32_t>(0.8f * std::min(skill, 90u)) + 3;

			case 7:
				return static_cast<int32_t>(0.7f * std::min(skill, 104u)) + 2;

			default:
				return -1;
		}
	}

	inline int32_t computeHitChanceTwoHanded(uint32_t distance, uint32_t skill)
	{
		switch (distance)
		{
			case 1:
				return static_cast<int32_t>(1.2f * std::min(skill, 74u)) + 1;

			case 2:
				return static_cast<int32_t>(3.2f * std::min(skill, 28u));

			case 3:
				return static_cast<int32_t>(2.0f * std::min(skill, 45u));

			case 4:
				return static_cast<int32_t>(1.55f * std::min(skill, 58u));

			case 5:
				return static_cast<int32_t>(1.2f * std::min(skill, 74u)) + 1;

			case 6:
				return static_cast<int32_t>(1.0f * std::min(skill, 90u));

			case 7:
				return static_cast<int32_t>(1.0f * std::min(skill, 90u));

			default:
				return -1;
		}
	}

	inline int32_t computeHitChanceCustom(uint32_t distance, uint32_t skill)
	{
		switch (distance)
		{
			case 1:
				return static_cast<int32_t>(1.35f * std::min(skill, 73u)) + 1;

			case 2:
				return static_cast<int32_t>(3.2f * std::min(skill, 30u)) + 4;

			case 3:
				return static_cast<int32_t>(2.05f * std::min(skill, 48u)) + 2;

			case 4:
				return static_cast<int32_t>(1.5f * std::min(skill, 65u)) + 2;

			case 5:
				return static_cast<int32_t>(1.35f * std::min(skill, 73u)) + 1;

			case 6:
				return static_cast<int32_t>(1.2f * std::min(skill, 87u)) - 4;

			case 7:
				return static_cast<int32_t>(1.1f * std::min(skill, 90u)) + 1;

			default:
				return -1;
		}
	}

	inline int32_t computeHitChance(uint32_t distance, uint32_t skill, int32_t maxHitChance)
	{
		switch (maxHitChance)
		{
			case 75:
				return computeHitChanceOneHanded(distance, skill);

			case 90:
				return computeHitChanceTwoHanded(distance, skill);

			case 100:
				return computeHitChanceCustom(distance, skill);

			default:
				return maxHitChance;
		}
	}

	inline const Tile* computeMissTile(const Player* player, const Creature* target)
	{
		if (!player || !target)
			return nullptr;

		const Tile* destinationTile = target->getTile();

		if (Position::areInRange<1, 1, 0>(player->getPosition(), target->getPosition()))
		{
			return destinationTile;
		}

		static const std::vector<std::pair<int32_t, int32_t>> offsets = {
			{-1, -1}, {-1, 0}, {-1, 1},
			{0, -1}, {0, 0}, {0, 1},
			{1, -1}, {1, 0}, {1, 1}
		};

		std::vector<std::pair<int32_t, int32_t>> shuffled = offsets;

		for (size_t i = 0; i < shuffled.size(); ++i)
		{
			const size_t randomIndex = static_cast<size_t>(random_range(static_cast<int32_t>(i), static_cast<int32_t>(shuffled.size() - 1)));

			std::swap(shuffled[i], shuffled[randomIndex]);
		}

		const Position basePosition = target->getPosition();

		for (const auto& offset : shuffled)
		{
			const Tile* tile = g_game.getTile(basePosition.x + offset.first, basePosition.y + offset.second, basePosition.z);

			if (tile && tile->ground && !tile->hasProperty(IMMOVABLEBLOCKSOLID))
			{
				return tile;
			}
		}

		return destinationTile;
	}
}

Equipment::Equipment() : m_interface("Equipment Interface")
{
	m_interface.initState();
	equipEvents = new MoveEvents();
}

Equipment::~Equipment()
{
	clear();
	delete equipEvents;
}

const Weapon* Equipment::getWeapon(const Item* item) const
{
	if (!item)
		return nullptr;

	const auto it = equipment.find(item->getID());

	return it != equipment.end() ? it->second : nullptr;
}

bool Equipment::onPlayerEquip(Player* player, Item* item, slots_t slot, bool isCheck)
{
	return equipEvents->onPlayerEquip(player, item, slot, isCheck);
}

ReturnValue Equipment::getEquipFailure(Player* player, Item* item, slots_t slot)
{
	return equipEvents->getEquipFailure(player, item, slot);
}

bool Equipment::onPlayerDeEquip(Player* player, Item* item, slots_t slot, bool isRemoval)
{
	return equipEvents->onPlayerDeEquip(player, item, slot, isRemoval);
}

bool Equipment::hasEquipEvent(Item* item)
{
	return equipEvents->hasEquipEvent(item);
}

void Equipment::clear()
{
	if (equipEvents)
	{
		equipEvents->clearConfiguredEvents();
	}

	for (auto& entry : equipment)
		delete entry.second;

	equipment.clear();
	m_interface.reInitState();
}

bool Equipment::loadItemDefinitions(bool warnOverrides)
{
	pugi::xml_document itemsDocument;
	const auto result = itemsDocument.load_file(getFilePath(FILE_TYPE_OTHER, "items/items.xml").c_str());
	if (!result || !itemsDocument.child("items"))
	{
		std::clog << "[Error - Equipment::loadItemDefinitions] Cannot load items.xml: " << result.description() << std::endl;
		return false;
	}

	const std::string scriptsPath = getFilePath(FILE_TYPE_OTHER, getScriptPath() + "/scripts/");
	std::set<int32_t> seenItems;
	for (pugi::xml_node itemNode = itemsDocument.child("items").first_child(); itemNode; itemNode = itemNode.next_sibling())
	{
		if (itemNode.type() != pugi::node_element || std::strcmp(itemNode.name(), "item") != 0)
			continue;

		pugi::xml_node definition;
		for (pugi::xml_node node = itemNode.first_child(); node; node = node.next_sibling())
		{
			if (node.type() != pugi::node_element || std::strcmp(node.name(), "attribute") != 0 ||
				asLowerCaseString(node.attribute("key").value()) != "equipment")
				continue;

			if (definition)
			{
				std::clog << "[Error - Equipment::loadItemDefinitions] Duplicate equipment block for item "
					<< itemNode.attribute("id").value() << std::endl;
				return false;
			}

			definition = node;
		}

		if (!definition)
			continue;

		pugi::xml_document normalizedDocument;
		if (definition.attribute("value"))
		{
			pugi::xml_node normalized = normalizedDocument.append_child("attribute");
			std::map<std::string, pugi::xml_node> sections;
			bool valid = true;
			for (const auto& entry : explodeString(definition.attribute("value").value(), ","))
			{
				const std::string name = asLowerCaseString(entry);
				if ((name != "weapon" && name != "equip") || sections.count(name))
				{
					valid = false;
					break;
				}

				pugi::xml_node section = normalized.append_child("attribute");
				section.append_attribute("key") = name.c_str();
				sections.emplace(name, section);
			}

			for (pugi::xml_attribute attribute = definition.first_attribute(); attribute; attribute = attribute.next_attribute())
			{
				const std::string name = attribute.name();
				if (name != "key" && name != "value" && name != "weapon" && name != "equip")
					valid = false;
			}

			for (const char* name : {"weapon", "equip"})
			{
				const auto attribute = definition.attribute(name);
				const auto section = sections.find(name);
				if (attribute && section == sections.end())
					valid = false;
				else if (attribute)
					section->second.append_attribute("value") = attribute.value();
			}

			if (sections.count("weapon") && !definition.attribute("weapon"))
				valid = false;

			for (pugi::xml_node field = definition.first_child(); field; field = field.next_sibling())
			{
				if (field.type() != pugi::node_element)
					continue;

				const std::string key = field.attribute("key").value();
				const size_t dot = key.find('.');
				const std::string name = dot == std::string::npos && sections.size() == 1
					? sections.begin()->first
					: (dot == std::string::npos ? "" : asLowerCaseString(key.substr(0, dot)));
				const auto section = sections.find(name);
				if (std::strcmp(field.name(), "attribute") != 0 || section == sections.end() ||
					(dot != std::string::npos && dot + 1 == key.size()))
				{
					valid = false;
					break;
				}

				pugi::xml_node copy = section->second.append_copy(field);
				if (dot != std::string::npos)
					copy.attribute("key") = key.substr(dot + 1).c_str();
			}

			if (!valid)
			{
				std::clog << "[Error - Equipment::loadItemDefinitions] Invalid compact equipment block for item "
					<< itemNode.attribute("id").value() << std::endl;
				return false;
			}

			definition = normalized;
		}

		IntegerVec ids;
		auto appendRange = [&](const std::string& firstText, const std::string& lastText)
		{
			int32_t first = 0, last = 0;
			if (!parseInteger32(firstText, first) || !parseInteger32(lastText, last) || first <= 0 || last > UINT16_MAX || first > last)
				return false;

			for (int32_t id = first; id <= last; ++id)
			{
				if (!Item::items.getElement(id) || !seenItems.insert(id).second)
					return false;

				ids.push_back(id);
			}

			return true;
		};

		bool validIds = true;
		const auto idAttribute = itemNode.attribute("id");
		const auto fromAttribute = itemNode.attribute("fromid");
		const auto toAttribute = itemNode.attribute("toid");
		if (idAttribute && !fromAttribute && !toAttribute)
		{
			for (const auto& entry : explodeString(idAttribute.value(), ";"))
			{
				const StringVec bounds = explodeString(entry, "-");
				if (bounds.empty() || bounds.size() > 2 || !appendRange(bounds[0], bounds.back()))
				{
					validIds = false;
					break;
				}
			}
		}
		else if (!idAttribute && fromAttribute && toAttribute)
		{
			const StringVec starts = explodeString(fromAttribute.value(), ";");
			const StringVec ends = explodeString(toAttribute.value(), ";");
			validIds = !starts.empty() && starts.size() == ends.size();
			for (size_t i = 0; validIds && i < starts.size(); ++i)
				validIds = appendRange(starts[i], ends[i]);
		}
		else
		{
			validIds = false;
		}

		if (!validIds || ids.empty())
		{
			std::clog << "[Error - Equipment::loadItemDefinitions] Invalid, missing or duplicate item IDs: id=\"" << idAttribute.value()
				<< "\" fromid=\"" << fromAttribute.value() << "\" toid=\"" << toAttribute.value() << "\"" << std::endl;
			return false;
		}

		auto loadDefinition = [&](int32_t id) -> bool
		{
			pugi::xml_document events;
			pugi::xml_node weapon, equip, deEquip;
			bool inheritWeaponRequirements = false;
			bool legacySlot = false;
			std::set<std::string> seenSections;
			for (pugi::xml_node section = definition.first_child(); section; section = section.next_sibling())
			{
				if (section.type() != pugi::node_element)
					continue;

				const std::string sectionName = asLowerCaseString(section.attribute("key").value());
				if (std::strcmp(section.name(), "attribute") != 0 || (sectionName != "weapon" && sectionName != "equip") ||
					!seenSections.insert(sectionName).second)
				{
					std::clog << "[Error - Equipment::loadItemDefinitions] Invalid or duplicate section on item " << id << std::endl;
					return false;
				}

				pugi::xml_node event;
				if (sectionName == "weapon")
				{
					const std::string kind = asLowerCaseString(section.attribute("value").value());
					if (kind != "melee" && kind != "distance" && kind != "wand")
					{
						std::clog << "[Error - Equipment::loadItemDefinitions] Invalid weapon type on item " << id << std::endl;
						return false;
					}

					weapon = events.append_child(kind.c_str());
					weapon.append_attribute("id") = id;
					event = weapon;
				}
				else
				{
					const std::string source = asLowerCaseString(section.attribute("value").value());
					if (!source.empty() && source != "weapon")
					{
						std::clog << "[Error - Equipment::loadItemDefinitions] Invalid equip requirements source on item " << id
							<< std::endl;
						return false;
					}

					inheritWeaponRequirements = source == "weapon";
					equip = events.append_child("movevent");
					equip.append_attribute("type") = "Equip";
					equip.append_attribute("itemid") = id;
					deEquip = events.append_child("movevent");
					deEquip.append_attribute("type") = "DeEquip";
					deEquip.append_attribute("itemid") = id;
					event = equip;
				}

				std::set<std::string> fields;
				for (pugi::xml_node field = section.first_child(); field; field = field.next_sibling())
				{
					if (field.type() != pugi::node_element)
						continue;

					const std::string key = asLowerCaseString(field.attribute("key").value());
					const std::string value = field.attribute("value").value();
					const bool vocation = key == "vocation" || key == "vocationid";
					const bool number = key == "level" || key == "maglevel" || key == "mana" || key == "manapercent" || key == "soul" ||
						key == "exhaustion" || key == "min" || key == "max";
					const bool boolean =
						key == "premium" || key == "enabled" || key == "unproperly" || key == "swing" || key == "legacyslot";
					const bool allowed = vocation || key == "level" || key == "maglevel" || key == "premium" || key == "script" ||
						(sectionName == "equip" ? key == "slot" || key == "legacyslot"
							: number || (boolean && key != "legacyslot") || key == "type");
					int32_t parsed = 0;
					const std::string lowerValue = asLowerCaseString(value);
					if (std::strcmp(field.name(), "attribute") != 0 || !allowed || value.empty() ||
						(!vocation && !fields.insert(key).second) || (number && (!parseInteger32(value, parsed) || parsed < 0)) ||
						(boolean && lowerValue != "0" && lowerValue != "1" && lowerValue != "true" && lowerValue != "false" &&
							lowerValue != "yes" && lowerValue != "no"))
					{
						std::clog << "[Error - Equipment::loadItemDefinitions] Invalid field '" << key << "' on item " << id << std::endl;
						return false;
					}

					if (vocation)
					{
						pugi::xml_node voc = event.append_child("vocation");
						voc.append_attribute(key == "vocation" ? "name" : "id") = value.c_str();
						const auto show = field.attribute("showInDescription");
						if (show)
						{
							const std::string showValue = asLowerCaseString(show.value());
							if (showValue != "0" && showValue != "1" && showValue != "true" && showValue != "false" && showValue != "yes" &&
								showValue != "no")
							{
								std::clog << "[Error - Equipment::loadItemDefinitions] Invalid vocation display flag on item " << id
									<< std::endl;
								return false;
							}

							voc.append_attribute("showInDescription") = show.value();
						}
						VocationMap map;
						StringVec descriptions;
						std::string error;
						if (!parseVocationNode(voc, map, descriptions, error))
						{
							std::clog << "[Error - Equipment::loadItemDefinitions] Item " << id << ": " << error << std::endl;
							return false;
						}
					}
					else if (key == "legacyslot")
					{
						legacySlot = lowerValue == "1" || lowerValue == "true" || lowerValue == "yes";
					}
					else if (key == "script")
					{
						if (value.find_first_of("/\\:") != std::string::npos || !fileExists(scriptsPath + value))
						{
							std::clog << "[Error - Equipment::loadItemDefinitions] Invalid script for item " << id << ": " << value
								<< std::endl;
							return false;
						}

						event.append_attribute("event") = "script";
						event.append_attribute("value") = value.c_str();
					}
					else
					{
						if (key == "type" && getCombatType(value) == COMBAT_NONE)
						{
							std::clog << "[Error - Equipment::loadItemDefinitions] Invalid combat type on item " << id << std::endl;
							return false;
						}

						event.append_attribute(key.c_str()) = value.c_str();
					}
				}

				if (!event.attribute("event"))
				{
					event.append_attribute("event") = "function";
					event.append_attribute("value") = sectionName == "weapon" ? "default" : "onEquipItem";
				}
			}
			if (!weapon && !equip)
			{
				std::clog << "[Error - Equipment::loadItemDefinitions] Empty equipment block on item " << id << std::endl;
				return false;
			}

			if (equip)
			{
				if (inheritWeaponRequirements)
				{
					if (!weapon || equip.attribute("level") || equip.attribute("maglevel") || equip.attribute("premium") ||
						equip.first_child())
					{
						std::clog << "[Error - Equipment::loadItemDefinitions] Invalid inherited equip requirements on item " << id
							<< std::endl;
						return false;
					}
					for (const char* name : {"level", "maglevel", "premium"})
					{
						if (const auto attribute = weapon.attribute(name))
							equip.append_copy(attribute);
					}
					for (pugi::xml_node vocation = weapon.first_child(); vocation; vocation = vocation.next_sibling())
						equip.append_copy(vocation);
				}
				if (legacySlot && !equip.attribute("slot"))
				{
					std::clog << "[Error - Equipment::loadItemDefinitions] Legacy slot requires an explicit slot on item " << id
						<< std::endl;
					return false;
				}
				if (!equip.attribute("slot"))
				{
					const auto slot = Item::items[id].wieldPosition;
					const bool twoHanded = (Item::items[id].slotPosition & SLOTP_TWO_HAND) != 0;
					const char* slotName = slot == SLOT_HEAD ? "head"
						: slot == SLOT_NECKLACE ? "necklace"
						: slot == SLOT_BACKPACK ? "backpack"
						: slot == SLOT_ARMOR ? "armor"
						: slot == SLOT_RIGHT ? "right-hand"
						: slot == SLOT_LEFT ? "left-hand"
						: slot == SLOT_LEGS ? "legs"
						: slot == SLOT_FEET ? "feet"
						: slot == SLOT_RING ? "ring"
						: slot == SLOT_AMMO ? "ammo"
						: slot == SLOT_HAND ? (twoHanded ? "two-handed" : "hand")
						: nullptr;

					if (!slotName)
					{
						std::clog << "[Error - Equipment::loadItemDefinitions] Missing valid slot for item " << id << std::endl;
						return false;
					}
					equip.append_attribute("slot") = slotName;
				}
				const std::string slot = asLowerCaseString(equip.attribute("slot").value());
				const std::set<std::string> slots = {
					"head", "necklace", "backpack", "armor", "left-hand", "right-hand",
					"hands", "two-handed", "hand", "shield", "legs", "feet",
					"ring", "ammo", "ammunition", "pickupable", "wherever", "any"
				};
				const bool legacyCompatible = slot == "body" || slot == "hands" || slot == "two-handed";
				if ((legacySlot && !legacyCompatible) || (!legacySlot && slots.find(slot) == slots.end()))
				{
					std::clog << "[Error - Equipment::loadItemDefinitions] Invalid slot on item " << id << std::endl;
					return false;
				}
				const std::string eventSlot =
					legacySlot ? (slot == "body" ? "wherever" : slot) : ((slot == "hands" || slot == "two-handed") ? "hand" : slot);
				equip.attribute("slot") = eventSlot.c_str();
				deEquip.append_attribute("slot") = eventSlot.c_str();
				deEquip.append_attribute("event") = "function";
				deEquip.append_attribute("value") = "onDeEquipItem";
			}
			if (weapon)
			{
				if (warnOverrides && equipment.find(id) != equipment.end())
					std::clog << "[Warning - Equipment::loadItemDefinitions] Item " << id << " weapon overrides equipment.xml or a mod."
						<< std::endl;

				if (!parseEventNode(weapon, scriptsPath, true))
				{
					std::clog << "[Error - Equipment::loadItemDefinitions] Cannot register weapon for item " << id << std::endl;
					return false;
				}
				if (!equip)
					equipEvents->restoreItemEquipDescription(id);
			}
			if (equip)
			{
				if (equipEvents->removeItemEquipEvents(id) && warnOverrides)
					std::clog << "[Warning - Equipment::loadItemDefinitions] Item " << id << " equip rules override equipment.xml or a mod."
						<< std::endl;

				if (!parseEventNode(equip, scriptsPath, false) || !parseEventNode(deEquip, scriptsPath, false))
				{
					std::clog << "[Error - Equipment::loadItemDefinitions] Cannot register equip rules for item " << id << std::endl;
					return false;
				}
			}

			return true;
		};

		for (const int32_t id : ids)
		{
			if (!loadDefinition(id))
				return false;
		}
	}

	return true;
}

bool Equipment::loadDefaults()
{
	if (!loadItemDefinitions())
		return false;

	const uint32_t itemsSize = Item::items.size();

	for (uint32_t i = 0; i <= itemsSize; ++i)
	{
		const ItemType* itemType = Item::items.getElement(i);

		if (!itemType || equipment.find(itemType->id) != equipment.end() || itemType->weaponType == WEAPON_NONE)
		{
			continue;
		}

		switch (itemType->weaponType)
		{
			case WEAPON_AXE:
			case WEAPON_SWORD:
			case WEAPON_CLUB:
			case WEAPON_FIST:
			{
				Weapon* weapon = new WeaponMelee(&m_interface);

				if (!weapon->configureWeapon(*itemType))
				{
					delete weapon;
					break;
				}

				equipment[itemType->id] = weapon;
				break;
			}

			case WEAPON_AMMO:
			case WEAPON_DIST:
			{
				if (itemType->weaponType == WEAPON_DIST && itemType->ammoType != AMMO_NONE)
				{
					break;
				}

				Weapon* weapon = new WeaponDistance(&m_interface);

				if (!weapon->configureWeapon(*itemType))
				{
					delete weapon;
					break;
				}

				equipment[itemType->id] = weapon;
				break;
			}

			default:
				break;
		}
	}

	return true;
}

Event* Equipment::getEvent(const std::string& nodeName)
{
	const std::string type = asLowerCaseString(nodeName);

	if (type == "movevent" || type == "moveevent" || type == "movement")
		return new MoveEvent(&m_interface);

	if (type == "melee")
		return new WeaponMelee(&m_interface);

	if (type == "distance" || type == "ammunition" || type == "ammo")
	{
		return new WeaponDistance(&m_interface);
	}

	if (type == "wand" || type == "rod")
		return new WeaponWand(&m_interface);

	return nullptr;
}

bool Equipment::registerEvent(Event* event, pugi::xml_node node, bool overrideEvent)
{
	if (auto* moveEvent = dynamic_cast<MoveEvent*>(event))
		return equipEvents->registerConfiguredEvent(moveEvent, node, overrideEvent);

	Weapon* weapon = dynamic_cast<Weapon*>(event);

	if (!weapon)
		return false;

	const auto it = equipment.find(weapon->getID());

	if (it == equipment.end())
	{
		equipment[weapon->getID()] = weapon;
		return true;
	}

	if (overrideEvent)
	{
		delete it->second;
		it->second = weapon;
		return true;
	}

	std::clog << "[Warning - Equipment::registerEvent] Duplicate registered item with id: " << weapon->getID() << std::endl;

	return false;
}

int32_t Equipment::getMaxMeleeDamage(int32_t attackSkill, int32_t attackValue)
{
	return static_cast<int32_t>(std::floor(attackSkill * attackValue * 0.085));
}

int32_t Equipment::getMaxWeaponDamage(int32_t level, int32_t attackSkill, int32_t attackValue, float attackFactor, double skillAttackFactor)
{
	if (attackFactor <= 0.0f)
		return 0;

	const double stance = attackFactor >= 1.8f ? 0.5 : attackFactor >= 1.1f ? 0.7 : 1.0;
	return static_cast<int32_t>(std::floor((attackSkill * attackValue * skillAttackFactor) + (level / 5)) * stance);
}

Weapon::Weapon(LuaInterface* interface) : Event(interface)
{
	params.blockedByArmor = true;
	params.blockedByShield = true;
	params.combatType = COMBAT_PHYSICALDAMAGE;
}

bool Weapon::configureEvent(pugi::xml_node node)
{
	if (!node)
		return false;

	int32_t intValue = 0;
	int32_t wieldInfo = 0;
	std::string stringValue;

	if (!readXMLInteger(node, "id", intValue))
	{
		std::clog << "Error: [Weapon::configureEvent] Weapon without id." << std::endl;

		return false;
	}

	if (intValue <= 0 || intValue > static_cast<int32_t>(std::numeric_limits<uint16_t>::max()))
	{
		std::clog << "Error: [Weapon::configureEvent] Invalid weapon id: " << intValue << std::endl;

		return false;
	}

	id = static_cast<uint16_t>(intValue);

	if (readXMLInteger(node, "lv", intValue) || readXMLInteger(node, "lvl", intValue) || readXMLInteger(node, "level", intValue))
	{
		level = intValue;

		if (level > 0)
			wieldInfo |= WIELDINFO_LEVEL;
	}

	if (readXMLInteger(node, "maglv", intValue) || readXMLInteger(node, "maglvl", intValue) || readXMLInteger(node, "maglevel", intValue))
	{
		magLevel = intValue;

		if (magLevel > 0)
			wieldInfo |= WIELDINFO_MAGLV;
	}

	if (readXMLInteger(node, "mana", intValue))
		mana = intValue;

	if (readXMLInteger(node, "manapercent", intValue))
		manaPercent = intValue;

	if (readXMLInteger(node, "soul", intValue))
		soul = intValue;

	if (readXMLInteger(node, "exhaust", intValue) || readXMLInteger(node, "exhaustion", intValue))
	{
		exhaustion = static_cast<uint32_t>(std::max<int32_t>(0, intValue));
	}

	if (readXMLString(node, "prem", stringValue) || readXMLString(node, "premium", stringValue))
	{
		premium = booleanString(stringValue);

		if (premium)
			wieldInfo |= WIELDINFO_PREMIUM;
	}

	if (readXMLString(node, "enabled", stringValue))
		enabled = booleanString(stringValue);

	if (readXMLString(node, "unproperly", stringValue))
		wieldUnproperly = booleanString(stringValue);

	if (readXMLString(node, "swing", stringValue))
		swing = booleanString(stringValue);

	if (readXMLString(node, "type", stringValue))
		params.combatType = getCombatType(stringValue);

	std::string error;
	StringVec vocationStrings;

	for (pugi::xml_node vocationNode = node.first_child(); vocationNode; vocationNode = vocationNode.next_sibling())
	{
		if (!parseVocationNode(vocationNode, vocWeaponMap, vocationStrings, error))
		{
			std::clog << "[Warning - Weapon::configureEvent] " << error << std::endl;
		}
	}

	if (!vocWeaponMap.empty())
		wieldInfo |= WIELDINFO_VOCREQ;

	if (wieldInfo != 0)
	{
		ItemType& itemType = Item::items.getItemType(id);

		itemType.minReqMagicLevel = getReqMagLv();
		itemType.minReqLevel = getReqLevel();
		itemType.wieldInfo = wieldInfo;
		itemType.vocationString = parseVocationString(vocationStrings);
	}

	return configureWeapon(Item::items[getID()]);
}

bool Weapon::loadFunction(const std::string& functionName)
{
	const std::string function = asLowerCaseString(functionName);

	if (function == "internalloadweapon" || function == "default")
	{
		m_scripted = EVENT_SCRIPT_FALSE;
		return configureWeapon(Item::items[getID()]);
	}

	return false;
}

bool Weapon::configureWeapon(const ItemType& itemType)
{
	id = itemType.id;
	return true;
}

int32_t Weapon::playerWeaponCheck(Player* player, Creature* target) const
{
	if (!player || !target)
		return 0;

	const Position& playerPosition = player->getPosition();
	const Position& targetPosition = target->getPosition();

	if (playerPosition.z != targetPosition.z)
		return 0;

	const ItemType& itemType = Item::items[id];
	int32_t range = itemType.shootRange;

	if (itemType.weaponType == WEAPON_AMMO)
	{
		Item* weapon = player->getWeapon(true);

		if (weapon)
			range = weapon->getShootRange();
	}

	if (std::max(std::abs(playerPosition.x - targetPosition.x), std::abs(playerPosition.y - targetPosition.y)) > range)
	{
		return 0;
	}

	if (player->hasFlag(PlayerFlag_IgnoreEquipCheck))
		return 100;

	if (!enabled)
		return 0;

	if (player->getMana() < getManaCost(player))
		return 0;

	if (player->getSoul() < soul)
		return 0;

	if (isPremium() && !player->isPremium())
		return 0;

	if (!vocWeaponMap.empty() && vocWeaponMap.find(player->getVocationId()) == vocWeaponMap.end())
	{
		return 0;
	}

	int32_t modifier = 100;

	if (player->getLevel() < getReqLevel())
	{
		if (!isWieldedUnproperly())
			return 0;

		double penalty = (getReqLevel() - player->getLevel()) * 0.02;

		penalty = clampDouble(penalty, 0.0, 0.5);

		modifier -= static_cast<int32_t>(modifier * penalty);
	}

	if (player->getMagicLevel() < getReqMagLv())
	{
		if (!isWieldedUnproperly())
			return 0;

		double penalty = (getReqMagLv() - player->getMagicLevel()) * 0.02;

		penalty = clampDouble(penalty, 0.0, 0.5);

		modifier -= static_cast<int32_t>(modifier * penalty);
	}

	return modifier;
}

bool Weapon::useWeapon(Player* player, Item* item, Creature* target) const
{
	if (!player || !item || !target)
		return false;

	const int32_t modifier = playerWeaponCheck(player, target);

	if (!modifier)
		return false;

	return internalUseWeapon(player, item, target, modifier);
}

bool Weapon::useFist(Player* player, Creature* target)
{
	if (!player || !target)
		return false;

	const Position& playerPosition = player->getPosition();
	const Position& targetPosition = target->getPosition();

	if (!Position::areInRange<1, 1>(playerPosition, targetPosition))
	{
		return false;
	}

	bool isCritical = false;

	const float attackFactor = player->getAttackFactor();

	const int32_t attackSkill = player->getSkill(SKILL_FIST, SKILL_LEVEL);

	const int32_t attackValue = g_config.getNumber(ConfigManager::FIST_BASE_ATTACK);

	double maxValue = Equipment::getMaxWeaponDamage(player->getLevel(), attackSkill, attackValue, attackFactor);

	if (computeCritical(player, maxValue))
	{
		player->sendCritical();
		isCritical = true;
	}

	maxValue *= getVocationMultiplier(player, MULTIPLIER_MELEE);

	const int32_t maxDamage = std::max<int32_t>(0, static_cast<int32_t>(std::floor(maxValue)));

	int32_t damage = -random_range(0, maxDamage, DISTRO_NORMAL);

	if (isCritical)
		damage = -maxDamage;

	CombatParams fist;
	fist.blockedByArmor = true;
	fist.blockedByShield = true;
	fist.combatType = COMBAT_PHYSICALDAMAGE;

	Combat::doCombatHealth(player, target, damage, damage, fist);

	if (!player->hasFlag(PlayerFlag_NotGainSkill) && player->getAddAttackSkill())
	{
		player->addSkillAdvance(SKILL_FIST, 1);
	}

	return true;
}

bool Weapon::internalUseWeapon(Player* player, Item* item, Creature* target, int32_t modifier) const
{
	if (!player || !item || !target)
		return false;

	if (isScripted())
	{
		LuaVariant variant;
		variant.type = VARIANT_NUMBER;
		variant.number = target->getID();

		executeUseWeapon(player, variant);
	}
	else
	{
		CombatParams combatParams = params;
		bool isCritical = false;
		Item* bow = nullptr;
		if (item->getWeaponType() == WEAPON_AMMO)
			bow = player->getWeapon(true);

		const Item* elementItem = item;
		if (item->getElementType() == COMBAT_NONE && bow && bow->getElementType() != COMBAT_NONE && bow->getElementDamage() > 0)
			elementItem = bow;

		const int32_t elementDamage = std::max<int32_t>(0, elementItem->getElementDamage());
		const int32_t physicalAttack =
			std::max<int32_t>(0, static_cast<int32_t>(item->getAttack()) + static_cast<int32_t>(item->getExtraAttack()) +
				(bow ? static_cast<int32_t>(bow->getAttack()) + static_cast<int32_t>(bow->getExtraAttack()) : 0));
		const int32_t combinedAttack = physicalAttack + elementDamage;

		const int32_t damage = (getWeaponDamage(player, target, item, isCritical) * modifier) / 100;

		if (elementItem->getElementType() != COMBAT_NONE && elementDamage > 0 && combinedAttack > 0)
		{
			combatParams.element.type = elementItem->getElementType();
			combatParams.element.ratio = static_cast<double>(elementDamage) / combinedAttack;
			combatParams.element.damage = 0;
		}
		else
		{
			combatParams.element.type = COMBAT_NONE;
			combatParams.element.ratio = 0.0;
			combatParams.element.damage = 0;
		}

		Combat::doCombatHealth(player, target, damage, damage, combatParams);
	}

	Tile* targetTile = target->getTile();

	onUsedAmmo(player, item, targetTile);
	onUsedWeapon(player, item, targetTile);

	return true;
}

bool Weapon::internalUseWeapon(Player* player, Item* item, Tile* tile) const
{
	if (!player || !item || !tile)
		return false;

	if (isScripted())
	{
		LuaVariant variant;
		variant.type = VARIANT_TARGETPOSITION;
		variant.pos = tile->getPosition();

		executeUseWeapon(player, variant);
	}
	else
	{
		Combat::postCombatEffects(player, tile->getPosition(), params);

		g_game.addMagicEffect(tile->getPosition(), MAGIC_EFFECT_POFF);
	}

	onUsedAmmo(player, item, tile);
	onUsedWeapon(player, item, tile);

	return true;
}

void Weapon::onUsedWeapon(Player* player, Item* item, Tile*) const
{
	if (!player || !item)
		return;

	if (!player->hasFlag(PlayerFlag_NotGainSkill))
	{
		skills_t skillType;
		uint64_t skillPoint = 0;

		if (getSkillType(player, item, skillType, skillPoint))
		{
			player->addSkillAdvance(skillType, skillPoint);
		}
	}

	if (!player->hasFlag(PlayerFlag_HasNoExhaustion) && exhaustion > 0)
	{
		player->addExhaust(exhaustion, EXHAUST_MELEE);
	}

	const int32_t manaCost = getManaCost(player);

	if (manaCost > 0)
	{
		player->changeMana(-manaCost);

		if (!player->hasFlag(PlayerFlag_NotGainMana) &&
			(player->getZone() != ZONE_HARDCORE || g_config.getBool(ConfigManager::PVPZONE_ADDMANASPENT)))
		{
			player->addManaSpent(manaCost);
		}
	}

	if (!player->hasFlag(PlayerFlag_HasInfiniteSoul) && soul > 0)
	{
		player->changeSoul(-soul);
	}
}

void Weapon::onUsedAmmo(Player* player, Item* item, Tile* destinationTile) const
{
	if (!player || !item)
		return;

	if (!g_config.getBool(ConfigManager::REMOVE_WEAPON_AMMO))
		return;

	switch (ammoAction)
	{
		case AMMOACTION_REMOVECOUNT:
		{
			if (item->isStackable())
				g_game.transformStackCount(item, std::max<int32_t>(0, static_cast<int32_t>(item->getItemCount()) - 1));
			else
				g_game.transformItem(item, item->getID(), std::max(0, static_cast<int32_t>(item->getItemCount()) - 1));

			break;
		}

		case AMMOACTION_REMOVECHARGE:
		{
			g_game.transformItem(item, item->getID(), std::max(0, static_cast<int32_t>(item->getCharges()) - 1));

			break;
		}

		case AMMOACTION_MOVE:
		{
			if (destinationTile && item->getParent())
			{
				g_game.internalMoveItem(player, item->getParent(), destinationTile, INDEX_WHEREEVER, item, 1, nullptr, FLAG_NOLIMIT);
			}

			break;
		}

		case AMMOACTION_MOVEBACK:
			break;

		default:
		{
			if (item->hasCharges())
			{
				g_game.transformItem(item, item->getID(), std::max(0, static_cast<int32_t>(item->getCharges()) - 1));
			}

			break;
		}
	}
}

int32_t Weapon::getManaCost(const Player* player) const
{
	if (!player)
		return 0;

	if (mana > 0)
		return mana;

	if (manaPercent > 0)
	{
		const int64_t calculatedMana = (static_cast<int64_t>(player->getMaxMana()) * manaPercent) / 100;

		return calculatedMana > std::numeric_limits<int32_t>::max() ? std::numeric_limits<int32_t>::max()
			: static_cast<int32_t>(calculatedMana);
	}

	return 0;
}

bool Weapon::executeUseWeapon(Player* player, const LuaVariant& variant) const
{
	if (!player || !m_interface)
		return false;

	if (!m_interface->reserveEnv())
	{
		std::clog << "[Error - Weapon::executeUseWeapon] Call stack overflow" << std::endl;

		return false;
	}

	ScriptEnviroment* environment = m_interface->getEnv();

	if (!environment)
	{
		m_interface->releaseEnv();
		return false;
	}

	if (m_scripted == EVENT_SCRIPT_BUFFER)
	{
		environment->setRealPos(player->getPosition());

		std::ostringstream scriptStream;

		scriptStream << "local cid = " << environment->addThing(player) << "\n";

		environment->streamVariant(scriptStream, "var", variant);

		if (m_scriptData)
			scriptStream << *m_scriptData;

		bool result = true;

		if (m_interface->loadBuffer(scriptStream.str()))
		{
			lua_State* state = m_interface->getState();

			if (state)
			{
				result = m_interface->getGlobalBool(state, "_result", true);
			}
			else
			{
				result = false;
			}
		}

		m_interface->releaseEnv();
		return result;
	}

	environment->setScriptId(m_scriptId, m_interface);

	environment->setRealPos(player->getPosition());

	lua_State* state = m_interface->getState();

	if (!state)
	{
		m_interface->releaseEnv();
		return false;
	}

	m_interface->pushFunction(m_scriptId);

	lua_pushinteger(state, environment->addThing(player));

	m_interface->pushVariant(state, variant);

	const bool result = m_interface->callFunction(2);

	m_interface->releaseEnv();
	return result;
}

WeaponMelee::WeaponMelee(LuaInterface* interface) : Weapon(interface) {}

bool WeaponMelee::useWeapon(Player* player, Item* item, Creature* target) const
{
	if (!player || !item || !target)
		return false;

	const int32_t modifier = playerWeaponCheck(player, target);

	if (!modifier)
		return false;

	return internalUseWeapon(player, item, target, modifier);
}

bool WeaponMelee::getSkillType(const Player* player, const Item* item, skills_t& skill, uint64_t& skillPoint) const
{
	skillPoint = 0;

	if (!player || !item)
		return false;

	if (player->getAddAttackSkill())
	{
		switch (player->getLastAttackBlockType())
		{
			case BLOCK_ARMOR:
			case BLOCK_NONE:
				skillPoint = 1;
				break;

			case BLOCK_DEFENSE:
			default:
				break;
		}
	}

	switch (item->getWeaponType())
	{
		case WEAPON_SWORD:
			skill = SKILL_SWORD;
			return true;

		case WEAPON_CLUB:
			skill = SKILL_CLUB;
			return true;

		case WEAPON_AXE:
			skill = SKILL_AXE;
			return true;

		case WEAPON_FIST:
			skill = SKILL_FIST;
			return true;

		default:
			break;
	}

	return false;
}

int32_t WeaponMelee::getWeaponDamage(const Player* player, const Creature*, const Item* item, bool& isCritical,
	bool maxDamage /* = false*/) const
{
	isCritical = false;

	if (!player || !item)
		return 0;

	const int32_t attackValue =
		std::max<int32_t>(0, static_cast<int32_t>(item->getAttack()) + static_cast<int32_t>(item->getExtraAttack()) +
			std::max<int32_t>(0, item->getElementDamage()));

	const int32_t attackSkill = player->getWeaponSkill(item);

	const float attackFactor = player->getAttackFactor();

	double maxValue = Equipment::getMaxWeaponDamage(player->getLevel(), attackSkill, attackValue, attackFactor);

	if (computeCritical(player, maxValue))
	{
		isCritical = true;
		maxDamage = true;
		player->sendCritical();
	}

	maxValue *= getVocationMultiplier(player, MULTIPLIER_MELEE);

	const int32_t maximumDamage = std::max<int32_t>(0, static_cast<int32_t>(std::floor(maxValue)));

	if (maxDamage)
		return -maximumDamage;

	const DamageRange range = computeDamageRange(player->getLevel(), maximumDamage);

	return -random_range(range.minDmg, range.maxDmg, DISTRO_NORMAL);
}

int32_t WeaponMelee::getWeaponElementDamage(const Player* player, const Item* item, bool critical /* = false*/) const
{
	if (!player || !item)
		return 0;

	const int32_t attackValue = item->getElementDamage();

	if (attackValue <= 0)
		return 0;

	const int32_t attackSkill = player->getWeaponSkill(item);

	const float attackFactor = player->getAttackFactor();

	double maxValue = Equipment::getMaxWeaponDamage(player->getLevel(), attackSkill, attackValue, attackFactor, 0.09);

	maxValue *= getVocationMultiplier(player, MULTIPLIER_MELEE);

	if (critical)
	{
		maxValue *= g_config.getDouble(ConfigManager::CRITICAL_HIT_MUL);
	}

	const int32_t maximumDamage = std::max<int32_t>(0, static_cast<int32_t>(std::floor(maxValue)));

	if (maximumDamage <= 0)
		return 0;

	if (critical)
		return -maximumDamage;

	return -random_range(1, maximumDamage, DISTRO_NORMAL);
}

WeaponDistance::WeaponDistance(LuaInterface* interface) : Weapon(interface)
{
	swing = false;
	params.blockedByShield = false;
}

bool WeaponDistance::configureWeapon(const ItemType& itemType)
{
	maxHitChance = itemType.ammoType != AMMO_NONE ? 90 : 75;

	if (itemType.hitChance >= 0)
		hitChance = itemType.hitChance;

	if (itemType.maxHitChance > 0)
		maxHitChance = itemType.maxHitChance;

	if (itemType.breakChance > 0)
		breakChance = itemType.breakChance;

	if (itemType.ammoAction != AMMOACTION_NONE)
		ammoAction = itemType.ammoAction;

	params.effects.distance = itemType.shootType;
	attack = itemType.attack;

	return Weapon::configureWeapon(itemType);
}

int32_t WeaponDistance::playerWeaponCheck(Player* player, Creature* target) const
{
	if (!player || !target)
		return 0;

	const ItemType& itemType = Item::items[id];

	if (itemType.weaponType == WEAPON_AMMO)
	{
		Item* bow = player->getWeapon(true);

		if (bow && g_equipment)
		{
			const Weapon* weapon = g_equipment->getWeapon(bow);

			if (weapon)
				return weapon->playerWeaponCheck(player, target);
		}
	}

	return Weapon::playerWeaponCheck(player, target);
}

bool WeaponDistance::useWeapon(Player* player, Item* item, Creature* target) const
{
	if (!player || !item || !target)
		return false;

	const int32_t modifier = playerWeaponCheck(player, target);

	if (!modifier)
		return false;

	int32_t chance = hitChance;

	if (chance == -1)
	{
		const Position& playerPosition = player->getPosition();
		const Position& targetPosition = target->getPosition();

		const uint32_t distance =
			static_cast<uint32_t>(std::max(std::abs(playerPosition.x - targetPosition.x), std::abs(playerPosition.y - targetPosition.y)));

		const uint32_t skill = static_cast<uint32_t>(player->getSkill(SKILL_DIST, SKILL_LEVEL));

		chance = computeHitChance(distance, skill, maxHitChance);
	}

	if (item->getWeaponType() == WEAPON_AMMO)
	{
		Item* bow = player->getWeapon(true);

		if (bow && bow->getHitChance() != -1)
			chance += bow->getHitChance();
	}

	chance = std::max<int32_t>(0, std::min<int32_t>(100, chance));

	if (random_range(1, 100) > chance)
	{
		const Tile* missTile = computeMissTile(player, target);

		if (!missTile)
			return false;

		return Weapon::internalUseWeapon(player, item, const_cast<Tile*>(missTile));
	}

	return Weapon::internalUseWeapon(player, item, target, modifier);
}

void WeaponDistance::onUsedAmmo(Player* player, Item* item, Tile* destinationTile) const
{
	if (!player || !item)
		return;

	if (!g_config.getBool(ConfigManager::REMOVE_WEAPON_AMMO))
		return;

	if (ammoAction == AMMOACTION_MOVEBACK && breakChance > 0 && random_range(1, 100) <= breakChance)
	{
		if (item->isStackable())
			g_game.transformStackCount(item, std::max<int32_t>(0, static_cast<int32_t>(item->getItemCount()) - 1));
		else
			g_game.transformItem(item, item->getID(), std::max(0, static_cast<int32_t>(item->getItemCount()) - 1));

		return;
	}

	Weapon::onUsedAmmo(player, item, destinationTile);
}

int32_t WeaponDistance::getWeaponDamage(const Player* player, const Creature*, const Item* item, bool& isCritical,
	bool maxDamage /* = false*/) const
{
	isCritical = false;

	if (!player || !item)
		return 0;

	int32_t attackValue = item->getAttack() + item->getExtraAttack();
	int32_t elementDamage = std::max<int32_t>(0, item->getElementDamage());

	if (item->getWeaponType() == WEAPON_AMMO)
	{
		Item* bow = const_cast<Player*>(player)->getWeapon(true);

		if (bow)
		{
			attackValue += bow->getAttack() + bow->getExtraAttack();

			if (elementDamage <= 0)
				elementDamage = std::max<int32_t>(0, bow->getElementDamage());
		}
	}

	attackValue += elementDamage;

	attackValue = std::max<int32_t>(0, attackValue);

	const int32_t attackSkill = player->getSkill(SKILL_DIST, SKILL_LEVEL);

	const float attackFactor = player->getAttackFactor();

	double maxValue = Equipment::getMaxWeaponDamage(player->getLevel(), attackSkill, attackValue, attackFactor);

	if (computeCritical(player, maxValue))
	{
		isCritical = true;
		maxDamage = true;
		player->sendCritical();
	}

	maxValue *= getVocationMultiplier(player, MULTIPLIER_DISTANCE);

	const int32_t maximumDamage = std::max<int32_t>(0, static_cast<int32_t>(std::floor(maxValue)));

	if (maxDamage)
		return -maximumDamage;

	const DamageRange range = computeDamageRange(player->getLevel(), maximumDamage);

	return -random_range(range.minDmg, range.maxDmg, DISTRO_NORMAL);
}

bool WeaponDistance::getSkillType(const Player* player, const Item*, skills_t& skill, uint64_t& skillPoint) const
{
	skill = SKILL_DIST;
	skillPoint = 0;

	if (!player)
		return false;

	if (player->getAddAttackSkill())
	{
		switch (player->getLastAttackBlockType())
		{
			case BLOCK_NONE:
				skillPoint = 2;
				break;

			case BLOCK_ARMOR:
				skillPoint = 1;
				break;

			case BLOCK_DEFENSE:
			default:
				break;
		}
	}

	return true;
}

WeaponWand::WeaponWand(LuaInterface* interface) : Weapon(interface)
{
	params.blockedByArmor = false;
	params.blockedByShield = false;
}

bool WeaponWand::configureEvent(pugi::xml_node node)
{
	if (!node || !Weapon::configureEvent(node))
		return false;

	int32_t intValue = 0;

	if (readXMLInteger(node, "min", intValue))
		minChange = std::max<int32_t>(0, intValue);

	if (readXMLInteger(node, "max", intValue))
		maxChange = std::max<int32_t>(0, intValue);

	if (minChange > maxChange)
		std::swap(minChange, maxChange);

	return true;
}

bool WeaponWand::configureWeapon(const ItemType& itemType)
{
	params.effects.distance = itemType.shootType;
	return Weapon::configureWeapon(itemType);
}

int32_t WeaponWand::getWeaponDamage(const Player* player, const Creature*, const Item*, bool& isCritical, bool maxDamage /* = false*/) const
{
	isCritical = false;

	if (!player)
		return 0;

	const double multiplier = getVocationMultiplier(player, MULTIPLIER_WAND);

	double maxValue = maxChange * multiplier;

	if (computeCritical(player, maxValue))
	{
		isCritical = true;
		maxDamage = true;
		player->sendCritical();
	}

	const int32_t maximumDamage = std::max<int32_t>(0, static_cast<int32_t>(maxValue));

	if (maxDamage)
		return -maximumDamage;

	const int32_t minimumDamage = std::max<int32_t>(0, static_cast<int32_t>(minChange * multiplier));

	return random_range(-minimumDamage, -maximumDamage, DISTRO_NORMAL);
}
