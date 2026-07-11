/// @file planner.cpp
/// @brief Implementation of the cost-based query planner.

#include "sql/planner.hpp"
#include <cmath>
#include <algorithm>
#include <cassert>
#include <limits>


namespace columnardb {

QueryPlanner::QueryPlanner(const Catalog& catalog) : catalog_(catalog) {}

CompOp QueryPlanner::ast_op_to_comp_op(const std::string& op) const {
    if (op == "=") return CompOp::EQ;
    if (op == "!=" || op == "<>") return CompOp::NE;
    if (op == "<") return CompOp::LT;
    if (op == ">") return CompOp::GT;
    if (op == "<=") return CompOp::LE;
    if (op == ">=") return CompOp::GE;
    return CompOp::EQ;
}

AggDef QueryPlanner::ast_agg_to_def(const sql::AggregateCall& agg) const {
    AggDef def;
    std::string func = agg.func;
    std::transform(func.begin(), func.end(), func.begin(),
                   [](unsigned char c) { return std::toupper(c); });

    if (func == "COUNT" && agg.is_star) def.func = AggFunc::COUNT_STAR;
    else if (func == "COUNT") def.func = AggFunc::COUNT;
    else if (func == "SUM") def.func = AggFunc::SUM;
    else if (func == "AVG") def.func = AggFunc::AVG;
    else if (func == "MIN") def.func = AggFunc::MIN;
    else if (func == "MAX") def.func = AggFunc::MAX;

    def.column_name = agg.column;
    if (agg.is_star) {
        def.alias = func + "(*)";
    } else {
        def.alias = func + "(" + agg.column + ")";
    }
    return def;
}

std::vector<Predicate> QueryPlanner::extract_predicates(const sql::Expr& expr) const {
    std::vector<Predicate> preds;

    if (expr.type == sql::Expr::Type::BINARY_OP) {
        if (expr.op == "AND" || expr.op == "OR") {
            auto left_preds = extract_predicates(*expr.left);
            auto right_preds = extract_predicates(*expr.right);
            preds.insert(preds.end(), left_preds.begin(), left_preds.end());
            preds.insert(preds.end(), right_preds.begin(), right_preds.end());
        } else {
            // Simple comparison: col OP value
            Predicate pred;
            if (expr.left && expr.left->type == sql::Expr::Type::COLUMN_REF) {
                pred.column_name = expr.left->col_ref.column;
            }
            pred.op = ast_op_to_comp_op(expr.op);
            if (expr.right) {
                if (expr.right->type == sql::Expr::Type::LITERAL) {
                    std::visit([&](auto&& v) {
                        using T = std::decay_t<decltype(v)>;
                        if constexpr (std::is_same_v<T, int64_t>) {
                            pred.value = static_cast<int32_t>(v);
                        } else if constexpr (std::is_same_v<T, double>) {
                            pred.value = v;
                        } else if constexpr (std::is_same_v<T, std::string>) {
                            pred.value = v;
                        } else {
                            pred.value = nullptr;
                        }
                    }, expr.right->literal);
                }
            }
            preds.push_back(pred);
        }
    }

    return preds;
}

double QueryPlanner::estimate_selectivity(const std::string& table, const Predicate& pred) const {
    auto it = catalog_.tables.find(table);
    if (it == catalog_.tables.end()) return 0.5; // Default

    auto* tbl = it->second;
    auto col_idx = tbl->column_index(pred.column_name);
    if (!col_idx) return 0.5;

    auto stats = tbl->column_stats(*col_idx);
    if (!stats.initialized || stats.row_count == 0) return 0.5;

    // Estimate based on operator
    switch (pred.op) {
        case CompOp::EQ: {
            // Assume uniform distribution: 1 / distinct_count
            if (stats.distinct_count > 0) {
                return 1.0 / static_cast<double>(stats.distinct_count);
            }
            return 0.01; // Conservative estimate
        }
        case CompOp::NE:
            return 0.9; // Most rows won't match
        case CompOp::LT:
        case CompOp::LE:
        case CompOp::GT:
        case CompOp::GE:
            return 0.33; // Rough estimate: 1/3 of data
    }
    return 0.5;
}

std::vector<std::string> QueryPlanner::extract_select_columns(const sql::SelectStmt& stmt) const {
    std::vector<std::string> cols;
    for (auto& item : stmt.select_list) {
        if (item->type == sql::Expr::Type::COLUMN_REF) {
            cols.push_back(item->col_ref.column);
        } else if (item->type == sql::Expr::Type::AGGREGATE) {
            if (!item->aggregate.column.empty()) {
                cols.push_back(item->aggregate.column);
            }
        } else if (item->type == sql::Expr::Type::STAR) {
            // Will be expanded later
        }
    }
    return cols;
}

std::unique_ptr<PlanNode> QueryPlanner::plan_select(const sql::SelectStmt& stmt) {
    auto it = catalog_.tables.find(stmt.from_table);
    if (it == catalog_.tables.end()) return nullptr;
    auto* table = it->second;

    double num_rows = static_cast<double>(table->row_count());

    // Start with a scan node
    auto scan = std::make_unique<PlanNode>();
    scan->table_name = stmt.from_table;
    scan->estimated_rows = num_rows;

    // Extract columns to project
    scan->columns = extract_select_columns(stmt);

    // Analyze WHERE clause
    std::vector<Predicate> predicates;
    bool use_index = false;
    Predicate index_pred;
    if (stmt.where_clause) {
        predicates = extract_predicates(*stmt.where_clause);

        // Check if index scan is beneficial
        for (auto it = predicates.begin(); it != predicates.end(); ++it) {
            if (catalog_.has_index(stmt.from_table, it->column_name)) {
                double sel = estimate_selectivity(stmt.from_table, *it);
                if (sel < PlanCosts::SELECTIVITY_THRESHOLD) {
                    use_index = true;
                    index_pred = *it;
                    predicates.erase(it);
                    break;
                }
            }
        }
    }

    if (use_index) {
        scan->type = PlanNodeType::INDEX_SCAN;
        scan->estimated_cost = std::log2(num_rows) * PlanCosts::INDEX_SEEK_COST;
        scan->predicates.push_back(index_pred);
    } else {
        scan->type = PlanNodeType::SEQ_SCAN;
        scan->estimated_cost = num_rows * PlanCosts::ROW_SCAN_COST;
    }

    std::unique_ptr<PlanNode> current = std::move(scan);

    // Add filter if WHERE clause exists
    if (!predicates.empty()) {
        auto filter = std::make_unique<PlanNode>();
        filter->type = PlanNodeType::FILTER;
        filter->predicates = std::move(predicates);
        filter->child = std::move(current);
        // Determine logic from AST
        if (stmt.where_clause && stmt.where_clause->type == sql::Expr::Type::BINARY_OP &&
            stmt.where_clause->op == "OR") {
            filter->logic = LogicOp::OR;
        }
        current = std::move(filter);
    }

    // Handle JOIN
    if (stmt.join) {
        auto join_node = std::make_unique<PlanNode>();
        join_node->type = PlanNodeType::HASH_JOIN;
        join_node->join_outer_col = stmt.join->left_col;
        join_node->join_inner_col = stmt.join->right_col;
        join_node->join_table = stmt.join->table_name;
        join_node->child = std::move(current);

        // Right child: scan of join table
        auto right_scan = std::make_unique<PlanNode>();
        right_scan->type = PlanNodeType::SEQ_SCAN;
        right_scan->table_name = stmt.join->table_name;
        join_node->right_child = std::move(right_scan);

        current = std::move(join_node);
    }

    // Handle GROUP BY / aggregates
    bool has_aggregates = false;
    std::vector<AggDef> agg_defs;
    for (auto& item : stmt.select_list) {
        if (item->type == sql::Expr::Type::AGGREGATE) {
            has_aggregates = true;
            agg_defs.push_back(ast_agg_to_def(item->aggregate));
        }
    }

    if (has_aggregates || !stmt.group_by.empty()) {
        auto agg_node = std::make_unique<PlanNode>();
        agg_node->type = PlanNodeType::AGGREGATE;
        agg_node->group_by = stmt.group_by;
        agg_node->aggregates = std::move(agg_defs);
        agg_node->child = std::move(current);
        current = std::move(agg_node);
    }

    // Handle LIMIT
    if (stmt.limit) {
        auto limit_node = std::make_unique<PlanNode>();
        limit_node->type = PlanNodeType::LIMIT;
        limit_node->limit_count = static_cast<size_t>(*stmt.limit);
        limit_node->child = std::move(current);
        current = std::move(limit_node);
    }

    return current;
}

std::unique_ptr<Operator> QueryPlanner::build_operator(const PlanNode& plan, TxnContext* txn, MVCCManager* mvcc) {
    switch (plan.type) {
        case PlanNodeType::SEQ_SCAN: {
            auto it = catalog_.tables.find(plan.table_name);
            if (it == catalog_.tables.end()) return nullptr;
            return std::make_unique<SeqScanOperator>(*it->second, plan.columns, txn, mvcc);
        }

        case PlanNodeType::FILTER: {
            auto child = build_operator(*plan.child, txn, mvcc);
            return std::make_unique<FilterOperator>(
                std::move(child), plan.predicates, plan.logic);
        }

        case PlanNodeType::AGGREGATE: {
            auto child = build_operator(*plan.child, txn, mvcc);
            return std::make_unique<AggregateOperator>(
                std::move(child), plan.group_by, plan.aggregates);
        }

        case PlanNodeType::HASH_JOIN: {
            auto outer = build_operator(*plan.child, txn, mvcc);
            auto inner = build_operator(*plan.right_child, txn, mvcc);
            return std::make_unique<HashJoinOperator>(
                std::move(outer), std::move(inner),
                plan.join_outer_col, plan.join_inner_col);
        }

        case PlanNodeType::LIMIT: {
            auto child = build_operator(*plan.child, txn, mvcc);
            return std::make_unique<LimitOperator>(std::move(child), plan.limit_count);
        }

        case PlanNodeType::INDEX_SCAN: {
            auto it = catalog_.tables.find(plan.table_name);
            if (it == catalog_.tables.end()) return nullptr;
            auto* table = it->second;

            std::vector<uint64_t> row_ids;
            if (!plan.predicates.empty()) {
                auto& pred = plan.predicates[0];
                std::string idx_key = plan.table_name + "." + pred.column_name;


                if (catalog_.int_indexes.count(idx_key)) {
                    auto* index = catalog_.int_indexes.at(idx_key);
                    int32_t val = 0;
                    if (std::holds_alternative<int32_t>(pred.value)) {
                        val = std::get<int32_t>(pred.value);
                    } else if (std::holds_alternative<int64_t>(pred.value)) {
                        val = static_cast<int32_t>(std::get<int64_t>(pred.value));
                    } else if (std::holds_alternative<double>(pred.value)) {
                        val = static_cast<int32_t>(std::get<double>(pred.value));
                    }

                    switch (pred.op) {
                        case CompOp::EQ:
                            row_ids = index->range_scan(val, val);
                            break;
                        case CompOp::LE:
                            row_ids = index->range_scan(std::numeric_limits<int32_t>::min(), val);
                            break;
                        case CompOp::LT:
                            row_ids = index->range_scan(std::numeric_limits<int32_t>::min(), val - 1);
                            break;
                        case CompOp::GE:
                            row_ids = index->range_scan(val, std::numeric_limits<int32_t>::max());
                            break;
                        case CompOp::GT:
                            row_ids = index->range_scan(val + 1, std::numeric_limits<int32_t>::max());
                            break;
                        default:
                            break;
                    }
                } else if (catalog_.str_indexes.count(idx_key)) {
                    auto* index = catalog_.str_indexes.at(idx_key);
                    std::string val;
                    if (std::holds_alternative<std::string>(pred.value)) {
                        val = std::get<std::string>(pred.value);
                    }

                    switch (pred.op) {
                        case CompOp::EQ:
                            row_ids = index->range_scan(val, val);
                            break;
                        case CompOp::LE:
                        case CompOp::LT:
                            row_ids = index->range_scan("", val);
                            break;
                        case CompOp::GE:
                        case CompOp::GT:
                            row_ids = index->range_scan(val, "\xFF\xFF\xFF\xFF");
                            break;
                        default:
                            break;
                    }
                }
            }

            return std::make_unique<IndexScanOperator>(*table, plan.columns, std::move(row_ids), txn, mvcc);
        }

        default:
            return nullptr;
    }
}

} // namespace columnardb
