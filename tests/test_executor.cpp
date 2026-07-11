/// @file test_executor.cpp
/// @brief End-to-end executor tests via the Database facade.

#include "test_framework.hpp"
#include "db.hpp"

using namespace columnardb;
using namespace columnardb::test;

TEST_CASE(e2e_create_table) {
    Database db;
    auto rs = db.execute("CREATE TABLE users (id INT, name VARCHAR(100), age INT)");
    ASSERT_TRUE(rs.success);
    ASSERT_TRUE(rs.message.find("created") != std::string::npos);

    auto* table = db.get_table("users");
    ASSERT_TRUE(table != nullptr);
    ASSERT_EQ(table->column_count(), 3u);
}

TEST_CASE(e2e_create_duplicate) {
    Database db;
    db.execute("CREATE TABLE t (id INT)");
    auto rs = db.execute("CREATE TABLE t (id INT)");
    ASSERT_FALSE(rs.success);
}

TEST_CASE(e2e_drop_table) {
    Database db;
    db.execute("CREATE TABLE t (id INT)");
    auto rs = db.execute("DROP TABLE t");
    ASSERT_TRUE(rs.success);
    ASSERT_TRUE(db.get_table("t") == nullptr);
}

TEST_CASE(e2e_insert_and_select) {
    Database db;
    db.execute("CREATE TABLE users (id INT, name VARCHAR(100), age INT)");
    db.execute("INSERT INTO users (id, name, age) VALUES (1, 'Alice', 30)");
    db.execute("INSERT INTO users (id, name, age) VALUES (2, 'Bob', 25)");
    db.execute("INSERT INTO users (id, name, age) VALUES (3, 'Charlie', 35)");

    auto rs = db.execute("SELECT name, age FROM users");
    ASSERT_TRUE(rs.success);
    ASSERT_EQ(rs.row_count(), 3u);
    ASSERT_EQ(rs.col_count(), 2u);
}

TEST_CASE(e2e_select_where) {
    Database db;
    db.execute("CREATE TABLE items (id INT, price INT)");
    for (int i = 1; i <= 100; i++) {
        db.execute("INSERT INTO items (id, price) VALUES (" +
                   std::to_string(i) + ", " + std::to_string(i * 10) + ")");
    }

    auto rs = db.execute("SELECT id, price FROM items WHERE price > 500");
    ASSERT_TRUE(rs.success);
    ASSERT_EQ(rs.row_count(), 50u); // ids 51-100
}

TEST_CASE(e2e_select_count) {
    Database db;
    db.execute("CREATE TABLE t (id INT)");
    for (int i = 0; i < 50; i++) {
        db.execute("INSERT INTO t (id) VALUES (" + std::to_string(i) + ")");
    }

    auto rs = db.execute("SELECT COUNT(*) FROM t");
    ASSERT_TRUE(rs.success);
    ASSERT_EQ(rs.row_count(), 1u);
    // COUNT(*) should be 50
    auto& count_val = rs.rows[0][0];
    ASSERT_EQ(std::get<int64_t>(count_val), 50);
}

TEST_CASE(e2e_select_sum) {
    Database db;
    db.execute("CREATE TABLE nums (val INT)");
    for (int i = 1; i <= 10; i++) {
        db.execute("INSERT INTO nums (val) VALUES (" + std::to_string(i) + ")");
    }

    auto rs = db.execute("SELECT SUM(val) FROM nums");
    ASSERT_TRUE(rs.success);
    ASSERT_EQ(rs.row_count(), 1u);
    // SUM(1..10) = 55
    auto sum_val = std::get<double>(rs.rows[0][0]);
    ASSERT_NEAR(sum_val, 55.0, 0.1);
}

TEST_CASE(e2e_select_limit) {
    Database db;
    db.execute("CREATE TABLE t (id INT)");
    for (int i = 0; i < 100; i++) {
        db.execute("INSERT INTO t (id) VALUES (" + std::to_string(i) + ")");
    }

    auto rs = db.execute("SELECT id FROM t LIMIT 5");
    ASSERT_TRUE(rs.success);
    ASSERT_EQ(rs.row_count(), 5u);
}

TEST_CASE(e2e_select_group_by) {
    Database db;
    db.execute("CREATE TABLE sales (dept VARCHAR(50), amount INT)");
    db.execute("INSERT INTO sales (dept, amount) VALUES ('A', 100)");
    db.execute("INSERT INTO sales (dept, amount) VALUES ('A', 200)");
    db.execute("INSERT INTO sales (dept, amount) VALUES ('B', 300)");
    db.execute("INSERT INTO sales (dept, amount) VALUES ('B', 400)");
    db.execute("INSERT INTO sales (dept, amount) VALUES ('C', 500)");

    auto rs = db.execute("SELECT dept, SUM(amount) FROM sales GROUP BY dept");
    ASSERT_TRUE(rs.success);
    ASSERT_EQ(rs.row_count(), 3u); // Three departments
}

TEST_CASE(e2e_bulk_insert) {
    Database db;
    db.execute("CREATE TABLE big (id INT, val INT)");

    // Insert 10K rows via loop
    for (int i = 0; i < 10000; i++) {
        db.execute("INSERT INTO big (id, val) VALUES (" +
                   std::to_string(i) + ", " + std::to_string(i % 50) + ")");
    }

    auto* table = db.get_table("big");
    ASSERT_EQ(table->row_count(), 10000u);

    auto rs = db.execute("SELECT COUNT(*) FROM big");
    ASSERT_TRUE(rs.success);
    ASSERT_EQ(std::get<int64_t>(rs.rows[0][0]), 10000);
}

TEST_CASE(e2e_select_star) {
    Database db;
    db.execute("CREATE TABLE t (a INT, b INT, c INT)");
    db.execute("INSERT INTO t (a, b, c) VALUES (1, 2, 3)");

    auto rs = db.execute("SELECT * FROM t");
    ASSERT_TRUE(rs.success);
    ASSERT_EQ(rs.row_count(), 1u);
    ASSERT_EQ(rs.col_count(), 3u);
}

TEST_CASE(e2e_error_missing_table) {
    Database db;
    auto rs = db.execute("SELECT * FROM nonexistent");
    ASSERT_FALSE(rs.success);
}

TEST_CASE(e2e_error_bad_sql) {
    Database db;
    auto rs = db.execute("SELECCT * FORM users");
    ASSERT_FALSE(rs.success);
}

TEST_CASE(e2e_multiple_tables) {
    Database db;
    db.execute("CREATE TABLE users (id INT, name VARCHAR(100))");
    db.execute("CREATE TABLE orders (id INT, user_id INT, amount INT)");

    db.execute("INSERT INTO users (id, name) VALUES (1, 'Alice')");
    db.execute("INSERT INTO users (id, name) VALUES (2, 'Bob')");
    db.execute("INSERT INTO orders (id, user_id, amount) VALUES (1, 1, 100)");
    db.execute("INSERT INTO orders (id, user_id, amount) VALUES (2, 2, 200)");

    auto rs1 = db.execute("SELECT name FROM users");
    ASSERT_EQ(rs1.row_count(), 2u);

    auto rs2 = db.execute("SELECT amount FROM orders");
    ASSERT_EQ(rs2.row_count(), 2u);
}

TEST_CASE(e2e_table_names) {
    Database db;
    db.execute("CREATE TABLE a (id INT)");
    db.execute("CREATE TABLE b (id INT)");
    db.execute("CREATE TABLE c (id INT)");

    auto names = db.table_names();
    ASSERT_EQ(names.size(), 3u);
}

TEST_CASE(e2e_select_where_indexed) {
    Database db;
    db.execute("CREATE TABLE items (id INT, price INT)");
    db.create_index("items", "id");

    for (int i = 1; i <= 1000; i++) {
        db.execute("INSERT INTO items (id, price) VALUES (" +
                   std::to_string(i) + ", " + std::to_string(i * 10) + ")");
    }

    auto rs = db.execute("SELECT price FROM items WHERE id = 42");
    ASSERT_TRUE(rs.success);
    ASSERT_EQ(rs.row_count(), 1u);
    ASSERT_EQ(std::get<int32_t>(rs.rows[0][0]), 420);
}

int main() {
    return run_all_tests("End-to-End Executor");
}
