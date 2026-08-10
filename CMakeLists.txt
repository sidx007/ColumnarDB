cmake_minimum_required(VERSION 3.20)
project(ColumnarDB CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# ---------- Platform detection ----------
if(WIN32)
    add_definitions(-DCOLUMNARDB_WINDOWS)
else()
    add_definitions(-DCOLUMNARDB_LINUX)
endif()

# ---------- Compiler flags ----------
if(MSVC)
    add_compile_options(/W4 /O2 /arch:AVX2)
else()
    # Check AVX2 support
    include(CheckCXXCompilerFlag)
    check_cxx_compiler_flag("-mavx2" COMPILER_SUPPORTS_AVX2)
    if(COMPILER_SUPPORTS_AVX2)
        add_compile_options(-mavx2)
        add_definitions(-DCOLUMNARDB_AVX2)
    endif()
    add_compile_options(-O3 -Wall -Wextra -Wpedantic -fno-omit-frame-pointer)
endif()

# ---------- Sanitizer build type ----------
if(CMAKE_BUILD_TYPE STREQUAL "Sanitize")
    if(NOT MSVC)
        add_compile_options(-fsanitize=address,undefined -g)
        add_link_options(-fsanitize=address,undefined)
    endif()
endif()

if(CMAKE_BUILD_TYPE STREQUAL "ThreadSanitize")
    if(NOT MSVC)
        add_compile_options(-fsanitize=thread -g)
        add_link_options(-fsanitize=thread)
    endif()
endif()

# ---------- Source files ----------
set(LIB_SOURCES
    src/allocator/slab_allocator.cpp
    src/storage/column.cpp
    src/storage/row_group.cpp
    src/storage/table.cpp
    src/index/bplus_tree.cpp
    src/simd/scan_kernels.cpp
    src/concurrency/mvcc.cpp
    src/concurrency/epoch_gc.cpp
    src/sql/lexer.cpp
    src/sql/parser.cpp
    src/sql/planner.cpp
    src/executor/scan_operator.cpp
    src/executor/filter_operator.cpp
    src/executor/aggregate_operator.cpp
    src/executor/hash_join_operator.cpp
    src/db.cpp
)

# ---------- Library target ----------
add_library(columnardb_lib STATIC ${LIB_SOURCES})
target_include_directories(columnardb_lib PUBLIC include)

# Threading support
find_package(Threads REQUIRED)
target_link_libraries(columnardb_lib PUBLIC Threads::Threads)

# ---------- Test files ----------
set(TEST_SOURCES
    tests/test_allocator.cpp
    tests/test_column.cpp
    tests/test_bplus_tree.cpp
    tests/test_mvcc.cpp
    tests/test_simd_kernels.cpp
    tests/test_sql_parser.cpp
    tests/test_planner.cpp
    tests/test_executor.cpp
    tests/test_stress.cpp
)

# Each test file has its own main() — create individual executables
foreach(test_src ${TEST_SOURCES})
    get_filename_component(test_name ${test_src} NAME_WE)
    add_executable(${test_name} ${test_src})
    target_link_libraries(${test_name} PRIVATE columnardb_lib)
endforeach()

# ---------- Benchmark files ----------
set(BENCH_SOURCES
    bench/bench_allocator.cpp
    bench/bench_scan.cpp
    bench/bench_query.cpp
    bench/bench_compress.cpp
)

foreach(bench_src ${BENCH_SOURCES})
    get_filename_component(bench_name ${bench_src} NAME_WE)
    add_executable(${bench_name} ${bench_src})
    target_link_libraries(${bench_name} PRIVATE columnardb_lib)
endforeach()

# ---------- Walkthrough example ----------
add_executable(example example.cpp)
target_link_libraries(example PRIVATE columnardb_lib)
