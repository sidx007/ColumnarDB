/// @file db.cpp
/// @brief Implementation of the Database facade.

#include "db.hpp"
#include <algorithm>
#include <stdexcept>
#include <sstream>
#include <cctype>

namespace columnardb {

Database::Database() : mvcc_(&gc_) {}
Database::~Database() = default;

void Database::update_catalog() {
    catalog_.tables.clear();
    for (auto& [name, table] : tables_) {
        catalog_.tables[name] = table.get();
    }
}

ColumnType Database::sql_type_to_column_type(const std::string& type_name) const {
    std::string upper = type_name;
    std::transform(upper.begin(), upper.end(), upper.begin(),
                   [](unsigned char c) { return std::toupper(c); });
    if (upper == "INT" || upper == "INTEGER") return ColumnType::INT32;
    if (upper == "BIGINT") return ColumnType::INT64;
    if (upper == "DOUBLE" || upper == "FLOAT") return ColumnType::FLOAT64;
    if (upper.substr(0, 7) == "VARCHAR") return ColumnType::VARCHAR;
    return ColumnType::VARCHAR; // Fallback
}

Table* Database::get_table(const std::string& name) {
    auto it = tables_.find(name);
    return it != tables_.end() ? it->second.get() : nullptr;
}

const Table* Database::get_table(const std::string& name) const {
    auto it = tables_.find(name);
    return it != tables_.end() ? it->second.get() : nullptr;
}

std::vector<std::string> Database::table_names() const {
    std::vector<std::string> names;
    for (auto& [name, _] : tables_) {
        names.push_back(name);
    }
    return names;
}

void Database::create_index(const std::string& table, const std::string& column) {
    auto* tbl = get_table(table);
    if (!tbl) return;

    auto col_idx = tbl->column_index(column);
    if (!col_idx) return;

    std::string key = table + "." + column;
    catalog_.indexed_columns.insert(key);

    auto col_type = tbl->schema()[*col_idx].type;
    if (col_type == ColumnType::INT32) {
        auto index = std::make_unique<BPlusTree<int32_t>>();
        // Populate index from existing data
        uint64_t global_row = 0;
        for (size_t rg = 0; rg < tbl->row_group_count(); rg++) {
            auto& rg_ref = tbl->row_group(rg);
            auto& col = rg_ref.column(*col_idx);
            for (size_t r = 0; r < rg_ref.row_count(); r++) {
                if (!col.is_null(r)) {
                    index->insert(col.get_int32(r), global_row);
                }
                global_row++;
            }
        }
        int_indexes_[key] = std::move(index);
        catalog_.int_indexes[key] = int_indexes_[key].get();
    } else if (col_type == ColumnType::VARCHAR) {
        auto index = std::make_unique<BPlusTree<std::string>>();
        uint64_t global_row = 0;
        for (size_t rg = 0; rg < tbl->row_group_count(); rg++) {
            auto& rg_ref = tbl->row_group(rg);
            auto& col = rg_ref.column(*col_idx);
            for (size_t r = 0; r < rg_ref.row_count(); r++) {
                if (!col.is_null(r)) {
                    index->insert(col.get_string(r), global_row);
                }
                global_row++;
            }
        }
        str_indexes_[key] = std::move(index);
        catalog_.str_indexes[key] = str_indexes_[key].get();
    }
}

ResultSet Database::execute(const std::string& sql) {
    std::lock_guard<std::mutex> db_guard(db_mtx_);
    sql::Parser parser(sql);
    auto result = parser.parse();

    if (!result.ok()) {
        ResultSet rs;
        rs.success = false;
        rs.error = result.error->message;
        return rs;
    }

    thread_local size_t thread_slot = gc_.register_thread();
    EpochGuard epoch_guard(gc_, thread_slot);
    auto* txn = mvcc_.begin_txn();

    auto& stmt = *result.value;
    ResultSet rs;
    try {
        switch (stmt.type) {
            case sql::Stmt::Type::CREATE_TABLE:
                rs = execute_create(*stmt.create_table);
                break;
            case sql::Stmt::Type::DROP_TABLE:
                rs = execute_drop(*stmt.drop_table);
                break;
            case sql::Stmt::Type::INSERT:
                rs = execute_insert(*stmt.insert, txn);
                break;
            case sql::Stmt::Type::SELECT:
                rs = execute_select(*stmt.select, txn);
                break;
        }
        if (rs.success) {
            mvcc_.commit(txn);
            if (stmt.type == sql::Stmt::Type::INSERT || stmt.type == sql::Stmt::Type::DROP_TABLE) {
                gc_.advance_epoch();
                gc_.gc();
            }
        } else {
            mvcc_.rollback(txn);
        }
    } catch (...) {
        mvcc_.rollback(txn);
        throw;
    }

    return rs;
}

ResultSet Database::execute_create(const sql::CreateTableStmt& stmt) {
    ResultSet rs;
    if (tables_.count(stmt.table_name)) {
        rs.success = false;
        rs.error = "Table '" + stmt.table_name + "' already exists";
        return rs;
    }

    std::vector<ColumnDef> schema;
    for (auto& col : stmt.columns) {
        ColumnDef def;
        def.name = col.name;
        def.type = sql_type_to_column_type(col.type_name);
        def.varchar_len = col.varchar_len;
        schema.push_back(def);
    }

    tables_[stmt.table_name] = std::make_unique<Table>(stmt.table_name, std::move(schema));
    update_catalog();

    rs.message = "Table '" + stmt.table_name + "' created";
    return rs;
}

ResultSet Database::execute_drop(const sql::DropTableStmt& stmt) {
    ResultSet rs;
    if (!tables_.count(stmt.table_name)) {
        rs.success = false;
        rs.error = "Table '" + stmt.table_name + "' not found";
        return rs;
    }

    tables_.erase(stmt.table_name);
    update_catalog();

    rs.message = "Table '" + stmt.table_name + "' dropped";
    return rs;
}

ResultSet Database::execute_insert(const sql::InsertStmt& stmt, TxnContext* txn) {
    ResultSet rs;
    auto* table = get_table(stmt.table_name);
    if (!table) {
        rs.success = false;
        rs.error = "Table '" + stmt.table_name + "' not found";
        return rs;
    }

    // Map insert columns to table columns
    std::vector<size_t> col_mapping;
    for (auto& col_name : stmt.columns) {
        auto idx = table->column_index(col_name);
        if (!idx) {
            rs.success = false;
            rs.error = "Column '" + col_name + "' not found in table '" + stmt.table_name + "'";
            return rs;
        }
        col_mapping.push_back(*idx);
    }

    size_t rows_inserted = 0;
    for (auto& value_row : stmt.values) {
        // Build full row with defaults/nulls for missing columns
        std::vector<RowGroup::Value> row(table->column_count(), nullptr);
        for (size_t i = 0; i < value_row.size() && i < col_mapping.size(); i++) {
            size_t target_col = col_mapping[i];
            auto target_type = table->schema()[target_col].type;

            std::visit([&](auto&& v) {
                using T = std::decay_t<decltype(v)>;
                if constexpr (std::is_same_v<T, int64_t>) {
                    switch (target_type) {
                        case ColumnType::INT32:
                            row[target_col] = static_cast<int32_t>(v);
                            break;
                        case ColumnType::INT64:
                            row[target_col] = v;
                            break;
                        case ColumnType::FLOAT64:
                            row[target_col] = static_cast<double>(v);
                            break;
                        case ColumnType::VARCHAR:
                            row[target_col] = std::to_string(v);
                            break;
                    }
                } else if constexpr (std::is_same_v<T, double>) {
                    if (target_type == ColumnType::FLOAT64)
                        row[target_col] = v;
                    else if (target_type == ColumnType::INT32)
                        row[target_col] = static_cast<int32_t>(v);
                    else if (target_type == ColumnType::INT64)
                        row[target_col] = static_cast<int64_t>(v);
                } else if constexpr (std::is_same_v<T, std::string>) {
                    row[target_col] = v;
                } else if constexpr (std::is_same_v<T, std::nullptr_t>) {
                    row[target_col] = nullptr;
                }
            }, value_row[i]);
        }

        table->insert_row(row, txn, &mvcc_);

        // Update B+ Tree indexes
        uint64_t new_row_id = table->row_count() - 1;
        for (size_t col_idx = 0; col_idx < table->column_count(); col_idx++) {
            std::string col_name = table->schema()[col_idx].name;
            std::string key = stmt.table_name + "." + col_name;
            if (catalog_.has_index(stmt.table_name, col_name)) {
                auto col_type = table->schema()[col_idx].type;
                auto& val = row[col_idx];
                if (col_type == ColumnType::INT32) {
                    if (int_indexes_.count(key)) {
                        int32_t int_val = std::get<int32_t>(val);
                        int_indexes_[key]->insert(int_val, new_row_id);
                    }
                } else if (col_type == ColumnType::VARCHAR) {
                    if (str_indexes_.count(key)) {
                        std::string str_val = std::get<std::string>(val);
                        str_indexes_[key]->insert(str_val, new_row_id);
                    }
                }
            }
        }

        rows_inserted++;
    }

    rs.message = std::to_string(rows_inserted) + " row(s) inserted";
    return rs;
}

ResultSet Database::execute_select(const sql::SelectStmt& stmt, TxnContext* txn) {
    ResultSet rs;

    QueryPlanner planner(catalog_);
    auto plan = planner.plan_select(stmt);
    if (!plan) {
        rs.success = false;
        rs.error = "Failed to plan query — table '" + stmt.from_table + "' not found";
        return rs;
    }

    auto op = planner.build_operator(*plan, txn, &mvcc_);
    if (!op) {
        rs.success = false;
        rs.error = "Failed to build query operator";
        return rs;
    }

    op->open();
    TupleBatch batch;
    while (op->next(batch)) {
        if (rs.column_names.empty()) {
            // Use aliases from select list where available
            for (size_t i = 0; i < batch.column_names.size(); i++) {
                if (i < stmt.select_list.size() && !stmt.select_list[i]->alias.empty()) {
                    rs.column_names.push_back(stmt.select_list[i]->alias);
                } else {
                    rs.column_names.push_back(batch.column_names[i]);
                }
            }
            rs.column_types = batch.column_types;
        }

        for (size_t r = 0; r < batch.row_count; r++) {
            std::vector<Value> row;
            for (size_t c = 0; c < batch.columns.size(); c++) {
                row.push_back(batch.columns[c][r]);
            }
            rs.rows.push_back(std::move(row));
        }
    }
    op->close();

    // Handle ORDER BY (post-processing for simplicity)
    if (!stmt.order_by.empty() && !rs.rows.empty()) {
        // Find column index for order
        for (auto& spec : stmt.order_by) {
            size_t col_idx = 0;
            for (size_t i = 0; i < rs.column_names.size(); i++) {
                if (rs.column_names[i] == spec.column) {
                    col_idx = i;
                    break;
                }
            }
            bool asc = spec.ascending;
            std::sort(rs.rows.begin(), rs.rows.end(),
                [col_idx, asc](const std::vector<Value>& a, const std::vector<Value>& b) {
                    auto sa = value_to_string(a[col_idx]);
                    auto sb = value_to_string(b[col_idx]);
                    return asc ? (sa < sb) : (sa > sb);
                });
        }
    }

    // If column names are still empty (no results), set them from the plan
    if (rs.column_names.empty()) {
        for (auto& item : stmt.select_list) {
            if (item->type == sql::Expr::Type::COLUMN_REF) {
                rs.column_names.push_back(item->col_ref.column);
            } else if (item->type == sql::Expr::Type::AGGREGATE) {
                std::string name = item->aggregate.func + "(";
                name += item->aggregate.is_star ? "*" : item->aggregate.column;
                name += ")";
                rs.column_names.push_back(name);
            } else if (item->type == sql::Expr::Type::STAR) {
                rs.column_names.push_back("*");
            }
        }
    }

    return rs;
}

} // namespace columnardb
