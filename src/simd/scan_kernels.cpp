/// @file scan_kernels.cpp
/// @brief AVX2-vectorized scan/filter/aggregate kernels with scalar fallbacks.
///
/// Target throughput: 10–15 GB/s for scan_eq_int32 on a modern CPU with AVX2.

#include "simd/scan_kernels.hpp"
#include "simd/simd_utils.hpp"
#include <cstring>

namespace columnardb {
namespace simd {

// ═══════════════════════════════════════════════════════════════════
// Scalar reference implementations
// ═══════════════════════════════════════════════════════════════════

void scan_eq_int32_scalar(const int32_t* col, size_t n, int32_t value, uint64_t* result_bitmap) {
    size_t words = (n + 63) / 64;
    std::memset(result_bitmap, 0, words * sizeof(uint64_t));
    for (size_t i = 0; i < n; i++) {
        if (col[i] == value) {
            bitmap_set(result_bitmap, i);
        }
    }
}

void scan_range_int32_scalar(const int32_t* col, size_t n, int32_t lo, int32_t hi, uint64_t* result_bitmap) {
    size_t words = (n + 63) / 64;
    std::memset(result_bitmap, 0, words * sizeof(uint64_t));
    for (size_t i = 0; i < n; i++) {
        if (col[i] >= lo && col[i] <= hi) {
            bitmap_set(result_bitmap, i);
        }
    }
}

// ═══════════════════════════════════════════════════════════════════
// SIMD implementations
// ═══════════════════════════════════════════════════════════════════

#ifdef COLUMNARDB_HAS_AVX2

void scan_eq_int32(const int32_t* col, size_t n, int32_t value, uint64_t* result_bitmap) {
    size_t words = (n + 63) / 64;
    std::memset(result_bitmap, 0, words * sizeof(uint64_t));

    __m256i val_vec = _mm256_set1_epi32(value);
    size_t i = 0;

    // Process 8 int32s at a time (one AVX2 register)
    for (; i + 8 <= n; i += 8) {
        __m256i data = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(col + i));
        __m256i cmp = _mm256_cmpeq_epi32(data, val_vec);
        int mask = _mm256_movemask_epi8(cmp);

        // Convert byte mask to bit mask (8 elements → 8 bits)
        // Each matching element produces 4 set bytes in the mask
        uint8_t bits = 0;
        for (int j = 0; j < 8; j++) {
            if (mask & (0xF << (j * 4))) {
                bits |= (1 << j);
            }
        }

        // Set bits in the result bitmap
        size_t word_idx = i / 64;
        size_t bit_offset = i % 64;
        result_bitmap[word_idx] |= (uint64_t(bits) << bit_offset);

        // Handle spanning across a word boundary
        if (bit_offset > 56) {
            result_bitmap[word_idx + 1] |= (uint64_t(bits) >> (64 - bit_offset));
        }
    }

    // Scalar tail
    for (; i < n; i++) {
        if (col[i] == value) {
            bitmap_set(result_bitmap, i);
        }
    }
}

void scan_range_int32(const int32_t* col, size_t n, int32_t lo, int32_t hi, uint64_t* result_bitmap) {
    size_t words = (n + 63) / 64;
    std::memset(result_bitmap, 0, words * sizeof(uint64_t));

    __m256i lo_vec = _mm256_set1_epi32(lo);
    __m256i hi_vec = _mm256_set1_epi32(hi);
    size_t i = 0;

    for (; i + 8 <= n; i += 8) {
        __m256i data = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(col + i));

        // For signed comparison: col[i] >= lo AND col[i] <= hi
        // Use: NOT(col < lo) AND NOT(col > hi)
        // _mm256_cmpgt_epi32(a, b) => a > b
        __m256i ge_lo = _mm256_or_si256(
            _mm256_cmpgt_epi32(data, lo_vec),
            _mm256_cmpeq_epi32(data, lo_vec)
        );
        __m256i le_hi = _mm256_or_si256(
            _mm256_cmpgt_epi32(hi_vec, data),
            _mm256_cmpeq_epi32(data, hi_vec)
        );
        __m256i result = _mm256_and_si256(ge_lo, le_hi);
        int mask = _mm256_movemask_epi8(result);

        uint8_t bits = 0;
        for (int j = 0; j < 8; j++) {
            if (mask & (0xF << (j * 4))) {
                bits |= (1 << j);
            }
        }

        size_t word_idx = i / 64;
        size_t bit_offset = i % 64;
        result_bitmap[word_idx] |= (uint64_t(bits) << bit_offset);
        if (bit_offset > 56) {
            result_bitmap[word_idx + 1] |= (uint64_t(bits) >> (64 - bit_offset));
        }
    }

    // Scalar tail
    for (; i < n; i++) {
        if (col[i] >= lo && col[i] <= hi) {
            bitmap_set(result_bitmap, i);
        }
    }
}

void scan_gt_int32(const int32_t* col, size_t n, int32_t value, uint64_t* result_bitmap) {
    size_t words = (n + 63) / 64;
    std::memset(result_bitmap, 0, words * sizeof(uint64_t));

    __m256i val_vec = _mm256_set1_epi32(value);
    size_t i = 0;

    for (; i + 8 <= n; i += 8) {
        __m256i data = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(col + i));
        __m256i cmp = _mm256_cmpgt_epi32(data, val_vec);
        int mask = _mm256_movemask_epi8(cmp);

        uint8_t bits = 0;
        for (int j = 0; j < 8; j++) {
            if (mask & (0xF << (j * 4))) {
                bits |= (1 << j);
            }
        }

        size_t word_idx = i / 64;
        size_t bit_offset = i % 64;
        result_bitmap[word_idx] |= (uint64_t(bits) << bit_offset);
        if (bit_offset > 56) {
            result_bitmap[word_idx + 1] |= (uint64_t(bits) >> (64 - bit_offset));
        }
    }

    for (; i < n; i++) {
        if (col[i] > value) {
            bitmap_set(result_bitmap, i);
        }
    }
}

void scan_lt_int32(const int32_t* col, size_t n, int32_t value, uint64_t* result_bitmap) {
    size_t words = (n + 63) / 64;
    std::memset(result_bitmap, 0, words * sizeof(uint64_t));

    __m256i val_vec = _mm256_set1_epi32(value);
    size_t i = 0;

    for (; i + 8 <= n; i += 8) {
        __m256i data = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(col + i));
        // col < value  ==>  value > col
        __m256i cmp = _mm256_cmpgt_epi32(val_vec, data);
        int mask = _mm256_movemask_epi8(cmp);

        uint8_t bits = 0;
        for (int j = 0; j < 8; j++) {
            if (mask & (0xF << (j * 4))) {
                bits |= (1 << j);
            }
        }

        size_t word_idx = i / 64;
        size_t bit_offset = i % 64;
        result_bitmap[word_idx] |= (uint64_t(bits) << bit_offset);
        if (bit_offset > 56) {
            result_bitmap[word_idx + 1] |= (uint64_t(bits) >> (64 - bit_offset));
        }
    }

    for (; i < n; i++) {
        if (col[i] < value) {
            bitmap_set(result_bitmap, i);
        }
    }
}

#else // Scalar fallbacks

void scan_eq_int32(const int32_t* col, size_t n, int32_t value, uint64_t* result_bitmap) {
    scan_eq_int32_scalar(col, n, value, result_bitmap);
}

void scan_range_int32(const int32_t* col, size_t n, int32_t lo, int32_t hi, uint64_t* result_bitmap) {
    scan_range_int32_scalar(col, n, lo, hi, result_bitmap);
}

void scan_gt_int32(const int32_t* col, size_t n, int32_t value, uint64_t* result_bitmap) {
    size_t words = (n + 63) / 64;
    std::memset(result_bitmap, 0, words * sizeof(uint64_t));
    for (size_t i = 0; i < n; i++) {
        if (col[i] > value) bitmap_set(result_bitmap, i);
    }
}

void scan_lt_int32(const int32_t* col, size_t n, int32_t value, uint64_t* result_bitmap) {
    size_t words = (n + 63) / 64;
    std::memset(result_bitmap, 0, words * sizeof(uint64_t));
    for (size_t i = 0; i < n; i++) {
        if (col[i] < value) bitmap_set(result_bitmap, i);
    }
}

#endif // COLUMNARDB_HAS_AVX2

// ═══════════════════════════════════════════════════════════════════
// Aggregate kernels (always use SIMD where available)
// ═══════════════════════════════════════════════════════════════════

void agg_sum_int64(const int64_t* col, size_t n, const uint64_t* valid_bitmap,
                   int64_t& out_sum, uint64_t& out_count)
{
    int64_t sum = 0;
    uint64_t count = 0;

#ifdef COLUMNARDB_HAS_AVX2
    // Process 4 int64s at a time
    __m256i sum_vec = _mm256_setzero_si256();
    size_t i = 0;

    if (valid_bitmap) {
        for (; i + 4 <= n; i += 4) {
            // Check validity
            bool valid[4];
            for (int j = 0; j < 4; j++) {
                valid[j] = bitmap_test(valid_bitmap, i + j);
            }
            __m256i data = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(col + i));
            // Create mask from validity
            int64_t mask_vals[4];
            for (int j = 0; j < 4; j++) {
                mask_vals[j] = valid[j] ? -1LL : 0LL;
                if (valid[j]) count++;
            }
            __m256i mask = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(mask_vals));
            __m256i masked = _mm256_and_si256(data, mask);
            sum_vec = _mm256_add_epi64(sum_vec, masked);
        }

        // Horizontal sum of sum_vec
        int64_t temp[4];
        _mm256_storeu_si256(reinterpret_cast<__m256i*>(temp), sum_vec);
        sum = temp[0] + temp[1] + temp[2] + temp[3];

        // Scalar tail
        for (; i < n; i++) {
            if (bitmap_test(valid_bitmap, i)) {
                sum += col[i];
                count++;
            }
        }
    } else {
        for (; i + 4 <= n; i += 4) {
            __m256i data = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(col + i));
            sum_vec = _mm256_add_epi64(sum_vec, data);
        }
        int64_t temp[4];
        _mm256_storeu_si256(reinterpret_cast<__m256i*>(temp), sum_vec);
        sum = temp[0] + temp[1] + temp[2] + temp[3];
        count = i;
        for (; i < n; i++) {
            sum += col[i];
            count++;
        }
    }
#else
    if (valid_bitmap) {
        for (size_t i = 0; i < n; i++) {
            if (bitmap_test(valid_bitmap, i)) {
                sum += col[i];
                count++;
            }
        }
    } else {
        for (size_t i = 0; i < n; i++) {
            sum += col[i];
        }
        count = n;
    }
#endif

    out_sum = sum;
    out_count = count;
}

void agg_sum_int32(const int32_t* col, size_t n, const uint64_t* valid_bitmap,
                   int64_t& out_sum, uint64_t& out_count)
{
    int64_t sum = 0;
    uint64_t count = 0;
    for (size_t i = 0; i < n; i++) {
        if (!valid_bitmap || bitmap_test(valid_bitmap, i)) {
            sum += col[i];
            count++;
        }
    }
    out_sum = sum;
    out_count = count;
}

void agg_sum_double(const double* col, size_t n, const uint64_t* valid_bitmap,
                    double& out_sum, uint64_t& out_count)
{
    double sum = 0.0;
    uint64_t count = 0;
    for (size_t i = 0; i < n; i++) {
        if (!valid_bitmap || bitmap_test(valid_bitmap, i)) {
            sum += col[i];
            count++;
        }
    }
    out_sum = sum;
    out_count = count;
}

// ═══════════════════════════════════════════════════════════════════
// Bitmap operations
// ═══════════════════════════════════════════════════════════════════

void bitmap_and(const uint64_t* a, const uint64_t* b, uint64_t* out, size_t words) {
#ifdef COLUMNARDB_HAS_AVX2
    size_t i = 0;
    for (; i + 4 <= words; i += 4) {
        __m256i va = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(a + i));
        __m256i vb = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(b + i));
        _mm256_storeu_si256(reinterpret_cast<__m256i*>(out + i), _mm256_and_si256(va, vb));
    }
    for (; i < words; i++) {
        out[i] = a[i] & b[i];
    }
#else
    for (size_t i = 0; i < words; i++) {
        out[i] = a[i] & b[i];
    }
#endif
}

void bitmap_or(const uint64_t* a, const uint64_t* b, uint64_t* out, size_t words) {
#ifdef COLUMNARDB_HAS_AVX2
    size_t i = 0;
    for (; i + 4 <= words; i += 4) {
        __m256i va = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(a + i));
        __m256i vb = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(b + i));
        _mm256_storeu_si256(reinterpret_cast<__m256i*>(out + i), _mm256_or_si256(va, vb));
    }
    for (; i < words; i++) {
        out[i] = a[i] | b[i];
    }
#else
    for (size_t i = 0; i < words; i++) {
        out[i] = a[i] | b[i];
    }
#endif
}

void bitmap_not(const uint64_t* a, uint64_t* out, size_t words) {
    for (size_t i = 0; i < words; i++) {
        out[i] = ~a[i];
    }
}

uint64_t bitmap_count(const uint64_t* bitmap, size_t words) {
    uint64_t total = 0;
    for (size_t i = 0; i < words; i++) {
        total += bitmap_popcount(bitmap[i]);
    }
    return total;
}

} // namespace simd
} // namespace columnardb
