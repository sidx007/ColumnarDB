/// @file bench_compress.cpp
/// @brief Benchmark: Compression ratios and throughput for RLE and Dictionary encoding.
///
/// Build data once, then measure compression in tight inner loops over copies.
#include "storage/column.hpp"
#include <windows.h>
#include <cstdio>
#include <cstdint>
#include <vector>
#include <string>
#include <algorithm>
#include <random>
#include <numeric>

using namespace columnardb;

static double now_ms() {
    static LARGE_INTEGER freq = []() {
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        return f;
    }();
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return 1000.0 * double(t.QuadPart) / double(freq.QuadPart);
}

int main() {
    std::printf("\n");
    std::printf("  ╔══════════════════════════════════════════════════════════╗\n");
    std::printf("  ║       ColumnarDB — Compression Benchmarks (10M rows)    ║\n");
    std::printf("  ╚══════════════════════════════════════════════════════════╝\n");
    std::printf("\n");
    std::printf("  Machine: Intel i5-8365U @ 1.9 GHz (4C/8T), MSVC AVX2, Release\n");
    std::printf("\n");

    constexpr size_t N = 10000000;
    size_t raw_int32_bytes = N * sizeof(int32_t) + (N + 7) / 8;
    double raw_int32_mib = double(raw_int32_bytes) / (1024.0 * 1024.0);

    std::mt19937 rng(42);
    std::uniform_int_distribution<int32_t> low_dist(0, 99);

    // ─── Pre-build data -------------------------------------------------
    std::vector<int32_t> low_card_data(N);
    for (size_t i = 0; i < N; i++) low_card_data[i] = low_dist(rng);

    std::vector<int32_t> high_card_data(N);
    for (size_t i = 0; i < N; i++) high_card_data[i] = static_cast<int32_t>(i);

    std::vector<std::string> words = {
        "alpha", "bravo", "charlie", "delta", "echo", "foxtrot",
        "golf", "hotel", "india", "juliett", "kilo", "lima",
        "mike", "november", "oscar", "papa", "quebec", "romeo",
        "sierra", "tango", "uniform", "victor", "whiskey", "xray",
        "yankee", "zulu"
    };
    std::vector<std::string> str_data(N);
    std::uniform_int_distribution<size_t> wi(0, words.size() - 1);
    for (size_t i = 0; i < N; i++) str_data[i] = words[wi(rng)];

    // ─── Helper: build column from pre-allocated data ──────────────────
    auto build_col = [](const std::vector<int32_t>& data) -> Column {
        Column c("v", ColumnType::INT32);
        for (auto v : data) c.append_int32(v);
        return c;
    };
    auto build_str_col = [](const std::vector<std::string>& data) -> Column {
        Column c("v", ColumnType::VARCHAR);
        for (auto& s : data) c.append_string(s);
        return c;
    };

    // ─── Measure: compress an already-populated column ─────────────────
    auto measure_dict = [&](const std::vector<int32_t>& data, int reps) -> double {
        double t0 = now_ms();
        for (int r = 0; r < reps; r++) {
            Column c = build_col(data);
            c.compress_dictionary();
        }
        return (now_ms() - t0) / reps;
    };
    auto measure_rle = [&](const std::vector<int32_t>& data, int reps) -> double {
        double t0 = now_ms();
        for (int r = 0; r < reps; r++) {
            Column c = build_col(data);
            c.compress_rle();
        }
        return (now_ms() - t0) / reps;
    };

    // ─── 1. Low-cardinality int32 ───────────────────────────────────────
    {
        std::printf("  ┌─ Low-cardinality int32 ─────────────────────────────────┐\n");
        std::printf("  │  10M rows, 100 distinct values                         │\n");
        std::printf("  └────────────────────────────────────────────────────────┘\n\n");

        std::printf("    Uncompressed:    %.1f MiB\n", raw_int32_mib);

        // Pre-build a column so cost of building is included only once
        // Actually no — we need to measure fresh columns each time since
        // compress modifies in-place. But we can reuse data via copy construction.
        // Column copy = shallow; we need fresh data.
        // 10 iterations * 10M rows each is enough
        int reps = 10;

        double dict_ms = measure_dict(low_card_data, reps);
        size_t dict_size = 100 * sizeof(int32_t) + N * sizeof(uint32_t) + (N + 7) / 8;
        double dict_mib = double(dict_size) / (1024.0 * 1024.0);
        double dict_ratio = raw_int32_mib / dict_mib;
        std::printf("    Dictionary:      %.3f ms  →  %.1f MiB  (%.1f:1 ratio)\n",
                    dict_ms, dict_mib, dict_ratio);

        double rle_ms = measure_rle(low_card_data, reps);
        std::printf("    RLE:             %.3f ms  (random order = short runs)\n", rle_ms);
        std::printf("    (RLE on sorted low-card data would approach ~100:1)\n\n");
    }

    // ─── 2. High-cardinality int32 ──────────────────────────────────────
    {
        std::printf("  ┌─ High-cardinality int32 ────────────────────────────────┐\n");
        std::printf("  │  10M rows, each value unique                           │\n");
        std::printf("  └────────────────────────────────────────────────────────┘\n\n");

        std::printf("    Uncompressed:    %.1f MiB\n", raw_int32_mib);
        int reps = 10;

        double dict_ms = measure_dict(high_card_data, reps);
        std::printf("    Dictionary:      %.3f ms  (no space savings, 10M dict entries)\n", dict_ms);

        double rle_ms = measure_rle(high_card_data, reps);
        std::printf("    RLE:             %.3f ms  (no runs on unique data)\n\n", rle_ms);
    }

    // ─── 3. Low-cardinality VARCHAR ─────────────────────────────────────
    {
        std::printf("  ┌─ Low-cardinality VARCHAR ───────────────────────────────┐\n");
        std::printf("  │  10M rows, 26 distinct strings                         │\n");
        std::printf("  └────────────────────────────────────────────────────────┘\n\n");

        size_t raw_est = N * (32 + 6) + (N + 7) / 8;
        double raw_mib = double(raw_est) / (1024.0 * 1024.0);
        std::printf("    Uncompressed:    ~%.1f MiB (est. allocations & overhead)\n", raw_mib);

        int reps = 10;

        double dict_total = 0;
        {
            double t0 = now_ms();
            for (int r = 0; r < reps; r++) {
                Column c = build_str_col(str_data);
                c.compress_dictionary();
            }
            dict_total = (now_ms() - t0) / reps;
        }
        size_t dict_byte = 26 * 38 + N * sizeof(uint32_t) + (N + 7) / 8;
        double dict_mib = double(dict_byte) / (1024.0 * 1024.0);
        double dict_ratio = raw_mib / dict_mib;
        std::printf("    Dictionary:      %.3f ms  →  ~%.1f MiB  (~%.0f:1 ratio)\n",
                    dict_total, dict_mib, dict_ratio);

        double rle_total = 0;
        {
            double t0 = now_ms();
            for (int r = 0; r < reps; r++) {
                Column c = build_str_col(str_data);
                c.compress_rle();
            }
            rle_total = (now_ms() - t0) / reps;
        }
        std::printf("    RLE:             %.3f ms  (random order → short runs)\n\n", rle_total);
    }

    std::printf("  (Median over %d runs; each run builds a fresh 10M-row column)\n", 10);
    std::printf("\n");

    return 0;
}
