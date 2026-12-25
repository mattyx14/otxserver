/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Compatibility helpers: C++14 type-erasure utilities used by dynamic item
 * attributes and death entries without requiring an external library.
 */

#ifndef OTX_COMPATIBILITY_H
#define OTX_COMPATIBILITY_H

#include <memory>
#include <cstdint>
#include <string>
#include <stdexcept>
#include <type_traits>
#include <typeinfo>
#include <utility>

namespace otx {
	class any
	{
		private:
			struct placeholder
			{
				virtual ~placeholder() {}
				virtual const std::type_info& type() const noexcept = 0;
				virtual std::unique_ptr<placeholder> clone() const = 0;
			};

			template <typename T> struct holder : placeholder
			{
				explicit holder(const T& storedValue) : value(storedValue) {}
				const std::type_info& type() const noexcept override { return typeid(T); }
				std::unique_ptr<placeholder> clone() const override { return std::unique_ptr<placeholder>(new holder(value)); }
				T value;
			};

			std::unique_ptr<placeholder> content;

		public:
			any() {}
			any(const any& other) : content(other.content ? other.content->clone() : nullptr) {}
			any(any&&) noexcept = default;

			template <typename T> any(const T& value) : content(new holder<typename std::decay<T>::type>(value)) {}

			any& operator=(const any& other)
			{
				if (this != &other)
					content = other.content ? other.content->clone() : nullptr;

				return *this;
			}

			any& operator=(any&&) noexcept = default;

			template <typename T> any& operator=(const T& value)
			{
				content.reset(new holder<typename std::decay<T>::type>(value));
				return *this;
			}

			bool empty() const noexcept { return !content; }
			const std::type_info& type() const noexcept { return content ? content->type() : typeid(void); }

			template <typename T> friend T* any_cast(any*) noexcept;
			template <typename T> friend const T* any_cast(const any*) noexcept;
	};

	template <typename T> T* any_cast(any* value) noexcept
	{
		if (!value || value->type() != typeid(T))
			return nullptr;

		return &static_cast<any::holder<T>*>(value->content.get())->value;
	}

	template <typename T> const T* any_cast(const any* value) noexcept
	{
		if (!value || value->type() != typeid(T))
			return nullptr;

		return &static_cast<const any::holder<T>*>(value->content.get())->value;
	}

	template <typename T> T any_cast(const any& value)
	{
		const T* result = any_cast<T>(&value);
		if (!result)
			throw std::bad_cast();

		return *result;
	}

	struct blank
	{
	};

	class attribute_value
	{
		public:
			attribute_value() : value(blank()) {}
			attribute_value(const blank& v) : value(v) {}
			attribute_value(const std::string& v) : value(v) {}
			attribute_value(int32_t v) : value(v) {}
			attribute_value(float v) : value(v) {}
			attribute_value(bool v) : value(v) {}
			bool empty() const { return any_cast<blank>(&value) != nullptr; }

			template <typename T> friend T* get(attribute_value*) noexcept;
			template <typename T> friend const T* get(const attribute_value*) noexcept;

		private:
			any value;
	};

	template <typename T> T* get(attribute_value* value) noexcept
	{
		return value ? any_cast<T>(&value->value) : nullptr;
	}

	template <typename T> const T* get(const attribute_value* value) noexcept
	{
		return value ? any_cast<T>(&value->value) : nullptr;
	}
}

#endif // OTX_COMPATIBILITY_H
