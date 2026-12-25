/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Core logic for NPC behavior, interaction, scripting, and event handling.
 * Manages speech, trading, movement, focus targeting, and Lua-driven actions.
 */

#include "otpch.h"

#include <functional>
#include <iostream>
#include <fstream>

#include "npc.h"
#include "tools.h"
#include "luascript.h"
#include "position.h"
#include "spells.h"
#include "vocation.h"
#include "configmanager.h"
#include "container.h"
#include "game.h"
#include "platform.h"

#include <pugixml.hpp>

extern ConfigManager g_config;
extern Game g_game;
extern Spells* g_spells;
extern Npcs g_npcs;

AutoList<Npc> Npc::autoList;
uint32_t Npc::npcAutoID = 0x80000000;

#ifdef __ENABLE_SERVER_DIAGNOSTIC__
uint32_t Npc::npcCount = 0;
#endif

NpcScript* Npc::m_interface = nullptr;

Npcs::~Npcs()
{
	for (auto& it : data)
	{
		delete it.second;
	}

	data.clear();
}

bool Npcs::reloadLibs()
{
	if (!Npc::m_interface)
		return true;

	const std::string globalPath = getFilePath(FILE_TYPE_OTHER, "lib/");
	return fileExists(globalPath) && Npc::m_interface->loadDirectory(globalPath, false, true);
}

bool Npcs::loadFromXml(bool reloading /* = false */)
{
	bool loadOk = true;
	std::set<std::string> currentFiles;

	std::function<void(const std::string&, FileType_t, bool)> loadNpcDirectory;
	loadNpcDirectory = [&](const std::string& directory, FileType_t path, bool catalogDirectory)
	{
		std::vector<otx::platform::DirectoryEntry> entries;
		if (!otx::platform::listDirectory(directory, entries))
			return;

		for (const auto& entry : entries)
		{
			if (entry.directory)
			{
				if (asLowerCaseString(entry.name) == "lib" || asLowerCaseString(entry.name) == "catalogs" ||
					(catalogDirectory && asLowerCaseString(entry.name) == "scripts"))
					continue;

				loadNpcDirectory(entry.path, path, catalogDirectory);
				continue;
			}

			const std::string lowerName = asLowerCaseString(entry.name);
			if (lowerName.size() < 4 || lowerName.substr(lowerName.size() - 4) != ".xml")
				continue;

			currentFiles.insert(entry.path);

			pugi::xml_document npcDoc;
			if (!npcDoc.load_file(entry.path.c_str()))
			{
				std::clog << "[Warning - Npcs::loadFromXml] Cannot load NPC definition: " << entry.path << "." << std::endl;
				std::clog << getLastXMLError() << std::endl;
				loadOk = false;
				continue;
			}

			pugi::xml_node npcNode = npcDoc.child("npc");
			if (!npcNode && catalogDirectory && npcDoc.child("interaction"))
			{
				currentFiles.erase(entry.path);
				continue;
			}

			std::string name;
			if (!npcNode || !readXMLString(npcNode, "name", name))
			{
				std::clog << "[Warning - Npcs::loadFromXml] Malformed NPC definition: " << entry.path << "." << std::endl;
				loadOk = false;
				continue;
			}

			NpcType* nType = getType(name);
			if (nType && !reloading)
				continue;

			if (!nType)
			{
				nType = new NpcType();
				nType->name = name;
				if (!setType(name, nType))
				{
					delete nType;
					return;
				}
			}

			nType->file = entry.path;
		};
	};

	loadNpcDirectory(getFilePath(FILE_TYPE_OTHER, "npc"), FILE_TYPE_OTHER, false);
	loadNpcDirectory(getFilePath(FILE_TYPE_OTHER, "npc/catalogs"), FILE_TYPE_OTHER, true);
	loadNpcDirectory(getFilePath(FILE_TYPE_MOD, "npc"), FILE_TYPE_MOD, false);
	loadNpcDirectory(getFilePath(FILE_TYPE_MOD, "npc/catalogs"), FILE_TYPE_MOD, true);

	if (loadOk && reloading)
	{
		for (auto it = data.begin(); it != data.end();)
		{
			NpcType* type = it->second;
			if (currentFiles.find(type->file) != currentFiles.end())
			{
				++it;
				continue;
			}

			retiredTypes.push_back(type);
			it = data.erase(it);
		}
	}

	return loadOk;
}

bool Npcs::parseNpcNode(pugi::xml_node node, FileType_t path, bool reloading /* = false */)
{
	std::string name;
	if (!readXMLString(node, "name", name))
	{
		std::clog << "[Warning - Npcs::parseNpcNode] Missing npc name!" << std::endl;
		return false;
	}

	bool new_nType = false;
	NpcType* nType = getType(name);
	if (!nType)
	{
		new_nType = true;
	}
	else if (reloading)
	{
		std::clog << "[Warning - Npcs::parseNpcNode] Duplicate registered npc with name: " << name << "." << std::endl;
		return false;
	}

	std::string strValue;
	if (!readXMLString(node, "file", strValue) && !readXMLString(node, "path", strValue))
	{
		std::clog << "[Warning - Npcs::loadFromXml] Missing file path for npc with name " << name << "." << std::endl;
		return false;
	}

	if (new_nType)
	{
		nType = new NpcType();
	}

	nType->name = name;
	toLowerCaseString(name);

	nType->file = getFilePath(path, "npc/" + strValue);

	if (readXMLString(node, "nameDescription", strValue) || readXMLString(node, "namedescription", strValue))
	{
		nType->nameDescription = strValue;
	}

	if (readXMLString(node, "script", strValue))
	{
		nType->script = strValue;
	}

	for (pugi::xml_node q = node.first_child(); q; q = q.next_sibling())
	{
		if (std::string(q.name()) == "look")
		{
			int32_t intValue = 0;

			if (readXMLInteger(q, "type", intValue))
			{
				nType->outfit.lookType = intValue;

				if (readXMLInteger(q, "head", intValue))
					nType->outfit.lookHead = intValue;
				if (readXMLInteger(q, "body", intValue))
					nType->outfit.lookBody = intValue;
				if (readXMLInteger(q, "legs", intValue))
					nType->outfit.lookLegs = intValue;
				if (readXMLInteger(q, "feet", intValue))
					nType->outfit.lookFeet = intValue;
				if (readXMLInteger(q, "addons", intValue))
					nType->outfit.lookAddons = intValue;
			}
			else if (readXMLInteger(q, "typeex", intValue))
			{
				nType->outfit.lookTypeEx = intValue;
			}
		}
	}

	if (new_nType)
	{
		data[name] = nType;
	}

	return true;
}

bool Npcs::reload()
{
	for (auto& it : Npc::autoList)
	{
		it.second->closeAllShopWindows();
	}

	DataMap tmp = data;
	if (!loadFromXml(true))
	{
		data = tmp;
		return false;
	}
	tmp.clear();

	delete Npc::m_interface;
	Npc::m_interface = nullptr;

	bool reloadSuccessful = true;
	for (auto& it : Npc::autoList)
	{
		reloadSuccessful = it.second->reload() && reloadSuccessful;
	}

	return reloadSuccessful;
}

NpcType* Npcs::getType(const std::string& name) const
{
	auto it = data.find(asLowerCaseString(name));
	if (it == data.end())
	{
		return nullptr;
	}

	return it->second;
}

bool Npcs::setType(std::string name, NpcType* nType)
{
	toLowerCaseString(name);
	if (data.find(name) != data.end())
	{
		return false;
	}

	data[name] = nType;
	return true;
}

Npc* Npc::createNpc(NpcType* nType)
{
	auto npc = new Npc(nType);
	if (!npc)
	{
		return nullptr;
	}

	if (npc->load())
	{
		return npc;
	}

	delete npc;
	return nullptr;
}

Npc* Npc::createNpc(const std::string& name)
{
	NpcType* nType = g_npcs.getType(name);
	if (!nType)
	{
		nType = new NpcType();
		nType->file = getFilePath(FILE_TYPE_OTHER, "npc/" + name + ".xml");

		if (!fileExists(nType->file.c_str()))
		{
			nType->file = getFilePath(FILE_TYPE_MOD, "npc/" + name + ".xml");

			if (!fileExists(nType->file.c_str()))
			{
				std::clog << "[Warning - Npc::createNpc] Cannot find npc with name: " << name << "." << std::endl;
				delete nType;
				return nullptr;
			}
		}

		nType->name = name;
		g_npcs.setType(name, nType);
	}

	return createNpc(nType);
}

Npc::Npc(NpcType* _nType) : Creature(), nType(_nType), m_npcEventHandler(nullptr)
{
#ifdef __ENABLE_SERVER_DIAGNOSTIC__
	++npcCount;
#endif
	reset();
}

Npc::~Npc()
{
	reset();
#ifdef __ENABLE_SERVER_DIAGNOSTIC__
	--npcCount;
#endif
}

void Npc::reset()
{
	loaded = false;
	walkTicks = 1500;
	thinkTicks = 1000;
	floorChange = false;
	attackable = false;
	walkable = false;
	hasBusyReply = false;
	hasScriptedFocus = false;
	focusCreature = 0;
	isIdle = true;
	talkRadius = 2;
	idleTime = 0;
	idleInterval = 5 * 60;
	lastVoice = OTSYS_TIME();
	defaultPublic = true;
	baseDirection = SOUTH;

	delete m_npcEventHandler;
	m_npcEventHandler = nullptr;

	for (auto it : responseList)
	{
		delete it;
	}

	for (auto it : stateList)
	{
		delete it;
	}

	responseList.clear();
	stateList.clear();
	queueList.clear();
	m_parameters.clear();
	itemListMap.clear();
	responseScriptMap.clear();
	shopPlayerList.clear();
	voiceList.clear();
	buyPriceMap.clear();
	sellPriceMap.clear();
}

bool Npc::load()
{
	if (isLoaded())
	{
		return true;
	}

	if (nType->file.empty())
	{
		std::clog << "[Warning - Npc::load] Cannot load npc with name: " << nType->name << "." << std::endl;
		return false;
	}

	if (!m_interface)
	{
		m_interface = new NpcScript();
		const std::string npcPath = getFilePath(FILE_TYPE_OTHER, "npc/lib");
		if (!m_interface->loadDirectory(npcPath, false, true, this))
		{
			std::clog << "[Error - Npc::load] Cannot load " << npcPath << std::endl;
			delete m_interface;
			m_interface = nullptr;
			return false;
		}

		const std::string catalogPath = getFilePath(FILE_TYPE_OTHER, "npc/catalogs/scripts");
		if (!m_interface->loadDirectory(catalogPath, false, true, this))
		{
			std::clog << "[Error - Npc::load] Cannot load " << catalogPath << std::endl;
			delete m_interface;
			m_interface = nullptr;
			return false;
		}
	}

	loaded = loadFromXml();
	if (!loaded)
	{
		delete m_npcEventHandler;
		m_npcEventHandler = nullptr;
	}

	defaultOutfit = currentOutfit = nType->outfit;
	return isLoaded();
}

bool Npc::reload()
{
	reset();
	if (!load())
		return false;

	// Simulate that the creature is placed on the map again.
	if (m_npcEventHandler)
	{
		m_npcEventHandler->onCreatureAppear(this);
	}

	if (walkTicks)
	{
		addEventWalk();
	}

	return true;
}

bool Npc::loadFromXml()
{
	pugi::xml_document doc;
	if (!doc.load_file(nType->file.c_str()))
	{
		std::clog << "[Warning - Npc::loadFromXml] Cannot load npc file: " << nType->file << "." << std::endl;
		std::clog << getLastXMLError() << std::endl;
		return false;
	}

	pugi::xml_node root = doc.child("npc");
	if (!root)
	{
		std::clog << "[Warning - Npc::loadFromXml] Malformed npc file: " << nType->file << "." << std::endl;
		return false;
	}

	applyNpcBasicInfo(root);
	applyNpcVisibility(root);
	applyNpcMovement(root);
	applyNpcCombatFlags(root);

	for (pugi::xml_node p = root.first_child(); p; p = p.next_sibling())
	{
		if (applyNpcHealth(p) || applyNpcLook(p) || applyNpcVoices(p) || applyNpcParameters(p) || applyNpcInteraction(p))
			continue;
	}

	if (nType->script.empty())
		return true;

	if (nType->script.find('/') != std::string::npos)
	{
		replaceString(nType->script, "|DATA|", getFilePath(FILE_TYPE_OTHER, "npc/scripts"));
		replaceString(nType->script, "|CATALOG|", getFilePath(FILE_TYPE_OTHER, "npc/catalogs/scripts"));
		replaceString(nType->script, "|MODS|", getFilePath(FILE_TYPE_MOD, "scripts"));
	}
	else
	{
		nType->script = getFilePath(FILE_TYPE_OTHER, "npc/scripts/" + nType->script);
	}

	m_npcEventHandler = new NpcEvents(nType->script, this);
	return m_npcEventHandler->isLoaded();
}

void Npc::applyNpcBasicInfo(pugi::xml_node root)
{
	std::string str;

	if (readXMLString(root, "name", str))
		nType->name = str;

	if (readXMLString(root, "script", str))
		nType->script = str;

	if (readXMLString(root, "namedescription", str) || readXMLString(root, "nameDescription", str))
		nType->nameDescription = str;

	if (nType->nameDescription.empty())
		nType->nameDescription = nType->name;
	else
		replaceString(nType->nameDescription, "|NAME|", nType->name);
}

void Npc::applyNpcVisibility(pugi::xml_node root)
{
	std::string str;

	if (readXMLString(root, "hidename", str))
		hideName = booleanString(str);

	if (readXMLString(root, "hideHealth", str) || readXMLString(root, "hidehealth", str))
		hideHealth = booleanString(str);
}

void Npc::applyNpcMovement(pugi::xml_node root)
{
	std::string str;
	int32_t iv = 0;

	baseSpeed = 100;
	if (readXMLInteger(root, "speed", iv))
		baseSpeed = iv;

	if (readXMLString(root, "walkable", str))
		walkable = booleanString(str);

	if (readXMLInteger(root, "walkinterval", iv))
		walkTicks = iv;

	if (readXMLInteger(root, "direction", iv) && iv >= NORTH && iv <= WEST)
	{
		direction = static_cast<Direction>(iv);
		baseDirection = direction;
	}

	if (readXMLString(root, "floorchange", str))
		floorChange = booleanString(str);
}

void Npc::applyNpcCombatFlags(pugi::xml_node root)
{
	std::string str;

	if (readXMLString(root, "attackable", str))
		attackable = booleanString(str);

	if (readXMLString(root, "skull", str))
		setSkull(getSkulls(str));

	if (readXMLString(root, "shield", str))
		setShield(getShields(str));

	if (readXMLString(root, "emblem", str))
		setEmblem(getEmblems(str));
}

bool Npc::applyNpcHealth(pugi::xml_node p)
{
	if (std::string(p.name()) != "health")
		return false;

	int32_t iv = 0;
	health = readXMLInteger(p, "now", iv) ? iv : 100;
	healthMax = readXMLInteger(p, "max", iv) ? iv : 100;
	return true;
}

bool Npc::applyNpcLook(pugi::xml_node p)
{
	if (std::string(p.name()) != "look")
		return false;

	int32_t iv = 0;
	if (readXMLInteger(p, "type", iv))
	{
		nType->outfit.lookType = iv;

		if (readXMLInteger(p, "head", iv))
			nType->outfit.lookHead = static_cast<uint8_t>(iv);
		if (readXMLInteger(p, "body", iv))
			nType->outfit.lookBody = static_cast<uint8_t>(iv);
		if (readXMLInteger(p, "legs", iv))
			nType->outfit.lookLegs = static_cast<uint8_t>(iv);
		if (readXMLInteger(p, "feet", iv))
			nType->outfit.lookFeet = static_cast<uint8_t>(iv);
		if (readXMLInteger(p, "addons", iv))
			nType->outfit.lookAddons = static_cast<uint8_t>(iv);
	}
	else if (readXMLInteger(p, "typeex", iv))
	{
		nType->outfit.lookTypeEx = iv;
	}

	return true;
}

bool Npc::applyNpcVoices(pugi::xml_node p)
{
	if (std::string(p.name()) != "voices")
		return false;

	std::string str;
	int32_t iv = 0;

	for (pugi::xml_node q = p.first_child(); q; q = q.next_sibling())
	{
		if (std::string(q.name()) != "voice")
			continue;

		if (!readXMLString(q, "text", str))
			continue;

		Voice v;
		v.text = str;
		v.interval = readXMLInteger(q, "interval2", iv) ? iv : 60;
		v.margin = readXMLInteger(q, "margin", iv) ? iv : 0;
		v.type = MSG_SPEAK_SAY;

		if (readXMLInteger(q, "type", iv))
			v.type = static_cast<MessageClasses>(iv);
		else if (readXMLString(q, "yell", str) && booleanString(str))
			v.type = MSG_SPEAK_YELL;

		if (readXMLString(q, "randomspectator", str) || readXMLString(q, "randomSpectator", str))
			v.randomSpectator = booleanString(str);
		else
			v.randomSpectator = false;

		voiceList.push_back(v);
	}

	return true;
}

bool Npc::applyNpcParameters(pugi::xml_node p)
{
	if (std::string(p.name()) != "parameters")
		return false;

	std::string key, value;
	for (pugi::xml_node q = p.first_child(); q; q = q.next_sibling())
		if (std::strcmp(q.name(), "parameter") == 0 && readXMLString(q, "key", key) && readXMLString(q, "value", value))
			m_parameters[key] = value;

	return true;
}

bool Npc::applyNpcInteraction(pugi::xml_node p)
{
	if (std::string(p.name()) != "interaction")
		return false;

	int32_t iv = 0;
	if (readXMLInteger(p, "talkradius", iv))
		talkRadius = iv;
	if (readXMLInteger(p, "idletime", iv))
		idleTime = iv;
	if (readXMLInteger(p, "idleinterval", iv))
		idleInterval = iv;
	if (readXMLInteger(p, "defaultpublic", iv))
		defaultPublic = (iv != 0);

	responseList = parseInteractionNode(p.first_child());
	return true;
}

uint32_t Npc::parseParamsNode(pugi::xml_node node)
{
	std::string value;
	if (!readXMLString(node, "param", value))
		return RESPOND_DEFAULT;

	static const std::unordered_map<std::string, uint32_t> paramFlags = {
		{"male", RESPOND_MALE},
		{"female", RESPOND_FEMALE},
		{"pzblock", RESPOND_PZBLOCK},
		{"lowmoney", RESPOND_LOWMONEY},
		{"noamount", RESPOND_NOAMOUNT},
		{"lowamount", RESPOND_LOWAMOUNT},
		{"premium", RESPOND_PREMIUM},
		{"promoted", RESPOND_PROMOTED},
		{"druid", RESPOND_DRUID},
		{"knight", RESPOND_KNIGHT},
		{"paladin", RESPOND_PALADIN},
		{"sorcerer", RESPOND_SORCERER},
		{"lowlevel", RESPOND_LOWLEVEL}
	};

	uint32_t params = RESPOND_DEFAULT;
	for (const std::string& raw : explodeString(value, ";"))
	{
		const std::string key = asLowerCaseString(raw);
		auto it = paramFlags.find(key);
		if (it != paramFlags.end())
			params |= it->second;
		else
			std::clog << "[Warning - Npc::parseParamsNode] NPC Name: " << nType->name << " - Unknown param " << raw << std::endl;
	}

	return params;
}

ResponseList Npc::parseInteractionNode(pugi::xml_node node)
{
	ResponseList responses;

	for (; node; node = node.next_sibling())
	{
		if (handleInteractionIncludeNode(node, responses))
			continue;

		if (handleInteractionItemListNode(node))
			continue;

		if (handleInteractionInteractNode(node, responses))
			continue;
	}

	return responses;
}

bool Npc::handleInteractionIncludeNode(pugi::xml_node node, ResponseList& outList)
{
	if (std::string(node.name()) != "include")
		return false;

	std::string file;
	if (!readXMLString(node, "file", file))
		return true;

	std::string path = getFilePath(FILE_TYPE_OTHER, "npc/lib/" + file);
	if (!fileExists(path))
	{
		path = getFilePath(FILE_TYPE_OTHER, "npc/catalogs/lib/" + file);
		if (!fileExists(path))
			path = getFilePath(FILE_TYPE_OTHER, "npc/catalogs/" + file);
		if (file == "merchant.xml" && !fileExists(path))
		{
			path = getFilePath(FILE_TYPE_OTHER, "npc/catalogs/lib/merchant_catalog.xml");
			if (!fileExists(path))
				path = getFilePath(FILE_TYPE_OTHER, "npc/catalogs/merchant_catalog.xml");
		}
	}

	pugi::xml_document doc;
	if (!doc.load_file(path.c_str()))
	{
		std::clog << "[Warning - Npc::parseInteractionNode] Cannot load interaction file (" << file << ")." << std::endl;
		std::clog << getLastXMLError() << std::endl;
		return true;
	}

	pugi::xml_node root = doc.child("interaction");
	if (root && root.first_child())
	{
		ResponseList included = parseInteractionNode(root.first_child());
		outList.insert(outList.end(), included.begin(), included.end());
	}
	else
	{
		std::clog << "[Error - Npc::parseInteractionNode] Malformed interaction file (" << file << ")." << std::endl;
	}

	return true;
}

bool Npc::handleInteractionItemListNode(pugi::xml_node node)
{
	if (std::string(node.name()) != "itemlist")
		return false;

	std::string str;
	int32_t iv = 0;

	if (!readXMLString(node, "listid", str))
		return true;

	if (itemListMap.count(str))
	{
		std::clog << "[Warning - Npc::parseInteractionNode] NPC Name: " << nType->name << " - Duplicate listId found: " << str << std::endl;
		return true;
	}

	auto& itemList = itemListMap[str];

	for (pugi::xml_node n = node.first_child(); n; n = n.next_sibling())
	{
		if (std::string(n.name()) != "item")
			continue;

		ListItem li;

		if (!readXMLInteger(n, "id", iv))
		{
			std::clog << "[Warning - Npc::parseInteractionNode] NPC Name: " << nType->name << " - Missing list item itemId" << std::endl;
			continue;
		}

		li.itemId = iv;
		const ItemType& it = Item::items[li.itemId];
		if (it.id == 0)
		{
			std::clog << "[Warning - Npc::parseInteractionNode] NPC Name: " << nType->name << " - Invalid list item itemId: " << li.itemId
				<< std::endl;
			continue;
		}

		if (readXMLInteger(n, "sellprice", iv) && iv >= 0)
			li.sellPrice = iv;
		if (readXMLInteger(n, "buyprice", iv) && iv >= 0)
			li.buyPrice = iv;

		if (!readXMLString(n, "keywords", li.keywords))
		{
			std::clog << "[Warning - Npc::parseInteractionNode] NPC Name: " << nType->name << " - Missing list item keywords" << std::endl;
			continue;
		}

		if (readXMLInteger(n, "subtype", iv))
			li.subType = iv;
		else if (it.stackable)
			li.subType = 1;
		else if (it.isFluidContainer() || it.isSplash())
			li.subType = 0;
		else
			li.subType = -1;

		if (!readXMLString(n, "name", li.name))
			li.name = it.name;
		if (!readXMLString(n, "pname", li.pluralName))
			li.pluralName = it.pluralName;

		itemList.push_back(li);
	}

	return true;
}

bool Npc::handleInteractionInteractNode(pugi::xml_node node, ResponseList& responses)
{
	if (std::string(node.name()) != "interact")
		return false;

	std::string str;
	int32_t iv = 0;

	NpcResponse::ResponseProperties prop;
	prop.publicize = defaultPublic;

	if (readXMLString(node, "keywords", str))
		prop.inputList.push_back(asLowerCaseString(str));
	else if (readXMLString(node, "event", str))
	{
		str = asLowerCaseString(str);
		if (str == "onbusy")
			hasBusyReply = true;

		prop.interactType = INTERACT_EVENT;
		prop.inputList.push_back(str);
	}

	if (readXMLInteger(node, "topic", iv))
		prop.topic = iv;
	if (readXMLInteger(node, "focus", iv))
		prop.focusStatus = iv;
	if (readXMLString(node, "storageId", str))
		prop.storageId = str;
	if (readXMLString(node, "storageValue", str))
		prop.storageValue = str;

	const uint32_t baseParams = parseParamsNode(node);

	if (readXMLString(node, "storageComp", str))
	{
		str = asLowerCaseString(str);
		if (str == "equal")
			prop.storageComp = STORAGE_EQUAL;
		else if (str == "notequal")
			prop.storageComp = STORAGE_NOTEQUAL;
		else if (str == "greaterorequal")
			prop.storageComp = STORAGE_GREATEROREQUAL;
		else if (str == "greater")
			prop.storageComp = STORAGE_GREATER;
		else if (str == "less")
			prop.storageComp = STORAGE_LESS;
		else if (str == "lessorequal")
			prop.storageComp = STORAGE_LESSOREQUAL;
	}

	for (pugi::xml_node n = node.first_child(); n; n = n.next_sibling())
	{
		if (std::strcmp(n.name(), "keywords") == 0)
		{
			str.clear();
			if (parseXMLContentString(n.first_child(), str))
			{
				trimString(str);
				if (!str.empty())
					prop.inputList.push_back(asLowerCaseString(str));
			}
		}
		else if (std::strcmp(n.name(), "list") == 0)
		{
			str.clear();
			if (parseXMLContentString(n.first_child(), str))
			{
				trimString(str);
				auto it = itemListMap.find(str);
				if (it != itemListMap.end())
					prop.itemList.insert(prop.itemList.end(), it->second.begin(), it->second.end());
			}
		}
	}

	for (pugi::xml_node r = node.first_child(); r; r = r.next_sibling())
	{
		if (std::string(r.name()) != "response")
			continue;

		prop.output.clear();
		prop.knowSpell.clear();
		prop.actionList.clear();
		prop.responseType = RESPONSE_DEFAULT;
		prop.params = baseParams | parseParamsNode(r);

		ScriptVars vars;

		if (readXMLString(r, "knowspell", str))
			prop.knowSpell = str;
		if (readXMLInteger(r, "public", iv))
			prop.publicize = (iv == 1);
		if (readXMLInteger(r, "b1", iv))
			vars.b1 = iv == 1;
		if (readXMLInteger(r, "b2", iv))
			vars.b2 = iv == 1;
		if (readXMLInteger(r, "b3", iv))
			vars.b3 = iv == 1;

		if (readXMLString(r, "text", str))
		{
			prop.responseType = RESPONSE_DEFAULT;
			prop.output = str;
		}
		else if (readXMLString(r, "function", str))
		{
			prop.responseType = RESPONSE_SCRIPT;
			prop.output = str;
		}

		ResponseList subResponses;
		for (pugi::xml_node s = r.first_child(); s; s = s.next_sibling())
		{
			if (std::strcmp(s.name(), "interact") == 0 && subResponses.empty())
			{
				ResponseList tmp = parseInteractionNode(s);
				subResponses.insert(subResponses.end(), tmp.begin(), tmp.end());
			}
			else if (std::strcmp(s.name(), "action") == 0)
			{
				ResponseAction a;
				if (!readXMLString(s, "name", str))
					continue;

				const std::string actionName = asLowerCaseString(str);
				if (readXMLInteger(s, "value", iv))
					a.intValue = iv;
				else if (!readXMLString(s, "value", a.strValue) && actionName == "script")
					parseXMLContentString(s.first_child(), a.strValue);

				if (actionName == "topic")
					a.actionType = ACTION_SETTOPIC;
				else if (actionName == "item")
					a.actionType = ACTION_SETITEM;
				else if (actionName == "subtype")
					a.actionType = ACTION_SETSUBTYPE;
				else if (actionName == "idle")
					a.actionType = ACTION_SETIDLE;
				else if (actionName == "price")
					a.actionType = ACTION_SETPRICE;
				else if (actionName == "amount")
					a.actionType = ACTION_SETAMOUNT;
				else if (actionName == "sell")
					a.actionType = ACTION_SELLITEM;
				else if (actionName == "buy")
					a.actionType = ACTION_BUYITEM;
				else if (actionName == "takemoney")
					a.actionType = ACTION_TAKEMONEY;
				else if (actionName == "givemoney")
					a.actionType = ACTION_GIVEMONEY;
				else if (actionName == "level")
					a.actionType = ACTION_SETLEVEL;
				else if (actionName == "spell")
					a.actionType = ACTION_SETSPELL;
				else if (actionName == "teachspell")
					a.actionType = ACTION_TEACHSPELL;
				else if (actionName == "unteachspell")
					a.actionType = ACTION_UNTEACHSPELL;
				else if (actionName == "storage")
				{
					a.actionType = ACTION_SETSTORAGE;
					readXMLString(s, "value", a.strValue);
				}
				else if (actionName == "effect")
				{
					if (!a.strValue.empty())
						a.intValue = getMagicEffect(asLowerCaseString(a.strValue));
					if (a.intValue != MAGIC_EFFECT_UNKNOWN)
						a.actionType = ACTION_SETEFFECT;
				}
				else if (actionName == "teleport")
				{
					if (a.strValue == "|TEMPLE|")
						a.actionType = ACTION_SETTELEPORT;
					else
					{
						StringVec coords = explodeString(a.strValue, ";");
						int32_t x, y, z;
						if (coords.size() == 3 && parseInteger32(coords[0], x) && parseInteger32(coords[1], y) &&
							parseInteger32(coords[2], z) && x > 0 && x <= 65535 && y > 0 && y <= 65535 && z >= 0 && z <= 15)
						{
							a.pos = Position(x, y, z);
							a.actionType = ACTION_SETTELEPORT;
						}
					}
				}
				else if (actionName == "giveitem")
					a.actionType = ACTION_GIVEITEM;
				else if (actionName == "takeitem")
					a.actionType = ACTION_TAKEITEM;
				else if (actionName == "addqueue")
					a.actionType = ACTION_ADDQUEUE;
				else if (actionName == "script")
					a.actionType = ACTION_SCRIPT;
				else if (actionName == "scriptparam")
					a.actionType = ACTION_SCRIPTPARAM;

				if (readXMLString(s, "key", str))
					a.key = str;

				if (a.actionType != ACTION_NONE)
					prop.actionList.push_back(a);
			}
		}

		responses.push_back(new NpcResponse(prop, subResponses, vars));
	}

	return true;
}

NpcState* Npc::getState(const Player* player, bool makeNew /*= true*/)
{
	const uint32_t cid = player->getID();

	for (NpcState* state : stateList)
		if (state->respondToCreature == cid)
			return state;

	if (!makeNew)
		return nullptr;

	NpcState* state = new NpcState();
	state->respondToCreature = cid;
	state->prevInteraction = 0;
	state->price = 0;
	state->sellPrice = -1;
	state->buyPrice = -1;
	state->amount = 1;
	state->itemId = 0;
	state->subType = -1;
	state->level = -1;
	state->topic = -1;
	state->ignore = false;
	state->inBackpacks = false;
	state->isIdle = true;
	state->isQueued = false;
	state->lastResponse = nullptr;
	state->respondToText.clear();
	state->prevRespondToText.clear();

	stateList.push_back(state);
	return state;
}

bool Npc::canSee(const Position& pos) const
{
	const Position& myPos = getPosition();
	return pos.z == myPos.z && Creature::canSee(myPos, pos, 3, 3);
}

bool Npc::isInSpawnZone(const Position& pos) const
{
	return Spawns::getInstance()->isInZone(spawnCenter, spawnRadius, pos);
}

void Npc::onCreatureAppear(const Creature* creature)
{
	Creature::onCreatureAppear(creature);

	if (m_npcEventHandler)
		m_npcEventHandler->onCreatureAppear(creature);

	if (creature == this)
	{
		if (walkTicks)
			addEventWalk();

		return;
	}

	Player* player = const_cast<Player*>(creature->getPlayer());
	if (!player)
		return;

	if (NpcState* state = getState(player))
	{
		state->respondToCreature = player->getID();
		onPlayerEnter(player, state);
	}
}

void Npc::onCreatureDisappear(const Creature* creature, bool isLogout)
{
	Creature::onCreatureDisappear(creature, isLogout);

	if (creature == this)
	{
		closeAllShopWindows();
		return;
	}

	if (m_npcEventHandler)
		m_npcEventHandler->onCreatureDisappear(creature);

	Player* player = const_cast<Player*>(creature->getPlayer());
	if (!player)
		return;

	if (player->getShopOwner() == this)
		removeShopPlayer(player);

	if (NpcState* state = getState(player))
	{
		state->respondToCreature = player->getID();
		onPlayerLeave(player, state);
	}
}

void Npc::onCreatureMove(
	const Creature* creature, const Tile* newTile, const Position& newPos, const Tile* oldTile, const Position& oldPos, bool teleport)
{
	Creature::onCreatureMove(creature, newTile, newPos, oldTile, oldPos, teleport);

	if (m_npcEventHandler)
		m_npcEventHandler->onCreatureMove(creature, oldPos, newPos);

	Player* player = const_cast<Player*>(creature->getPlayer());
	if (!player)
		return;

	NpcState* state = getState(player);
	if (!state)
		return;

	const bool seeNew = canSee(newPos);
	const bool seeOld = canSee(oldPos);

	state->respondToCreature = player->getID();

	if (seeNew && !seeOld)
		onPlayerEnter(player, state);
	else if (!seeNew && seeOld)
		onPlayerLeave(player, state);
	else if (seeNew && seeOld)
	{
		const NpcResponse* response = getResponse(player, state, EVENT_PLAYER_MOVE);
		executeResponse(player, state, response);
	}
}

void Npc::onCreatureSay(const Creature* creature, MessageClasses type, const std::string& text, Position* pos /*= nullptr*/)
{
	if (m_npcEventHandler)
		m_npcEventHandler->onCreatureSay(creature, type, text, pos);

	const Player* player = creature->getPlayer();
	if (!player || (type != MSG_SPEAK_SAY && type != MSG_NPC_TO))
		return;

	const Position destPos = pos ? *pos : creature->getPosition();
	const Position& myPos = getPosition();

	if (!canSee(destPos))
		return;

	if (destPos.x < myPos.x - talkRadius || destPos.x > myPos.x + talkRadius || destPos.y < myPos.y - talkRadius ||
		destPos.y > myPos.y + talkRadius)
	{
		if (NpcState* state = getState(player, false))
			state->respondToText.clear();

		return;
	}

	if (NpcState* state = getState(player))
	{
		state->respondToText = text;
		state->respondToCreature = player->getID();
		if (!hasBusyReply && !responseList.empty())
		{
			const NpcResponse* response = nullptr;
			if (state->lastResponse)
				response = getResponse(state->lastResponse->getResponseList(), player, state, text);
			if (!response)
				response = getResponse(player, state, text);
			if (!response && !state->isIdle)
			{
				const std::string lowerText = asLowerCaseString(text);
				if (lowerText == "buy" || lowerText == "sell" || lowerText.compare(0, 4, "buy ") == 0 ||
					lowerText.compare(0, 5, "sell ") == 0)
				{
					state->lastResponse = nullptr;
					doSay("Please specify an available item more precisely.", MSG_NPC_FROM, const_cast<Player*>(player));
				}
			}

			executeResponse(const_cast<Player*>(player), state, response);
			state->respondToText.clear();
			state->prevInteraction = OTSYS_TIME();
		}
	}
}

void Npc::onPlayerCloseChannel(const Player* player)
{
	if (NpcState* state = getState(player, true))
	{
		const NpcResponse* response = getResponse(player, state, EVENT_PLAYER_CHATCLOSE);
		executeResponse(const_cast<Player*>(player), state, response);
		state->isIdle = true;
		if (!hasScriptedFocus && focusCreature == static_cast<int32_t>(player->getID()))
			setCreatureFocus(nullptr);
	}

	if (m_npcEventHandler)
		m_npcEventHandler->onPlayerCloseChannel(player);
}

void Npc::onPlayerEnter(Player* player, NpcState* state)
{
	const NpcResponse* response = getResponse(player, state, EVENT_PLAYER_ENTER);
	executeResponse(player, state, response);
}

void Npc::onPlayerLeave(Player* player, NpcState* state)
{
	if (player->getShopOwner() == this)
		player->closeShopWindow();

	const NpcResponse* response = getResponse(player, state, EVENT_PLAYER_LEAVE);
	executeResponse(player, state, response);
	state->isIdle = true;
	if (!hasScriptedFocus && focusCreature == static_cast<int32_t>(player->getID()))
		setCreatureFocus(nullptr);
}

void Npc::onThink(uint32_t interval)
{
	Creature::onThink(interval);
	if (isRemoved())
		return;

	if (thinkTicks > 0 && interval < thinkTicks)
	{
		return;
	}

	if (!m_npcEventHandler && stateList.empty() && queueList.empty() && focusCreature == 0 && voiceList.empty())
	{
		return;
	}

	SpectatorVec spectators;
	g_game.getSpectators(spectators, getPosition(), true, true);

	bool hasPlayersNearby = false;
	std::vector<Player*> players;
	players.reserve(spectators.size());

	for (Creature* c : spectators)
	{
		Player* p = c->getPlayer();
		if (p && !p->isRemoved())
		{
			hasPlayersNearby = true;
			players.push_back(p);
		}
	}

	if (!hasPlayersNearby && stateList.empty())
	{
		return;
	}

	if (m_npcEventHandler)
	{
		m_npcEventHandler->onThink();
	}

	if (!players.empty() && !voiceList.empty())
	{
		const int64_t now = OTSYS_TIME();
		for (const Voice& v : voiceList)
		{
			if (now < lastVoice + v.margin)
			{
				continue;
			}

			if (static_cast<uint32_t>(random_range(0, MAX_RAND_RANGE)) > (MAX_RAND_RANGE / v.interval))
			{
				continue;
			}

			Player* target = nullptr;
			if (v.randomSpectator)
			{
				const size_t idx = random_range(0, static_cast<int32_t>(players.size()));
				if (idx < players.size())
				{
					target = players[idx];
				}
			}

			doSay(v.text, v.type, target);
			lastVoice = now;
			break;
		}
	}

	const bool idleResponse = idleInterval > 0 && static_cast<uint32_t>(random_range(0, MAX_RAND_RANGE)) <= (MAX_RAND_RANGE / idleInterval);

	if (walkTicks && getTimeSinceLastMove() >= walkTicks)
	{
		addEventWalk();
	}

	isIdle = true;

	for (auto it = stateList.begin(); it != stateList.end();)
	{
		NpcState* state = *it;
		Player* player = g_game.getPlayerByID(state->respondToCreature);

		bool closeConversation = false;
		bool idleTimeout = false;

		if (!state->isQueued)
		{
			if (!state->prevInteraction)
			{
				state->prevInteraction = OTSYS_TIME();
			}

			if (!queueList.empty() && state->isIdle && state->respondToText.empty())
			{
				closeConversation = true;
			}
			else if (idleTime > 0 && (OTSYS_TIME() - state->prevInteraction) > static_cast<uint64_t>(idleTime * 1000))
			{
				idleTimeout = true;
				closeConversation = true;
			}
		}

		if (idleResponse && player)
		{
			executeResponse(player, state, getResponse(player, EVENT_IDLE));
		}

		if (!player || closeConversation)
		{
			if (queueList.empty())
			{
				if (idleTimeout && player)
				{
					onPlayerLeave(player, state);
				}
			}
			else
			{
				while (!queueList.empty())
				{
					Player* next = g_game.getPlayerByID(*queueList.begin());
					queueList.erase(queueList.begin());

					if (next)
					{
						if (NpcState* nextState = getState(next, false))
						{
							nextState->respondToText = nextState->prevRespondToText;
							nextState->isQueued = false;
							break;
						}
					}
				}
			}

			delete state;
			it = stateList.erase(it);
			continue;
		}

		if (!state->respondToText.empty())
		{
			const NpcResponse* response = nullptr;

			if (hasBusyReply && !isIdle)
			{
				response = getResponse(player, state, EVENT_BUSY);
			}
			else
			{
				if (state->lastResponse)
				{
					response = getResponse(state->lastResponse->getResponseList(), player, state, state->respondToText);
				}

				if (!response)
				{
					response = getResponse(player, state, state->respondToText);
				}
			}

			executeResponse(player, state, response);
			state->respondToText.clear();
			state->prevRespondToText.clear();
			state->prevInteraction = OTSYS_TIME();
			isIdle = false;
		}

		++it;
	}

	if (!hasScriptedFocus)
	{
		Player* focusedPlayer = nullptr;
		for (const NpcState* state : stateList)
		{
			if (!state->isIdle && !state->isQueued)
			{
				Player* player = g_game.getPlayerByID(state->respondToCreature);
				if (player && canSee(player->getPosition()))
				{
					focusedPlayer = player;
					if (player->getID() == static_cast<uint32_t>(focusCreature))
						break;
				}
			}
		}

		if (focusedPlayer || focusCreature)
			setCreatureFocus(focusedPlayer);
	}
}

void Npc::executeResponse(Player* player, NpcState* state, const NpcResponse* response)
{
	if (!response)
		return;

	state->lastResponse = response;
	if (response->getFocusState() != -1)
		state->isIdle = !response->getFocusState();
	if (!hasScriptedFocus && !state->isIdle)
		setCreatureFocus(player);
	else if (!hasScriptedFocus && focusCreature == static_cast<int32_t>(player->getID()))
		setCreatureFocus(nullptr);

	bool resetTopic = true;

	if (response->getAmount() != -1)
		state->amount = response->getAmount();

	if (!executeResponseActions(player, state, response, resetTopic))
	{
		state->lastResponse = nullptr;
		state->respondToText.clear();
		state->prevInteraction = OTSYS_TIME();
		return;
	}

	if (response->getResponseType() == RESPONSE_DEFAULT)
		executeResponseDefaultText(player, state, response);
	else
		executeResponseScript(player, state, response);

	if (resetTopic && response->getTopic() == state->topic)
		state->topic = -1;

	state->respondToText.clear();
	state->prevInteraction = OTSYS_TIME();
}

uint64_t Npc::resolvePrice(const ResponseAction& action, const NpcState* npcState) const
{
	if (action.strValue == "|PRICE|")
		return std::max(0, npcState->price);

	if (action.strValue == "|SELLPRICE|")
		return std::max(0, npcState->sellPrice);

	if (action.strValue == "|BUYPRICE|")
		return std::max(0, npcState->buyPrice);

	if (action.intValue >= 0)
		return action.intValue;

	return npcState->price;
}

int32_t Npc::resolveItemId(const ResponseAction& action, const NpcState* npcState) const
{
	if (action.strValue == "|ITEMID|")
		return npcState->itemId;

	if (action.intValue >= 0)
		return action.intValue;

	return npcState->itemId;
}

std::string Npc::resolveSpellName(const ResponseAction& action, const NpcState* state) const
{
	return (action.strValue == "|SPELL|") ? state->spellName : action.strValue;
}

bool Npc::executeResponseActions(Player* player, NpcState* npcState, const NpcResponse* response, bool& resetTopic)
{
	for (auto it = response->getFirstAction(); it != response->getEndAction(); ++it)
	{
		switch (it->actionType)
		{
			case ACTION_SETTOPIC:
				npcState->topic = it->intValue;
				resetTopic = false;
				break;

			case ACTION_SETSELLPRICE:
				npcState->sellPrice = it->intValue;
				break;

			case ACTION_SETBUYPRICE:
				npcState->buyPrice = it->intValue;
				break;

			case ACTION_SETITEM:
				npcState->itemId = it->intValue;
				break;

			case ACTION_SETSUBTYPE:
				npcState->subType = it->intValue;
				break;

			case ACTION_SETEFFECT:
				g_game.addMagicEffect(player->getPosition(), it->intValue);
				break;

			case ACTION_SETPRICE:
				if (it->strValue == "|SELLPRICE|")
					npcState->price = npcState->sellPrice;
				else if (it->strValue == "|BUYPRICE|")
					npcState->price = npcState->buyPrice;
				else
					npcState->price = it->intValue;
				break;

			case ACTION_SETTELEPORT:
			{
				Position teleportTo = (it->strValue == "|TEMPLE|") ? player->getMasterPosition() : it->pos;

				g_game.internalTeleport(player, teleportTo, false);
				break;
			}

			case ACTION_SETIDLE:
				npcState->isIdle = (it->intValue != 0);
				break;

			case ACTION_NONE:
			case ACTION_SCRIPTPARAM:
				break;

			case ACTION_SETLEVEL:
				if (it->strValue == "|SPELLLEVEL|")
				{
					npcState->level = -1;
					if (InstantSpell* spell = g_spells->getInstantSpellByName(npcState->spellName))
						npcState->level = spell->getLevel();
				}
				else
					npcState->level = it->intValue;
				break;

			case ACTION_SETSPELL:
				npcState->spellName.clear();
				if (g_spells->getInstantSpellByName(it->strValue))
					npcState->spellName = it->strValue;
				break;

			case ACTION_SETLISTNAME:
				npcState->listName = it->strValue;
				break;

			case ACTION_SETLISTPNAME:
				npcState->listPluralName = it->strValue;
				break;

			case ACTION_SETAMOUNT:
				npcState->amount = (it->strValue == "|AMOUNT|") ? npcState->amount : it->intValue;
				break;

			case ACTION_TEACHSPELL:
				player->learnInstantSpell(resolveSpellName(*it, npcState));
				break;

			case ACTION_UNTEACHSPELL:
				player->unlearnInstantSpell(resolveSpellName(*it, npcState));
				break;

			case ACTION_SETSTORAGE:
				if (!it->key.empty())
					player->setStorage(it->key, it->strValue);
				break;

			case ACTION_ADDQUEUE:
				if (std::find(queueList.begin(), queueList.end(), player->getID()) == queueList.end())
				{
					queueList.push_back(player->getID());
					npcState->isQueued = true;
				}
				break;

			case ACTION_SELLITEM:
			{
				const ItemType& itType = Item::items[npcState->itemId];
				if (itType.id == 0 || npcState->amount <= 0 || npcState->price < 0)
				{
					doSay("This item cannot be sold.", MSG_NPC_FROM, player);
					return false;
				}

				const uint64_t money = resolvePrice(*it, npcState) * static_cast<uint64_t>(npcState->amount);
				const int32_t subType = itType.hasSubType() && !itType.stackable ? npcState->subType : -1;
				const bool onlyContainers = npcState->ignore || g_config.getBool(ConfigManager::ALWAYS_IGNORE_EQUIPPED_SELLING);
				std::list<Cylinder*> cylinders;
				std::vector<std::pair<Item*, int32_t>> items;
				int32_t remaining = npcState->amount;
				cylinders.push_back(player);
				while (!cylinders.empty() && remaining > 0)
				{
					Cylinder* cylinder = cylinders.front();
					cylinders.pop_front();
					for (int32_t index = cylinder->__getFirstIndex(); index < cylinder->__getLastIndex() && remaining > 0; ++index)
					{
						Thing* thing = cylinder->__getThing(index);
						Item* item = thing ? thing->getItem() : nullptr;
						if (!item)
							continue;

						Container* container = item->getContainer();
						const bool eligible = (!onlyContainers || cylinder != player) && item->getID() == itType.id &&
							(subType == -1 || item->getSubType() == subType) && (!container || container->empty());
						if (eligible)
						{
							const int32_t itemCount = std::min<int32_t>(remaining, item->isStackable() ? item->getItemCount() : 1);
							items.emplace_back(item, itemCount);
							remaining -= itemCount;
						}
						else if (container)
							cylinders.push_back(container);
					}
				}

				if (remaining > 0)
				{
					doSay("You do not have enough eligible items to sell. Containers must be empty.", MSG_NPC_FROM, player);
					return false;
				}

				int32_t sold = 0;
				for (const auto& entry : items)
				{
					if (g_game.internalRemoveItem(this, entry.first, entry.second) != RET_NOERROR)
						break;

					sold += entry.second;
				}
				if (sold > 0)
				{
					const uint64_t payment = money / static_cast<uint64_t>(npcState->amount) * static_cast<uint64_t>(sold);
					g_game.addMoney(player, payment, FLAG_NOLIMIT);
					doSay("Sold " + std::to_string(sold) + " " + itType.name + " for " + std::to_string(payment) + " gold.", MSG_NPC_FROM,
						player);
				}
				if (sold < npcState->amount)
				{
					doSay("Some items could not be sold.", MSG_NPC_FROM, player);
					return false;
				}

				break;
			}

			case ACTION_BUYITEM:
			{
				const ItemType& itType = Item::items[npcState->itemId];
				if (itType.id == 0 || npcState->amount <= 0 || npcState->price < 0)
				{
					doSay("This item cannot be bought.", MSG_NPC_FROM, player);
					return false;
				}

				if (npcState->inBackpacks)
				{
					doSay("This merchant cannot pack purchases in backpacks.", MSG_NPC_FROM, player);
					return false;
				}

				const uint64_t unitPrice = resolvePrice(*it, npcState);
				const uint64_t money = unitPrice * static_cast<uint64_t>(npcState->amount);
				if (!g_game.removeMoney(player, money, 0, true, true))
				{
					doSay("You do not have enough gold.", MSG_NPC_FROM, player);
					return false;
				}

				const int32_t subType = itType.hasSubType() ? npcState->subType : -1;
				const bool dropOnMap = npcState->ignore || g_config.getBool(ConfigManager::SHOP_DROP_ON_NO_CAPACITY);

				int32_t amount = npcState->amount;
				int32_t delivered = 0;

				if (itType.stackable)
				{
					while (amount > 0)
					{
						const int32_t stack = std::min<int32_t>(100, amount);
						Item* item = Item::CreateItem(itType.id, stack);
						if (!item)
							break;

						ReturnValue ret =
							g_game.internalPlayerAddItem(this, player, item, dropOnMap, static_cast<slots_t>(INDEX_WHEREEVER));

						if (ret != RET_NOERROR)
						{
							delete item;
							break;
						}

						amount -= stack;
						delivered += stack;
					}
				}
				else
				{
					for (int32_t i = 0; i < amount; ++i)
					{
						Item* item = Item::CreateItem(itType.id, subType);
						if (!item)
							break;

						if (g_game.internalPlayerAddItem(this, player, item, dropOnMap) != RET_NOERROR)
						{
							delete item;
							break;
						}
						++delivered;
					}
				}

				if (delivered > 0)
					doSay("Bought " + std::to_string(delivered) + " " + itType.name + " for " +
						std::to_string(unitPrice * static_cast<uint64_t>(delivered)) + " gold.",
						MSG_NPC_FROM, player);
				if (delivered < npcState->amount)
				{
					g_game.addMoney(player, unitPrice * static_cast<uint64_t>(npcState->amount - delivered), FLAG_NOLIMIT);
					doSay("There was not enough room for all requested items.", MSG_NPC_FROM, player);
					return false;
				}

				break;
			}

			case ACTION_TAKEITEM:
			{
				const int32_t itemId = resolveItemId(*it, npcState);
				const ItemType& itType = Item::items[itemId];
				if (itType.id == 0)
					break;

				const int32_t subType = itType.hasSubType() ? npcState->subType : -1;
				if (static_cast<int64_t>(player->__getItemTypeCount(itemId, subType)) >= static_cast<int64_t>(npcState->amount))
					g_game.removeItemOfType(player, itemId, npcState->amount, subType);
				break;
			}

			case ACTION_GIVEITEM:
			{
				const int32_t itemId = resolveItemId(*it, npcState);
				const ItemType& itType = Item::items[itemId];
				if (itType.id == 0)
					break;

				const int32_t subType = itType.hasSubType() ? npcState->subType : -1;
				for (int32_t i = 0; i < npcState->amount; ++i)
				{
					Item* item = Item::CreateItem(itType.id, subType);
					if (g_game.internalPlayerAddItem(this, player, item) != RET_NOERROR)
						delete item;
				}
				break;
			}

			case ACTION_TAKEMONEY:
				g_game.removeMoney(player, resolvePrice(*it, npcState), 0, true, true);
				break;

			case ACTION_GIVEMONEY:
				g_game.addMoney(player, resolvePrice(*it, npcState));
				break;

			case ACTION_SCRIPT:
			{
				if (m_interface->reserveEnv())
				{
					ScriptEnviroment* env = m_interface->getEnv();
					lua_State* L = m_interface->getState();
					const char* globals[] = {"cid", "text", "name", "idletime", "idleinterval", "itemlist", "_state"};
					int savedGlobals[7];
					for (size_t i = 0; i < 7; ++i)
					{
						lua_getglobal(L, globals[i]);
						savedGlobals[i] = luaL_ref(L, LUA_REGISTRYINDEX);
					}
					lua_pushinteger(L, env->addThing(player));
					lua_setglobal(L, "cid");
					lua_pushlstring(L, npcState->respondToText.data(), npcState->respondToText.size());
					lua_setglobal(L, "text");
					lua_pushstring(L, player->getName().c_str());
					lua_setglobal(L, "name");
					lua_pushinteger(L, idleTime);
					lua_setglobal(L, "idletime");
					lua_pushinteger(L, idleInterval);
					lua_setglobal(L, "idleinterval");
					lua_newtable(L);
					int32_t index = 1;
					for (const ListItem& li : response->prop.itemList)
					{
						lua_newtable(L);
						LuaInterface::setField(L, "id", li.itemId);
						LuaInterface::setField(L, "subType", li.subType);
						LuaInterface::setField(L, "buy", li.buyPrice);
						LuaInterface::setField(L, "sell", li.sellPrice);
						LuaInterface::setField(L, "name", li.name);
						lua_rawseti(L, -2, index++);
					}
					lua_setglobal(L, "itemlist");
					NpcScript::pushState(L, npcState);
					lua_setglobal(L, "_state");
					const int32_t previousTopic = npcState->topic;
					if (m_interface->loadBuffer(it->strValue, this))
					{
						lua_getglobal(L, "_state");
						if (lua_istable(L, -1))
							NpcScript::popState(L, npcState);
						lua_pop(L, 1);
						if (npcState->topic != previousTopic)
							resetTopic = false;
					}
					for (size_t i = 0; i < 7; ++i)
					{
						lua_rawgeti(L, LUA_REGISTRYINDEX, savedGlobals[i]);
						lua_setglobal(L, globals[i]);
						luaL_unref(L, LUA_REGISTRYINDEX, savedGlobals[i]);
					}
					m_interface->releaseEnv();
				}

				break;
			}
		}
	}

	return true;
}

void Npc::executeResponseDefaultText(Player* player, NpcState* npcState, const NpcResponse* response)
{
	std::string text = formatResponse(player, npcState, response);
	if (text.empty())
		return;

	const bool pub = response->publicize();

	doSay(text, pub ? MSG_SPEAK_SAY : MSG_NPC_FROM, pub ? nullptr : player);
}

void Npc::executeResponseScript(Player* player, NpcState* npcState, const NpcResponse* response)
{
	const std::string& name = response->getText();

	int32_t functionId = -1;
	auto fit = responseScriptMap.find(name);
	if (fit != responseScriptMap.end())
		functionId = fit->second;
	else
	{
		functionId = m_interface->getEvent(name);
		responseScriptMap[name] = functionId;
	}

	if (functionId == -1)
		return;

	if (!m_interface->reserveEnv())
	{
		std::clog << "[Error] Call stack overflow." << std::endl;
		return;
	}

	ScriptEnviroment* env = m_interface->getEnv();
	lua_State* L = m_interface->getState();

	env->setScriptId(functionId, m_interface);
	env->setRealPos(getPosition());

	Npc* prevNpc = env->getNpc();
	env->setNpc(this);

	m_interface->pushFunction(functionId);

	int32_t paramCount = 0;

	for (auto it = response->getFirstAction(); it != response->getEndAction(); ++it)
	{
		if (it->actionType != ACTION_SCRIPTPARAM)
			continue;

		if (it->strValue == "|PLAYER|")
			lua_pushinteger(L, env->addThing(player));
		else if (it->strValue == "|TEXT|")
			lua_pushstring(L, npcState->respondToText.c_str());
		else
		{
			std::clog << "[Warning - Npc::executeResponse] Unknown script param: " << it->strValue << std::endl;
			break;
		}

		++paramCount;
	}

	NpcScript::pushState(L, npcState);
	lua_setglobal(L, "_state");

	m_interface->callFunction(paramCount);

	lua_getglobal(L, "_state");
	NpcScript::popState(L, npcState);

	if (prevNpc)
	{
		env->setRealPos(prevNpc->getPosition());
		env->setNpc(prevNpc);
	}

	m_interface->releaseEnv();
}

void Npc::doSay(const std::string& text, MessageClasses type, Player* player)
{
	if (player)
	{
		player->sendCreatureSay(this, type, text);
		player->onCreatureSay(this, type, text);
		return;
	}

	std::string tmp = text;
	replaceString(tmp, "{", "");
	replaceString(tmp, "}", "");
	g_game.internalCreatureSay(this, type, tmp, false);
}

uint32_t Npc::getListItemPrice(uint16_t itemId, ShopEvent_t type)
{
	if (type == SHOPEVENT_BUY)
	{
		auto it = buyPriceMap.find(itemId);
		if (it != buyPriceMap.end())
			return it->second;
	}
	else if (type == SHOPEVENT_SELL)
	{
		auto it = sellPriceMap.find(itemId);
		if (it != sellPriceMap.end())
			return it->second;
	}

	for (const auto& it : itemListMap)
	{
		for (const ListItem& li : it.second)
		{
			if (li.itemId != itemId)
				continue;

			if (li.buyPrice >= 0)
				buyPriceMap[itemId] = li.buyPrice;
			if (li.sellPrice >= 0)
				sellPriceMap[itemId] = li.sellPrice;

			if (type == SHOPEVENT_BUY)
				return li.buyPrice;
			if (type == SHOPEVENT_SELL)
				return li.sellPrice;

			return 0;
		}
	}

	return 0;
}

void Npc::onPlayerTrade(Player* player, ShopEvent_t type, int32_t callback, uint16_t itemId, uint8_t itemCount, uint8_t amount,
	bool ignore /*= false*/, bool inBackpacks /*= false*/)
{
	if (!player || player->isRemoved())
	{
		return;
	}

	if (NpcState* state = getState(player, true))
	{
		state->subType = itemCount;
		state->itemId = itemId;
		state->ignore = ignore;
		state->inBackpacks = inBackpacks;

		if (type == SHOPEVENT_BUY)
		{
			if (amount <= 0)
				amount = 1;

			state->amount = amount;
			state->buyPrice = getListItemPrice(itemId, SHOPEVENT_BUY);
			executeResponse(player, state, getResponse(player, state, EVENT_PLAYER_SHOPBUY));
		}
		else if (type == SHOPEVENT_SELL)
		{
			state->amount = amount;
			state->sellPrice = getListItemPrice(itemId, SHOPEVENT_SELL);
			executeResponse(player, state, getResponse(player, state, EVENT_PLAYER_SHOPSELL));
		}
	}

	if (m_npcEventHandler)
	{
		m_npcEventHandler->onPlayerTrade(player, callback, itemId, itemCount, amount, ignore, inBackpacks);
	}
	else
	{
	}

	player->sendGoods();
}

void Npc::onPlayerEndTrade(Player* player, int32_t buyCallback, int32_t sellCallback)
{
	lua_State* L = getInterface()->getState();
	if (buyCallback != -1)
		luaL_unref(L, LUA_REGISTRYINDEX, buyCallback);
	if (sellCallback != -1)
		luaL_unref(L, LUA_REGISTRYINDEX, sellCallback);

	removeShopPlayer(player);

	if (NpcState* state = getState(player, true))
		executeResponse(player, state, getResponse(player, state, EVENT_PLAYER_SHOPCLOSE));

	if (m_npcEventHandler)
		m_npcEventHandler->onPlayerEndTrade(player);
}

bool Npc::getNextStep(Direction& dir, uint32_t& flags)
{
	if (Creature::getNextStep(dir, flags))
		return true;

	if (!walkTicks || !isIdle || focusCreature || getTimeSinceLastMove() < walkTicks)
		return false;

	for (const NpcState* state : stateList)
		if (!state->isIdle && !state->isQueued)
			return false;

	return getRandomStep(dir);
}

bool Npc::canWalkTo(const Position& fromPos, Direction dir)
{
	if (cannotMove)
		return false;

	const Position toPos = getNextPosition(dir, fromPos);
	if (!Spawns::getInstance()->isInWalkZone(masterPosition, masterRadius, toPos))
		return false;

	Tile* tile = g_game.getTile(toPos);
	if (!tile)
		return false;

	if (g_game.isSwimmingPool(nullptr, getTile(), false) != g_game.isSwimmingPool(nullptr, tile, false))
		return false;

	if (!floorChange && (tile->floorChange() || tile->positionChange()))
		return false;

	return tile->__queryAdd(0, this, 1, FLAG_PATHFINDING) == RET_NOERROR;
}

bool Npc::getRandomStep(Direction& dir)
{
	std::vector<Direction> dirs;
	dirs.reserve(8);

	const Position from = getPosition();
	for (int32_t i = NORTH; i < SOUTHWEST; ++i)
	{
		const Direction d = static_cast<Direction>(i);
		if (canWalkTo(from, d))
			dirs.push_back(d);
	}

	if (dirs.empty())
		return false;

	dir = dirs[random_range(0, static_cast<int32_t>(dirs.size()) - 1)];
	return true;
}

void Npc::setCreatureFocus(Creature* creature)
{
	if (!creature)
	{
		if (!walkTicks)
			g_game.internalCreatureTurn(this, baseDirection);

		focusCreature = 0;
		return;
	}

	const Position pos = creature->getPosition();
	const Position myPos = getPosition();
	const int32_t dx = myPos.x - pos.x;
	const int32_t dy = myPos.y - pos.y;

	float tan = 10.0f;
	if (dx != 0)
		tan = static_cast<float>(dy) / dx;

	Direction dir = SOUTH;
	if (std::abs(tan) < 1)
		dir = (dx > 0) ? WEST : EAST;
	else if (dy > 0)
		dir = NORTH;

	g_game.internalCreatureTurn(this, dir);
	focusCreature = creature->getID();
}

const NpcResponse* Npc::getResponse(
	const ResponseList& responses, const Player* player, NpcState* npcState, const std::string& text, bool exactMatch /*= false*/)
{
	const std::string textString = asLowerCaseString(text);
	const StringVec wordList = explodeString(textString, " ");

	int32_t bestMatchCount = 0;
	int32_t totalMatchCount = 0;
	NpcResponse* response = nullptr;
	int32_t bestAmount = -1;
	const ListItem* bestItem = nullptr;

	for (NpcResponse* it : responses)
	{
		int32_t matchCount = 0;
		int32_t matchedAmount = -1;
		const ListItem* matchedItem = nullptr;
		const uint32_t params = it->getParams();

		if (params != RESPOND_DEFAULT)
		{
			if (hasBitSet(RESPOND_MALE, params))
			{
				if (!player->getSex(false))
					continue;
				++matchCount;
			}

			if (hasBitSet(RESPOND_FEMALE, params))
			{
				if (player->getSex(false))
					continue;
				++matchCount;
			}

			if (hasBitSet(RESPOND_PZBLOCK, params))
			{
				if (!player->isPzLocked())
					continue;
				++matchCount;
			}

			if (hasBitSet(RESPOND_PREMIUM, params))
			{
				if (!player->isPremium())
					continue;
				++matchCount;
			}

			if (hasBitSet(RESPOND_PROMOTED, params))
			{
				const uint32_t vocId = player->vocation->getId();
				if (vocId == VOCATION_NONE || vocId == VOCATION_SORCERER || vocId == VOCATION_DRUID || vocId == VOCATION_KNIGHT ||
					vocId == VOCATION_PALADIN)
					continue;

				++matchCount;
			}

			if (params & (RESPOND_DRUID | RESPOND_KNIGHT | RESPOND_PALADIN | RESPOND_SORCERER))
			{
				Vocation* voc = player->vocation;
				for (uint32_t i = 0; i <= player->promotionLevel; ++i)
					voc = Vocations::getInstance()->getVocation(voc->getFromVocation());

				const uint32_t vocationId = voc->getId();

				if ((hasBitSet(RESPOND_DRUID, params) && vocationId != VOCATION_DRUID) ||
					(hasBitSet(RESPOND_KNIGHT, params) && vocationId != VOCATION_KNIGHT) ||
					(hasBitSet(RESPOND_PALADIN, params) && vocationId != VOCATION_PALADIN) ||
					(hasBitSet(RESPOND_SORCERER, params) && vocationId != VOCATION_SORCERER))
					continue;

				++matchCount;
			}

			if (hasBitSet(RESPOND_LOWLEVEL, params))
			{
				if (static_cast<int32_t>(player->getLevel()) >= npcState->level)
					continue;
				++matchCount;
			}

			if (hasBitSet(RESPOND_LOWMONEY, params))
			{
				if (g_game.getMoney(player) >=
					static_cast<uint64_t>(std::max(0, npcState->price)) * static_cast<uint64_t>(std::max(0, npcState->amount)))
					continue;
				++matchCount;
			}

			if (params & (RESPOND_LOWAMOUNT | RESPOND_NOAMOUNT))
			{
				if (static_cast<int64_t>(player->__getItemTypeCount(npcState->itemId)) >= static_cast<int64_t>(npcState->amount))
					continue;

				if (hasBitSet(RESPOND_LOWAMOUNT, params))
				{
					if (npcState->amount == 1)
						continue;
					++matchCount;
				}

				if (hasBitSet(RESPOND_NOAMOUNT, params))
				{
					if (npcState->amount > 1)
						continue;
					++matchCount;
				}
			}
		}

		if (!it->getKnowSpell().empty())
		{
			std::string spell = it->getKnowSpell();
			if (spell == "|SPELL|")
				spell = npcState->spellName;

			if (!player->hasLearnedInstantSpell(spell))
				continue;

			++matchCount;
		}

		if ((it->scriptVars.b1 && !npcState->scriptVars.b1) || (it->scriptVars.b2 && !npcState->scriptVars.b2) ||
			(it->scriptVars.b3 && !npcState->scriptVars.b3))
			continue;

		matchCount += it->scriptVars.b1 + it->scriptVars.b2 + it->scriptVars.b3;

		if (!it->getStorageId().empty())
		{
			std::string value;
			player->getStorage(it->getStorageId(), value);

			std::string storageValue = it->getStorage();
			if (asLowerCaseString(storageValue) == "_time")
				storageValue = std::to_string(time(nullptr));

			const int32_t v1 = std::stoi(value.empty() ? "0" : value);
			const int32_t v2 = std::stoi(storageValue);

			bool ok = false;
			switch (it->getStorageComp())
			{
				case STORAGE_LESS:
					ok = v1 < v2;
					break;
				case STORAGE_LESSOREQUAL:
					ok = v1 <= v2;
					break;
				case STORAGE_EQUAL:
					ok = value == storageValue;
					break;
				case STORAGE_NOTEQUAL:
					ok = value != storageValue;
					break;
				case STORAGE_GREATEROREQUAL:
					ok = v1 >= v2;
					break;
				case STORAGE_GREATER:
					ok = v1 > v2;
					break;
				default:
					break;
			}

			if (!ok)
				continue;

			++matchCount;
		}

		if (it->getInteractType() == INTERACT_TEXT || it->getFocusState() != -1)
		{
			if (npcState->isIdle && it->getFocusState() != 1)
				continue;
			if (!npcState->isIdle && it->getFocusState() == 1)
				continue;
		}

		if (it->getTopic() != -1 && npcState->topic != it->getTopic())
			continue;

		if (npcState->topic != -1 && npcState->topic == it->getTopic())
			matchCount += 1000;

		if (it->getInteractType() == INTERACT_EVENT)
		{
			if (it->getInputText() == textString)
				++matchCount;
			else
				matchCount = 0;
		}
		else if (it->getInteractType() == INTERACT_TEXT)
		{
			int32_t matchAll = 0, total = 0;
			int32_t words = getMatchCount(it, wordList, exactMatch, matchAll, total, matchedAmount, matchedItem);

			if (words > 0)
			{
				words -= matchAll;
				words -= (total - matchAll - words);
				matchCount += words * 100000;
			}
			else
				matchCount = 0;
		}

		if (matchCount > bestMatchCount)
		{
			bestMatchCount = matchCount;
			totalMatchCount = 0;
			response = it;
			bestAmount = matchedAmount;
			bestItem = matchedItem;
		}
		else if (bestMatchCount > 0 && matchCount == bestMatchCount)
			++totalMatchCount;
	}

	if (totalMatchCount > 1)
		return nullptr;

	if (response && bestAmount > 0)
		npcState->amount = bestAmount;
	if (response && bestItem)
	{
		npcState->ignore = false;
		npcState->inBackpacks = false;
		npcState->itemId = bestItem->itemId;
		npcState->subType = bestItem->subType;
		npcState->buyPrice = bestItem->buyPrice;
		npcState->sellPrice = bestItem->sellPrice;
		npcState->listName = bestItem->name;
		npcState->listPluralName = bestItem->pluralName;
	}
	return response;
}

uint32_t Npc::getMatchCount(const NpcResponse* response, const StringVec& wordList, bool exactMatch, int32_t& matchAllCount,
	int32_t& totalKeywordCount, int32_t& amount, const ListItem*& item)
{
	matchAllCount = totalKeywordCount = 0;
	int32_t bestMatchCount = 0;

	for (const std::string& keywords : response->getInputList())
	{
		auto lastWordMatch = wordList.begin();
		int32_t matchCount = 0;
		int32_t candidateAmount = -1;
		int32_t candidateWildcards = 0;
		bool invalidMatch = false;
		const ListItem* candidateItem = nullptr;

		StringVec keywordList = explodeString(keywords, ";");
		const bool requiresList = std::find(keywordList.begin(), keywordList.end(), "|list|") != keywordList.end();
		for (const std::string& kit : keywordList)
		{
			const std::string tmpKit = asLowerCaseString(kit);

			if (!exactMatch && kit == "|*|")
			{
				++candidateWildcards;
			}
			else if (tmpKit == "|amount|")
			{
				candidateAmount = 1;
				if (lastWordMatch != wordList.end())
				{
					try
					{
						size_t parsed = 0;
						const int32_t value = std::stoi(*lastWordMatch, &parsed);
						if (parsed == lastWordMatch->size())
						{
							if (value < 1 || value > 100)
							{
								invalidMatch = true;
								break;
							}
							candidateAmount = value;
							++lastWordMatch;
						}
					}
					catch (const std::out_of_range&)
					{
						invalidMatch = true;
						break;
					}
					catch (const std::invalid_argument&)
					{
					}
				}
			}
			else if (tmpKit == "|list|")
			{
				int32_t bestScore = 0;
				bool ambiguous = false;
				for (const ListItem& listItem : response->prop.itemList)
				{
					const StringVec itemKeywords = explodeString(asLowerCaseString(listItem.keywords), ";");
					const StringVec pluralWords = explodeString(asLowerCaseString(listItem.pluralName), " ");
					int32_t matchedWords = 0;
					int32_t matchedKeywords = 0;
					bool valid = true;
					for (auto word = lastWordMatch; word != wordList.end(); ++word)
					{
						if (word->empty() || *word == "a" || *word == "an" || *word == "the")
							continue;

						bool found = false;
						for (const std::string& keyword : itemKeywords)
						{
							if (!keyword.empty() && (*word == keyword || *word == keyword + "s" || *word == keyword + "es"))
							{
								found = true;
								++matchedKeywords;
								break;
							}
						}
						if (!found && std::find(pluralWords.begin(), pluralWords.end(), *word) != pluralWords.end())
							found = true;
						if (!found)
						{
							valid = false;
							break;
						}
						++matchedWords;
					}
					const int32_t score = valid && matchedWords > 0
						? matchedWords * 2 + (matchedKeywords == static_cast<int32_t>(itemKeywords.size()) ? 1 : 0)
						: 0;
					if (score > bestScore)
					{
						bestScore = score;
						candidateItem = &listItem;
						ambiguous = false;
					}
					else if (score > 0 && score == bestScore)
						ambiguous = true;
				}
				if (!candidateItem || ambiguous)
				{
					invalidMatch = true;
					break;
				}
			}
			else
			{
				auto wit = lastWordMatch;
				for (; wit != wordList.end(); ++wit)
				{
					size_t pos = wit->find_first_of("!\"#�%&/()=?`{[]}\\^*><,.-_~");
					if (pos == std::string::npos)
						pos = 0;

					if (wit->find(kit, pos) == pos)
						break;
				}

				if (wit == wordList.end())
				{
					if (requiresList)
					{
						invalidMatch = true;
						break;
					}
					continue;
				}

				lastWordMatch = wit + 1;
			}

			++matchCount;
			if (lastWordMatch == wordList.end() && tmpKit != "|amount|")
				break;
		}
		if (invalidMatch || (requiresList && !candidateItem))
			continue;

		if (matchCount > bestMatchCount)
		{
			bestMatchCount = matchCount;
			totalKeywordCount = keywordList.size();
			amount = candidateAmount;
			matchAllCount = candidateWildcards;
			item = candidateItem;
		}
	}

	return bestMatchCount;
}

const NpcResponse* Npc::getResponse(const Player* player, NpcState* npcState, const std::string& text)
{
	return getResponse(responseList, player, npcState, text);
}

const NpcResponse* Npc::getResponse(const Player* /* player */, NpcEvent_t eventType)
{
	const std::string eventName = getEventResponseName(eventType);
	if (eventName.empty())
		return nullptr;

	std::vector<NpcResponse*> result;
	for (NpcResponse* r : responseList)
	{
		if (r->getInteractType() == INTERACT_EVENT && r->getInputText() == asLowerCaseString(eventName))
			result.push_back(r);
	}

	if (result.empty())
		return nullptr;

	return result[random_range(0, static_cast<int32_t>(result.size()) - 1)];
}

const NpcResponse* Npc::getResponse(const Player* player, NpcState* npcState, NpcEvent_t eventType)
{
	const std::string eventName = getEventResponseName(eventType);
	if (eventName.empty())
		return nullptr;

	return getResponse(responseList, player, npcState, eventName, true);
}

std::string Npc::getEventResponseName(NpcEvent_t eventType)
{
	switch (eventType)
	{
		case EVENT_BUSY:
			return "onBusy";
		case EVENT_THINK:
			return "onThink";
		case EVENT_IDLE:
			return "onIdle";
		case EVENT_PLAYER_ENTER:
			return "onPlayerEnter";
		case EVENT_PLAYER_MOVE:
			return "onPlayerMove";
		case EVENT_PLAYER_LEAVE:
			return "onPlayerLeave";
		case EVENT_PLAYER_SHOPSELL:
			return "onPlayerShopSell";
		case EVENT_PLAYER_SHOPBUY:
			return "onPlayerShopBuy";
		case EVENT_PLAYER_SHOPCLOSE:
			return "onPlayerShopClose";
		case EVENT_PLAYER_CHATCLOSE:
			return "onPlayerChatClose";
		default:
			return "";
	}
}

std::string Npc::formatResponse(Creature* creature, const NpcState* npcState, const NpcResponse* response) const
{
	std::string text = response->getText();

	replaceString(text, "|PRICE|", std::to_string(static_cast<int64_t>(npcState->price) * npcState->amount));
	replaceString(text, "|AMOUNT|", std::to_string(npcState->amount));
	replaceString(text, "|LEVEL|", std::to_string(npcState->level));
	replaceString(text, "|N1|", std::to_string(npcState->scriptVars.n1));
	replaceString(text, "|N2|", std::to_string(npcState->scriptVars.n2));
	replaceString(text, "|N3|", std::to_string(npcState->scriptVars.n3));

	replaceString(text, "|S1|", npcState->scriptVars.s1);
	replaceString(text, "|S2|", npcState->scriptVars.s2);
	replaceString(text, "|S3|", npcState->scriptVars.s3);

	if (npcState->itemId != -1)
	{
		const ItemType& it = Item::items[npcState->itemId];
		const std::string itemName = (npcState->amount <= 1 ? it.article + " " + it.name : it.pluralName);
		replaceString(text, "|ITEMNAME|", itemName);
	}

	replaceString(text, "|NAME|", creature->getName());
	replaceString(text, "|NPCNAME|", nType->name);
	return text;
}

void Npc::addShopPlayer(Player* player)
{
	if (std::find(shopPlayerList.begin(), shopPlayerList.end(), player) == shopPlayerList.end())
		shopPlayerList.push_back(player);
}

void Npc::removeShopPlayer(const Player* player)
{
	if (!player)
		return;

	for (auto it = shopPlayerList.begin(); it != shopPlayerList.end();)
	{
		if (*it == player)
			it = shopPlayerList.erase(it);
		else
			++it;
	}
}

void Npc::closeAllShopWindows()
{
	std::vector<uint32_t> players;
	players.reserve(shopPlayerList.size());
	for (Player* player : shopPlayerList)
	{
		if (player && !player->isRemoved() && player->getShopOwner() == this)
			players.push_back(player->getID());
	}

	shopPlayerList.clear();

	for (uint32_t playerId : players)
	{
		Player* player = g_game.getPlayerByID(playerId);
		if (player && !player->isRemoved() && player->getShopOwner() == this)
			player->closeShopWindow();
	}
}

NpcScript* Npc::getInterface()
{
	return m_interface;
}

NpcScript::NpcScript() : LuaInterface("NpcScript Interface")
{
	initState();
}

void NpcScript::registerFunctions()
{
	LuaInterface::registerFunctions();
	lua_register(m_luaState, "selfFocus", NpcScript::luaActionFocus);
	lua_register(m_luaState, "selfSay", NpcScript::luaActionSay);
	lua_register(m_luaState, "selfFollow", NpcScript::luaActionFollow);

	lua_register(m_luaState, "getNpcId", NpcScript::luaGetNpcId);
	lua_register(m_luaState, "getNpcParameter", NpcScript::luaGetNpcParameter);

	lua_register(m_luaState, "getNpcState", NpcScript::luaGetNpcState);
	lua_register(m_luaState, "setNpcState", NpcScript::luaSetNpcState);

	lua_register(m_luaState, "openShopWindow", NpcScript::luaOpenShopWindow);
	lua_register(m_luaState, "closeShopWindow", NpcScript::luaCloseShopWindow);
	lua_register(m_luaState, "getShopOwner", NpcScript::luaGetShopOwner);
}

int32_t NpcScript::luaActionFocus(lua_State* L)
{
	ScriptEnviroment* env = getEnv();
	Npc* npc = env->getNpc();
	if (!npc)
		return 0;

	Creature* creature = env->getCreatureByUID(popNumber(L));
	npc->hasScriptedFocus = (creature != nullptr);
	npc->setCreatureFocus(creature);
	return 0;
}

int32_t NpcScript::luaActionSay(lua_State* L)
{
	int32_t params = lua_gettop(L);
	int32_t target = 0;
	MessageClasses type = MSG_NONE;

	if (params > 2)
		type = static_cast<MessageClasses>(popNumber(L));
	if (params > 1)
		target = popNumber(L);

	ScriptEnviroment* env = getEnv();
	Npc* npc = env->getNpc();
	if (!npc)
		return 0;

	Player* player = env->getPlayerByUID(target);
	if (type == MSG_NONE)
		type = player ? MSG_NPC_FROM : MSG_SPEAK_SAY;

	npc->doSay(popString(L), type, player);
	return 0;
}

int32_t NpcScript::luaActionFollow(lua_State* L)
{
	uint32_t cid = popNumber(L);
	ScriptEnviroment* env = getEnv();

	Creature* creature = env->getCreatureByUID(cid);
	if (cid && !creature)
	{
		lua_pushboolean(L, false);
		return 1;
	}

	Npc* npc = env->getNpc();
	if (!npc)
	{
		lua_pushboolean(L, false);
		return 1;
	}

	lua_pushboolean(L, npc->setFollowCreature(creature, true));
	return 1;
}

int32_t NpcScript::luaGetNpcId(lua_State* L)
{
	ScriptEnviroment* env = getEnv();
	if (Npc* npc = env->getNpc())
		lua_pushinteger(L, env->addThing(npc));
	else
		lua_pushnil(L);

	return 1;
}

int32_t NpcScript::luaGetNpcParameter(lua_State* L)
{
	ScriptEnviroment* env = getEnv();
	Npc* npc = env->getNpc();
	if (!npc)
	{
		lua_pushnil(L);
		return 1;
	}

	auto it = npc->m_parameters.find(popString(L));
	if (it != npc->m_parameters.end())
		lua_pushstring(L, it->second.c_str());
	else
		lua_pushnil(L);

	return 1;
}

int32_t NpcScript::luaGetNpcState(lua_State* L)
{
	ScriptEnviroment* env = getEnv();
	Npc* npc = env->getNpc();
	const Player* player = env->getPlayerByUID(popNumber(L));

	if (npc && player)
		NpcScript::pushState(L, npc->getState(player));
	else
		lua_pushnil(L);

	return 1;
}

int32_t NpcScript::luaSetNpcState(lua_State* L)
{
	ScriptEnviroment* env = getEnv();
	Npc* npc = env->getNpc();
	const Player* player = env->getPlayerByUID(popNumber(L));

	if (npc && player)
	{
		NpcState* state = npc->getState(player);
		NpcScript::popState(L, state);
		lua_pushboolean(L, true);
	}
	else
		lua_pushboolean(L, false);

	return 1;
}

void NpcScript::pushState(lua_State* L, NpcState* state)
{
	lua_newtable(L);

	setField(L, "price", state->price);
	setField(L, "amount", state->amount);
	setField(L, "itemid", state->itemId);
	setField(L, "subtype", state->subType);
	setFieldBool(L, "ignore", state->ignore);
	setFieldBool(L, "ignorecapacity", state->ignore);
	setFieldBool(L, "ignoreequipped", state->ignore);
	setFieldBool(L, "inbackpacks", state->inBackpacks);
	setField(L, "topic", state->topic);
	setField(L, "level", state->level);
	setField(L, "spellname", state->spellName);
	setField(L, "listname", state->listName);
	setField(L, "listpname", state->listPluralName);
	setFieldBool(L, "isidle", state->isIdle);

	setField(L, "n1", state->scriptVars.n1);
	setField(L, "n2", state->scriptVars.n2);
	setField(L, "n3", state->scriptVars.n3);

	setFieldBool(L, "b1", state->scriptVars.b1);
	setFieldBool(L, "b2", state->scriptVars.b2);
	setFieldBool(L, "b3", state->scriptVars.b3);

	setField(L, "s1", state->scriptVars.s1);
	setField(L, "s2", state->scriptVars.s2);
	setField(L, "s3", state->scriptVars.s3);
}

void NpcScript::popState(lua_State* L, NpcState*& state)
{
	state->price = getField(L, "price");
	state->amount = getField(L, "amount");
	state->itemId = getField(L, "itemid");
	state->subType = getField(L, "subtype");
	state->ignore = getFieldBool(L, "ignore") || getFieldBool(L, "ignorecapacity") || getFieldBool(L, "ignoreequipped");
	state->inBackpacks = getFieldBool(L, "inbackpacks");
	state->topic = getField(L, "topic");
	state->level = getField(L, "level");
	state->spellName = getFieldString(L, "spellname");
	state->listName = getFieldString(L, "listname");
	state->listPluralName = getFieldString(L, "listpname");
	state->isIdle = getFieldBool(L, "isidle");

	state->scriptVars.n1 = getField(L, "n1");
	state->scriptVars.n2 = getField(L, "n2");
	state->scriptVars.n3 = getField(L, "n3");

	state->scriptVars.b1 = getFieldBool(L, "b1");
	state->scriptVars.b2 = getFieldBool(L, "b2");
	state->scriptVars.b3 = getFieldBool(L, "b3");

	state->scriptVars.s1 = getFieldString(L, "s1");
	state->scriptVars.s2 = getFieldString(L, "s2");
	state->scriptVars.s3 = getFieldString(L, "s3");
}

int32_t NpcScript::luaOpenShopWindow(lua_State* L)
{
	ScriptEnviroment* env = getEnv();
	Npc* npc = env->getNpc();
	if (!npc)
	{
		errorEx(getError(LUA_ERROR_CREATURE_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	const bool refresh = lua_gettop(L) >= 5 && popBoolean(L);
	int32_t sellCallback = -1;
	if (lua_isfunction(L, -1))
		sellCallback = popCallback(L);
	else
		lua_pop(L, 1);

	int32_t buyCallback = -1;
	if (lua_isfunction(L, -1))
		buyCallback = popCallback(L);
	else
		lua_pop(L, 1);

	if (!lua_istable(L, -1))
	{
		if (buyCallback != -1)
			luaL_unref(L, LUA_REGISTRYINDEX, buyCallback);
		if (sellCallback != -1)
			luaL_unref(L, LUA_REGISTRYINDEX, sellCallback);
		error(__FUNCTION__, "Item list is not a table");
		lua_pushboolean(L, false);
		return 1;
	}

	ShopInfoList itemList;
	lua_pushnil(L);
	while (lua_next(L, -2))
	{
		ShopInfo item;
		item.itemId = getField(L, "id");
		item.subType = getField(L, "subType");
		item.buyPrice = getField(L, "buy");
		item.sellPrice = getField(L, "sell");
		item.itemName = getFieldString(L, "name");
		itemList.push_back(item);
		lua_pop(L, 1);
	}
	lua_pop(L, 1);

	Player* player = env->getPlayerByUID(popNumber(L));
	if (!player)
	{
		if (buyCallback != -1)
			luaL_unref(L, LUA_REGISTRYINDEX, buyCallback);
		if (sellCallback != -1)
			luaL_unref(L, LUA_REGISTRYINDEX, sellCallback);
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	if (player->getShopOwner() == npc)
	{
		if (buyCallback != -1)
			luaL_unref(L, LUA_REGISTRYINDEX, buyCallback);
		if (sellCallback != -1)
			luaL_unref(L, LUA_REGISTRYINDEX, sellCallback);
		if (refresh)
		{
			int32_t currentBuyCallback = -1, currentSellCallback = -1;
			player->getShopOwner(currentBuyCallback, currentSellCallback);
			player->setShopOwner(npc, currentBuyCallback, currentSellCallback, itemList);
			player->openShopWindow(npc);
		}
		lua_pushboolean(L, true);
		return 1;
	}

	player->closeShopWindow(false);
	npc->addShopPlayer(player);
	player->setShopOwner(npc, buyCallback, sellCallback, itemList);
	player->openShopWindow(npc);

	lua_pushboolean(L, true);
	return 1;
}

int32_t NpcScript::luaCloseShopWindow(lua_State* L)
{
	ScriptEnviroment* env = getEnv();
	Player* player = env->getPlayerByUID(popNumber(L));
	if (!player)
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	player->closeShopWindow();
	lua_pushboolean(L, true);
	return 1;
}

int32_t NpcScript::luaGetShopOwner(lua_State* L)
{
	ScriptEnviroment* env = getEnv();
	Player* player = env->getPlayerByUID(popNumber(L));
	if (!player)
	{
		errorEx(getError(LUA_ERROR_PLAYER_NOT_FOUND));
		lua_pushboolean(L, false);
		return 1;
	}

	if (Npc* npc = player->getShopOwner())
		lua_pushinteger(L, env->addThing(npc));
	else
		lua_pushnil(L);

	return 1;
}

NpcEvents::NpcEvents(std::string file, Npc* npc) : m_npc(npc), m_interface(npc->getInterface())
{
	if (!m_interface->loadFile(file, npc))
	{
		std::clog << "[Warning - NpcEvents::NpcEvents] Cannot load script: " << file << std::endl
			<< m_interface->getLastError() << std::endl;
		m_loaded = false;
		return;
	}

	m_onCreatureSay = m_interface->getEvent("onCreatureSay");
	m_onCreatureDisappear = m_interface->getEvent("onCreatureDisappear");
	m_onCreatureAppear = m_interface->getEvent("onCreatureAppear");
	m_onCreatureMove = m_interface->getEvent("onCreatureMove");
	m_onPlayerCloseChannel = m_interface->getEvent("onPlayerCloseChannel");
	m_onPlayerEndTrade = m_interface->getEvent("onPlayerEndTrade");
	m_onThink = m_interface->getEvent("onThink");
	m_loaded = true;
}

void NpcEvents::onCreatureAppear(const Creature* creature)
{
	if (m_onCreatureAppear == -1)
		return;

	if (m_interface->reserveEnv())
	{
		ScriptEnviroment* env = m_interface->getEnv();
		lua_State* L = m_interface->getState();

		env->setScriptId(m_onCreatureAppear, m_interface);
		env->setRealPos(m_npc->getPosition());
		env->setNpc(m_npc);

		m_interface->pushFunction(m_onCreatureAppear);
		lua_pushinteger(L, env->addThing(const_cast<Creature*>(creature)));

		m_interface->callFunction(1);
		m_interface->releaseEnv();
	}
	else
		std::clog << "[Error - NpcEvents::onCreatureAppear] NPC Name: " << m_npc->getName() << " - Call stack overflow" << std::endl;
}

void NpcEvents::onCreatureDisappear(const Creature* creature)
{
	if (m_onCreatureDisappear == -1)
		return;

	if (m_interface->reserveEnv())
	{
		ScriptEnviroment* env = m_interface->getEnv();
		lua_State* L = m_interface->getState();

		env->setScriptId(m_onCreatureDisappear, m_interface);
		env->setRealPos(m_npc->getPosition());
		env->setNpc(m_npc);

		m_interface->pushFunction(m_onCreatureDisappear);
		lua_pushinteger(L, env->addThing(const_cast<Creature*>(creature)));

		m_interface->callFunction(1);
		m_interface->releaseEnv();
	}
	else
		std::clog << "[Error - NpcEvents::onCreatureDisappear] NPC Name: " << m_npc->getName() << " - Call stack overflow" << std::endl;
}

void NpcEvents::onCreatureMove(const Creature* creature, const Position& oldPos, const Position& newPos)
{
	if (m_onCreatureMove == -1)
		return;

	if (m_interface->reserveEnv())
	{
		ScriptEnviroment* env = m_interface->getEnv();
		lua_State* L = m_interface->getState();

		env->setScriptId(m_onCreatureMove, m_interface);
		env->setRealPos(m_npc->getPosition());
		env->setNpc(m_npc);

		m_interface->pushFunction(m_onCreatureMove);
		lua_pushinteger(L, env->addThing(const_cast<Creature*>(creature)));
		LuaInterface::pushPosition(L, oldPos, 0);
		LuaInterface::pushPosition(L, newPos, 0);

		m_interface->callFunction(3);
		m_interface->releaseEnv();
	}
	else
		std::clog << "[Error - NpcEvents::onCreatureMove] NPC Name: " << m_npc->getName() << " - Call stack overflow" << std::endl;
}

void NpcEvents::onCreatureSay(const Creature* creature, MessageClasses type, const std::string& text, Position*)
{
	if (m_onCreatureSay == -1)
		return;

	if (m_interface->reserveEnv())
	{
		ScriptEnviroment* env = m_interface->getEnv();
		lua_State* L = m_interface->getState();

		env->setScriptId(m_onCreatureSay, m_interface);
		env->setRealPos(m_npc->getPosition());
		env->setNpc(m_npc);

		m_interface->pushFunction(m_onCreatureSay);
		lua_pushinteger(L, env->addThing(const_cast<Creature*>(creature)));
		lua_pushinteger(L, type);
		lua_pushstring(L, text.c_str());

		m_interface->callFunction(3);
		m_interface->releaseEnv();
	}
	else
		std::clog << "[Error - NpcEvents::onCreatureSay] NPC Name: " << m_npc->getName() << " - Call stack overflow" << std::endl;
}

void NpcEvents::onPlayerTrade(
	const Player* player, int32_t callback, uint16_t itemid, uint8_t count, uint8_t amount, bool ignore, bool inBackpacks)
{
	if (callback == -1)
	{
		return;
	}

	if (m_interface->reserveEnv())
	{
		ScriptEnviroment* env = m_interface->getEnv();
		lua_State* L = m_interface->getState();

		env->setScriptId(-1, m_interface);
		env->setRealPos(m_npc->getPosition());
		env->setNpc(m_npc);

		uint32_t cid = env->addThing(const_cast<Player*>(player));
		LuaInterface::pushCallback(L, callback);

		lua_pushinteger(L, cid);
		lua_pushinteger(L, itemid);
		lua_pushinteger(L, count);
		lua_pushinteger(L, amount);
		lua_pushboolean(L, ignore);
		lua_pushboolean(L, inBackpacks);

		m_interface->callFunction(6);
		m_interface->releaseEnv();
	}
	else
		std::clog << "[Error - NpcEvents::onPlayerTrade] NPC Name: " << m_npc->getName() << " - Call stack overflow" << std::endl;
}

void NpcEvents::onPlayerEndTrade(const Player* player)
{
	if (m_onPlayerEndTrade == -1)
		return;

	if (m_interface->reserveEnv())
	{
		ScriptEnviroment* env = m_interface->getEnv();
		lua_State* L = m_interface->getState();

		env->setScriptId(m_onPlayerEndTrade, m_interface);
		env->setRealPos(m_npc->getPosition());
		env->setNpc(m_npc);

		m_interface->pushFunction(m_onPlayerEndTrade);
		lua_pushinteger(L, env->addThing(const_cast<Player*>(player)));

		m_interface->callFunction(1);
		m_interface->releaseEnv();
	}
	else
		std::clog << "[Error - NpcEvents::onPlayerEndTrade] NPC Name: " << m_npc->getName() << " - Call stack overflow" << std::endl;
}

void NpcEvents::onPlayerCloseChannel(const Player* player)
{
	if (m_onPlayerCloseChannel == -1)
		return;

	if (m_interface->reserveEnv())
	{
		ScriptEnviroment* env = m_interface->getEnv();
		lua_State* L = m_interface->getState();

		env->setScriptId(m_onPlayerCloseChannel, m_interface);
		env->setRealPos(m_npc->getPosition());
		env->setNpc(m_npc);

		m_interface->pushFunction(m_onPlayerCloseChannel);
		lua_pushinteger(L, env->addThing(const_cast<Player*>(player)));

		m_interface->callFunction(1);
		m_interface->releaseEnv();
	}
	else
		std::clog << "[Error - NpcEvents::onPlayerCloseChannel] NPC Name: " << m_npc->getName() << " - Call stack overflow" << std::endl;
}

void NpcEvents::onThink()
{
	if (m_onThink == -1)
		return;

	if (m_interface->reserveEnv())
	{
		ScriptEnviroment* env = m_interface->getEnv();

		env->setScriptId(m_onThink, m_interface);
		env->setRealPos(m_npc->getPosition());
		env->setNpc(m_npc);

		m_interface->pushFunction(m_onThink);
		m_interface->callFunction(0);
		m_interface->releaseEnv();
	}
	else
		std::clog << "[Error - NpcEvents::onThink] NPC Name: " << m_npc->getName() << " - Call stack overflow" << std::endl;
}
