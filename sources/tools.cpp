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

#include "otpch.h"
#include "tools.h"

#include <iostream>
#include <fstream>
#include <iomanip>
#include <ctime>
#include <cerrno>
#include <cstdlib>
#include <limits>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#else
#include <sys/stat.h>
#endif

//std::put_time for old GCC
#if __GNUC__ && __GNUC__ < 5
#include <ostream>  // std::basic_ostream
#include <ios>      // std::ios_base
#include <locale>   // std::use_facet, std::time_put
#include <iterator> // std::ostreambuf_iterator

template <typename CharT> struct _put_time
{
	const std::tm* time;
	const char* fmt;
};

template <typename CharT> inline _put_time<CharT> put_time(const std::tm* time, const CharT* fmt)
{
	return {time, fmt};
}

template <typename CharT, typename Traits>
std::basic_ostream<CharT, Traits>& operator<<(std::basic_ostream<CharT, Traits>& os, _put_time<CharT> f)
{
	typedef typename std::ostreambuf_iterator<CharT, Traits> Iter;
	typedef std::time_put<CharT, Iter> TimePut;

	const CharT* const fmt_end = f.fmt + Traits::length(f.fmt);
	const TimePut& mp = std::use_facet<TimePut>(os.getloc());

	std::ios_base::iostate err = std::ios_base::goodbit;
	try
	{
		if (mp.put(Iter(os.rdbuf()), os, os.fill(), f.time, f.fmt, fmt_end).failed())
			err |= std::ios_base::badbit;
	}
	catch (...)
	{
		err |= std::ios_base::badbit;
	}

	if (err)
		os.setstate(err);

	return os;
}

#endif

#include "sha1.h"
#include <random>

#include "vocation.h"
#include "configmanager.h"

extern ConfigManager g_config;

std::string transformToSHA1(const std::string& plainText, bool upperCase)
{
	SHA1 sha1;
	unsigned sha1Hash[5];
	std::stringstream hexStream;

	sha1.Input(reinterpret_cast<const uint8_t*>(plainText.c_str()), plainText.length());

	sha1.Result(sha1Hash);

	hexStream.flags(std::ios::hex | std::ios::uppercase);

	for (uint32_t i = 0; i < 5; ++i)
		hexStream << std::setw(8) << std::setfill('0') << static_cast<uint32_t>(sha1Hash[i]);

	std::string hexStr = hexStream.str();

	if (!upperCase)
		toLowerCaseString(hexStr);

	return hexStr;
}

void _encrypt(std::string& str, bool upperCase)
{
	switch (g_config.getNumber(ConfigManager::ENCRYPTION))
	{
		case ENCRYPTION_SHA1:
			str = transformToSHA1(str, upperCase);
			break;

		default:
		{
			if (upperCase)
				std::transform(str.begin(), str.end(), str.begin(), upchar);

			break;
		}
	}
}

bool encryptTest(std::string plain, std::string& hash)
{
	std::transform(hash.begin(), hash.end(), hash.begin(), upchar);
	_encrypt(plain, true);
	return plain == hash;
}

bool replaceString(std::string& text, const std::string& key, const std::string& value)
{
	if (key.empty())
		return false;

	bool replaced = false;
	std::string::size_type pos = 0;

	while ((pos = text.find(key, pos)) != std::string::npos)
	{
		text.replace(pos, key.size(), value);
		pos += value.size();
		replaced = true;
	}

	return replaced;
}

void trim_right(std::string& source, const std::string& t)
{
	source.erase(source.find_last_not_of(t) + 1);
}

void trim_left(std::string& source, const std::string& t)
{
	source.erase(0, source.find_first_not_of(t));
}

void toLowerCaseString(std::string& source)
{
	auto toLower = [](unsigned char character) -> char
	{
		return static_cast<char>(std::tolower(character));
	};
	std::transform(source.begin(), source.end(), source.begin(), std::move(toLower));
}

void toUpperCaseString(std::string& source)
{
	std::transform(source.begin(), source.end(), source.begin(), upchar);
}

std::string asLowerCaseString(const std::string& source)
{
	std::string s = source;
	toLowerCaseString(s);
	return s;
}

std::string asUpperCaseString(const std::string& source)
{
	std::string s = source;
	toUpperCaseString(s);
	return s;
}

bool booleanString(std::string source)
{
	toLowerCaseString(source);
	return (source == "yes" || source == "true" || std::atoi(source.c_str()) > 0);
}

std::string ucfirst(std::string source)
{
	for (size_t i = 0; i < source.length(); ++i)
	{
		if (source[i] != ' ')
		{
			source[i] = upchar(source[i]);
			break;
		}
	}

	return source;
}

std::string ucwords(std::string source)
{
	bool tmp = true;

	for (size_t i = 0; i < source.length(); ++i)
	{
		if (source[i] == ' ')
			tmp = true;
		else if (tmp)
		{
			source[i] = upchar(source[i]);
			tmp = false;
		}
	}

	return source;
}

bool parseInteger32(const std::string& s, int32_t& out)
{
	if (s.empty())
		return false;

	errno = 0;
	char* endptr = nullptr;

	long val = std::strtol(s.c_str(), &endptr, 10);

	if (endptr == s.c_str() || *endptr != '\0' || errno == ERANGE)
		return false;

	if (val < std::numeric_limits<int32_t>::min() || val > std::numeric_limits<int32_t>::max())
		return false;

	out = static_cast<int32_t>(val);
	return true;
}

bool readXMLInteger(pugi::xml_node node, const char* tag, int32_t& value)
{
	pugi::xml_attribute attribute = node.attribute(tag);
	if (!attribute)
		return false;

	std::string tmp(attribute.value());

	trimString(tmp);
	return parseInteger32(tmp, value);
}

bool readXMLInteger64(pugi::xml_node node, const char* tag, int64_t& value)
{
	pugi::xml_attribute attribute = node.attribute(tag);
	if (!attribute)
		return false;

	std::string tmp(attribute.value());

	trimString(tmp);

	if (tmp.empty())
		return false;

	errno = 0;
	char* endptr = nullptr;

	long long val = std::strtoll(tmp.c_str(), &endptr, 10);

	if (endptr == tmp.c_str() || *endptr != '\0' || errno == ERANGE)
		return false;

	value = static_cast<int64_t>(val);
	return true;
}

bool readXMLFloat(pugi::xml_node node, const char* tag, float& value)
{
	pugi::xml_attribute attribute = node.attribute(tag);
	if (!attribute)
		return false;

	value = static_cast<float>(std::atof(attribute.value()));
	return true;
}

bool readXMLString(pugi::xml_node node, const char* tag, std::string& value)
{
	pugi::xml_attribute attribute = node.attribute(tag);
	if (!attribute)
		return false;

	if (!utf8ToLatin1(const_cast<char*>(attribute.value()), value))
		value = attribute.value();

	return true;
}

bool readXMLContentString(pugi::xml_node node, std::string& value)
{
	if (!node)
		return false;

	const char* nodeValue = node.value();
	if (!utf8ToLatin1(const_cast<char*>(nodeValue), value))
		value = nodeValue;

	return true;
}

bool parseXMLContentString(pugi::xml_node node, std::string& value)
{
	bool result = false;
	std::string compareValue;

	while (node)
	{
		if (node.type() != pugi::node_pcdata && node.type() != pugi::node_cdata)
		{
			node = node.next_sibling();
			continue;
		}

		if (!readXMLContentString(node, compareValue))
		{
			node = node.next_sibling();
			continue;
		}

		trim_left(compareValue, "\r");
		trim_left(compareValue, "\n");
		trim_left(compareValue, " ");

		if (compareValue.length() > value.length())
		{
			value = compareValue;

			if (!result)
				result = true;
		}

		node = node.next_sibling();
	}

	return result;
}

std::string getLastXMLError()
{
	return "Unknown XML error.";
}

bool utf8ToLatin1(char* inText, std::string& outText)
{
	outText.clear();

	if (!inText)
		return false;

	const std::string input(inText);
	if (input.empty())
		return false;

	for (size_t i = 0; i < input.size();)
	{
		const uint8_t first = static_cast<uint8_t>(input[i]);
		uint32_t codePoint;
		size_t length;

		if (first < 0x80)
		{
			codePoint = first;
			length = 1;
		}
		else if ((first & 0xE0) == 0xC0)
		{
			codePoint = first & 0x1F;
			length = 2;
		}
		else if ((first & 0xF0) == 0xE0)
		{
			codePoint = first & 0x0F;
			length = 3;
		}
		else if ((first & 0xF8) == 0xF0)
		{
			codePoint = first & 0x07;
			length = 4;
		}
		else
		{
			return false;
		}

		if (i + length > input.size())
			return false;

		for (size_t j = 1; j < length; ++j)
		{
			const uint8_t continuation = static_cast<uint8_t>(input[i + j]);
			if ((continuation & 0xC0) != 0x80)
				return false;

			codePoint = (codePoint << 6) | (continuation & 0x3F);
		}

		if (codePoint > 0xFF)
			return false;

		outText.push_back(static_cast<char>(codePoint));
		i += length;
	}

	return true;
}

bool latin1ToUtf8(char* inText, std::string& outText)
{
	outText.clear();

	if (!inText)
		return false;

	const std::string input(inText);
	if (input.empty())
		return false;

	outText.reserve(input.size());
	for (const unsigned char character : input)
	{
		if (character < 0x80)
			outText.push_back(static_cast<char>(character));
		else
		{
			outText.push_back(static_cast<char>(0xC0 | (character >> 6)));
			outText.push_back(static_cast<char>(0x80 | (character & 0x3F)));
		}
	}

	return true;
}

StringVec explodeString(const std::string& string, const std::string& separators, bool trim /* = true*/, uint16_t limit /* = 0*/)
{
	StringVec returnVector;

	size_t start = 0, end = 0;

	uint16_t i = 1;

	while ((end = string.find_first_of(separators, start)) != std::string::npos)
	{
		std::string t = string.substr(start, end - start);

		if (trim)
			trimString(t);

		returnVector.push_back(t);
		start = end + 1;

		++i;

		if (limit > 0 && i > limit)
			break;
	}

	std::string t = string.substr(start);

	if (trim)
		trimString(t);

	returnVector.push_back(t);

	return returnVector;
}

IntegerVec vectorAtoi(const StringVec& stringVector)
{
	IntegerVec returnVector;

	for (const auto& value : stringVector)
	{
		int32_t number = 0;

		if (parseInteger32(value, number))
		{
			returnVector.push_back(number);
		}
		else
		{
			std::cerr << "Invalid argument for range integers: " << value << std::endl;
		}
	}

	return returnVector;
}

bool hasBitSet(uint32_t flag, uint32_t flags)
{
	return ((flags & flag) == flag);
}

uint32_t rand24b()
{
	return ((rand() << 12) ^ rand()) & 0xFFFFFF;
}

std::mt19937& getRandomGenerator()
{
	static std::random_device rd;
	static std::mt19937 generator(rd());
	return generator;
}

int32_t normal_random(int32_t minNumber, int32_t maxNumber)
{
	static std::normal_distribution<float> normalRand(0.45f, 0.22f);

	if (minNumber == maxNumber)
	{
		return minNumber;
	}
	else if (minNumber > maxNumber)
	{
		std::swap(minNumber, maxNumber);
	}

	int32_t increment;
	const int32_t diff = maxNumber - minNumber;
	const float v = normalRand(getRandomGenerator());

	if (v < 0.0f)
	{
		increment = diff / 2;
	}
	else if (v > 1.0f)
	{
		increment = (diff + 1) / 2;
	}
	else
	{
		increment = static_cast<int32_t>(round(v * diff));
	}

	return minNumber + increment;
}

int32_t uniform_random(int32_t minNumber, int32_t maxNumber)
{
	static std::uniform_int_distribution<int32_t> uniformRand;

	if (minNumber == maxNumber)
	{
		return minNumber;
	}
	else if (minNumber > maxNumber)
	{
		std::swap(minNumber, maxNumber);
	}

	return uniformRand(getRandomGenerator(), std::uniform_int_distribution<int32_t>::param_type(minNumber, maxNumber));
}

int32_t random_range(int32_t lowestNumber, int32_t highestNumber, DistributionType_t type /* = DISTRO_UNIFORM*/)
{
	if (lowestNumber == highestNumber)
		return lowestNumber;

	if (lowestNumber > highestNumber)
		std::swap(lowestNumber, highestNumber);

	switch (type)
	{
		case DISTRO_UNIFORM:
			return uniform_random(lowestNumber, highestNumber);

		case DISTRO_NORMAL:
			return normal_random(lowestNumber, highestNumber);

		default:
			break;
	}

	const float randMax = 16777216.0f;

	return lowestNumber +
		static_cast<int32_t>(
			static_cast<float>(highestNumber - lowestNumber) * (1.0f - std::sqrt(static_cast<float>(rand24b()) / randMax)));
}

char upchar(char character)
{
	if ((character >= 97 && character <= 122) || (character <= -1 && character >= -32))
	{
		character -= 32;
	}

	return character;
}

bool isNumber(char character)
{
	return (character >= 48 && character <= 57);
}

bool isLowercaseLetter(char character)
{
	return (character >= 97 && character <= 122);
}

bool isUppercaseLetter(char character)
{
	return (character >= 65 && character <= 90);
}

bool isPasswordCharacter(char character)
{
	return ((character >= 33 && character <= 47) || (character >= 58 && character <= 64) || (character >= 91 && character <= 96) ||
		(character >= 123 && character <= 126));
}

bool isValidAccountName(std::string text)
{
	toLowerCaseString(text);

	uint32_t textLength = text.length();

	for (uint32_t size = 0; size < textLength; ++size)
	{
		if (!isLowercaseLetter(text[size]) && !isNumber(text[size]))
			return false;
	}

	return true;
}

bool isValidPassword(std::string text)
{
	toLowerCaseString(text);

	uint32_t textLength = text.length();

	for (uint32_t size = 0; size < textLength; ++size)
	{
		if (!isLowercaseLetter(text[size]) && !isNumber(text[size]) && !isPasswordCharacter(text[size]))
		{
			return false;
		}
	}

	return true;
}

bool isValidName(std::string text, bool forceUppercaseOnFirstLetter /* = true*/)
{
	if (text.empty())
		return false;

	uint32_t textLength = text.length(), lenBeforeSpace = 1, lenBeforeQuote = 1, lenBeforeDash = 1, repeatedCharacter = 0;

	char lastChar = 32;

	if (forceUppercaseOnFirstLetter)
	{
		if (!isUppercaseLetter(text[0]))
			return false;
	}
	else if (!isLowercaseLetter(text[0]) && !isUppercaseLetter(text[0]))
	{
		return false;
	}

	for (uint32_t size = 1; size < textLength; ++size)
	{
		if (text[size] != 32)
		{
			lenBeforeSpace++;

			if (text[size] != 39)
			{
				lenBeforeQuote++;
			}
			else
			{
				if (lenBeforeQuote <= 1 || size == textLength - 1 || text[size + 1] == 32)
				{
					return false;
				}

				lenBeforeQuote = 0;
			}

			if (text[size] != 45)
			{
				lenBeforeDash++;
			}
			else
			{
				if (lenBeforeDash <= 1 || size == textLength - 1 || text[size + 1] == 32)
				{
					return false;
				}

				lenBeforeDash = 0;
			}

			if (text[size] == lastChar)
			{
				repeatedCharacter++;

				if (repeatedCharacter > 2)
					return false;
			}
			else
			{
				repeatedCharacter = 0;
			}

			lastChar = text[size];
		}
		else
		{
			if (lenBeforeSpace <= 1 || size == textLength - 1 || text[size + 1] == 32)
			{
				return false;
			}

			lenBeforeSpace = lenBeforeQuote = lenBeforeDash = 0;
		}

		if (!(isLowercaseLetter(text[size]) || text[size] == 32 || text[size] == 39 || text[size] == 45 ||
			(isUppercaseLetter(text[size]) && text[size - 1] == 32)))
		{
			return false;
		}
	}

	return true;
}

bool isNumbers(std::string text)
{
	uint32_t textLength = text.length();

	for (uint32_t size = 0; size < textLength; ++size)
	{
		if (!isNumber(text[size]))
			return false;
	}

	return true;
}

bool checkText(std::string text, std::string str)
{
	trimString(text);
	return asLowerCaseString(text) == str;
}

std::string generateRecoveryKey(int32_t fieldCount, int32_t fieldLenght, bool mixCase /* = false*/)
{
	if (fieldCount <= 0 || fieldLenght <= 0)
		return "";

	std::ostringstream key;

	int32_t i = 0, j = 0, lastNumber = 99, number = 0;
	char character = 0, lastCharacter = 0;
	bool madeNumber = false, madeCharacter = false;

	do
	{
		do
		{
			madeNumber = madeCharacter = false;

			if ((mixCase && !random_range(0, 2)) || (!mixCase && !random_range(0, 1)))
			{
				number = random_range(2, 9);

				if (number != lastNumber)
				{
					key << number;
					lastNumber = number;
					madeNumber = true;
				}
			}
			else
			{
				if (mixCase && !random_range(0, 1))
					character = static_cast<char>(random_range(97, 122));
				else
					character = static_cast<char>(random_range(65, 90));

				if (character != lastCharacter)
				{
					key << character;
					lastCharacter = character;
					madeCharacter = true;
				}
			}
		} while ((!madeCharacter && !madeNumber) ? true : (++j && j < fieldLenght));

		lastCharacter = character = static_cast<char>(0);
		number = j = 0;
		lastNumber = 99;

		if (i < fieldCount - 1)
			key << "-";
	} while (++i && i < fieldCount);

	return key.str();
}

std::string trimString(std::string& str)
{
	str.erase(str.find_last_not_of(" ") + 1);
	return str.erase(0, str.find_first_not_of(" "));
}

std::string parseParams(tokenizer::iterator& it, tokenizer::iterator end)
{
	if (it == end)
		return "";

	std::string tmp = (*it);
	++it;

	if (tmp.empty())
		return tmp;

	if (tmp[0] == '"')
	{
		tmp.erase(0, 1);

		while (it != end && (tmp.empty() || tmp[tmp.length() - 1] != '"'))
		{
			tmp += " " + (*it);
			++it;
		}

		if (!tmp.empty() && tmp[tmp.length() - 1] == '"')
			tmp.erase(tmp.length() - 1);
	}

	return tmp;
}

std::string formatDate(time_t _time /* = 0*/)
{
	if (!_time)
		_time = std::time(nullptr);

	const tm* tms = localtime(&_time);
	std::ostringstream s;

	if (tms)
		s << tms->tm_mday << "/" << (tms->tm_mon + 1) << "/" << (tms->tm_year + 1900) << " " << tms->tm_hour << ":" << tms->tm_min << ":"
			<< tms->tm_sec;
	else
		s << "UNIX Time: " << static_cast<int32_t>(_time);

	return s.str();
}

std::string formatDateEx(time_t _time /* = 0*/, std::string format /* = "%d %b %Y, %H:%M:%S"*/)
{
	if (!_time)
		_time = std::time(nullptr);

	const std::tm* tms = std::localtime(&_time);
	char buffer[100] = {};

	if (tms)
	{
		if (std::strftime(buffer, sizeof(buffer), format.c_str(), tms) == 0)
			return "";
	}
	else
	{
		std::snprintf(buffer, sizeof(buffer), "UNIX Time: %lld", static_cast<long long>(_time));
	}

	return buffer;
}

std::string formatTime(time_t /* _time */, bool ms /* = false*/)
{
	using namespace std::chrono;

	const auto now = system_clock::now();
	const auto millisec = duration_cast<milliseconds>(now.time_since_epoch()) % 1000;

	const time_t timer = system_clock::to_time_t(now);
	const std::tm* localTime = std::localtime(&timer);

	if (!localTime)
		return "";

	std::ostringstream oss;
	oss << std::put_time(localTime, "%H:%M:%S");

	if (ms)
	{
		oss << '.' << std::setfill('0') << std::setw(3) << millisec.count();
	}

	return oss.str();
}

std::string convertIPAddress(uint32_t ip)
{
	char buffer[16] = {};

	std::snprintf(buffer, sizeof(buffer), "%u.%u.%u.%u", static_cast<unsigned int>(ip & 0xFF), static_cast<unsigned int>((ip >> 8) & 0xFF),
		static_cast<unsigned int>((ip >> 16) & 0xFF), static_cast<unsigned int>((ip >> 24) & 0xFF));

	return buffer;
}

Skulls_t getSkulls(std::string strValue)
{
	std::string tmpStrValue = asLowerCaseString(strValue);

	if (tmpStrValue == "black" || tmpStrValue == "5")
		return SKULL_BLACK;

	if (tmpStrValue == "red" || tmpStrValue == "4")
		return SKULL_RED;

	if (tmpStrValue == "white" || tmpStrValue == "3")
		return SKULL_WHITE;

	if (tmpStrValue == "green" || tmpStrValue == "2")
		return SKULL_GREEN;

	if (tmpStrValue == "yellow" || tmpStrValue == "1")
		return SKULL_YELLOW;

	return SKULL_NONE;
}

PartyShields_t getShields(std::string strValue)
{
	std::string tmpStrValue = asLowerCaseString(strValue);

	if (tmpStrValue == "whitenoshareoff" || tmpStrValue == "10")
		return SHIELD_YELLOW_NOSHAREDEXP;

	if (tmpStrValue == "blueshareoff" || tmpStrValue == "9")
		return SHIELD_BLUE_NOSHAREDEXP;

	if (tmpStrValue == "yellowshareblink" || tmpStrValue == "8")
		return SHIELD_YELLOW_NOSHAREDEXP_BLINK;

	if (tmpStrValue == "blueshareblink" || tmpStrValue == "7")
		return SHIELD_BLUE_NOSHAREDEXP_BLINK;

	if (tmpStrValue == "yellowshareon" || tmpStrValue == "6")
		return SHIELD_YELLOW_SHAREDEXP;

	if (tmpStrValue == "blueshareon" || tmpStrValue == "5")
		return SHIELD_BLUE_SHAREDEXP;

	if (tmpStrValue == "yellow" || tmpStrValue == "4")
		return SHIELD_YELLOW;

	if (tmpStrValue == "blue" || tmpStrValue == "3")
		return SHIELD_BLUE;

	if (tmpStrValue == "whiteyellow" || tmpStrValue == "2")
		return SHIELD_WHITEYELLOW;

	if (tmpStrValue == "whiteblue" || tmpStrValue == "1")
		return SHIELD_WHITEBLUE;

	return SHIELD_NONE;
}

GuildEmblems_t getEmblems(std::string strValue)
{
	std::string tmpStrValue = asLowerCaseString(strValue);

	if (tmpStrValue == "blue" || tmpStrValue == "neutral" || tmpStrValue == "3")
		return GUILDEMBLEM_NEUTRAL;

	if (tmpStrValue == "red" || tmpStrValue == "enemy" || tmpStrValue == "2")
		return GUILDEMBLEM_ENEMY;

	if (tmpStrValue == "green" || tmpStrValue == "ally" || tmpStrValue == "1")
		return GUILDEMBLEM_ALLY;

	return GUILDEMBLEM_NONE;
}

Direction getDirection(std::string string)
{
	if (string == "north" || string == "n" || string == "0")
		return NORTH;

	if (string == "east" || string == "e" || string == "1")
		return EAST;

	if (string == "south" || string == "s" || string == "2")
		return SOUTH;

	if (string == "west" || string == "w" || string == "3")
		return WEST;

	if (string == "southwest" || string == "south west" || string == "south-west" || string == "sw" || string == "4")
	{
		return SOUTHWEST;
	}

	if (string == "southeast" || string == "south east" || string == "south-east" || string == "se" || string == "5")
	{
		return SOUTHEAST;
	}

	if (string == "northwest" || string == "north west" || string == "north-west" || string == "nw" || string == "6")
	{
		return NORTHWEST;
	}

	if (string == "northeast" || string == "north east" || string == "north-east" || string == "ne" || string == "7")
	{
		return NORTHEAST;
	}

	return SOUTH;
}

Direction getDirectionTo(Position pos1, Position pos2, bool extended /* = true*/)
{
	Direction direction = NORTH;

	if (pos1.x > pos2.x)
	{
		direction = WEST;

		if (extended)
		{
			if (pos1.y > pos2.y)
				direction = NORTHWEST;
			else if (pos1.y < pos2.y)
				direction = SOUTHWEST;
		}
	}
	else if (pos1.x < pos2.x)
	{
		direction = EAST;

		if (extended)
		{
			if (pos1.y > pos2.y)
				direction = NORTHEAST;
			else if (pos1.y < pos2.y)
				direction = SOUTHEAST;
		}
	}
	else
	{
		if (pos1.y > pos2.y)
			direction = NORTH;
		else if (pos1.y < pos2.y)
			direction = SOUTH;
	}

	return direction;
}

Direction getReverseDirection(Direction dir)
{
	switch (dir)
	{
		case NORTH:
			return SOUTH;

		case SOUTH:
			return NORTH;

		case WEST:
			return EAST;

		case EAST:
			return WEST;

		case SOUTHWEST:
			return NORTHEAST;

		case NORTHWEST:
			return SOUTHEAST;

		case NORTHEAST:
			return SOUTHWEST;

		case SOUTHEAST:
			return NORTHWEST;

		default:
			break;
	}

	return SOUTH;
}

Position getNextPosition(Direction direction, Position pos)
{
	switch (direction)
	{
		case NORTH:
			pos.y--;
			break;

		case SOUTH:
			pos.y++;
			break;

		case WEST:
			pos.x--;
			break;

		case EAST:
			pos.x++;
			break;

		case SOUTHWEST:
			pos.x--;
			pos.y++;
			break;

		case NORTHWEST:
			pos.x--;
			pos.y--;
			break;

		case SOUTHEAST:
			pos.x++;
			pos.y++;
			break;

		case NORTHEAST:
			pos.x++;
			pos.y--;
			break;

		default:
			break;
	}

	return pos;
}

struct AmmoTypeNames
{
	const char* name;
	Ammo_t ammoType;
};

struct MagicEffectNames
{
	const char* name;
	MagicEffect_t magicEffect;
};

struct ShootTypeNames
{
	const char* name;
	ShootEffect_t shootType;
};

struct CombatTypeNames
{
	const char* name;
	CombatType_t combatType;
};

struct AmmoActionNames
{
	const char* name;
	AmmoAction_t ammoAction;
};

struct FluidTypeNames
{
	const char* name;
	FluidTypes_t fluidType;
};

struct SkillIdNames
{
	const char* name;
	skills_t skillId;
};

struct WeaponTypeNames
{
	const char* name;
	WeaponType_t weaponType;
};

MagicEffectNames magicEffectNames[] = {
	{"redspark", MAGIC_EFFECT_DRAW_BLOOD},
	{"bluebubble", MAGIC_EFFECT_LOSE_ENERGY},
	{"poff", MAGIC_EFFECT_POFF},
	{"yellowspark", MAGIC_EFFECT_BLOCKHIT},
	{"explosionarea", MAGIC_EFFECT_EXPLOSION_AREA},
	{"explosion", MAGIC_EFFECT_EXPLOSION_DAMAGE},
	{"firearea", MAGIC_EFFECT_FIRE_AREA},
	{"yellowbubble", MAGIC_EFFECT_YELLOW_RINGS},
	{"greenbubble", MAGIC_EFFECT_POISON_RINGS},
	{"blackspark", MAGIC_EFFECT_HIT_AREA},
	{"teleport", MAGIC_EFFECT_TELEPORT},
	{"energy", MAGIC_EFFECT_ENERGY_DAMAGE},
	{"blueshimmer", MAGIC_EFFECT_WRAPS_BLUE},
	{"redshimmer", MAGIC_EFFECT_WRAPS_RED},
	{"greenshimmer", MAGIC_EFFECT_WRAPS_GREEN},
	{"fire", MAGIC_EFFECT_HITBY_FIRE},
	{"greenspark", MAGIC_EFFECT_POISON},
	{"mortarea", MAGIC_EFFECT_MORT_AREA},
	{"greennote", MAGIC_EFFECT_SOUND_GREEN},
	{"rednote", MAGIC_EFFECT_SOUND_RED},
	{"poison", MAGIC_EFFECT_POISON_AREA},
	{"yellownote", MAGIC_EFFECT_SOUND_YELLOW},
	{"purplenote", MAGIC_EFFECT_SOUND_PURPLE},
	{"bluenote", MAGIC_EFFECT_SOUND_BLUE},
	{"whitenote", MAGIC_EFFECT_SOUND_WHITE},
	{"bubbles", MAGIC_EFFECT_BUBBLES},
	{"dice", MAGIC_EFFECT_CRAPS},
	{"giftwraps", MAGIC_EFFECT_GIFT_WRAPS},
	{"yellowfirework", MAGIC_EFFECT_FIREWORK_YELLOW},
	{"redfirework", MAGIC_EFFECT_FIREWORK_RED},
	{"bluefirework", MAGIC_EFFECT_FIREWORK_BLUE},
	{"stun", MAGIC_EFFECT_STUN},
	{"sleep", MAGIC_EFFECT_SLEEP},
	{"watercreature", MAGIC_EFFECT_WATERCREATURE},
	{"groundshaker", MAGIC_EFFECT_GROUNDSHAKER},
	{"hearts", MAGIC_EFFECT_HEARTS},
	{"fireattack", MAGIC_EFFECT_FIREATTACK},
	{"energyarea", MAGIC_EFFECT_ENERGY_AREA},
	{"smallclouds", MAGIC_EFFECT_SMALLCLOUDS},
	{"holydamage", MAGIC_EFFECT_HOLYDAMAGE},
	{"bigclouds", MAGIC_EFFECT_BIGCLOUDS},
	{"icearea", MAGIC_EFFECT_ICEAREA},
	{"icetornado", MAGIC_EFFECT_ICETORNADO},
	{"iceattack", MAGIC_EFFECT_ICEATTACK},
	{"stones", MAGIC_EFFECT_STONES},
	{"smallplants", MAGIC_EFFECT_SMALLPLANTS},
	{"carniphila", MAGIC_EFFECT_CARNIPHILA},
	{"purpleenergy", MAGIC_EFFECT_PURPLEENERGY},
	{"yellowenergy", MAGIC_EFFECT_YELLOWENERGY},
	{"holyarea", MAGIC_EFFECT_HOLYAREA},
	{"bigplants", MAGIC_EFFECT_BIGPLANTS},
	{"cake", MAGIC_EFFECT_CAKE},
	{"giantice", MAGIC_EFFECT_GIANTICE},
	{"watersplash", MAGIC_EFFECT_WATERSPLASH},
	{"plantattack", MAGIC_EFFECT_PLANTATTACK},
	{"tutorialarrow", MAGIC_EFFECT_TUTORIALARROW},
	{"tutorialsquare", MAGIC_EFFECT_TUTORIALSQUARE},
	{"mirrorhorizontal", MAGIC_EFFECT_MIRRORHORIZONTAL},
	{"mirrorvertical", MAGIC_EFFECT_MIRRORVERTICAL},
	{"skullhorizontal", MAGIC_EFFECT_SKULLHORIZONTAL},
	{"skullvertical", MAGIC_EFFECT_SKULLVERTICAL},
	{"assassin", MAGIC_EFFECT_ASSASSIN},
	{"stepshorizontal", MAGIC_EFFECT_STEPSHORIZONTAL},
	{"bloodysteps", MAGIC_EFFECT_BLOODYSTEPS},
	{"stepsvertical", MAGIC_EFFECT_STEPSVERTICAL},
	{"yalaharighost", MAGIC_EFFECT_YALAHARIGHOST},
	{"bats", MAGIC_EFFECT_BATS},
	{"smoke", MAGIC_EFFECT_SMOKE},
	{"insects", MAGIC_EFFECT_INSECTS},
	{"dragonhead", MAGIC_EFFECT_DRAGONHEAD}
};

ShootTypeNames shootTypeNames[] = {
	{"spear", SHOOT_EFFECT_SPEAR},
	{"bolt", SHOOT_EFFECT_BOLT},
	{"arrow", SHOOT_EFFECT_ARROW},
	{"fire", SHOOT_EFFECT_FIRE},
	{"energy", SHOOT_EFFECT_ENERGY},
	{"poisonarrow", SHOOT_EFFECT_POISONARROW},
	{"burstarrow", SHOOT_EFFECT_BURSTARROW},
	{"throwingstar", SHOOT_EFFECT_THROWINGSTAR},
	{"throwingknife", SHOOT_EFFECT_THROWINGKNIFE},
	{"smallstone", SHOOT_EFFECT_SMALLSTONE},
	{"death", SHOOT_EFFECT_DEATH},
	{"largerock", SHOOT_EFFECT_LARGEROCK},
	{"snowball", SHOOT_EFFECT_SNOWBALL},
	{"powerbolt", SHOOT_EFFECT_POWERBOLT},
	{"poison", SHOOT_EFFECT_POISONFIELD},
	{"infernalbolt", SHOOT_EFFECT_INFERNALBOLT},
	{"huntingspear", SHOOT_EFFECT_HUNTINGSPEAR},
	{"enchantedspear", SHOOT_EFFECT_ENCHANTEDSPEAR},
	{"redstar", SHOOT_EFFECT_REDSTAR},
	{"greenstar", SHOOT_EFFECT_GREENSTAR},
	{"royalspear", SHOOT_EFFECT_ROYALSPEAR},
	{"sniperarrow", SHOOT_EFFECT_SNIPERARROW},
	{"onyxarrow", SHOOT_EFFECT_ONYXARROW},
	{"piercingbolt", SHOOT_EFFECT_PIERCINGBOLT},
	{"whirlwindsword", SHOOT_EFFECT_WHIRLWINDSWORD},
	{"whirlwindaxe", SHOOT_EFFECT_WHIRLWINDAXE},
	{"whirlwindclub", SHOOT_EFFECT_WHIRLWINDCLUB},
	{"etherealspear", SHOOT_EFFECT_ETHEREALSPEAR},
	{"ice", SHOOT_EFFECT_ICE},
	{"earth", SHOOT_EFFECT_EARTH},
	{"holy", SHOOT_EFFECT_HOLY},
	{"suddendeath", SHOOT_EFFECT_SUDDENDEATH},
	{"flasharrow", SHOOT_EFFECT_FLASHARROW},
	{"flammingarrow", SHOOT_EFFECT_FLAMMINGARROW},
	{"flamingarrow", SHOOT_EFFECT_FLAMMINGARROW},
	{"shiverarrow", SHOOT_EFFECT_SHIVERARROW},
	{"energyball", SHOOT_EFFECT_ENERGYBALL},
	{"smallice", SHOOT_EFFECT_SMALLICE},
	{"smallholy", SHOOT_EFFECT_SMALLHOLY},
	{"smallearth", SHOOT_EFFECT_SMALLEARTH},
	{"eartharrow", SHOOT_EFFECT_EARTHARROW},
	{"explosion", SHOOT_EFFECT_EXPLOSION},
	{"cake", SHOOT_EFFECT_CAKE}
};

CombatTypeNames combatTypeNames[] = {
	{"physical", COMBAT_PHYSICALDAMAGE},
	{"energy", COMBAT_ENERGYDAMAGE},
	{"earth", COMBAT_EARTHDAMAGE},
	{"fire", COMBAT_FIREDAMAGE},
	{"undefined", COMBAT_UNDEFINEDDAMAGE},
	{"lifedrain", COMBAT_LIFEDRAIN},
	{"life drain", COMBAT_LIFEDRAIN},
	{"manadrain", COMBAT_MANADRAIN},
	{"mana drain", COMBAT_MANADRAIN},
	{"healing", COMBAT_HEALING},
	{"drown", COMBAT_DROWNDAMAGE},
	{"ice", COMBAT_ICEDAMAGE},
	{"holy", COMBAT_HOLYDAMAGE},
	{"death", COMBAT_DEATHDAMAGE}
};

AmmoTypeNames ammoTypeNames[] = {
	{"spear", AMMO_SPEAR},
	{"arrow", AMMO_ARROW},
	{"poisonarrow", AMMO_ARROW},
	{"burstarrow", AMMO_ARROW},
	{"bolt", AMMO_BOLT},
	{"powerbolt", AMMO_BOLT},
	{"smallstone", AMMO_STONE},
	{"largerock", AMMO_STONE},
	{"throwingstar", AMMO_THROWINGSTAR},
	{"throwingknife", AMMO_THROWINGKNIFE},
	{"snowball", AMMO_SNOWBALL},
	{"huntingspear", AMMO_SPEAR},
	{"royalspear", AMMO_SPEAR},
	{"enchantedspear", AMMO_SPEAR},
	{"sniperarrow", AMMO_ARROW},
	{"onyxarrow", AMMO_ARROW},
	{"piercingbolt", AMMO_BOLT},
	{"infernalbolt", AMMO_BOLT},
	{"flasharrow", AMMO_ARROW},
	{"flammingarrow", AMMO_ARROW},
	{"flamingarrow", AMMO_ARROW},
	{"shiverarrow", AMMO_ARROW},
	{"eartharrow", AMMO_ARROW},
	{"etherealspear", AMMO_SPEAR}
};

AmmoActionNames ammoActionNames[] = {
	{"move", AMMOACTION_MOVE},
	{"moveback", AMMOACTION_MOVEBACK},
	{"move back", AMMOACTION_MOVEBACK},
	{"removecharge", AMMOACTION_REMOVECHARGE},
	{"remove charge", AMMOACTION_REMOVECHARGE},
	{"removecount", AMMOACTION_REMOVECOUNT},
	{"remove count", AMMOACTION_REMOVECOUNT}
};

FluidTypeNames fluidTypeNames[] = {
	{"none", FLUID_NONE},
	{"water", FLUID_WATER},
	{"blood", FLUID_BLOOD},
	{"beer", FLUID_BEER},
	{"slime", FLUID_SLIME},
	{"lemonade", FLUID_LEMONADE},
	{"milk", FLUID_MILK},
	{"mana", FLUID_MANA},
	{"life", FLUID_LIFE},
	{"oil", FLUID_OIL},
	{"urine", FLUID_URINE},
	{"coconutmilk", FLUID_COCONUTMILK},
	{"coconut milk", FLUID_COCONUTMILK},
	{"wine", FLUID_WINE},
	{"mud", FLUID_MUD},
	{"fruitjuice", FLUID_FRUITJUICE},
	{"fruit juice", FLUID_FRUITJUICE},
	{"lava", FLUID_LAVA},
	{"rum", FLUID_RUM},
	{"swamp", FLUID_SWAMP},
	{"tea", FLUID_TEA},
	{"mead", FLUID_MEAD}
};

SkillIdNames skillIdNames[] = {
	{"fist", SKILL_FIST},
	{"club", SKILL_CLUB},
	{"sword", SKILL_SWORD},
	{"axe", SKILL_AXE},
	{"distance", SKILL_DIST},
	{"dist", SKILL_DIST},
	{"shielding", SKILL_SHIELD},
	{"shield", SKILL_SHIELD},
	{"fishing", SKILL_FISH},
	{"fish", SKILL_FISH},
	{"level", SKILL__LEVEL},
	{"magic", SKILL__MAGLEVEL},
	{"magiclevel", SKILL__MAGLEVEL},
	{"magic level", SKILL__MAGLEVEL},
	{"experience", SKILL__EXPERIENCE}
};

WeaponTypeNames weaponTypeNames[] = {
	{"", WEAPON_NONE},
	{"sword", WEAPON_SWORD},
	{"club", WEAPON_CLUB},
	{"axe", WEAPON_AXE},
	{"distance", WEAPON_DIST},
	{"shield", WEAPON_SHIELD},
	{"fist", WEAPON_FIST},
	{"wand", WEAPON_WAND},
	{"ammunition", WEAPON_AMMO}
};

MagicEffect_t getMagicEffect(const std::string& strValue)
{
	for (const auto& entry : magicEffectNames)
	{
		if (iequals(strValue, entry.name))
			return entry.magicEffect;
	}

	return MAGIC_EFFECT_UNKNOWN;
}

ShootEffect_t getShootType(const std::string& strValue)
{
	for (const auto& entry : shootTypeNames)
	{
		if (iequals(strValue, entry.name))
			return entry.shootType;
	}

	return SHOOT_EFFECT_UNKNOWN;
}

CombatType_t getCombatType(const std::string& strValue)
{
	for (const auto& entry : combatTypeNames)
	{
		if (iequals(strValue, entry.name))
			return entry.combatType;
	}

	return COMBAT_NONE;
}

Ammo_t getAmmoType(const std::string& strValue)
{
	for (const auto& entry : ammoTypeNames)
	{
		if (iequals(strValue, entry.name))
			return entry.ammoType;
	}

	return AMMO_NONE;
}

AmmoAction_t getAmmoAction(const std::string& strValue)
{
	for (const auto& entry : ammoActionNames)
	{
		if (iequals(strValue, entry.name))
			return entry.ammoAction;
	}

	return AMMOACTION_NONE;
}

FluidTypes_t getFluidType(const std::string& strValue)
{
	for (const auto& entry : fluidTypeNames)
	{
		if (iequals(strValue, entry.name))
			return entry.fluidType;
	}

	return FLUID_NONE;
}

skills_t getSkillId(const std::string& strValue)
{
	for (const auto& entry : skillIdNames)
	{
		if (iequals(strValue, entry.name))
			return entry.skillId;
	}

	return SKILL_FIST;
}

WeaponType_t getWeaponType(const std::string& strValue)
{
	for (const auto& entry : weaponTypeNames)
	{
		if (iequals(strValue, entry.name))
			return entry.weaponType;
	}

	return WEAPON_NONE;
}

void getCombatDetails(CombatType_t combatType, MagicEffect_t& magicEffect, Color_t& textColor)
{
	switch (combatType)
	{
		case COMBAT_PHYSICALDAMAGE:
		{
			textColor = COLOR_RED;
			magicEffect = MAGIC_EFFECT_DRAW_BLOOD;
			break;
		}

		case COMBAT_ENERGYDAMAGE:
		{
			textColor = COLOR_PURPLE;
			magicEffect = MAGIC_EFFECT_ENERGY_DAMAGE;
			break;
		}

		case COMBAT_EARTHDAMAGE:
		{
			textColor = COLOR_LIGHTGREEN;
			magicEffect = MAGIC_EFFECT_POISON_RINGS;
			break;
		}

		case COMBAT_DROWNDAMAGE:
		{
			textColor = COLOR_LIGHTBLUE;
			magicEffect = MAGIC_EFFECT_LOSE_ENERGY;
			break;
		}

		case COMBAT_FIREDAMAGE:
		{
			textColor = COLOR_ORANGE;
			magicEffect = MAGIC_EFFECT_HITBY_FIRE;
			break;
		}

		case COMBAT_ICEDAMAGE:
		{
			textColor = COLOR_TEAL;
			magicEffect = MAGIC_EFFECT_ICEATTACK;
			break;
		}

		case COMBAT_HOLYDAMAGE:
		{
			textColor = COLOR_YELLOW;
			magicEffect = MAGIC_EFFECT_HOLYDAMAGE;
			break;
		}

		case COMBAT_DEATHDAMAGE:
		{
			textColor = COLOR_DARKRED;
			magicEffect = MAGIC_EFFECT_SMALLCLOUDS;
			break;
		}

		case COMBAT_LIFEDRAIN:
		{
			textColor = COLOR_RED;
			magicEffect = MAGIC_EFFECT_WRAPS_RED;
			break;
		}

		case COMBAT_MANADRAIN:
		{
			textColor = COLOR_BLUE;
			magicEffect = MAGIC_EFFECT_LOSE_ENERGY;
			break;
		}

		default:
			break;
	}
}

std::string getCombatName(CombatType_t combatType)
{
	switch (combatType)
	{
		case COMBAT_PHYSICALDAMAGE:
			return "physical";
		case COMBAT_ENERGYDAMAGE:
			return "energy";
		case COMBAT_EARTHDAMAGE:
			return "earth";
		case COMBAT_FIREDAMAGE:
			return "fire";
		case COMBAT_UNDEFINEDDAMAGE:
			return "undefined";
		case COMBAT_LIFEDRAIN:
			return "life drain";
		case COMBAT_MANADRAIN:
			return "mana drain";
		case COMBAT_HEALING:
			return "healing";
		case COMBAT_DROWNDAMAGE:
			return "drown";
		case COMBAT_ICEDAMAGE:
			return "ice";
		case COMBAT_HOLYDAMAGE:
			return "holy";
		case COMBAT_DEATHDAMAGE:
			return "death";
		default:
			break;
	}

	return "unknown";
}

std::string getSkillName(uint16_t skillId, bool suffix /* = true*/)
{
	switch (skillId)
	{
		case SKILL_FIST:
		{
			std::string tmp = "fist";

			if (suffix)
				tmp += " fighting";

			return tmp;
		}

		case SKILL_CLUB:
		{
			std::string tmp = "club";

			if (suffix)
				tmp += " fighting";

			return tmp;
		}

		case SKILL_SWORD:
		{
			std::string tmp = "sword";

			if (suffix)
				tmp += " fighting";

			return tmp;
		}

		case SKILL_AXE:
		{
			std::string tmp = "axe";

			if (suffix)
				tmp += " fighting";

			return tmp;
		}

		case SKILL_DIST:
		{
			std::string tmp = "distance";

			if (suffix)
				tmp += " fighting";

			return tmp;
		}

		case SKILL_SHIELD:
			return "shielding";

		case SKILL_FISH:
			return "fishing";

		case SKILL__MAGLEVEL:
			return "magic level";

		case SKILL__LEVEL:
			return "level";

		default:
			break;
	}

	return "unknown";
}

std::string getReason(int32_t reasonId)
{
	switch (reasonId)
	{
		case 0:
			return "Offensive Name";
		case 1:
			return "Invalid Name Format";
		case 2:
			return "Unsuitable Name";
		case 3:
			return "Name Inciting Rule Violation";
		case 4:
			return "Offensive Statement";
		case 5:
			return "Spamming";
		case 6:
			return "Illegal Advertising";
		case 7:
			return "Off-Topic Public Statement";
		case 8:
			return "Non-English Public Statement";
		case 9:
			return "Inciting Rule Violation";
		case 10:
			return "Bug Abuse";
		case 11:
			return "Game Weakness Abuse";
		case 12:
			return "Using Unofficial Software to Play";
		case 13:
			return "Hacking";
		case 14:
			return "Multi-Clienting";
		case 15:
			return "Account Trading or Sharing";
		case 16:
			return "Threatening Gamemaster";
		case 17:
			return "Pretending to Have Influence on Rule Enforcement";
		case 18:
			return "False Report to Gamemaster";
		case 19:
			return "Destructive Behaviour";
		case 20:
			return "Excessive Unjustified Player Killing";
		default:
			break;
	}

	return "Unknown Reason";
}

std::string getAction(ViolationAction_t actionId, bool ipBanishment)
{
	std::string action = "Unknown";

	switch (actionId)
	{
		case ACTION_NOTATION:
			action = "Notation";
			break;

		case ACTION_NAMEREPORT:
			action = "Name Report";
			break;

		case ACTION_BANISHMENT:
			action = "Banishment";
			break;

		case ACTION_BANREPORT:
			action = "Name Report + Banishment";
			break;

		case ACTION_BANFINAL:
			action = "Banishment + Final Warning";
			break;

		case ACTION_BANREPORTFINAL:
			action = "Name Report + Banishment + Final Warning";
			break;

		case ACTION_STATEMENT:
			action = "Statement Report";
			break;

		case ACTION_DELETION:
			action = "Deletion";
			break;

		case ACTION_NAMELOCK:
			action = "Name Lock";
			break;

		case ACTION_BANLOCK:
			action = "Name Lock + Banishment";
			break;

		case ACTION_BANLOCKFINAL:
			action = "Name Lock + Banishment + Final Warning";
			break;

		default:
			break;
	}

	if (ipBanishment)
		action += " + IP Banishment";

	return action;
}

std::string getWeaponName(WeaponType_t weaponType)
{
	switch (weaponType)
	{
		case WEAPON_SWORD:
			return "sword";
		case WEAPON_CLUB:
			return "club";
		case WEAPON_AXE:
			return "axe";
		case WEAPON_DIST:
			return "distance";
		case WEAPON_SHIELD:
			return "shield";
		case WEAPON_WAND:
			return "wand";
		case WEAPON_FIST:
			return "fist";
		case WEAPON_AMMO:
			return "ammunition";
		default:
			break;
	}

	return "";
}

std::string parseVocationString(const StringVec& vocStringVec)
{
	std::string result;

	for (size_t i = 0; i < vocStringVec.size(); ++i)
	{
		if (i > 0)
		{
			if (i + 1 < vocStringVec.size())
				result += ", ";
			else
				result += " and ";
		}

		result += vocStringVec[i];
		result += 's';
	}

	return result;
}

bool parseVocationNode(pugi::xml_node vocationNode, VocationMap& vocationMap, StringVec& vocStringVec, std::string& errorStr)
{
	if (std::strcmp(vocationNode.name(), "vocation") != 0)
		return true;

	int32_t vocationId = -1;
	std::string strValue, tmpStrValue;

	if (readXMLString(vocationNode, "name", strValue))
	{
		vocationId = Vocations::getInstance()->getVocationId(strValue);

		if (vocationId != -1)
		{
			vocationMap[vocationId] = true;

			int32_t promotedVocation = Vocations::getInstance()->getPromotedVocation(vocationId);

			if (promotedVocation != -1)
				vocationMap[promotedVocation] = true;
		}
		else
		{
			errorStr = "Wrong vocation name: " + strValue;
			return false;
		}
	}
	else if (readXMLString(vocationNode, "id", strValue))
	{
		IntegerVec intVector;

		if (!parseIntegerVec(strValue, intVector))
		{
			errorStr = "Invalid vocation id - '" + strValue + "'";
			return false;
		}

		for (size_t i = 0; i < intVector.size(); ++i)
		{
			Vocation* vocation = Vocations::getInstance()->getVocation(intVector[i]);

			if (vocation && vocation->getName() != "")
			{
				vocationId = vocation->getId();
				strValue = vocation->getName();

				vocationMap[vocationId] = true;

				int32_t promotedVocation = Vocations::getInstance()->getPromotedVocation(vocationId);

				if (promotedVocation != -1)
					vocationMap[promotedVocation] = true;
			}
			else
			{
				std::ostringstream ss;
				ss << "Wrong vocation id: " << intVector[i];

				errorStr = ss.str();
				return false;
			}
		}
	}

	if (vocationId != -1 && (!readXMLString(vocationNode, "showInDescription", tmpStrValue) || booleanString(tmpStrValue)))
	{
		vocStringVec.push_back(asLowerCaseString(strValue));
	}

	return true;
}

bool parseIntegerVec(std::string str, IntegerVec& intVector)
{
	const StringVec strVector = explodeString(str, ",;");

	for (const auto& value : strVector)
	{
		if (value.empty())
			return false;

		const StringVec rangeVector = explodeString(value, "-");

		if (rangeVector.empty() || rangeVector.size() > 2)
			return false;

		int32_t firstValue = 0;

		if (!parseInteger32(rangeVector[0], firstValue))
			return false;

		intVector.push_back(firstValue);

		if (rangeVector.size() == 2)
		{
			int32_t lastValue = 0;

			if (!parseInteger32(rangeVector[1], lastValue))
				return false;

			while (firstValue < lastValue)
				intVector.push_back(++firstValue);
		}
	}

	return true;
}

bool fileExists(const std::string& filename)
{
#ifdef _WIN32
	const DWORD attributes = GetFileAttributesA(filename.c_str());
	return attributes != INVALID_FILE_ATTRIBUTES;
#else
	struct stat buffer;
	return stat(filename.c_str(), &buffer) == 0;
#endif
}

uint32_t adlerChecksum(uint8_t* data, size_t length)
{
	if (!data || !length || length > NETWORK_MAX_SIZE)
		return 0;

	const uint16_t adler = 65521;

	uint32_t a = 1;
	uint32_t b = 0;

	while (length > 0)
	{
		size_t tmp = length > 5552 ? 5552 : length;
		length -= tmp;

		do
		{
			a += *data++;
			b += a;
		} while (--tmp);

		a %= adler;
		b %= adler;
	}

	return (b << 16) | a;
}

std::string getFilePath(FileType_t type, std::string name /* = ""*/)
{
#ifdef __FILESYSTEM_HIERARCHY_STANDARD__
	std::string path = "/var/lib/tfs/";
#else
	std::string path = g_config.getString(ConfigManager::DATA_DIRECTORY);
#endif

	switch (type)
	{
		case FILE_TYPE_OTHER:
			path += name;
			break;

		case FILE_TYPE_XML:
			path += "XML/" + name;
			break;

		case FILE_TYPE_LOG:
#ifndef __FILESYSTEM_HIERARCHY_STANDARD__
			path = g_config.getString(ConfigManager::LOGS_DIRECTORY) + name;
#else
			path = "/var/log/tfs/" + name;
#endif
			break;

		case FILE_TYPE_MOD:
		{
#ifndef __FILESYSTEM_HIERARCHY_STANDARD__
			path = "mods/" + name;
#else
			path = "/usr/share/tfs/" + name;
#endif
			break;
		}

		case FILE_TYPE_CONFIG:
		{
#if defined(__HOMEDIR_CONF__)
			if (fileExists("~/.tfs/" + name))
				path = "~/.tfs/" + name;
			else
#endif
#if defined(__FILESYSTEM_HIERARCHY_STANDARD__)
				path = "/etc/tfs/" + name;
#else
				path = name;
#endif
			break;
		}

		default:
			std::clog << "> ERROR: Wrong file type!" << std::endl;
			break;
	}

	return path;
}

uint8_t serverFluidToClient(uint8_t serverFluid)
{
	uint8_t size = static_cast<uint8_t>(sizeof(clientToServerFluidMap) / sizeof(uint8_t));

	for (uint8_t i = 0; i < size; ++i)
	{
		if (clientToServerFluidMap[i] == serverFluid)
			return i;
	}

	return 0;
}

uint8_t clientFluidToServer(uint8_t clientFluid)
{
	uint8_t size = static_cast<uint8_t>(sizeof(clientToServerFluidMap) / sizeof(uint8_t));

	if (clientFluid >= size)
		return 0;

	return clientToServerFluidMap[clientFluid];
}
