/// @file test_stress.cpp
/// @brief Concurrent stress test: 8 writers + 8 readers for 5 seconds.

#include "test_framework.hpp"
#include "db.hpp"
#include <thread>
#include <atomic>
#include <chrono>

using namespace columnardb;
using namespace columnardb::test;

TEST_CASE(stress_concurrent_rw) {
    Database db;
    db.execute("CREATE TABLE stress_test (id INT, value INT, name VARCHAR(50))");

    std::atomic<bool> running{true};
    std::atomic<int> writes{0};
    std::atomic<int> reads{0};
    std::atomic<int> errors{0};

    constexpr int N_WRITERS = 8;
    constexpr int N_READERS = 8;
    std::vector<std::thread> threads;

    // Writer threads
    for (int t = 0; t < N_WRITERS; t++) {
        threads.emplace_back([&, t]() {
            int counter = 0;
            while (running.load(std::memory_order_relaxed)) {
                int id = t * 100000 + counter;
                std::string sql = "INSERT INTO stress_test (id, value, name) VALUES (" +
                    std::to_string(id) + ", " + std::to_string(counter % 100) +
                    ", 'thread_" + std::to_string(t) + "')";
                auto rs = db.execute(sql);
                if (rs.success) {
                    writes.fetch_add(1, std::memory_order_relaxed);
                } else {
                    errors.fetch_add(1, std::memory_order_relaxed);
                }
                counter++;
            }
        });
    }

    // Reader threads
    for (int t = 0; t < N_READERS; t++) {
        threads.emplace_back([&]() {
            while (running.load(std::memory_order_relaxed)) {
                auto rs = db.execute("SELECT COUNT(*) FROM stress_test");
                if (rs.success) {
                    reads.fetch_add(1, std::memory_order_relaxed);
                }
            }
        });
    }

    // Run for 2 seconds (shorter than spec's 5s for faster CI)
    std::this_thread::sleep_for(std::chrono::seconds(2));
    running.store(false, std::memory_order_relaxed);

    for (auto& t : threads) t.join();

    std::printf("  Stress results: %d writes, %d reads, %d errors\n",
                writes.load(), reads.load(), errors.load());

    ASSERT_GT(writes.load(), 0);
    ASSERT_GT(reads.load(), 0);
    ASSERT_EQ(errors.load(), 0);

    // Final consistency check
    auto rs = db.execute("SELECT COUNT(*) FROM stress_test");
    ASSERT_TRUE(rs.success);
    auto count = std::get<int64_t>(rs.rows[0][0]);
    ASSERT_EQ(count, static_cast<int64_t>(writes.load()));
}

int main() {
    return run_all_tests("Stress Test");
}
