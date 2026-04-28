#pragma once
/// @file test_framework.hpp
/// @brief Minimal hand-rolled test framework — no external dependencies.

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <chrono>
#include <functional>
#include <string>
#include <vector>
#include <stdexcept>
#include <iostream>
#include <sstream>
#include <cmath>
#include <type_traits>

namespace columnardb {
namespace test {

// ─── Color helpers (ANSI) ───────────────────────────────────────────
#ifdef _WIN32
inline void enable_colors() {
    // On Windows 10+, ANSI is usually supported in modern terminals
}
#else
inline void enable_colors() {}
#endif

inline const char* color_green()  { return "\033[32m"; }
inline const char* color_red()    { return "\033[31m"; }
inline const char* color_yellow() { return "\033[33m"; }
inline const char* color_cyan()   { return "\033[36m"; }
inline const char* color_reset()  { return "\033[0m";  }

// ─── Test registry ──────────────────────────────────────────────────
struct TestCase {
    std::string name;
    std::string file;
    int line;
    std::function<void()> func;
};

/// @brief Global test registry singleton
inline std::vector<TestCase>& test_registry() {
    static std::vector<TestCase> registry;
    return registry;
}

/// @brief Register a test case
inline int register_test(const char* name, const char* file, int line, std::function<void()> func) {
    test_registry().push_back({name, file, line, std::move(func)});
    return 0;
}

// ─── Assertion counters ─────────────────────────────────────────────
inline int& assertion_pass_count() { static int n = 0; return n; }
inline int& assertion_fail_count() { static int n = 0; return n; }

// ─── Assertion exception ────────────────────────────────────────────
struct AssertionFailure : std::runtime_error {
    using std::runtime_error::runtime_error;
};

// ─── Core assertion macros ──────────────────────────────────────────

#define ASSERT_TRUE(expr) \
    do { \
        if (!(expr)) { \
            ::columnardb::test::assertion_fail_count()++; \
            std::ostringstream _ss; \
            _ss << "ASSERT_TRUE failed: " << #expr \
                << "  [" << __FILE__ << ":" << __LINE__ << "]"; \
            throw ::columnardb::test::AssertionFailure(_ss.str()); \
        } \
        ::columnardb::test::assertion_pass_count()++; \
    } while(0)

#define ASSERT_FALSE(expr) \
    do { \
        if ((expr)) { \
            ::columnardb::test::assertion_fail_count()++; \
            std::ostringstream _ss; \
            _ss << "ASSERT_FALSE failed: " << #expr \
                << "  [" << __FILE__ << ":" << __LINE__ << "]"; \
            throw ::columnardb::test::AssertionFailure(_ss.str()); \
        } \
        ::columnardb::test::assertion_pass_count()++; \
    } while(0)

// Helper to make enum types streamable
template<typename T>
auto streamable_value(const T& v) -> typename std::enable_if<std::is_enum<T>::value, int>::type {
    return static_cast<int>(v);
}
template<typename T>
auto streamable_value(const T& v) -> typename std::enable_if<!std::is_enum<T>::value, const T&>::type {
    return v;
}

#define ASSERT_EQ(a, b) \
    do { \
        auto _a = (a); auto _b = (b); \
        if (!(_a == _b)) { \
            ::columnardb::test::assertion_fail_count()++; \
            std::ostringstream _ss; \
            _ss << "ASSERT_EQ failed: " << #a << " == " << #b \
                << "  (got " << ::columnardb::test::streamable_value(_a) \
                << " vs " << ::columnardb::test::streamable_value(_b) << ")" \
                << "  [" << __FILE__ << ":" << __LINE__ << "]"; \
            throw ::columnardb::test::AssertionFailure(_ss.str()); \
        } \
        ::columnardb::test::assertion_pass_count()++; \
    } while(0)

#define ASSERT_NE(a, b) \
    do { \
        auto _a = (a); auto _b = (b); \
        if (_a == _b) { \
            ::columnardb::test::assertion_fail_count()++; \
            std::ostringstream _ss; \
            _ss << "ASSERT_NE failed: " << #a << " != " << #b \
                << "  (both " << ::columnardb::test::streamable_value(_a) << ")" \
                << "  [" << __FILE__ << ":" << __LINE__ << "]"; \
            throw ::columnardb::test::AssertionFailure(_ss.str()); \
        } \
        ::columnardb::test::assertion_pass_count()++; \
    } while(0)

#define ASSERT_LT(a, b) \
    do { \
        auto _a = (a); auto _b = (b); \
        if (!(_a < _b)) { \
            ::columnardb::test::assertion_fail_count()++; \
            std::ostringstream _ss; \
            _ss << "ASSERT_LT failed: " << #a << " < " << #b \
                << "  (got " << ::columnardb::test::streamable_value(_a) \
                << " vs " << ::columnardb::test::streamable_value(_b) << ")" \
                << "  [" << __FILE__ << ":" << __LINE__ << "]"; \
            throw ::columnardb::test::AssertionFailure(_ss.str()); \
        } \
        ::columnardb::test::assertion_pass_count()++; \
    } while(0)

#define ASSERT_LE(a, b) \
    do { \
        auto _a = (a); auto _b = (b); \
        if (!(_a <= _b)) { \
            ::columnardb::test::assertion_fail_count()++; \
            std::ostringstream _ss; \
            _ss << "ASSERT_LE failed: " << #a << " <= " << #b \
                << "  (got " << ::columnardb::test::streamable_value(_a) \
                << " vs " << ::columnardb::test::streamable_value(_b) << ")" \
                << "  [" << __FILE__ << ":" << __LINE__ << "]"; \
            throw ::columnardb::test::AssertionFailure(_ss.str()); \
        } \
        ::columnardb::test::assertion_pass_count()++; \
    } while(0)

#define ASSERT_GT(a, b) \
    do { \
        auto _a = (a); auto _b = (b); \
        if (!(_a > _b)) { \
            ::columnardb::test::assertion_fail_count()++; \
            std::ostringstream _ss; \
            _ss << "ASSERT_GT failed: " << #a << " > " << #b \
                << "  (got " << ::columnardb::test::streamable_value(_a) \
                << " vs " << ::columnardb::test::streamable_value(_b) << ")" \
                << "  [" << __FILE__ << ":" << __LINE__ << "]"; \
            throw ::columnardb::test::AssertionFailure(_ss.str()); \
        } \
        ::columnardb::test::assertion_pass_count()++; \
    } while(0)

#define ASSERT_GE(a, b) \
    do { \
        auto _a = (a); auto _b = (b); \
        if (!(_a >= _b)) { \
            ::columnardb::test::assertion_fail_count()++; \
            std::ostringstream _ss; \
            _ss << "ASSERT_GE failed: " << #a << " >= " << #b \
                << "  (got " << ::columnardb::test::streamable_value(_a) \
                << " vs " << ::columnardb::test::streamable_value(_b) << ")" \
                << "  [" << __FILE__ << ":" << __LINE__ << "]"; \
            throw ::columnardb::test::AssertionFailure(_ss.str()); \
        } \
        ::columnardb::test::assertion_pass_count()++; \
    } while(0)

#define ASSERT_NEAR(a, b, eps) \
    do { \
        auto _a = (a); auto _b = (b); \
        if (std::fabs(_a - _b) > (eps)) { \
            ::columnardb::test::assertion_fail_count()++; \
            std::ostringstream _ss; \
            _ss << "ASSERT_NEAR failed: |" << #a << " - " << #b \
                << "| <= " << #eps \
                << "  (got |" << _a << " - " << _b << "| = " << std::fabs(_a-_b) << ")" \
                << "  [" << __FILE__ << ":" << __LINE__ << "]"; \
            throw ::columnardb::test::AssertionFailure(_ss.str()); \
        } \
        ::columnardb::test::assertion_pass_count()++; \
    } while(0)

#define ASSERT_THROWS(expr, exception_type) \
    do { \
        bool _caught = false; \
        try { expr; } \
        catch (const exception_type&) { _caught = true; } \
        catch (...) {} \
        if (!_caught) { \
            ::columnardb::test::assertion_fail_count()++; \
            std::ostringstream _ss; \
            _ss << "ASSERT_THROWS failed: " << #expr \
                << " did not throw " << #exception_type \
                << "  [" << __FILE__ << ":" << __LINE__ << "]"; \
            throw ::columnardb::test::AssertionFailure(_ss.str()); \
        } \
        ::columnardb::test::assertion_pass_count()++; \
    } while(0)

#define ASSERT_NO_THROW(expr) \
    do { \
        try { expr; } \
        catch (const std::exception& e) { \
            ::columnardb::test::assertion_fail_count()++; \
            std::ostringstream _ss; \
            _ss << "ASSERT_NO_THROW failed: " << #expr \
                << " threw: " << e.what() \
                << "  [" << __FILE__ << ":" << __LINE__ << "]"; \
            throw ::columnardb::test::AssertionFailure(_ss.str()); \
        } \
        catch (...) { \
            ::columnardb::test::assertion_fail_count()++; \
            std::ostringstream _ss; \
            _ss << "ASSERT_NO_THROW failed: " << #expr \
                << " threw unknown exception" \
                << "  [" << __FILE__ << ":" << __LINE__ << "]"; \
            throw ::columnardb::test::AssertionFailure(_ss.str()); \
        } \
        ::columnardb::test::assertion_pass_count()++; \
    } while(0)

// ─── TEST_CASE macro ────────────────────────────────────────────────
#define TEST_CASE(name) \
    static void test_func_##name(); \
    static int test_reg_##name = ::columnardb::test::register_test( \
        #name, __FILE__, __LINE__, test_func_##name); \
    static void test_func_##name()

// ─── Test runner ────────────────────────────────────────────────────
/// @brief Run all registered tests, print results, return exit code
inline int run_all_tests(const char* suite_name = "ColumnarDB") {
    enable_colors();
    auto& tests = test_registry();

    std::printf("\n%s═══ %s Test Suite ═══%s\n\n",
                color_cyan(), suite_name, color_reset());

    int passed = 0, failed = 0, skipped = 0;
    auto suite_start = std::chrono::high_resolution_clock::now();

    for (auto& tc : tests) {
        std::printf("  ▸ %-50s ", tc.name.c_str());
        auto t0 = std::chrono::high_resolution_clock::now();
        try {
            tc.func();
            auto t1 = std::chrono::high_resolution_clock::now();
            auto ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
            std::printf("%s PASS %s (%.1f ms)\n", color_green(), color_reset(), ms);
            passed++;
        } catch (const AssertionFailure& e) {
            auto t1 = std::chrono::high_resolution_clock::now();
            auto ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
            std::printf("%s FAIL %s (%.1f ms)\n", color_red(), color_reset(), ms);
            std::printf("    %s%s%s\n", color_red(), e.what(), color_reset());
            failed++;
        } catch (const std::exception& e) {
            std::printf("%s ERROR %s\n", color_red(), color_reset());
            std::printf("    %sUnexpected exception: %s%s\n",
                        color_red(), e.what(), color_reset());
            failed++;
        } catch (...) {
            std::printf("%s ERROR %s\n", color_red(), color_reset());
            std::printf("    %sUnknown exception%s\n", color_red(), color_reset());
            failed++;
        }
    }

    auto suite_end = std::chrono::high_resolution_clock::now();
    auto total_ms = std::chrono::duration<double, std::milli>(suite_end - suite_start).count();

    std::printf("\n%s═══ Results ═══%s\n", color_cyan(), color_reset());
    std::printf("  Tests:      %d passed, %d failed, %d total\n",
                passed, failed, passed + failed);
    std::printf("  Assertions: %d passed, %d failed\n",
                assertion_pass_count(), assertion_fail_count());
    std::printf("  Time:       %.1f ms\n\n", total_ms);

    if (failed > 0) {
        std::printf("  %s✗ SOME TESTS FAILED%s\n\n", color_red(), color_reset());
        return 1;
    }
    std::printf("  %s✓ ALL TESTS PASSED%s\n\n", color_green(), color_reset());
    return 0;
}

} // namespace test
} // namespace columnardb
