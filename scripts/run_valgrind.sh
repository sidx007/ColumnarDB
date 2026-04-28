#!/bin/bash
# ColumnarDB Valgrind memcheck runner

set -e

echo "Building ColumnarDB with debug info..."
cmake -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build -j$(nproc 2>/dev/null || echo 4)

echo ""
echo "Running tests under Valgrind..."
echo ""

TESTS=(test_allocator test_column test_bplus_tree test_simd_kernels test_sql_parser test_planner test_executor)

for t in "${TESTS[@]}"; do
    echo "========================================"
    echo "Valgrind: $t"
    echo "========================================"
    valgrind --tool=memcheck --leak-check=full --show-leak-kinds=all --error-exitcode=1 ./build/$t
    echo ""
done

echo "All Valgrind checks complete."
