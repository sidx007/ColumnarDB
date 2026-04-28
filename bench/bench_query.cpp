/// @file bench_query.cpp
/// @brief Benchmark: End-to-end query throughput.

#include "db.hpp"
#include <chrono>
#include <cstdio>
#include <vector>
#include <algorithm>

using namespace columnardb;

template<typename Func>
double measure_ms(Func&& func, int warmup = 3, int runs = 10) {
    for (int i = 0; i < warmup; i++) func();
    std::vector<double> times;
    for (int i = 0; i < runs; i++) {
        auto t0 = std::chrono::high_resolution_clock::now();
        func();
        auto t1 = std::chrono::high_resolution_clock::now();
        times.push_back(std::chrono::duration<double, std::milli>(t1 - t0).count());
    }
    std::sort(times.begin(), times.end());
    return times[runs / 2];
}

int main() {
    Database db;

    // Setup: create table and insert rows
    db.execute("CREATE TABLE bench (id INT, category INT, value INT, name VARCHAR(50))");

    std::printf("\nbench_query — Setting up test data (100K rows)...\n");
    auto t0 = std::chrono::high_resolution_clock::now();

    // Batch insert via direct table API for speed
    auto* table = db.get_table("bench");
    for (int i = 0; i < 100000; i++) {
        table->insert_row({
            int32_t(i),
            int32_t(i % 100),
            int32_t(i * 7 % 1000),
            std::string("item_" + std::to_string(i))
        });
    }

    auto t1 = std::chrono::high_resolution_clock::now();
    double setup_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
    std::printf("  Setup: %.1f ms (%.0f rows/sec)\n\n", setup_ms, 100000.0 / (setup_ms / 1000.0));

    // ─── Full scan ──────────────────────────────────────────────
    double full_scan_ms = measure_ms([&]() {
        db.execute("SELECT id, value FROM bench");
    });
    std::printf("  %-35s %8.2f ms  (%6.0f rows/ms)\n",
                "SELECT id, value FROM bench", full_scan_ms, 100000.0 / full_scan_ms);

    // ─── Filtered scan ──────────────────────────────────────────
    double filter_ms = measure_ms([&]() {
        db.execute("SELECT id FROM bench WHERE value > 500");
    });
    std::printf("  %-35s %8.2f ms  (%6.0f rows/ms)\n",
                "SELECT ... WHERE value > 500", filter_ms, 100000.0 / filter_ms);

    // ─── COUNT(*) ───────────────────────────────────────────────
    double count_ms = measure_ms([&]() {
        db.execute("SELECT COUNT(*) FROM bench");
    });
    std::printf("  %-35s %8.2f ms  (%6.0f rows/ms)\n",
                "SELECT COUNT(*) FROM bench", count_ms, 100000.0 / count_ms);

    // ─── GROUP BY ───────────────────────────────────────────────
    double group_ms = measure_ms([&]() {
        db.execute("SELECT category, SUM(value) FROM bench GROUP BY category");
    });
    std::printf("  %-35s %8.2f ms  (%6.0f rows/ms)\n",
                "GROUP BY category, SUM(value)", group_ms, 100000.0 / group_ms);

    // ─── LIMIT ──────────────────────────────────────────────────
    double limit_ms = measure_ms([&]() {
        db.execute("SELECT id FROM bench LIMIT 100");
    });
    std::printf("  %-35s %8.2f ms\n",
                "SELECT id LIMIT 100", limit_ms);

    std::printf("\n");
    return 0;
}
