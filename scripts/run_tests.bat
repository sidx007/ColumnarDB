@echo off
REM ColumnarDB test runner for Windows
echo Building ColumnarDB...
cmake -B build -DCMAKE_BUILD_TYPE=Release -G "MinGW Makefiles" 2>NUL
if errorlevel 1 (
    cmake -B build -DCMAKE_BUILD_TYPE=Release
)
cmake --build build -j%NUMBER_OF_PROCESSORS%

if errorlevel 1 (
    echo BUILD FAILED
    exit /b 1
)

echo.
echo Running individual test suites...
echo.

for %%t in (test_allocator test_column test_bplus_tree test_mvcc test_simd_kernels test_sql_parser test_planner test_executor test_stress) do (
    echo ========================================
    echo Running %%t...
    echo ========================================
    build\%%t.exe
    if errorlevel 1 (
        echo %%t FAILED
    )
    echo.
)

echo All test suites complete.
