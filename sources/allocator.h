/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * Allocator system: custom memory pools, operator overloading,
 * and optimized resource management for server performance.
 */

#ifndef OTX_ALLOCATOR_DECLARATIONS_H
#define OTX_ALLOCATOR_DECLARATIONS_H

#ifdef OTX_ALLOCATOR_H
#include <array>
#include <cstddef>
#include <mutex>

class PoolManager
{
	public:
		static PoolManager* getInstance();
		void* allocate(std::size_t size);
		void deallocate(void* memory);
#ifdef OTX_ALLOCATOR_STATS
		void dumpStats();
#endif

	private:
		static constexpr std::size_t bucketCount = 9;
		static constexpr std::size_t cacheLimit = 64;

		struct alignas(std::max_align_t) Block
		{
			Block* next;
			std::size_t bucket;
		};

		struct Bucket
		{
			std::mutex lock;
			Block* freeList = nullptr;
			std::size_t cached = 0;
#ifdef OTX_ALLOCATOR_STATS
			std::size_t allocations = 0;
			std::size_t deallocations = 0;
#endif
		};

		PoolManager() = default;
		PoolManager(const PoolManager&) = delete;
		PoolManager& operator=(const PoolManager&) = delete;

		std::array<Bucket, bucketCount> buckets;
};
#endif // OTX_ALLOCATOR_H
#endif // OTX_ALLOCATOR_DECLARATIONS_H
