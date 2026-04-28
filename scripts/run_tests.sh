#!/bin/bash
# ColumnarDB test runner for Linux/macOS

set -e

echo "Building ColumnarDB..."
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j$(nproc 2>/dev/null || sysctl -n hw.ncpu 2>/dev/null || echo 4)

echo ""
echo "Running individual test suites..."
echo ""

TESTS=(test_allocator test_column test_bplus_tree test_mvcc test_simd_kernels test_sql_parser test_planner test_executor test_stress)

PASS=0
FAIL=0

for t in "${TESTS[@]}"; do
    echo "========================================"
    echo "Running $t..."
    echo "========================================"
    if ./build/$t; then
        ((PASS++))
    else
        ((FAIL++))
        echo "$t FAILED"
    fi
    echo ""
done

echo "========================================"
echo "Summary: $PASS passed, $FAIL failed"
echo "========================================"
