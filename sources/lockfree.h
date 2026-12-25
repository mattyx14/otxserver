/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
  * Allocator system: Provides a bounded pooling allocator using C++14
 * synchronization primitives for safe memory reuse in multi-threaded code.
 *
 * Notes:
 * This allocator manages raw memory only (no constructor/destructor calls).
 * Safe for concurrent use without a third-party dependency.
 * Compatible with STL containers (copy/move constructors provided).
 */

#ifndef OTX_LOCKFREE_H
#define OTX_LOCKFREE_H

#include <array>
#include <limits>
#include <memory>
#include <mutex>
#include <new>
#include <type_traits>

template <typename T, std::size_t CAPACITY> class LockfreePoolingAllocator
{
	public:
		using value_type = T;
		template <typename U> struct rebind
		{
			using other = LockfreePoolingAllocator<U, CAPACITY>;
		};

		// Default, copy and move constructors for STL compatibility
		LockfreePoolingAllocator() noexcept = default;
		LockfreePoolingAllocator(const LockfreePoolingAllocator&) noexcept = default;
		LockfreePoolingAllocator(LockfreePoolingAllocator&&) noexcept = default;
		LockfreePoolingAllocator& operator=(const LockfreePoolingAllocator&) noexcept = default;
		LockfreePoolingAllocator& operator=(LockfreePoolingAllocator&&) noexcept = default;

		template <typename U> LockfreePoolingAllocator(const LockfreePoolingAllocator<U, CAPACITY>&) noexcept {}

		// allocate may throw std::bad_alloc, so no noexcept here
		T* allocate(std::size_t count) const
		{
			if (count > std::numeric_limits<std::size_t>::max() / sizeof(T))
				throw std::bad_alloc();

			if (count != 1)
				return std::allocator<T>().allocate(count);

			T* p = nullptr;
			if (!getFreeList().pop(p))
			{
				p = std::allocator<T>().allocate(1);
			}

			return p;
		}

		void deallocate(T* p, std::size_t count) const noexcept
		{
			if (!p)
				return;

			if (count != 1 || !getFreeList().bounded_push(p))
				std::allocator<T>().deallocate(p, count);
		}

	private:
		class FreeList
		{
			public:
				bool pop(T*& value)
				{
					std::lock_guard<std::mutex> guard(lock);
					if (size == 0)
						return false;

					value = values[--size];
					return true;
				}

				bool bounded_push(T* value)
				{
					std::lock_guard<std::mutex> guard(lock);
					if (size >= CAPACITY)
						return false;

					values[size++] = value;
					return true;
				}

			private:
				std::mutex lock;
				std::array<T*, CAPACITY> values{};
				std::size_t size = 0;
		};

		static FreeList& getFreeList()
		{
			// Keep the cache available while static containers are being destroyed.
			static typename std::aligned_storage<sizeof(FreeList), alignof(FreeList)>::type storage;
			static FreeList* freeList = new (&storage) FreeList();
			return *freeList;
		}
};

template <typename T, typename U, std::size_t CAPACITY>
bool operator==(const LockfreePoolingAllocator<T, CAPACITY>&, const LockfreePoolingAllocator<U, CAPACITY>&) noexcept
{
	return true;
}

template <typename T, typename U, std::size_t CAPACITY>
bool operator!=(const LockfreePoolingAllocator<T, CAPACITY>& left, const LockfreePoolingAllocator<U, CAPACITY>& right) noexcept
{
	return !(left == right);
}

#endif // OTX_LOCKFREE_H
