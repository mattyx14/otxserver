/**
 * OTX Server 2 â€” OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 â€” https://www.gnu.org/licenses/gpl-3.0.html
 *
 * ScriptManager: Handles loading of system scripts, XML-based mods, Lua libraries,
 * and event-driven gameplay extensions.
 */

#include "otpch.h"
#include "scriptmanager.h"

#include "actions.h"
#include "movement.h"
#include "spells.h"
#include "talkaction.h"
#include "creatureevent.h"
#include "globalevent.h"
#include "equipment.h"

#include "monsters.h"
#include "npc.h"
#include "spawn.h"
#include "raids.h"
#include "group.h"
#include "vocation.h"
#include "outfit.h"
#include "quests.h"
#include "items.h"
#include "chat.h"
#include "spectators.h"

#include "configmanager.h"
#include "luascript.h"
#include "platform.h"

#include <pugixml.hpp>

// Global script systems
Actions* g_actions = nullptr;
CreatureEvents* g_creatureEvents = nullptr;
Spells* g_spells = nullptr;
TalkActions* g_talkActions = nullptr;
MoveEvents* g_moveEvents = nullptr;
Equipment* g_equipment = nullptr;
GlobalEvents* g_globalEvents = nullptr;

extern Chat g_chat;
extern ConfigManager g_config;
extern Monsters g_monsters;
extern Npcs g_npcs;

ScriptManager::ScriptManager() : modsLoaded(false)
{
	g_equipment = new Equipment();
	g_spells = new Spells();
	g_actions = new Actions();
	g_talkActions = new TalkActions();
	g_moveEvents = new MoveEvents();
	g_creatureEvents = new CreatureEvents();
	g_globalEvents = new GlobalEvents();
}

bool ScriptManager::loadSystem()
{
	auto log = [](const std::string& label, bool ok)
	{
		std::clog << "[LOAD] " << label << (ok ? "\n" : "  FAILED\n");
		return ok;
	};

	if (!log("equipment.xml", g_equipment->loadFromXml()))
		return false;
	if (!log("equipment defaults", g_equipment->loadDefaults()))
		return false;
	if (!log("spells.xml", g_spells->loadFromXml()))
		return false;
	if (!log("actions.xml", g_actions->loadFromXml()))
		return false;
	if (!log("talkactions.xml", g_talkActions->loadFromXml()))
		return false;
	if (!log("movements.xml", g_moveEvents->loadFromXml()))
		return false;
	if (!log("creaturescripts.xml", g_creatureEvents->loadFromXml()))
		return false;
	if (!log("globalscripts.xml", g_globalEvents->loadFromXml()))
		return false;

	return true;
}

bool ScriptManager::loadMods(bool verbose)
{
	const std::string modsPath = getFilePath(FILE_TYPE_MOD);
	if (!otx::platform::pathExists(modsPath))
	{
		std::clog << "[ERROR] ScriptManager::loadMods - Could not locate mods directory\n";
		return false;
	}

	int32_t total = 0;
	int32_t disabled = 0;
	int32_t failed = 0;

	auto logMod = [&](const std::string& file, bool ok, bool enabled)
	{
		if (ok)
		{
			if (enabled && verbose)
				std::clog << "[MOD] " << file << "\n";
			else if (!enabled && verbose)
			{
				std::clog << "[MOD] " << file << "  DISABLED\n";
				++disabled;
			}
			else if (!enabled)
				++disabled;
		}
		else
		{
			if (verbose)
				std::clog << "[MOD] " << file << "  FAILED\n";
			++failed;
		}
	};

	std::vector<otx::platform::DirectoryEntry> entries;
	if (!otx::platform::listDirectory(modsPath, entries))
	{
		std::clog << "[ERROR] ScriptManager::loadMods - Could not enumerate mods directory\n";
		return false;
	}

	for (const auto& entry : entries)
	{
		if (entry.directory)
			continue;

		std::string file = entry.name;
		std::string lower = asLowerCaseString(file);

		if (lower.size() < 4 || lower.substr(lower.size() - 4) != ".xml")
			continue;

		bool enabled = false;
		bool ok = loadFromXml(file, enabled);

		logMod(file, ok, enabled);
		++total;
	}

	std::clog << "[LOAD] Mods: " << total - disabled - failed << " loaded, " << disabled << " disabled, " << failed << " failed)\n";
	modsLoaded = (total > 0);
	return failed == 0;
}

bool ScriptManager::reloadLibs()
{
	std::vector<Player*> activeOutfits;
	for (auto& entry : Player::autoList)
	{
		Player* player = entry.second;
		if (!player->hasOutfitAttributes())
			continue;

		if (!player->removeOutfitAttributes())
		{
			for (Player* previous : activeOutfits)
				previous->applyOutfitAttributes();
			return false;
		}
		activeOutfits.push_back(player);
	}

	Outfits::LuaAddonRegistry previousRegistry;
	Outfits::getInstance()->swapLuaAddonRegistry(previousRegistry);
	bool reloadSuccessful = true;

	reloadSuccessful = g_actions->reloadLibs() && reloadSuccessful;
	reloadSuccessful = g_moveEvents->reloadLibs() && reloadSuccessful;
	reloadSuccessful = g_creatureEvents->reloadLibs() && reloadSuccessful;
	reloadSuccessful = g_globalEvents->reloadLibs() && reloadSuccessful;
	reloadSuccessful = g_spells->reloadLibs() && reloadSuccessful;
	reloadSuccessful = g_talkActions->reloadLibs() && reloadSuccessful;
	reloadSuccessful = g_equipment->reloadLibs() && reloadSuccessful;
	reloadSuccessful = g_npcs.reloadLibs() && reloadSuccessful;

	if (!reloadSuccessful)
		Outfits::getInstance()->swapLuaAddonRegistry(previousRegistry);

	for (auto& entry : Player::autoList)
	{
		Player* player = entry.second;
		if (reloadSuccessful || std::find(activeOutfits.begin(), activeOutfits.end(), player) != activeOutfits.end())
			player->applyOutfitAttributes();
	}

	return reloadSuccessful;
}

void ScriptManager::clearMods()
{
	modMap.clear();
	libMap.clear();
}

bool ScriptManager::reloadMods(bool verbose)
{
	clearMods();
	if (!loadMods(verbose))
		return false;

	return !g_equipment || !g_equipment->isLoaded() || g_equipment->loadItemDefinitions(false);
}

bool ScriptManager::isModEnabled(const std::string& name) const
{
	const std::string key = asLowerCaseString(name);
	const auto it = modMap.find(key);
	if (it != modMap.end())
		return it->second.enabled;

	return false;
}

bool ScriptManager::loadFromXml(const std::string& file, bool& enabled)
{
	enabled = false;

	pugi::xml_document doc;
	auto result = doc.load_file(getFilePath(FILE_TYPE_MOD, file).c_str());
	if (!result)
	{
		std::clog << "[ERROR] ScriptManager::loadFromXml - Cannot load mod " << file << "\n";
		std::clog << getLastXMLError() << "\n";
		return false;
	}

	pugi::xml_node root = doc.child("mod");
	if (!root)
	{
		std::clog << "[ERROR] ScriptManager::loadFromXml - Malformed mod " << file << "\n";
		std::clog << getLastXMLError() << "\n";
		return false;
	}

	ModBlock mod;
	std::string strValue;
	int32_t intValue = 0;

	if (!readXMLString(root, "name", strValue))
		strValue = file;

	mod.name = strValue;
	mod.file = file;
	mod.enabled = true;

	if (readXMLString(root, "enabled", strValue) && !booleanString(strValue))
		mod.enabled = false;

	if (readXMLString(root, "author", strValue))
		mod.author = strValue;
	if (readXMLString(root, "version", strValue))
		mod.version = strValue;
	if (readXMLString(root, "contact", strValue))
		mod.contact = strValue;

	bool supported = true;

	for (pugi::xml_node p = root.child("server"); p; p = p.next_sibling("server"))
	{
		supported = false;

		for (pugi::xml_node versionNode = p.first_child(); versionNode; versionNode = versionNode.next_sibling())
		{
			if (std::strcmp(versionNode.name(), "version") != 0)
				continue;

			std::string id = SOFTWARE_VERSION;
			if (readXMLString(versionNode, "id", strValue))
				id = asLowerCaseString(strValue);

			IntegerVec protocol{CLIENT_VERSION_MIN};
			if (readXMLString(versionNode, "protocol", strValue))
				protocol = vectorAtoi(explodeString(strValue, "-"));

			int16_t database = VERSION_DATABASE;
			if (readXMLInteger(versionNode, "database", intValue))
				database = intValue;

			if (id == asLowerCaseString(SOFTWARE_VERSION) && database >= VERSION_DATABASE && protocol[0] >= CLIENT_VERSION_MIN &&
				(protocol.size() < 2 || protocol[1] <= CLIENT_VERSION_MAX))
			{
				supported = true;
				break;
			}
		}
	}

	if (!supported)
	{
		std::clog << "[WARN] ScriptManager::loadFromXml - Mod not supported: " << file << "\n";
		return false;
	}

	if (mod.enabled)
	{
		std::string scriptsPath = getFilePath(FILE_TYPE_MOD, "scripts/");

		for (pugi::xml_node p = root.first_child(); p; p = p.next_sibling())
		{
			if (std::strcmp(p.name(), "quest") == 0)
				Quests::getInstance()->parseQuestNode(p, modsLoaded);

			else if (std::strcmp(p.name(), "outfit") == 0)
				Outfits::getInstance()->parseOutfitNode(p);

			else if (std::strcmp(p.name(), "vocation") == 0)
				Vocations::getInstance()->parseVocationNode(p);

			else if (std::strcmp(p.name(), "group") == 0)
				Groups::getInstance()->parseGroupNode(p);

			else if (std::strcmp(p.name(), "raid") == 0)
				Raids::getInstance()->parseRaidNode(p, modsLoaded, FILE_TYPE_MOD);

			else if (std::strcmp(p.name(), "spawn") == 0)
				Spawns::getInstance()->parseSpawnNode(p, modsLoaded);

			else if (std::strcmp(p.name(), "channel") == 0)
				g_chat.parseChannelNode(p);

			else if (std::strcmp(p.name(), "npc") == 0)
				g_npcs.parseNpcNode(p, FILE_TYPE_MOD);

			else if (std::strcmp(p.name(), "monster") == 0)
			{
				std::string path, name;
				if ((readXMLString(p, "file", path) || readXMLString(p, "path", path)) && readXMLString(p, "name", name))
				{
					g_monsters.loadMonster(getFilePath(FILE_TYPE_MOD, "monster/" + path), name, true);
				}
			}

			else if (std::strcmp(p.name(), "item") == 0)
			{
				for (pugi::xml_node attr = p.first_child(); attr; attr = attr.next_sibling())
				{
					if (attr.type() == pugi::node_element && std::strcmp(attr.name(), "attribute") == 0 &&
						asLowerCaseString(attr.attribute("key").value()) == "equipment")
					{
						std::clog << "[ERROR] ScriptManager::loadFromXml] Equipment blocks in mod items are not supported: " << file
							<< ", item " << p.attribute("id").value() << "\n";
						return false;
					}
				}

				if (readXMLInteger(p, "id", intValue))
					Item::items.parseItemNode(p, intValue);
			}

			else if (std::strcmp(p.name(), "castRewards") == 0)
				Spectators::parseRewardsConfig(p);

			else if (std::strcmp(p.name(), "description") == 0 || std::strcmp(p.name(), "info") == 0)
			{
				if (parseXMLContentString(p.first_child(), strValue))
				{
					replaceString(strValue, "\t", " ");
					trimString(strValue);
					mod.description = strValue;
				}
			}

			else if (std::strcmp(p.name(), "lib") == 0 || std::strcmp(p.name(), "config") == 0)
			{
				if (!readXMLString(p, "name", strValue))
				{
					strValue = (std::strcmp(p.name(), "lib") == 0) ? mod.name + "-lib" : mod.name + "-config";
				}
				else
					toLowerCaseString(strValue);

				std::string strLib;
				if (parseXMLContentString(p.first_child(), strLib))
				{
					std::string key = asLowerCaseString(strValue);
					auto it = libMap.find(key);

					if (it == libMap.end())
					{
						LibBlock lb;
						lb.first = file;
						lb.second = strLib;
						libMap[key] = lb;
					}
					else
					{
						std::clog << "[WARN] ScriptManager::loadFromXml] Duplicate lib \"" << key << "\" in mod " << file
							<< " (previously declared in " << it->second.first << ")\n";
					}
				}
			}

			else if (!g_actions->parseEventNode(p, scriptsPath, modsLoaded))
			{
				if (!g_talkActions->parseEventNode(p, scriptsPath, modsLoaded))
				{
					if (!g_moveEvents->parseEventNode(p, scriptsPath, modsLoaded))
					{
						if (!g_creatureEvents->parseEventNode(p, scriptsPath, modsLoaded))
						{
							if (!g_globalEvents->parseEventNode(p, scriptsPath, modsLoaded))
							{
								if (!g_spells->parseEventNode(p, scriptsPath, modsLoaded))
									g_equipment->parseEventNode(p, scriptsPath, modsLoaded);
							}
						}
					}
				}
			}
		}
	}

	enabled = mod.enabled;

	std::string key = asLowerCaseString(mod.name);
	trimString(key);
	modMap[key] = mod;

	return true;
}
