#pragma once
/// @file scan_kernels.hpp
/// @brief AVX2-vectorized scan/filter/aggregate kernels with scalar fallbacks.

#include <cstdint>
#include <cstddef>

namespace columnardb {
namespace simd {

// ─── Scan kernels ───────────────────────────────────────────────────

/// @brief Equality scan: set result_bitmap bit where col[i] == value
void scan_eq_int32(const int32_t* col, size_t n, int32_t value, uint64_t* result_bitmap);

/// @brief Range scan: set bit where lo <= col[i] <= hi
void scan_range_int32(const int32_t* col, size_t n, int32_t lo, int32_t hi, uint64_t* result_bitmap);

/// @brief Greater-than scan: set bit where col[i] > value
void scan_gt_int32(const int32_t* col, size_t n, int32_t value, uint64_t* result_bitmap);

/// @brief Less-than scan: set bit where col[i] < value
void scan_lt_int32(const int32_t* col, size_t n, int32_t value, uint64_t* result_bitmap);

// ─── Aggregate kernels ──────────────────────────────────────────────

/// @brief Sum and count of non-null int64 values
void agg_sum_int64(const int64_t* col, size_t n, const uint64_t* valid_bitmap,
                   int64_t& out_sum, uint64_t& out_count);

/// @brief Sum of int32 values (with valid bitmap)
void agg_sum_int32(const int32_t* col, size_t n, const uint64_t* valid_bitmap,
                   int64_t& out_sum, uint64_t& out_count);

/// @brief Sum of double values (with valid bitmap)
void agg_sum_double(const double* col, size_t n, const uint64_t* valid_bitmap,
                    double& out_sum, uint64_t& out_count);

// ─── Bitmap operations ──────────────────────────────────────────────

/// @brief Bitmap AND: out[i] = a[i] & b[i]
void bitmap_and(const uint64_t* a, const uint64_t* b, uint64_t* out, size_t words);

/// @brief Bitmap OR: out[i] = a[i] | b[i]
void bitmap_or(const uint64_t* a, const uint64_t* b, uint64_t* out, size_t words);

/// @brief Bitmap NOT: out[i] = ~a[i]
void bitmap_not(const uint64_t* a, uint64_t* out, size_t words);

/// @brief Count total set bits across all words
uint64_t bitmap_count(const uint64_t* bitmap, size_t words);

// ─── Scalar reference implementations (for testing) ─────────────────

/// @brief Scalar equality scan (reference implementation)
void scan_eq_int32_scalar(const int32_t* col, size_t n, int32_t value, uint64_t* result_bitmap);

/// @brief Scalar range scan (reference implementation)
void scan_range_int32_scalar(const int32_t* col, size_t n, int32_t lo, int32_t hi, uint64_t* result_bitmap);

} // namespace simd
} // namespace columnardb
