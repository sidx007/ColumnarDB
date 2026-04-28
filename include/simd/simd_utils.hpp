#pragma once
/// @file simd_utils.hpp
/// @brief Portability wrappers for SIMD intrinsics — AVX2, SSE4.2, scalar fallback.

#include <cstdint>
#include <cstddef>

// ─── SIMD detection ─────────────────────────────────────────────────
#if defined(__AVX2__) || defined(COLUMNARDB_AVX2)
    #define COLUMNARDB_HAS_AVX2 1
    #include <immintrin.h>
#elif defined(__SSE4_2__)
    #define COLUMNARDB_HAS_SSE42 1
    #include <nmmintrin.h>
#else
    #define COLUMNARDB_SCALAR_ONLY 1
#endif

namespace columnardb {
namespace simd {

/// @brief Check at runtime if AVX2 is available
inline bool has_avx2() {
#ifdef COLUMNARDB_HAS_AVX2
    return true;
#else
    return false;
#endif
}

/// @brief Check at runtime if SSE4.2 is available
inline bool has_sse42() {
#ifdef COLUMNARDB_HAS_SSE42
    return true;
#elif defined(COLUMNARDB_HAS_AVX2)
    return true;  // AVX2 implies SSE4.2
#else
    return false;
#endif
}

/// @brief Number of int32s per SIMD register
inline constexpr size_t int32_per_register() {
#ifdef COLUMNARDB_HAS_AVX2
    return 8;  // 256 bits / 32 bits
#elif defined(COLUMNARDB_HAS_SSE42)
    return 4;  // 128 bits / 32 bits
#else
    return 1;
#endif
}

/// @brief Number of int64s per SIMD register
inline constexpr size_t int64_per_register() {
#ifdef COLUMNARDB_HAS_AVX2
    return 4;  // 256 bits / 64 bits
#elif defined(COLUMNARDB_HAS_SSE42)
    return 2;
#else
    return 1;
#endif
}

/// @brief Bitmap utility: set a bit in a bitmap
inline void bitmap_set(uint64_t* bitmap, size_t idx) {
    bitmap[idx / 64] |= (uint64_t(1) << (idx % 64));
}

/// @brief Bitmap utility: test a bit in a bitmap
inline bool bitmap_test(const uint64_t* bitmap, size_t idx) {
    return (bitmap[idx / 64] & (uint64_t(1) << (idx % 64))) != 0;
}

/// @brief Bitmap utility: count set bits
inline uint64_t bitmap_popcount(uint64_t word) {
#ifdef __GNUC__
    return __builtin_popcountll(word);
#elif defined(_MSC_VER)
    return __popcnt64(word);
#else
    // Fallback
    uint64_t count = 0;
    while (word) { count += word & 1; word >>= 1; }
    return count;
#endif
}

} // namespace simd
} // namespace columnardb
