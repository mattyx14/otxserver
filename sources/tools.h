/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Tools: Shared utility framework used across the server engine.
 * Provides XML processing, string manipulation, hashing, randomization,
 * validation, combat lookups, vocation parsing, networking helpers,
 * file utilities, and general-purpose support functions.
 */

#ifndef OTX_TOOLS_H
#define OTX_TOOLS_H

#include "otsystem.h"
#include "enums.h"
#include "const.h"
#include "utils.h"
#include "position.h"

#include <pugixml.hpp>

#include <cstdint>
#include <cstdlib>
#include <ctime>
#include <map>
#include <sstream>
#include <string>
#include <vector>

using StringVec = std::vector<std::string>;
using IntegerVec = std::vector<int32_t>;
using VocationMap = std::map<int32_t, bool>;

template <typename DamageList> inline int32_t getTotalDamageHelper(const DamageList& list, int32_t minDamage, int32_t maxDamage)
{
	if (!list.empty())
	{
		int32_t result = 0;

		for (const auto& dmg : list)
			result += dmg.value;

		return std::abs(result);
	}

	return std::abs((minDamage + maxDamage) / 2);
}

class tokenizer
{
	public:
		using container_type = std::vector<std::string>;
		using iterator = container_type::const_iterator;

		tokenizer(const std::string& source, const std::string& separators)
		{
			std::string token;

			for (const char character : source)
			{
				if (separators.find(character) != std::string::npos)
				{
					if (!token.empty())
					{
						tokens.push_back(token);
						token.clear();
					}
				}
				else
				{
					token += character;
				}
			}

			if (!token.empty())
				tokens.push_back(token);
		}

		iterator begin() const { return tokens.begin(); }

		iterator end() const { return tokens.end(); }

	private:
		container_type tokens;
};

enum FileType_t
{
	FILE_TYPE_XML,
	FILE_TYPE_LOG,
	FILE_TYPE_OTHER,
	FILE_TYPE_CONFIG,
	FILE_TYPE_MOD
};

enum DistributionType_t
{
	DISTRO_UNIFORM,
	DISTRO_SQUARE,
	DISTRO_NORMAL
};

template <typename T> inline void asString(const T& object, std::string& string)
{
	std::ostringstream stream;
	stream << object;
	string = stream.str();
}

template <typename T> inline std::string asString(const T& object)
{
	std::ostringstream stream;
	stream << object;
	return stream.str();
}

template <typename T> inline T fromString(const std::string& string)
{
	std::istringstream stream(string);
	T value;
	stream >> value;
	return value;
}

void trim_right(std::string& source, const std::string& t);
void trim_left(std::string& source, const std::string& t);
std::string trimString(std::string& str);

void toLowerCaseString(std::string& source);
void toUpperCaseString(std::string& source);

std::string asLowerCaseString(const std::string& source);
std::string asUpperCaseString(const std::string& source);

bool iequals(const std::string& a, const std::string& b);

bool replaceString(std::string& text, const std::string& key, const std::string& value);

bool booleanString(std::string source);

char upchar(char character);

std::string ucfirst(std::string source);
std::string ucwords(std::string source);

bool isNumber(char character);
bool isNumbers(std::string text);
bool isLowercaseLetter(char character);
bool isUppercaseLetter(char character);
bool isPasswordCharacter(char character);

bool isValidAccountName(std::string text);
bool isValidPassword(std::string text);
bool isValidName(std::string text, bool forceUppercaseOnFirstLetter = true);

std::string transformToSHA1(const std::string& plainText, bool upperCase);

void _encrypt(std::string& str, bool upperCase);
bool encryptTest(std::string plain, std::string& hash);

StringVec explodeString(const std::string& string, const std::string& separators, bool trim = true, uint16_t limit = 0);

IntegerVec vectorAtoi(const StringVec& stringVector);

std::string parseParams(tokenizer::iterator& it, tokenizer::iterator end);

bool checkText(std::string text, std::string str);

std::string convertIPAddress(uint32_t ip);

std::string generateRecoveryKey(int32_t fieldCount, int32_t fieldLenght, bool mixCase = false);

std::string formatDate(time_t _time = 0);

std::string formatDateEx(time_t _time = 0, std::string format = "%d %b %Y, %H:%M:%S");

std::string formatTime(time_t _time = 0, bool ms = false);

uint32_t rand24b();

int32_t normal_random(int32_t minNumber, int32_t maxNumber);

int32_t uniform_random(int32_t minNumber, int32_t maxNumber);

int32_t random_range(int32_t lowestNumber, int32_t highestNumber, DistributionType_t type = DISTRO_UNIFORM);

bool hasBitSet(uint32_t flag, uint32_t flags);

uint32_t adlerChecksum(uint8_t* data, size_t length);

bool utf8ToLatin1(char* inText, std::string& outText);

bool latin1ToUtf8(char* inText, std::string& outText);

bool parseInteger32(const std::string& s, int32_t& out);

bool readXMLInteger(pugi::xml_node node, const char* tag, int32_t& value);

bool readXMLInteger64(pugi::xml_node node, const char* tag, int64_t& value);

bool readXMLFloat(pugi::xml_node node, const char* tag, float& value);

bool readXMLString(pugi::xml_node node, const char* tag, std::string& value);

bool readXMLContentString(pugi::xml_node node, std::string& value);

bool parseXMLContentString(pugi::xml_node node, std::string& value);

std::string getLastXMLError();

std::string parseVocationString(const StringVec& vocStringVec);

bool parseVocationNode(pugi::xml_node vocationNode, VocationMap& vocationMap, StringVec& vocStringVec, std::string& errorStr);

bool parseIntegerVec(std::string str, IntegerVec& intVector);

Skulls_t getSkulls(std::string strValue);
PartyShields_t getShields(std::string strValue);
GuildEmblems_t getEmblems(std::string strValue);

Direction getDirection(std::string string);

Direction getDirectionTo(Position pos1, Position pos2, bool extended = true);

Direction getReverseDirection(Direction dir);

Position getNextPosition(Direction direction, Position pos);

MagicEffect_t getMagicEffect(const std::string& strValue);
ShootEffect_t getShootType(const std::string& strValue);
Ammo_t getAmmoType(const std::string& strValue);
AmmoAction_t getAmmoAction(const std::string& strValue);
CombatType_t getCombatType(const std::string& strValue);
FluidTypes_t getFluidType(const std::string& strValue);
skills_t getSkillId(const std::string& strValue);
WeaponType_t getWeaponType(const std::string& strValue);

void getCombatDetails(CombatType_t combatType, MagicEffect_t& magicEffect, Color_t& textColor);

std::string getCombatName(CombatType_t combatType);
std::string getSkillName(uint16_t skillId, bool suffix = true);
std::string getReason(int32_t reasonId);

std::string getAction(ViolationAction_t actionId, bool ipBanishment);

std::string getWeaponName(WeaponType_t weaponType);

bool fileExists(const std::string& filename);

std::string getFilePath(FileType_t type, std::string name = "");

uint8_t serverFluidToClient(uint8_t serverFluid);
uint8_t clientFluidToServer(uint8_t clientFluid);

#endif // OTX_TOOLS_H
