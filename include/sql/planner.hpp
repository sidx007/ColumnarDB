#pragma once
/// @file planner.hpp
/// @brief Cost-based query planner — decides between index scan vs. full scan,
///        join strategies, and GROUP BY implementation.

#include "sql/ast.hpp"
#include "index/bplus_tree.hpp"

#include "storage/table.hpp"
#include "executor/result_set.hpp"
#include "executor/scan_operator.hpp"
#include "executor/filter_operator.hpp"
#include "executor/aggregate_operator.hpp"
#include "executor/hash_join_operator.hpp"
#include <memory>
#include <unordered_map>
#include <unordered_set>

namespace columnardb {

/// @brief Cost constants for the query planner
struct PlanCosts {
    static constexpr double ROW_SCAN_COST = 1.0;
    static constexpr double INDEX_SEEK_COST = 10.0;
    static constexpr double HASH_PROBE_COST = 1.5;
    static constexpr double SELECTIVITY_THRESHOLD = 0.10; // 10%
};

/// @brief Physical plan node type
enum class PlanNodeType {
    SEQ_SCAN,
    INDEX_SCAN,
    FILTER,
    PROJECTION,
    HASH_JOIN,
    AGGREGATE,
    LIMIT,
    ORDER_BY
};

/// @brief Physical plan node
struct PlanNode {
    PlanNodeType type;
    double estimated_cost = 0.0;
    double estimated_rows = 0.0;

    // For scan nodes
    std::string table_name;
    std::vector<std::string> columns;

    // For filter
    std::vector<Predicate> predicates;
    LogicOp logic = LogicOp::AND;

    // For aggregate
    std::vector<std::string> group_by;
    std::vector<AggDef> aggregates;

    // For join
    std::string join_outer_col;
    std::string join_inner_col;
    std::string join_table;

    // For limit
    size_t limit_count = 0;

    // For order by
    std::vector<sql::OrderSpec> order_specs;

    // Children
    std::unique_ptr<PlanNode> child;
    std::unique_ptr<PlanNode> right_child; // For joins
};

/// @brief Database catalog interface for the planner
struct Catalog {
    std::unordered_map<std::string, Table*> tables;
    std::unordered_set<std::string> indexed_columns;  ///< Columns with B+ tree indexes
    std::unordered_map<std::string, BPlusTree<int32_t>*> int_indexes;
    std::unordered_map<std::string, BPlusTree<std::string>*> str_indexes;

    /// @brief Check if a column has an index
    bool has_index(const std::string& table, const std::string& column) const {
        return indexed_columns.count(table + "." + column) > 0;
    }
};

struct TxnContext;
class MVCCManager;

/// @brief Cost-based query planner
class QueryPlanner {
public:
    /// @brief Construct planner with catalog reference
    explicit QueryPlanner(const Catalog& catalog);

    /// @brief Plan a SELECT statement
    std::unique_ptr<PlanNode> plan_select(const sql::SelectStmt& stmt);

    /// @brief Build an operator tree from a physical plan
    std::unique_ptr<Operator> build_operator(const PlanNode& plan, TxnContext* txn = nullptr, MVCCManager* mvcc = nullptr);

private:
    const Catalog& catalog_;

    /// @brief Estimate selectivity of a predicate using column statistics
    double estimate_selectivity(const std::string& table, const Predicate& pred) const;

    /// @brief Convert AST WHERE clause to predicates
    std::vector<Predicate> extract_predicates(const sql::Expr& expr) const;

    /// @brief Convert AST expression operator to CompOp
    CompOp ast_op_to_comp_op(const std::string& op) const;

    /// @brief Convert AST aggregate to AggDef
    AggDef ast_agg_to_def(const sql::AggregateCall& agg) const;

    /// @brief Extract column names from select list
    std::vector<std::string> extract_select_columns(const sql::SelectStmt& stmt) const;
};

} // namespace columnardb
