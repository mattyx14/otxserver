/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * ItemAttributes system: C++14 refactored implementation for dynamic item attributes.
 * Provides creation, modification, serialization, and deserialization of custom
 * properties such as text, charges, unique IDs, and gameplay modifiers.
 * Includes safe accessors for string, integer, float, and boolean values,
 * ensuring type safety and compatibility with legacy data formats.
 */

#include "otpch.h"
#include "itemattributes.h"
#include "fileloader.h"
#include "utils.h"
#include <algorithm>
#include <cctype>
#include <cstring>

namespace
{
inline const ItemAttribute* findAttrPtr(const std::unique_ptr<ItemAttributes::AttributeMap>& map, const std::string& key) noexcept
{
	if (!map)
		return nullptr;

	auto it = map->find(key);
	return (it != map->end()) ? &it->second : nullptr;
}
}

ItemAttributes::ItemAttributes(const ItemAttributes& o)
{
	if (o.attributes)
	{
		attributes = std::make_unique<AttributeMap>(*o.attributes);
	}
}

bool ItemAttribute::equals(const ItemAttribute& other) const
{
	if (const std::string* value = otx::get<std::string>(&m_data))
	{
		const std::string* otherValue = otx::get<std::string>(&other.m_data);
		return otherValue && *value == *otherValue;
	}
	if (const int32_t* value = otx::get<int32_t>(&m_data))
	{
		const int32_t* otherValue = otx::get<int32_t>(&other.m_data);
		return otherValue && *value == *otherValue;
	}
	if (const float* value = otx::get<float>(&m_data))
	{
		const float* otherValue = otx::get<float>(&other.m_data);
		return otherValue && std::memcmp(value, otherValue, sizeof(float)) == 0;
	}
	if (const bool* value = otx::get<bool>(&m_data))
	{
		const bool* otherValue = otx::get<bool>(&other.m_data);
		return otherValue && *value == *otherValue;
	}
	return m_data.empty() && other.m_data.empty();
}

bool ItemAttributes::hasSafeStackAttributes() const
{
	if (!attributes)
		return true;

	for (const auto& entry : *attributes)
	{
		if (entry.first.size() != 3 && entry.first.size() != 4)
			continue;

		std::string key = entry.first;
		std::transform(key.begin(), key.end(), key.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
		if (key == "uid" || key == "uuid")
			return false;
	}

	auto it = attributes->find("decaying");
	if (it != attributes->end())
	{
		const int32_t* state = otx::get<int32_t>(&it->second.getRaw());
		if (!state || *state < 0 || *state > 2)
			return false;
	}
	return true;
}

bool ItemAttributes::hasEqualAttributes(const ItemAttributes& other) const
{
	const size_t size = attributes ? attributes->size() - attributes->count("serial") - attributes->count("decaying") : 0;
	const size_t otherSize = other.attributes ? other.attributes->size() - other.attributes->count("serial") - other.attributes->count("decaying") : 0;
	if (size != otherSize)
		return false;
	if (!size)
		return true;

	for (const auto& entry : *attributes)
	{
		if (entry.first == "serial" || entry.first == "decaying")
			continue;

		auto it = other.attributes->find(entry.first);
		if (it == other.attributes->end() || !entry.second.equals(it->second))
			return false;
	}
	return true;
}

void ItemAttributes::createAttributes()
{
	if (!attributes)
	{
		attributes = std::make_unique<AttributeMap>();
	}
}

void ItemAttributes::eraseAttribute(const char* key)
{
	if (!attributes)
		return;

	auto it = attributes->find(key);
	if (it != attributes->end())
	{
		attributes->erase(it);
	}
}

void ItemAttributes::setAttribute(const char* key, const ItemAttribute::Value& value)
{
	createAttributes();
	(*attributes)[key].set(value);
}

ItemAttribute::Value ItemAttributes::getAttribute(const char* key) const
{
	if (!attributes)
		return ItemAttribute::Value();

	auto it = attributes->find(key);
	if (it == attributes->end())
		return ItemAttribute::Value();

	return it->second.getRaw();
}

void ItemAttributes::setAttribute(const char* key, const otx::any& value)
{
	createAttributes();
	ItemAttribute::Value v;
	if (value.type() == typeid(std::string))
	{
		v = safe_any_cast<std::string>(value);
	}
	else if (value.type() == typeid(int32_t))
	{
		v = safe_any_cast<int32_t>(value);
	}
	else if (value.type() == typeid(float))
	{
		v = safe_any_cast<float>(value);
	}
	else if (value.type() == typeid(bool))
	{
		v = safe_any_cast<bool>(value);
	}
	else
	{
		std::clog << "[ItemAttributes::setAttribute]: Unsupported any type\n";
		return;
	}

	(*attributes)[key].set(v);
}

void ItemAttributes::setAttribute(const char* key, const std::string& value)
{
	createAttributes();
	(*attributes)[key].set(value);
}

void ItemAttributes::setAttribute(const char* key, int32_t value)
{
	createAttributes();
	(*attributes)[key].set(value);
}

void ItemAttributes::setAttribute(const char* key, float value)
{
	createAttributes();
	(*attributes)[key].set(value);
}

void ItemAttributes::setAttribute(const char* key, bool value)
{
	createAttributes();
	(*attributes)[key].set(value);
}

std::string ItemAttributes::getStringAttribute(const std::string& key, bool& ok) const
{
	const ItemAttribute* attr = findAttrPtr(attributes, key);
	if (!attr)
	{
		ok = false;
		return {};
	}

	return attr->getString(ok);
}

int32_t ItemAttributes::getIntegerAttribute(const std::string& key, bool& ok) const
{
	const ItemAttribute* attr = findAttrPtr(attributes, key);
	if (!attr)
	{
		ok = false;
		return 0;
	}

	return attr->getInteger(ok);
}

float ItemAttributes::getFloatAttribute(const std::string& key, bool& ok) const
{
	const ItemAttribute* attr = findAttrPtr(attributes, key);
	if (!attr)
	{
		ok = false;
		return 0.0f;
	}

	return attr->getFloat(ok);
}

bool ItemAttributes::getBooleanAttribute(const std::string& key, bool& ok) const
{
	const ItemAttribute* attr = findAttrPtr(attributes, key);
	if (!attr)
	{
		ok = false;
		return false;
	}

	return attr->getBoolean(ok);
}

std::string ItemAttribute::getString(bool& ok) const
{
	if (const std::string* s = otx::get<std::string>(&m_data))
	{
		ok = true;
		return *s;
	}

	ok = false;
	return {};
}

int32_t ItemAttribute::getInteger(bool& ok) const
{
	if (const int32_t* i = otx::get<int32_t>(&m_data))
	{
		ok = true;
		return *i;
	}

	ok = false;
	return 0;
}

float ItemAttribute::getFloat(bool& ok) const
{
	if (const float* f = otx::get<float>(&m_data))
	{
		ok = true;
		return *f;
	}

	ok = false;
	return 0.0f;
}

bool ItemAttribute::getBoolean(bool& ok) const
{
	if (const bool* b = otx::get<bool>(&m_data))
	{
		ok = true;
		return *b;
	}

	ok = false;
	return false;
}

bool ItemAttributes::unserializeMap(PropStream& stream)
{
	uint16_t n;
	if (!stream.getShort(n))
		return true;

	createAttributes();
	attributes->reserve(n);

	while (n--)
	{
		std::string key;
		if (!stream.getString(key))
			return false;

		ItemAttribute attr;
		if (!attr.unserialize(stream))
			return false;

		(*attributes)[std::move(key)] = std::move(attr);
	}

	return true;
}

void ItemAttributes::serializeMap(PropWriteStream& stream) const
{
	const uint16_t count = static_cast<uint16_t>(std::min<size_t>(0xFFFF, attributes ? attributes->size() : 0));
	stream.addShort(count);
	if (!attributes)
		return;

	int32_t written = 0;
	for (const auto& kv : *attributes)
	{
		if (written > 0xFFFF)
			break;

		const std::string& key = kv.first;
		if (key.size() > 0xFFFF)
		{
			stream.addString(key.substr(0, 0xFFFF));
		}
		else
		{
			stream.addString(key);
		}

		kv.second.serialize(stream);
		++written;
	}
}

bool ItemAttribute::unserialize(PropStream& stream)
{
	uint8_t t = 0;
	stream.getByte(t);
	switch (t)
	{
		case 1:
		{
			std::string v;
			if (!stream.getLongString(v))
				return false;

			set(v);
			break;
		}
		case 2:
		{
			uint32_t v;
			if (!stream.getLong(v))
				return false;

			set(static_cast<int32_t>(v));
			break;
		}
		case 3:
		{
			float v;
			if (!stream.getFloat(v))
				return false;

			set(v);
			break;
		}
		case 4:
		{
			uint8_t v;
			if (!stream.getByte(v))
				return false;

			set(v != 0);
			break;
		}
		default:
			return false;
	}

	return true;
}

void ItemAttribute::serialize(PropWriteStream& stream) const
{
	if (const std::string* s = otx::get<std::string>(&m_data))
	{
		stream.addByte(1);
		stream.addLongString(*s);
	}
	else if (const int32_t* i = otx::get<int32_t>(&m_data))
	{
		stream.addByte(2);
		stream.addLong(*i);
	}
	else if (const float* f = otx::get<float>(&m_data))
	{
		stream.addByte(3);
		stream.addType(*f);
	}
	else if (const bool* b = otx::get<bool>(&m_data))
	{
		stream.addByte(4);
		stream.addByte(*b);
	}
	else
	{
		std::clog << "[ItemAttribute::serialize]: Invalid data type.\n";
	}
}
