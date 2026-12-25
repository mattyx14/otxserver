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

#ifndef OTX_OUTFIT_ATTRIBUTES_MODE_H
#define OTX_OUTFIT_ATTRIBUTES_MODE_H

#include <string>

enum class OutfitAttributesMode
{
	Lua,
	Xml,
	None
};

inline const char* outfitAttributesModeName(OutfitAttributesMode mode)
{
	switch (mode)
	{
		case OutfitAttributesMode::Lua: return "lua";
		case OutfitAttributesMode::Xml: return "xml";
		case OutfitAttributesMode::None: return "none";
	}
	return "";
}

inline bool parseOutfitAttributesMode(const std::string& value, OutfitAttributesMode& mode)
{
	if (value == "lua")
		mode = OutfitAttributesMode::Lua;
	else if (value == "xml")
		mode = OutfitAttributesMode::Xml;
	else if (value == "none")
		mode = OutfitAttributesMode::None;
	else
		return false;
	return true;
}

#endif // OTX_OUTFIT_ATTRIBUTES_MODE_H
