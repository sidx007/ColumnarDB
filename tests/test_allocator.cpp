/// @file test_allocator.cpp
/// @brief Tests for slab allocator and arena allocator.

#include "test_framework.hpp"
#include "allocator/slab_allocator.hpp"
#include "allocator/arena.hpp"
#include <thread>
#include <vector>
#include <set>
#include <cstring>

using namespace columnardb;
using namespace columnardb::test;

// ─── Slab Allocator Tests ───────────────────────────────────────────

TEST_CASE(slab_alloc_basic_8) {
    auto& alloc = SlabAllocator::instance();
    alloc.track_allocations(true);
    alloc.reset_stats();

    void* p = alloc.allocate(8);
    ASSERT_TRUE(p != nullptr);
    // Check 64-byte alignment
    ASSERT_EQ(reinterpret_cast<uintptr_t>(p) % 64, 0u);
    alloc.deallocate(p, 8);
}

TEST_CASE(slab_alloc_all_size_classes) {
    auto& alloc = SlabAllocator::instance();
    for (size_t sc : {8, 16, 32, 64, 128, 256, 512}) {
        void* p = alloc.allocate(sc);
        ASSERT_TRUE(p != nullptr);
        ASSERT_EQ(reinterpret_cast<uintptr_t>(p) % 64, 0u);
        // Write to verify it's usable memory
        std::memset(p, 0xAB, sc);
        alloc.deallocate(p, sc);
    }
}

TEST_CASE(slab_alloc_many_alloc_free) {
    auto& alloc = SlabAllocator::instance();
    alloc.track_allocations(true);
    alloc.reset_stats();

    std::vector<void*> ptrs;
    for (int i = 0; i < 10000; i++) {
        void* p = alloc.allocate(32);
        ASSERT_TRUE(p != nullptr);
        ptrs.push_back(p);
    }
    // All pointers should be unique
    std::set<void*> unique_ptrs(ptrs.begin(), ptrs.end());
    ASSERT_EQ(unique_ptrs.size(), ptrs.size());

    for (auto* p : ptrs) {
        alloc.deallocate(p, 32);
    }
}

TEST_CASE(slab_alloc_fragmentation_cycle) {
    auto& alloc = SlabAllocator::instance();
    // 10K alloc/free cycles to test fragmentation handling
    for (int cycle = 0; cycle < 100; cycle++) {
        std::vector<void*> ptrs;
        for (int i = 0; i < 100; i++) {
            ptrs.push_back(alloc.allocate(64));
        }
        // Free in reverse order
        for (auto it = ptrs.rbegin(); it != ptrs.rend(); ++it) {
            alloc.deallocate(*it, 64);
        }
    }
    // If we get here without crash, fragmentation is handled
    ASSERT_TRUE(true);
}

TEST_CASE(slab_alloc_tracking) {
    auto& alloc = SlabAllocator::instance();
    alloc.track_allocations(true);
    alloc.reset_stats();

    void* p1 = alloc.allocate(16);
    void* p2 = alloc.allocate(16);
    auto idx = size_class_index(16);
    ASSERT_EQ(alloc.stats(idx).alloc_count.load(), 2u);
    ASSERT_EQ(alloc.stats(idx).active_count.load(), 2u);

    alloc.deallocate(p1, 16);
    ASSERT_EQ(alloc.stats(idx).free_count.load(), 1u);
    ASSERT_EQ(alloc.stats(idx).active_count.load(), 1u);

    alloc.deallocate(p2, 16);
}

TEST_CASE(slab_alloc_thread_safety) {
    auto& alloc = SlabAllocator::instance();
    constexpr int N_THREADS = 8;
    constexpr int N_ALLOCS = 1000;
    std::vector<std::thread> threads;

    for (int t = 0; t < N_THREADS; t++) {
        threads.emplace_back([&]() {
            std::vector<void*> ptrs;
            for (int i = 0; i < N_ALLOCS; i++) {
                void* p = alloc.allocate(128);
                std::memset(p, 0, 128);
                ptrs.push_back(p);
            }
            for (auto* p : ptrs) {
                alloc.deallocate(p, 128);
            }
        });
    }

    for (auto& t : threads) t.join();
    ASSERT_TRUE(true); // Survived without crash
}

// ─── Size Class Tests ───────────────────────────────────────────────

TEST_CASE(size_class_lookup) {
    ASSERT_EQ(size_class_index(1), 0u);   // → 8
    ASSERT_EQ(size_class_index(8), 0u);   // → 8
    ASSERT_EQ(size_class_index(9), 1u);   // → 16
    ASSERT_EQ(size_class_index(16), 1u);  // → 16
    ASSERT_EQ(size_class_index(33), 3u);  // → 64
    ASSERT_EQ(size_class_index(512), 6u); // → 512
    ASSERT_EQ(size_class_index(513), NUM_SIZE_CLASSES); // Too large
}

// ─── Arena Allocator Tests ──────────────────────────────────────────

TEST_CASE(arena_basic_alloc) {
    ArenaAllocator arena(4096);
    void* p = arena.alloc(100);
    ASSERT_TRUE(p != nullptr);
    ASSERT_GT(arena.bytes_used(), 0u);
}

TEST_CASE(arena_alignment) {
    ArenaAllocator arena(4096);
    void* p1 = arena.alloc(7, 16);
    ASSERT_EQ(reinterpret_cast<uintptr_t>(p1) % 16, 0u);
    void* p2 = arena.alloc(3, 32);
    ASSERT_EQ(reinterpret_cast<uintptr_t>(p2) % 32, 0u);
}

TEST_CASE(arena_reset) {
    ArenaAllocator arena(4096);
    arena.alloc(1000);
    arena.alloc(1000);
    size_t used_before = arena.bytes_used();
    ASSERT_GT(used_before, 0u);

    arena.reset();
    ASSERT_EQ(arena.bytes_used(), 0u);

    // Can still allocate after reset
    void* p = arena.alloc(500);
    ASSERT_TRUE(p != nullptr);
}

TEST_CASE(arena_large_alloc) {
    ArenaAllocator arena(1024);
    // Allocate more than chunk size
    void* p = arena.alloc(2048);
    ASSERT_TRUE(p != nullptr);
}

TEST_CASE(arena_many_allocs) {
    ArenaAllocator arena(4096);
    for (int i = 0; i < 1000; i++) {
        void* p = arena.alloc(10);
        ASSERT_TRUE(p != nullptr);
        std::memset(p, 0xFF, 10);
    }
    ASSERT_GT(arena.total_allocated(), 0u);
}

TEST_CASE(arena_typed_alloc) {
    ArenaAllocator arena(4096);
    int* p = arena.alloc_object<int>(42);
    ASSERT_TRUE(p != nullptr);
    ASSERT_EQ(*p, 42);

    struct Point { double x, y; };
    auto* pt = arena.alloc_object<Point>(Point{1.0, 2.0});
    ASSERT_NEAR(pt->x, 1.0, 0.001);
    ASSERT_NEAR(pt->y, 2.0, 0.001);
}

// ─── Main ───────────────────────────────────────────────────────────

int main() {
    return run_all_tests("Allocator");
}
