/// @file bench_allocator.cpp
/// @brief Benchmark: SlabAllocator vs malloc.

#include "allocator/slab_allocator.hpp"
#include <chrono>
#include <cstdio>
#include <cstdlib>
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
    return times[runs / 2]; // median
}

int main() {
    constexpr int N = 100000;
    constexpr size_t SIZES[] = {8, 16, 32, 64, 128, 256, 512};

    std::printf("\nbench_allocator — SlabAllocator vs malloc, %d alloc/free cycles\n\n", N);
    std::printf("  %-12s %12s %12s %10s\n", "Size", "Slab (ms)", "malloc (ms)", "Speedup");
    std::printf("  %-12s %12s %12s %10s\n", "----", "---------", "----------", "-------");

    for (auto sz : SIZES) {
        auto& alloc = SlabAllocator::instance();

        double slab_ms = measure_ms([&]() {
            std::vector<void*> ptrs(N);
            for (int i = 0; i < N; i++) {
                ptrs[i] = alloc.allocate(sz);
            }
            for (int i = 0; i < N; i++) {
                alloc.deallocate(ptrs[i], sz);
            }
        });

        double malloc_ms = measure_ms([&]() {
            std::vector<void*> ptrs(N);
            for (int i = 0; i < N; i++) {
                ptrs[i] = std::malloc(sz);
            }
            for (int i = 0; i < N; i++) {
                std::free(ptrs[i]);
            }
        });

        double speedup = malloc_ms / slab_ms;
        std::printf("  %-12zu %10.2f ms %10.2f ms %8.1fx\n",
                    sz, slab_ms, malloc_ms, speedup);
    }

    std::printf("\n");
    return 0;
}
