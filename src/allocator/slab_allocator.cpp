/// @file slab_allocator.cpp
/// @brief Implementation of the slab/pool allocator and arena allocator.

#include "allocator/slab_allocator.hpp"
#include "allocator/arena.hpp"
#include <cassert>
#include <cstring>
#include <algorithm>
#include <new>

#ifdef COLUMNARDB_WINDOWS
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <sys/mman.h>
#endif

namespace columnardb {

// ─── Utility functions ──────────────────────────────────────────────

size_t size_class_index(size_t size) {
    for (size_t i = 0; i < NUM_SIZE_CLASSES; i++) {
        if (size <= SLAB_SIZE_CLASSES[i]) return i;
    }
    return NUM_SIZE_CLASSES; // Too large
}

size_t size_class_round_up(size_t size) {
    for (size_t i = 0; i < NUM_SIZE_CLASSES; i++) {
        if (size <= SLAB_SIZE_CLASSES[i]) return SLAB_SIZE_CLASSES[i];
    }
    return size; // Fallback
}

// ─── OS memory primitives ───────────────────────────────────────────

void* SlabAllocator::os_alloc(size_t size) {
#ifdef COLUMNARDB_WINDOWS
    void* ptr = VirtualAlloc(nullptr, size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!ptr) throw std::bad_alloc();
    return ptr;
#else
    void* ptr = mmap(nullptr, size, PROT_READ | PROT_WRITE,
                     MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (ptr == MAP_FAILED) throw std::bad_alloc();
    return ptr;
#endif
}

void SlabAllocator::os_free(void* ptr, size_t size) {
#ifdef COLUMNARDB_WINDOWS
    (void)size;
    VirtualFree(ptr, 0, MEM_RELEASE);
#else
    munmap(ptr, size);
#endif
}

// ─── Thread-local caches ────────────────────────────────────────────

std::array<ThreadCache, NUM_SIZE_CLASSES>& get_thread_caches() {
    thread_local std::array<ThreadCache, NUM_SIZE_CLASSES> caches{};
    return caches;
}

// ─── SlabAllocator implementation ───────────────────────────────────

SlabAllocator& SlabAllocator::instance() {
    static SlabAllocator alloc;
    return alloc;
}

SlabAllocator::SlabAllocator() = default;

SlabAllocator::~SlabAllocator() {
    destroy();
}

void SlabAllocator::destroy() {
    for (size_t i = 0; i < NUM_SIZE_CLASSES; i++) {
        std::lock_guard<std::mutex> lock(region_locks_[i]);
        for (auto* region : regions_[i]) {
            os_free(region->base, SLAB_REGION_SIZE);
            delete region;
        }
        regions_[i].clear();
    }
}

SlabRegion* SlabAllocator::allocate_region(size_t sci) {
    auto* region = new SlabRegion();
    region->base = os_alloc(SLAB_REGION_SIZE);

    // Actual slot size: round up the size class to CACHE_LINE_SIZE (64 bytes)
    size_t raw_size = SLAB_SIZE_CLASSES[sci];
    region->slot_size = (raw_size + CACHE_LINE_SIZE - 1) & ~(CACHE_LINE_SIZE - 1);
    if (region->slot_size < CACHE_LINE_SIZE) region->slot_size = CACHE_LINE_SIZE;

    region->num_slots = SLAB_REGION_SIZE / region->slot_size;

    // Build intrusive free list from back to front so first allocation gets first slot
    region->free_list = nullptr;
    auto* base = static_cast<uint8_t*>(region->base);
    for (size_t j = 0; j < region->num_slots; j++) {
        auto* slot = reinterpret_cast<FreeSlot*>(base + j * region->slot_size);
        slot->next = region->free_list;
        region->free_list = slot;
    }

    return region;
}

void SlabAllocator::refill_cache(size_t sci, ThreadCache& cache) {
    std::lock_guard<std::mutex> lock(region_locks_[sci]);

    // Try to grab from existing regions
    for (auto* region : regions_[sci]) {
        std::lock_guard<std::mutex> rlock(region->lock);
        while (cache.count < THREAD_CACHE_SIZE && region->free_list) {
            auto* slot = region->free_list;
            region->free_list = slot->next;
            slot->next = cache.head;
            cache.head = slot;
            cache.count++;
        }
        if (cache.count >= THREAD_CACHE_SIZE) return;
    }

    // Need a new region
    auto* region = allocate_region(sci);
    regions_[sci].push_back(region);

    std::lock_guard<std::mutex> rlock(region->lock);
    while (cache.count < THREAD_CACHE_SIZE && region->free_list) {
        auto* slot = region->free_list;
        region->free_list = slot->next;
        slot->next = cache.head;
        cache.head = slot;
        cache.count++;
    }
}

void SlabAllocator::drain_cache(size_t sci, ThreadCache& cache) {
    std::lock_guard<std::mutex> lock(region_locks_[sci]);
    if (regions_[sci].empty()) return;

    // Return all to the last region's free list
    auto* region = regions_[sci].back();
    std::lock_guard<std::mutex> rlock(region->lock);
    while (cache.head) {
        auto* slot = cache.head;
        cache.head = slot->next;
        slot->next = region->free_list;
        region->free_list = slot;
        cache.count--;
    }
}

void* SlabAllocator::allocate(size_t size) {
    size_t sci = size_class_index(size);
    if (sci >= NUM_SIZE_CLASSES) {
        // Fallback to OS alloc for oversized requests
        return os_alloc(size);
    }

    auto& caches = get_thread_caches();
    auto& cache = caches[sci];

    if (cache.count == 0) {
        refill_cache(sci, cache);
    }

    assert(cache.head != nullptr);
    auto* slot = cache.head;
    cache.head = slot->next;
    cache.count--;

    if (tracking_enabled_) {
        stats_[sci].alloc_count.fetch_add(1, std::memory_order_relaxed);
        stats_[sci].active_count.fetch_add(1, std::memory_order_relaxed);
    }

    return slot;
}

void SlabAllocator::deallocate(void* ptr, size_t size) {
    if (!ptr) return;

    size_t sci = size_class_index(size);
    if (sci >= NUM_SIZE_CLASSES) {
        os_free(ptr, size);
        return;
    }

    auto& caches = get_thread_caches();
    auto& cache = caches[sci];

    auto* slot = static_cast<FreeSlot*>(ptr);
    slot->next = cache.head;
    cache.head = slot;
    cache.count++;

    if (tracking_enabled_) {
        stats_[sci].free_count.fetch_add(1, std::memory_order_relaxed);
        stats_[sci].active_count.fetch_sub(1, std::memory_order_relaxed);
    }

    // Drain if cache is too full
    if (cache.count > THREAD_CACHE_SIZE * 2) {
        // Return half
        size_t to_return = cache.count / 2;
        std::lock_guard<std::mutex> lock(region_locks_[sci]);
        if (!regions_[sci].empty()) {
            auto* region = regions_[sci].back();
            std::lock_guard<std::mutex> rlock(region->lock);
            for (size_t i = 0; i < to_return && cache.head; i++) {
                auto* s = cache.head;
                cache.head = s->next;
                s->next = region->free_list;
                region->free_list = s;
                cache.count--;
            }
        }
    }
}

void SlabAllocator::track_allocations(bool enable) {
    tracking_enabled_ = enable;
}

const AllocStats& SlabAllocator::stats(size_t sci) const {
    return stats_[sci];
}

uint64_t SlabAllocator::total_active() const {
    uint64_t total = 0;
    for (size_t i = 0; i < NUM_SIZE_CLASSES; i++) {
        total += stats_[i].active_count.load(std::memory_order_relaxed);
    }
    return total;
}

void SlabAllocator::reset_stats() {
    for (size_t i = 0; i < NUM_SIZE_CLASSES; i++) {
        stats_[i].alloc_count.store(0, std::memory_order_relaxed);
        stats_[i].free_count.store(0, std::memory_order_relaxed);
        stats_[i].active_count.store(0, std::memory_order_relaxed);
    }
}

// ═══════════════════════════════════════════════════════════════════
// ArenaAllocator implementation
// ═══════════════════════════════════════════════════════════════════

static void* arena_os_alloc(size_t size) {
#ifdef COLUMNARDB_WINDOWS
    void* ptr = VirtualAlloc(nullptr, size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!ptr) throw std::bad_alloc();
    return ptr;
#else
    void* ptr = mmap(nullptr, size, PROT_READ | PROT_WRITE,
                     MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (ptr == MAP_FAILED) throw std::bad_alloc();
    return ptr;
#endif
}

static void arena_os_free(void* ptr, size_t size) {
#ifdef COLUMNARDB_WINDOWS
    (void)size;
    VirtualFree(ptr, 0, MEM_RELEASE);
#else
    munmap(ptr, size);
#endif
}

ArenaAllocator::ArenaAllocator(size_t chunk_size)
    : chunk_size_(chunk_size) {}

ArenaAllocator::~ArenaAllocator() {
    for (auto& chunk : chunks_) {
        arena_os_free(chunk.data, chunk.size);
    }
}

ArenaAllocator::ArenaAllocator(ArenaAllocator&& other) noexcept
    : chunks_(std::move(other.chunks_))
    , chunk_size_(other.chunk_size_)
    , current_chunk_(other.current_chunk_)
    , cursor_(other.cursor_)
    , end_(other.end_)
{
    other.cursor_ = nullptr;
    other.end_ = nullptr;
    other.current_chunk_ = 0;
}

ArenaAllocator& ArenaAllocator::operator=(ArenaAllocator&& other) noexcept {
    if (this != &other) {
        for (auto& chunk : chunks_) {
            arena_os_free(chunk.data, chunk.size);
        }
        chunks_ = std::move(other.chunks_);
        chunk_size_ = other.chunk_size_;
        current_chunk_ = other.current_chunk_;
        cursor_ = other.cursor_;
        end_ = other.end_;
        other.cursor_ = nullptr;
        other.end_ = nullptr;
        other.current_chunk_ = 0;
    }
    return *this;
}

uint8_t* ArenaAllocator::align_up(uint8_t* ptr, size_t alignment) {
    auto addr = reinterpret_cast<uintptr_t>(ptr);
    auto aligned = (addr + alignment - 1) & ~(alignment - 1);
    return reinterpret_cast<uint8_t*>(aligned);
}

void ArenaAllocator::allocate_chunk(size_t min_size) {
    size_t alloc_size = std::max(chunk_size_, min_size);
    auto* data = static_cast<uint8_t*>(arena_os_alloc(alloc_size));
    chunks_.push_back({data, alloc_size});
    current_chunk_ = chunks_.size() - 1;
    cursor_ = data;
    end_ = data + alloc_size;
}

void* ArenaAllocator::alloc(size_t size, size_t alignment) {
    if (cursor_) {
        uint8_t* aligned = align_up(cursor_, alignment);
        if (aligned + size <= end_) {
            cursor_ = aligned + size;
            return aligned;
        }

        // Try next existing chunk
        while (current_chunk_ + 1 < chunks_.size()) {
            current_chunk_++;
            auto& chunk = chunks_[current_chunk_];
            cursor_ = chunk.data;
            end_ = chunk.data + chunk.size;
            aligned = align_up(cursor_, alignment);
            if (aligned + size <= end_) {
                cursor_ = aligned + size;
                return aligned;
            }
        }
    }

    // Need a new chunk
    allocate_chunk(size + alignment);
    uint8_t* aligned = align_up(cursor_, alignment);
    cursor_ = aligned + size;
    return aligned;
}

void ArenaAllocator::reset() {
    if (!chunks_.empty()) {
        current_chunk_ = 0;
        cursor_ = chunks_[0].data;
        end_ = chunks_[0].data + chunks_[0].size;
    } else {
        cursor_ = nullptr;
        end_ = nullptr;
    }
}

size_t ArenaAllocator::total_allocated() const {
    size_t total = 0;
    for (auto& chunk : chunks_) {
        total += chunk.size;
    }
    return total;
}

size_t ArenaAllocator::bytes_used() const {
    if (!cursor_ || chunks_.empty()) return 0;
    size_t used = 0;
    for (size_t i = 0; i < current_chunk_; i++) {
        used += chunks_[i].size;
    }
    used += static_cast<size_t>(cursor_ - chunks_[current_chunk_].data);
    return used;
}

} // namespace columnardb
