/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Allocator system: custom memory pools, operator overloading,
 * and optimized resource management for server performance.
 */

#include "otpch.h"

#ifdef OTX_ALLOCATOR_H
#include "allocator.h"
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <new>
#include <type_traits>

PoolManager* PoolManager::getInstance()
{
	// The manager must outlive static objects that use the global delete operators.
	static std::aligned_storage<sizeof(PoolManager), alignof(PoolManager)>::type storage;
	static PoolManager* instance = new (&storage) PoolManager();
	return instance;
}

void* PoolManager::allocate(std::size_t size)
{
	if (size == 0)
		size = 1;

	std::size_t index = 0;
	std::size_t capacity = 16;
	while (index < bucketCount && size > capacity)
	{
		capacity *= 2;
		++index;
	}

	if (index < bucketCount)
	{
		Bucket& bucket = buckets[index];
		std::lock_guard<std::mutex> guard(bucket.lock);

		if (bucket.freeList)
		{
			Block* block = bucket.freeList;
			bucket.freeList = block->next;
			--bucket.cached;
#ifdef OTX_ALLOCATOR_STATS
			++bucket.allocations;
#endif
			return block + 1;
		}
	}
	else
	{
		capacity = size;
	}

	if (capacity > std::numeric_limits<std::size_t>::max() - sizeof(Block))
		return nullptr;

	void* storage = std::malloc(sizeof(Block) + capacity);
	if (!storage)
		return nullptr;

	Block* block = new (storage) Block;
	block->bucket = index;
#ifdef OTX_ALLOCATOR_STATS
	if (index < bucketCount)
	{
		Bucket& bucket = buckets[index];
		std::lock_guard<std::mutex> guard(bucket.lock);
		++bucket.allocations;
	}
#endif
	return block + 1;
}

void PoolManager::deallocate(void* memory)
{
	if (!memory)
		return;

	Block* block = static_cast<Block*>(memory) - 1;

	if (block->bucket < bucketCount)
	{
		Bucket& bucket = buckets[block->bucket];
		std::lock_guard<std::mutex> guard(bucket.lock);
#ifdef OTX_ALLOCATOR_STATS
		++bucket.deallocations;
#endif
		if (bucket.cached < cacheLimit)
		{
			block->next = bucket.freeList;
			bucket.freeList = block;
			++bucket.cached;
			return;
		}
	}

	std::free(block);
}

#ifdef OTX_ALLOCATOR_STATS
void PoolManager::dumpStats()
{
	for (std::size_t index = 0; index < bucketCount; ++index)
	{
		std::size_t allocated, deallocated, cached;
		{
			Bucket& bucket = buckets[index];
			std::lock_guard<std::mutex> guard(bucket.lock);
			allocated = bucket.allocations;
			deallocated = bucket.deallocations;
			cached = bucket.cached;
		}

		std::fprintf(stderr, "Pool %zu bytes: allocations=%zu deallocations=%zu cached=%zu\n", static_cast<std::size_t>(16) << index,
			allocated, deallocated, cached);
	}
}
#endif

void* operator new(std::size_t bytes)
{
	for (;;)
	{
		if (void* memory = PoolManager::getInstance()->allocate(bytes))
			return memory;

		std::new_handler handler = std::get_new_handler();

		if (!handler)
			throw std::bad_alloc();

		handler();
	}
}

void* operator new[](std::size_t bytes)
{
	return ::operator new(bytes);
}

void operator delete(void* memory) noexcept
{
	PoolManager::getInstance()->deallocate(memory);
}

void operator delete[](void* memory) noexcept
{
	::operator delete(memory);
}

void operator delete(void* memory, std::size_t) noexcept
{
	::operator delete(memory);
}

void operator delete[](void* memory, std::size_t) noexcept
{
	::operator delete(memory);
}

#endif // OTX_ALLOCATOR_H
