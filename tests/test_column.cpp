/// @file test_column.cpp
/// @brief Tests for column storage, null bitmap, and compression.

#include "test_framework.hpp"
#include "storage/column.hpp"
#include "storage/row_group.hpp"
#include "storage/table.hpp"

using namespace columnardb;
using namespace columnardb::test;

TEST_CASE(column_int32_insert_and_read) {
    Column col("id", ColumnType::INT32);
    for (int32_t i = 0; i < 100; i++) {
        col.append_int32(i);
    }
    ASSERT_EQ(col.size(), 100u);
    ASSERT_EQ(col.get_int32(0), 0);
    ASSERT_EQ(col.get_int32(50), 50);
    ASSERT_EQ(col.get_int32(99), 99);
}

TEST_CASE(column_string_insert_and_read) {
    Column col("name", ColumnType::VARCHAR);
    col.append_string("Alice");
    col.append_string("Bob");
    col.append_string("Charlie");
    ASSERT_EQ(col.size(), 3u);
    ASSERT_EQ(col.get_string(0), std::string("Alice"));
    ASSERT_EQ(col.get_string(2), std::string("Charlie"));
}

TEST_CASE(column_null_bitmap) {
    Column col("val", ColumnType::INT32);
    col.append_int32(10);
    col.append_null();
    col.append_int32(30);
    col.append_null();
    col.append_int32(50);

    ASSERT_FALSE(col.is_null(0));
    ASSERT_TRUE(col.is_null(1));
    ASSERT_FALSE(col.is_null(2));
    ASSERT_TRUE(col.is_null(3));
    ASSERT_FALSE(col.is_null(4));

    ASSERT_EQ(col.get_int32(0), 10);
    ASSERT_EQ(col.get_int32(2), 30);
    ASSERT_EQ(col.get_int32(4), 50);
}

TEST_CASE(column_stats) {
    Column col("val", ColumnType::INT32);
    for (int32_t i = 1; i <= 100; i++) {
        col.append_int32(i);
    }
    col.append_null();

    auto& stats = col.stats();
    ASSERT_EQ(std::get<int32_t>(stats.min_value), 1);
    ASSERT_EQ(std::get<int32_t>(stats.max_value), 100);
    ASSERT_EQ(stats.null_count, 1u);
    ASSERT_EQ(stats.row_count, 101u);
}

TEST_CASE(column_large_insert) {
    Column col("big", ColumnType::INT32);
    for (int32_t i = 0; i < 1000000; i++) {
        col.append_int32(i);
    }
    ASSERT_EQ(col.size(), 1000000u);
    ASSERT_EQ(col.get_int32(999999), 999999);
}

TEST_CASE(column_double) {
    Column col("price", ColumnType::FLOAT64);
    col.append_double(3.14);
    col.append_double(2.72);
    ASSERT_NEAR(col.get_double(0), 3.14, 0.001);
    ASSERT_NEAR(col.get_double(1), 2.72, 0.001);
}

TEST_CASE(column_raw_access) {
    Column col("data", ColumnType::INT32);
    col.append_int32(10);
    col.append_int32(20);
    col.append_int32(30);

    const int32_t* raw = col.raw_int32();
    ASSERT_TRUE(raw != nullptr);
    ASSERT_EQ(raw[0], 10);
    ASSERT_EQ(raw[1], 20);
    ASSERT_EQ(raw[2], 30);
}

// ─── Compression Tests ──────────────────────────────────────────────

TEST_CASE(column_rle_compression) {
    Column col("status", ColumnType::INT32);
    // Create RLE-friendly data: many repeated values
    for (int i = 0; i < 100; i++) col.append_int32(1);
    for (int i = 0; i < 200; i++) col.append_int32(2);
    for (int i = 0; i < 50; i++) col.append_int32(3);

    ASSERT_EQ(col.compression(), Compression::NONE);
    col.compress_rle();
    ASSERT_EQ(col.compression(), Compression::RLE);
    ASSERT_EQ(col.size(), 350u);

    // Read back
    ASSERT_EQ(col.get_int32(0), 1);
    ASSERT_EQ(col.get_int32(99), 1);
    ASSERT_EQ(col.get_int32(100), 2);
    ASSERT_EQ(col.get_int32(299), 2);
    ASSERT_EQ(col.get_int32(300), 3);

    // Decompress
    col.decompress();
    ASSERT_EQ(col.compression(), Compression::NONE);
    ASSERT_EQ(col.size(), 350u);
    ASSERT_EQ(col.get_int32(0), 1);
    ASSERT_EQ(col.get_int32(300), 3);
}

TEST_CASE(column_dictionary_compression) {
    Column col("category", ColumnType::VARCHAR);
    for (int i = 0; i < 100; i++) {
        col.append_string(i % 3 == 0 ? "A" : (i % 3 == 1 ? "B" : "C"));
    }

    col.compress_dictionary();
    ASSERT_EQ(col.compression(), Compression::DICTIONARY);
    ASSERT_EQ(col.size(), 100u);

    ASSERT_EQ(col.get_string(0), std::string("A"));
    ASSERT_EQ(col.get_string(1), std::string("B"));
    ASSERT_EQ(col.get_string(2), std::string("C"));
    ASSERT_EQ(col.get_string(3), std::string("A"));

    col.decompress();
    ASSERT_EQ(col.compression(), Compression::NONE);
    ASSERT_EQ(col.get_string(0), std::string("A"));
}

// ─── RowGroup Tests ─────────────────────────────────────────────────

TEST_CASE(rowgroup_basic) {
    std::vector<ColumnDef> schema = {
        {"id", ColumnType::INT32},
        {"name", ColumnType::VARCHAR}
    };
    RowGroup rg(schema);
    ASSERT_EQ(rg.row_count(), 0u);
    ASSERT_FALSE(rg.is_full());

    rg.append_row({int32_t(1), std::string("Alice")});
    rg.append_row({int32_t(2), std::string("Bob")});
    ASSERT_EQ(rg.row_count(), 2u);
    ASSERT_EQ(rg.column(0).get_int32(0), 1);
    ASSERT_EQ(rg.column(1).get_string(1), std::string("Bob"));
}

// ─── Table Tests ────────────────────────────────────────────────────

TEST_CASE(table_basic) {
    std::vector<ColumnDef> schema = {
        {"id", ColumnType::INT32},
        {"value", ColumnType::FLOAT64}
    };
    Table table("test", schema);
    ASSERT_EQ(table.name(), std::string("test"));
    ASSERT_EQ(table.column_count(), 2u);
    ASSERT_EQ(table.row_count(), 0u);

    table.insert_row({int32_t(1), 3.14});
    table.insert_row({int32_t(2), 2.72});
    ASSERT_EQ(table.row_count(), 2u);
}

TEST_CASE(table_column_lookup) {
    std::vector<ColumnDef> schema = {
        {"id", ColumnType::INT32},
        {"name", ColumnType::VARCHAR}
    };
    Table table("users", schema);
    auto idx = table.column_index("name");
    ASSERT_TRUE(idx.has_value());
    ASSERT_EQ(*idx, 1u);

    auto missing = table.column_index("nonexistent");
    ASSERT_FALSE(missing.has_value());
}

TEST_CASE(table_many_rows) {
    std::vector<ColumnDef> schema = {{"id", ColumnType::INT32}};
    Table table("big", schema);
    for (int32_t i = 0; i < 100000; i++) {
        table.insert_row({i});
    }
    ASSERT_EQ(table.row_count(), 100000u);
    ASSERT_GT(table.row_group_count(), 1u); // Should span multiple row groups
}

int main() {
    return run_all_tests("Column/Storage");
}
