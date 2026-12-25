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

#ifndef OTX_ITEM_ATTRIBUTES_H
#define OTX_ITEM_ATTRIBUTES_H

#include "otsystem.h"
#include <unordered_map>
#include <memory>
#include <string>
#include "compatibility.h"

class PropWriteStream;
class PropStream;

class ItemAttribute
{
	public:
		typedef otx::attribute_value Value;

		ItemAttribute() : m_data(otx::blank()) {}
		ItemAttribute(const std::string& s) : m_data(s) {}
		ItemAttribute(int32_t i) : m_data(i) {}
		ItemAttribute(float f) : m_data(f) {}
		ItemAttribute(bool b) : m_data(b) {}

		void set(const std::string& s) { m_data = s; }
		void set(int32_t v) { m_data = v; }
		void set(float v) { m_data = v; }
		void set(bool v) { m_data = v; }
		void set(const Value& v) { m_data = v; }

		std::string getString(bool& ok) const;
		int32_t getInteger(bool& ok) const;
		float getFloat(bool& ok) const;
		bool getBoolean(bool& ok) const;

		void serialize(PropWriteStream& stream) const;
		bool unserialize(PropStream& stream);
		bool equals(const ItemAttribute& other) const;

		const Value& getRaw() const { return m_data; }

	private:
		Value m_data;
};

class ItemAttributes
{
	public:
		ItemAttributes() = default;
		ItemAttributes(const ItemAttributes& i);
		virtual ~ItemAttributes() = default;

		void serializeMap(PropWriteStream& stream) const;
		bool unserializeMap(PropStream& stream);

		void eraseAttribute(const char* key);

		void setAttribute(const char* key, const ItemAttribute::Value& value);
		ItemAttribute::Value getAttribute(const char* key) const;

		void setAttribute(const char* key, const otx::any& value);

		void setAttribute(const char* key, const std::string& value);
		void setAttribute(const char* key, int32_t value);
		void setAttribute(const char* key, float value);
		void setAttribute(const char* key, bool value);

		std::string getStringAttribute(const std::string& key, bool& ok) const;
		int32_t getIntegerAttribute(const std::string& key, bool& ok) const;
		float getFloatAttribute(const std::string& key, bool& ok) const;
		bool getBooleanAttribute(const std::string& key, bool& ok) const;

		using AttributeMap = std::unordered_map<std::string, ItemAttribute>;

	protected:
		void createAttributes();
		bool hasSafeStackAttributes() const;
		bool hasEqualAttributes(const ItemAttributes& other) const;
		std::unique_ptr<AttributeMap> attributes;
};

#endif // OTX_ITEM_ATTRIBUTES_H
