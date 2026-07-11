#pragma once
/// @file db.hpp
/// @brief Top-level Database facade — the unified entry point for ColumnarDB.

#include "storage/table.hpp"
#include "index/bplus_tree.hpp"
#include "concurrency/mvcc.hpp"
#include "concurrency/epoch_gc.hpp"
#include "sql/parser.hpp"
#include "sql/planner.hpp"
#include "executor/result_set.hpp"
#include <string>
#include <unordered_map>
#include <memory>
#include <mutex>

namespace columnardb {

/// @brief The ColumnarDB database engine
///
/// Provides a unified interface for executing SQL statements.
/// Owns all tables, indexes, and the MVCC/GC subsystem.
class Database {
public:
    Database();
    ~Database();

    /// @brief Execute a SQL statement and return the result
    ResultSet execute(const std::string& sql);

    /// @brief Get a table by name (returns nullptr if not found)
    Table* get_table(const std::string& name);
    const Table* get_table(const std::string& name) const;

    /// @brief List all table names
    std::vector<std::string> table_names() const;

    /// @brief Create an index on a column
    void create_index(const std::string& table, const std::string& column);

    /// @brief Get the MVCC manager
    MVCCManager& mvcc() { return mvcc_; }

    /// @brief Get the epoch GC
    EpochGC& gc() { return gc_; }

private:
    std::unordered_map<std::string, std::unique_ptr<Table>> tables_;
    std::unordered_map<std::string, std::unique_ptr<BPlusTree<int32_t>>> int_indexes_;
    std::unordered_map<std::string, std::unique_ptr<BPlusTree<std::string>>> str_indexes_;

    mutable std::mutex db_mtx_;  ///< Protects database-level operations

    EpochGC gc_;
    MVCCManager mvcc_;
    Catalog catalog_;

    /// @brief Execute a CREATE TABLE statement
    ResultSet execute_create(const sql::CreateTableStmt& stmt);

    /// @brief Execute a DROP TABLE statement
    ResultSet execute_drop(const sql::DropTableStmt& stmt);

    /// @brief Execute an INSERT statement
    ResultSet execute_insert(const sql::InsertStmt& stmt, TxnContext* txn = nullptr);

    /// @brief Execute a SELECT statement
    ResultSet execute_select(const sql::SelectStmt& stmt, TxnContext* txn = nullptr);

    /// @brief Update the catalog after schema changes
    void update_catalog();

    /// @brief Convert SQL column type to ColumnType
    ColumnType sql_type_to_column_type(const std::string& type_name) const;
};

} // namespace columnardb
