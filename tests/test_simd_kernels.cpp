/// @file test_simd_kernels.cpp
/// @brief Tests for SIMD scan kernels.

#include "test_framework.hpp"
#include "simd/scan_kernels.hpp"
#include "simd/simd_utils.hpp"
#include <vector>
#include <cstring>

using namespace columnardb;
using namespace columnardb::test;

TEST_CASE(simd_scan_eq_basic) {
    std::vector<int32_t> data = {1, 2, 3, 2, 5, 2, 7, 8};
    std::vector<uint64_t> bitmap(1, 0);

    simd::scan_eq_int32(data.data(), data.size(), 2, bitmap.data());

    ASSERT_TRUE(simd::bitmap_test(bitmap.data(), 1));
    ASSERT_TRUE(simd::bitmap_test(bitmap.data(), 3));
    ASSERT_TRUE(simd::bitmap_test(bitmap.data(), 5));
    ASSERT_FALSE(simd::bitmap_test(bitmap.data(), 0));
    ASSERT_FALSE(simd::bitmap_test(bitmap.data(), 2));
}

TEST_CASE(simd_scan_eq_large) {
    constexpr size_t N = 10000;
    std::vector<int32_t> data(N);
    for (size_t i = 0; i < N; i++) data[i] = static_cast<int32_t>(i % 100);

    size_t words = (N + 63) / 64;
    std::vector<uint64_t> bitmap(words, 0);
    std::vector<uint64_t> ref_bitmap(words, 0);

    simd::scan_eq_int32(data.data(), N, 42, bitmap.data());
    simd::scan_eq_int32_scalar(data.data(), N, 42, ref_bitmap.data());

    // SIMD and scalar should produce identical results
    for (size_t i = 0; i < N; i++) {
        ASSERT_EQ(simd::bitmap_test(bitmap.data(), i),
                  simd::bitmap_test(ref_bitmap.data(), i));
    }
}

TEST_CASE(simd_scan_eq_not_multiple_of_8) {
    // Edge case: n not a multiple of 8
    std::vector<int32_t> data = {5, 5, 5, 5, 5}; // 5 elements
    std::vector<uint64_t> bitmap(1, 0);

    simd::scan_eq_int32(data.data(), data.size(), 5, bitmap.data());

    for (size_t i = 0; i < 5; i++) {
        ASSERT_TRUE(simd::bitmap_test(bitmap.data(), i));
    }
}

TEST_CASE(simd_scan_eq_no_matches) {
    std::vector<int32_t> data = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10};
    std::vector<uint64_t> bitmap(1, 0);

    simd::scan_eq_int32(data.data(), data.size(), 99, bitmap.data());

    for (size_t i = 0; i < data.size(); i++) {
        ASSERT_FALSE(simd::bitmap_test(bitmap.data(), i));
    }
}

TEST_CASE(simd_scan_range) {
    std::vector<int32_t> data = {1, 5, 10, 15, 20, 25, 30, 35};
    std::vector<uint64_t> bitmap(1, 0);

    simd::scan_range_int32(data.data(), data.size(), 10, 25, bitmap.data());

    ASSERT_FALSE(simd::bitmap_test(bitmap.data(), 0)); // 1
    ASSERT_FALSE(simd::bitmap_test(bitmap.data(), 1)); // 5
    ASSERT_TRUE(simd::bitmap_test(bitmap.data(), 2));  // 10
    ASSERT_TRUE(simd::bitmap_test(bitmap.data(), 3));  // 15
    ASSERT_TRUE(simd::bitmap_test(bitmap.data(), 4));  // 20
    ASSERT_TRUE(simd::bitmap_test(bitmap.data(), 5));  // 25
    ASSERT_FALSE(simd::bitmap_test(bitmap.data(), 6)); // 30
}

TEST_CASE(simd_scan_range_vs_scalar) {
    constexpr size_t N = 10000;
    std::vector<int32_t> data(N);
    for (size_t i = 0; i < N; i++) data[i] = static_cast<int32_t>(i);

    size_t words = (N + 63) / 64;
    std::vector<uint64_t> bitmap(words, 0);
    std::vector<uint64_t> ref_bitmap(words, 0);

    simd::scan_range_int32(data.data(), N, 100, 200, bitmap.data());
    simd::scan_range_int32_scalar(data.data(), N, 100, 200, ref_bitmap.data());

    for (size_t i = 0; i < N; i++) {
        ASSERT_EQ(simd::bitmap_test(bitmap.data(), i),
                  simd::bitmap_test(ref_bitmap.data(), i));
    }
}

TEST_CASE(simd_scan_gt) {
    std::vector<int32_t> data = {1, 2, 3, 4, 5, 6, 7, 8};
    std::vector<uint64_t> bitmap(1, 0);

    simd::scan_gt_int32(data.data(), data.size(), 5, bitmap.data());

    ASSERT_FALSE(simd::bitmap_test(bitmap.data(), 4)); // 5 is NOT > 5
    ASSERT_TRUE(simd::bitmap_test(bitmap.data(), 5));  // 6 > 5
    ASSERT_TRUE(simd::bitmap_test(bitmap.data(), 6));  // 7 > 5
}

TEST_CASE(simd_agg_sum_int64) {
    std::vector<int64_t> data = {10, 20, 30, 40, 50};
    // All valid (bitmap all ones)
    std::vector<uint64_t> valid(1, ~uint64_t(0));

    int64_t sum = 0;
    uint64_t count = 0;
    simd::agg_sum_int64(data.data(), data.size(), valid.data(), sum, count);

    ASSERT_EQ(sum, 150);
    ASSERT_EQ(count, 5u);
}

TEST_CASE(simd_agg_sum_with_nulls) {
    std::vector<int64_t> data = {10, 20, 30, 40, 50};
    // Only elements 0, 2, 4 are valid
    uint64_t valid_bits = 0;
    simd::bitmap_set(&valid_bits, 0);
    simd::bitmap_set(&valid_bits, 2);
    simd::bitmap_set(&valid_bits, 4);

    int64_t sum = 0;
    uint64_t count = 0;
    simd::agg_sum_int64(data.data(), data.size(), &valid_bits, sum, count);

    ASSERT_EQ(sum, 90); // 10 + 30 + 50
    ASSERT_EQ(count, 3u);
}

TEST_CASE(simd_bitmap_and) {
    uint64_t a = 0xFF00FF00ULL;
    uint64_t b = 0xF0F0F0F0ULL;
    uint64_t out = 0;
    simd::bitmap_and(&a, &b, &out, 1);
    ASSERT_EQ(out, (a & b));
}

TEST_CASE(simd_bitmap_or) {
    uint64_t a = 0xFF00FF00ULL;
    uint64_t b = 0xF0F0F0F0ULL;
    uint64_t out = 0;
    simd::bitmap_or(&a, &b, &out, 1);
    ASSERT_EQ(out, (a | b));
}

TEST_CASE(simd_bitmap_count) {
    uint64_t bitmap = 0b1010101010101010ULL;
    ASSERT_EQ(simd::bitmap_count(&bitmap, 1), 8u);
}

TEST_CASE(simd_bitmap_not) {
    uint64_t a = 0xFF00FF00ULL;
    uint64_t out = 0;
    simd::bitmap_not(&a, &out, 1);
    ASSERT_EQ(out, ~a);
}

int main() {
    return run_all_tests("SIMD Kernels");
}
