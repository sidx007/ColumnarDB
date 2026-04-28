/// @file bench_scan.cpp
/// @brief Benchmark: SIMD vs scalar scan throughput.

#include "simd/scan_kernels.hpp"
#include "simd/simd_utils.hpp"
#include <chrono>
#include <cstdio>
#include <vector>
#include <cstdlib>
#include <algorithm>

using namespace columnardb::simd;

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
    constexpr size_t N = 10000000; // 10M rows
    std::vector<int32_t> data(N);
    for (size_t i = 0; i < N; i++) {
        data[i] = static_cast<int32_t>(i % 1000);
    }

    size_t words = (N + 63) / 64;
    std::vector<uint64_t> bitmap(words, 0);
    double data_gb = static_cast<double>(N * sizeof(int32_t)) / (1024.0 * 1024.0 * 1024.0);

    // ─── Equality Scan ──────────────────────────────────────────
    std::printf("\nbench_scan — int32 equality scan, %zuM rows\n\n", N / 1000000);

    double simd_eq_ms = measure_ms([&]() {
        scan_eq_int32(data.data(), N, 42, bitmap.data());
    });

    double scalar_eq_ms = measure_ms([&]() {
        scan_eq_int32_scalar(data.data(), N, 42, bitmap.data());
    });

    double simd_gbps = data_gb / (simd_eq_ms / 1000.0);
    double scalar_gbps = data_gb / (scalar_eq_ms / 1000.0);
    double speedup = scalar_eq_ms / simd_eq_ms;

    std::printf("  %-16s %zuM rows in %6.2f ms → %5.1f GB/s\n",
                "SIMD/AVX2:", N / 1000000, simd_eq_ms, simd_gbps);
    std::printf("  %-16s %zuM rows in %6.2f ms → %5.1f GB/s\n",
                "Scalar:", N / 1000000, scalar_eq_ms, scalar_gbps);
    std::printf("  Speedup: %.1fx\n\n", speedup);

    // ─── Range Scan ─────────────────────────────────────────────
    std::printf("bench_scan — int32 range scan [100, 200], %zuM rows\n\n", N / 1000000);

    double simd_range_ms = measure_ms([&]() {
        scan_range_int32(data.data(), N, 100, 200, bitmap.data());
    });

    double scalar_range_ms = measure_ms([&]() {
        scan_range_int32_scalar(data.data(), N, 100, 200, bitmap.data());
    });

    simd_gbps = data_gb / (simd_range_ms / 1000.0);
    scalar_gbps = data_gb / (scalar_range_ms / 1000.0);
    speedup = scalar_range_ms / simd_range_ms;

    std::printf("  %-16s %zuM rows in %6.2f ms → %5.1f GB/s\n",
                "SIMD/AVX2:", N / 1000000, simd_range_ms, simd_gbps);
    std::printf("  %-16s %zuM rows in %6.2f ms → %5.1f GB/s\n",
                "Scalar:", N / 1000000, scalar_range_ms, scalar_gbps);
    std::printf("  Speedup: %.1fx\n\n", speedup);

    // ─── Bitmap AND ─────────────────────────────────────────────
    std::printf("bench_scan — bitmap AND, %zu words\n\n", words);

    std::vector<uint64_t> a(words, 0xDEADBEEFCAFEBABEULL);
    std::vector<uint64_t> b(words, 0x0123456789ABCDEFULL);
    std::vector<uint64_t> out(words, 0);

    double bitmap_ms = measure_ms([&]() {
        bitmap_and(a.data(), b.data(), out.data(), words);
    });

    double bitmap_gb = static_cast<double>(words * sizeof(uint64_t) * 3) / (1024.0 * 1024.0 * 1024.0);
    double bitmap_gbps = bitmap_gb / (bitmap_ms / 1000.0);

    std::printf("  %-16s %6.2f ms → %5.1f GB/s\n\n",
                "bitmap_and:", bitmap_ms, bitmap_gbps);

    return 0;
}
