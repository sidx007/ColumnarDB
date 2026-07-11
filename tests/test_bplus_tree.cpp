/// @file test_bplus_tree.cpp
/// @brief Tests for B+ tree index.

#include "test_framework.hpp"
#include "index/bplus_tree.hpp"
#include <thread>
#include <vector>
#include <algorithm>
#include <random>

using namespace columnardb;
using namespace columnardb::test;

TEST_CASE(bptree_empty) {
    BPlusTree<int32_t> tree;
    ASSERT_TRUE(tree.empty());
    ASSERT_EQ(tree.size(), 0u);
    ASSERT_FALSE(tree.lookup(42).has_value());
}

TEST_CASE(bptree_single_insert) {
    BPlusTree<int32_t> tree;
    tree.insert(42, 100);
    ASSERT_EQ(tree.size(), 1u);
    ASSERT_FALSE(tree.empty());
    auto val = tree.lookup(42);
    ASSERT_TRUE(val.has_value());
    ASSERT_EQ(*val, 100u);
}

TEST_CASE(bptree_many_inserts) {
    BPlusTree<int32_t> tree;
    for (int32_t i = 0; i < 100000; i++) {
        tree.insert(i, static_cast<uint64_t>(i * 10));
    }
    ASSERT_EQ(tree.size(), 100000u);
    ASSERT_GT(tree.height(), 1u); // Must have multiple levels
    ASSERT_GT(tree.node_count(), 1u);
}

TEST_CASE(bptree_point_lookup) {
    BPlusTree<int32_t> tree;
    for (int32_t i = 0; i < 1000; i++) {
        tree.insert(i, static_cast<uint64_t>(i));
    }

    // Lookup every inserted key
    for (int32_t i = 0; i < 1000; i++) {
        auto val = tree.lookup(i);
        ASSERT_TRUE(val.has_value());
        ASSERT_EQ(*val, static_cast<uint64_t>(i));
    }

    // Lookup missing key
    ASSERT_FALSE(tree.lookup(9999).has_value());
}

TEST_CASE(bptree_range_scan) {
    BPlusTree<int32_t> tree;
    for (int32_t i = 0; i < 1000; i++) {
        tree.insert(i, static_cast<uint64_t>(i));
    }

    auto result = tree.range_scan(100, 199);
    ASSERT_EQ(result.size(), 100u);
    for (size_t i = 0; i < result.size(); i++) {
        ASSERT_EQ(result[i], 100u + i);
    }
}

TEST_CASE(bptree_range_scan_edges) {
    BPlusTree<int32_t> tree;
    for (int32_t i = 0; i < 100; i++) {
        tree.insert(i * 2, static_cast<uint64_t>(i)); // Even numbers only
    }

    auto result = tree.range_scan(3, 9);
    // Should include: 4, 6, 8
    ASSERT_EQ(result.size(), 3u);
}

TEST_CASE(bptree_random_order) {
    BPlusTree<int32_t> tree;
    std::vector<int32_t> keys(10000);
    for (int32_t i = 0; i < 10000; i++) keys[i] = i;

    std::mt19937 rng(42);
    std::shuffle(keys.begin(), keys.end(), rng);

    for (auto key : keys) {
        tree.insert(key, static_cast<uint64_t>(key));
    }

    // All keys should be findable
    for (int32_t i = 0; i < 10000; i++) {
        auto val = tree.lookup(i);
        ASSERT_TRUE(val.has_value());
        ASSERT_EQ(*val, static_cast<uint64_t>(i));
    }
}

TEST_CASE(bptree_string_keys) {
    BPlusTree<std::string> tree;
    tree.insert("apple", 1);
    tree.insert("banana", 2);
    tree.insert("cherry", 3);
    tree.insert("date", 4);

    ASSERT_EQ(*tree.lookup("banana"), 2u);
    ASSERT_FALSE(tree.lookup("fig").has_value());

    auto range = tree.range_scan("banana", "date");
    ASSERT_EQ(range.size(), 3u); // banana, cherry, date
}

TEST_CASE(bptree_fill_factor) {
    BPlusTree<int32_t> tree;
    for (int32_t i = 0; i < 10000; i++) {
        tree.insert(i, static_cast<uint64_t>(i));
    }
    double ff = tree.fill_factor();
    ASSERT_GT(ff, 0.3); // Should have reasonable fill factor
    ASSERT_LE(ff, 1.0);
}

TEST_CASE(bptree_concurrent_inserts) {
    BPlusTree<int32_t> tree;
    constexpr int N_THREADS = 4;
    constexpr int N_PER_THREAD = 10000;
    std::vector<std::thread> threads;

    for (int t = 0; t < N_THREADS; t++) {
        threads.emplace_back([&tree, t]() {
            for (int i = 0; i < N_PER_THREAD; i++) {
                int32_t key = t * N_PER_THREAD + i;
                tree.insert(key, static_cast<uint64_t>(key));
            }
        });
    }
    for (auto& t : threads) t.join();

    ASSERT_EQ(tree.size(), static_cast<size_t>(N_THREADS * N_PER_THREAD));

    // Verify all keys present
    for (int32_t i = 0; i < N_THREADS * N_PER_THREAD; i++) {
        auto val = tree.lookup(i);
        ASSERT_TRUE(val.has_value());
    }
}

TEST_CASE(bptree_clear) {
    BPlusTree<int32_t> tree;
    for (int32_t i = 0; i < 100; i++) tree.insert(i, static_cast<uint64_t>(i));
    ASSERT_EQ(tree.size(), 100u);
    tree.clear();
    ASSERT_TRUE(tree.empty());
    ASSERT_EQ(tree.size(), 0u);
}

TEST_CASE(bptree_bulk_assertions) {
    BPlusTree<int32_t> tree;
    constexpr int N = 20000;
    for (int32_t i = 0; i < N; i++) {
        tree.insert(i, static_cast<uint64_t>(i));
    }
    for (int32_t i = 0; i < N; i++) {
        auto val = tree.lookup(i);
        ASSERT_TRUE(val.has_value());
        ASSERT_EQ(*val, static_cast<uint64_t>(i));
    }
}

int main() {
    return run_all_tests("B+ Tree");
}
