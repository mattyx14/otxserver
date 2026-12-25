/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * ScriptManager: Handles loading of system scripts, XML-based mods, Lua libraries,
 * and event-driven gameplay extensions.
 */

#ifndef OTX_SCRIPTMANAGER_H
#define OTX_SCRIPTMANAGER_H

#include "otsystem.h"
#include <map>
#include <string>

// Mod metadata block
struct ModBlock
{
	std::string name;
	std::string description;
	std::string author;
	std::string version;
	std::string contact;
	std::string file;
	bool enabled = true;
};

using ModMap = std::map<std::string, ModBlock>;

// Lua library block
struct LibBlock
{
	std::string first;  // file where the lib was declared
	std::string second; // lib content
};

using LibMap = std::map<std::string, LibBlock>;

class ScriptManager
{
	public:
		static ScriptManager* getInstance()
		{
			static ScriptManager instance;
			return &instance;
		}

		ScriptManager();
		~ScriptManager() { clearMods(); }

		bool loadSystem();
		bool loadMods(bool verbose = false);
		bool reloadLibs();

		void clearMods();
		bool reloadMods(bool verbose = false);

		// Iterators (C++14 inline, noexcept)
		inline auto getFirstLib() noexcept { return libMap.begin(); }
		inline auto getLastLib() noexcept { return libMap.end(); }

		inline auto getFirstMod() noexcept { return modMap.begin(); }
		inline auto getLastMod() noexcept { return modMap.end(); }
		bool isModEnabled(const std::string& name) const;

	protected:
		bool loadFromXml(const std::string& file, bool& enabled);

	private:
		bool modsLoaded = false;

		LibMap libMap;
		ModMap modMap;
};

#endif // OTX_SCRIPTMANAGER_H
