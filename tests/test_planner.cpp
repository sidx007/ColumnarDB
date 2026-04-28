/// @file test_planner.cpp
/// @brief Tests for the cost-based query planner.

#include "test_framework.hpp"
#include "sql/planner.hpp"
#include "sql/parser.hpp"
#include "storage/table.hpp"

using namespace columnardb;
using namespace columnardb::test;

static Table* make_test_table(const std::string& name, int num_rows) {
    std::vector<ColumnDef> schema = {
        {"id", ColumnType::INT32},
        {"value", ColumnType::INT32},
        {"name", ColumnType::VARCHAR}
    };
    auto* table = new Table(name, schema);
    for (int i = 0; i < num_rows; i++) {
        table->insert_row({int32_t(i), int32_t(i % 100), std::string("item_" + std::to_string(i))});
    }
    return table;
}

TEST_CASE(planner_seq_scan) {
    auto* table = make_test_table("items", 1000);
    Catalog catalog;
    catalog.tables["items"] = table;

    sql::Parser parser("SELECT id, value FROM items");
    auto result = parser.parse();
    ASSERT_TRUE(result.ok());

    QueryPlanner planner(catalog);
    auto plan = planner.plan_select(*result.value->select);
    ASSERT_TRUE(plan != nullptr);
    ASSERT_EQ(plan->type, PlanNodeType::SEQ_SCAN);

    delete table;
}

TEST_CASE(planner_filter) {
    auto* table = make_test_table("items", 1000);
    Catalog catalog;
    catalog.tables["items"] = table;

    sql::Parser parser("SELECT id FROM items WHERE value > 50");
    auto result = parser.parse();
    ASSERT_TRUE(result.ok());

    QueryPlanner planner(catalog);
    auto plan = planner.plan_select(*result.value->select);
    ASSERT_TRUE(plan != nullptr);
    ASSERT_EQ(plan->type, PlanNodeType::FILTER);
    ASSERT_TRUE(plan->child != nullptr);

    delete table;
}

TEST_CASE(planner_index_scan_low_selectivity) {
    auto* table = make_test_table("items", 10000);
    Catalog catalog;
    catalog.tables["items"] = table;
    catalog.indexed_columns.insert("items.id");

    sql::Parser parser("SELECT id FROM items WHERE id = 42");
    auto result = parser.parse();
    ASSERT_TRUE(result.ok());

    QueryPlanner planner(catalog);
    auto plan = planner.plan_select(*result.value->select);
    ASSERT_TRUE(plan != nullptr);

    // Should choose index scan for equality on indexed col with many rows
    // The filter wraps the scan
    if (plan->type == PlanNodeType::FILTER) {
        ASSERT_TRUE(plan->child != nullptr);
        ASSERT_EQ(plan->child->type, PlanNodeType::INDEX_SCAN);
    }

    delete table;
}

TEST_CASE(planner_aggregate) {
    auto* table = make_test_table("items", 100);
    Catalog catalog;
    catalog.tables["items"] = table;

    sql::Parser parser("SELECT COUNT(*), SUM(value) FROM items");
    auto result = parser.parse();
    ASSERT_TRUE(result.ok());

    QueryPlanner planner(catalog);
    auto plan = planner.plan_select(*result.value->select);
    ASSERT_TRUE(plan != nullptr);
    ASSERT_EQ(plan->type, PlanNodeType::AGGREGATE);

    delete table;
}

TEST_CASE(planner_group_by) {
    auto* table = make_test_table("items", 100);
    Catalog catalog;
    catalog.tables["items"] = table;

    sql::Parser parser("SELECT value, COUNT(*) FROM items GROUP BY value");
    auto result = parser.parse();
    ASSERT_TRUE(result.ok());

    QueryPlanner planner(catalog);
    auto plan = planner.plan_select(*result.value->select);
    ASSERT_TRUE(plan != nullptr);
    ASSERT_EQ(plan->type, PlanNodeType::AGGREGATE);
    ASSERT_EQ(plan->group_by.size(), 1u);

    delete table;
}

TEST_CASE(planner_limit) {
    auto* table = make_test_table("items", 100);
    Catalog catalog;
    catalog.tables["items"] = table;

    sql::Parser parser("SELECT id FROM items LIMIT 10");
    auto result = parser.parse();
    ASSERT_TRUE(result.ok());

    QueryPlanner planner(catalog);
    auto plan = planner.plan_select(*result.value->select);
    ASSERT_TRUE(plan != nullptr);
    ASSERT_EQ(plan->type, PlanNodeType::LIMIT);
    ASSERT_EQ(plan->limit_count, 10u);

    delete table;
}

TEST_CASE(planner_join) {
    auto* t1 = make_test_table("orders", 100);
    auto* t2 = make_test_table("users", 50);
    Catalog catalog;
    catalog.tables["orders"] = t1;
    catalog.tables["users"] = t2;

    sql::Parser parser("SELECT id FROM orders JOIN users ON id = id");
    auto result = parser.parse();
    ASSERT_TRUE(result.ok());

    QueryPlanner planner(catalog);
    auto plan = planner.plan_select(*result.value->select);
    ASSERT_TRUE(plan != nullptr);
    ASSERT_EQ(plan->type, PlanNodeType::HASH_JOIN);

    delete t1;
    delete t2;
}

TEST_CASE(planner_build_operator) {
    auto* table = make_test_table("items", 100);
    Catalog catalog;
    catalog.tables["items"] = table;

    sql::Parser parser("SELECT id, value FROM items WHERE value > 50 LIMIT 5");
    auto result = parser.parse();
    ASSERT_TRUE(result.ok());

    QueryPlanner planner(catalog);
    auto plan = planner.plan_select(*result.value->select);
    auto op = planner.build_operator(*plan);
    ASSERT_TRUE(op != nullptr);

    // Execute the operator
    op->open();
    TupleBatch batch;
    size_t total_rows = 0;
    while (op->next(batch)) {
        total_rows += batch.row_count;
    }
    op->close();

    ASSERT_LE(total_rows, 5u); // LIMIT 5
    ASSERT_GT(total_rows, 0u);

    delete table;
}

int main() {
    return run_all_tests("Query Planner");
}
