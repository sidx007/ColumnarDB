#pragma once
/// @file slab_allocator.hpp
/// @brief Custom slab/pool allocator with thread-local caches for high-performance
///        fixed-size object allocation. All allocations are 64-byte aligned.

#include <cstddef>
#include <cstdint>
#include <array>
#include <atomic>
#include <mutex>
#include <vector>

namespace columnardb {

/// @brief Size classes managed by the slab allocator
constexpr size_t SLAB_SIZE_CLASSES[] = {8, 16, 32, 64, 128, 256, 512};
constexpr size_t NUM_SIZE_CLASSES = 7;
constexpr size_t SLAB_REGION_SIZE = 2 * 1024 * 1024;  // 2 MB per slab region
constexpr size_t CACHE_LINE_SIZE = 64;
constexpr size_t THREAD_CACHE_SIZE = 64;  // Objects per thread-local cache

/// @brief Returns the size class index for a given size, or NUM_SIZE_CLASSES if too large
size_t size_class_index(size_t size);

/// @brief Returns the actual allocation size for a given requested size
size_t size_class_round_up(size_t size);

/// @brief Intrusive free list node — embedded in free slots
struct FreeSlot {
    FreeSlot* next;
};

/// @brief A 2MB slab region for a specific size class
struct SlabRegion {
    void* base;          ///< Base pointer of the mmap'd/VirtualAlloc'd region
    size_t slot_size;    ///< Size of each slot (aligned to 64 bytes)
    size_t num_slots;    ///< Total slots in this region
    FreeSlot* free_list; ///< Head of the free list
    std::mutex lock;     ///< Protects the free list

    SlabRegion() : base(nullptr), slot_size(0), num_slots(0), free_list(nullptr) {}
};

/// @brief Debug allocation statistics per size class
struct AllocStats {
    std::atomic<uint64_t> alloc_count{0};
    std::atomic<uint64_t> free_count{0};
    std::atomic<uint64_t> active_count{0};
};

/// @brief Thread-local cache for a single size class — avoids contention on global free list
struct ThreadCache {
    FreeSlot* head = nullptr;
    size_t count = 0;
};

/// @brief Custom slab/pool allocator — singleton
///
/// Manages fixed-size object pools for sizes 8–512 bytes.
/// Each slab is a 2MB region split into fixed-size slots with an intrusive free list.
/// Thread-local caches reduce lock contention. All allocations are 64-byte aligned.
class SlabAllocator {
public:
    /// @brief Get the singleton instance
    static SlabAllocator& instance();

    /// @brief Allocate memory of the given size (must be <= 512)
    void* allocate(size_t size);

    /// @brief Deallocate memory previously allocated with allocate()
    void deallocate(void* ptr, size_t size);

    /// @brief Enable debug tracking of allocation statistics
    void track_allocations(bool enable = true);

    /// @brief Get allocation statistics for a size class
    const AllocStats& stats(size_t size_class_idx) const;

    /// @brief Total active allocations across all size classes
    uint64_t total_active() const;

    /// @brief Reset all stats counters (for testing)
    void reset_stats();

    /// @brief Destroy all slab regions and free OS memory (for testing cleanup)
    void destroy();

    ~SlabAllocator();

    // Non-copyable, non-movable
    SlabAllocator(const SlabAllocator&) = delete;
    SlabAllocator& operator=(const SlabAllocator&) = delete;

private:
    SlabAllocator();

    /// @brief Allocate a new 2MB slab region for a given size class
    SlabRegion* allocate_region(size_t size_class_idx);

    /// @brief Refill thread-local cache from global free list
    void refill_cache(size_t size_class_idx, ThreadCache& cache);

    /// @brief Drain thread-local cache back to global free list
    void drain_cache(size_t size_class_idx, ThreadCache& cache);

    /// @brief Allocate a raw OS memory region (mmap or VirtualAlloc)
    static void* os_alloc(size_t size);

    /// @brief Free a raw OS memory region
    static void os_free(void* ptr, size_t size);

    /// @brief Per-size-class slab regions
    std::array<std::vector<SlabRegion*>, NUM_SIZE_CLASSES> regions_;

    /// @brief Per-size-class mutex for region management
    std::array<std::mutex, NUM_SIZE_CLASSES> region_locks_;

    /// @brief Debug allocation statistics
    std::array<AllocStats, NUM_SIZE_CLASSES> stats_;
    bool tracking_enabled_ = false;
};

/// @brief Get thread-local caches for each size class
std::array<ThreadCache, NUM_SIZE_CLASSES>& get_thread_caches();

} // namespace columnardb
