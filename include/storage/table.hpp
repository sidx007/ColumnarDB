#pragma once
/// @file table.hpp
/// @brief Table — a named collection of columns with schema, composed of row groups.

#include "storage/row_group.hpp"
#include "storage/column.hpp"
#include "concurrency/mvcc.hpp"

#include <string>
#include <vector>
#include <memory>
#include <optional>
#include <unordered_map>
#include <mutex>
#include <shared_mutex>

namespace columnardb {

/// @brief A table is a named collection of columns organized into row groups.
class Table {
public:
    /// @brief Construct a table with a name and schema
    Table(std::string name, std::vector<ColumnDef> schema);

    /// @brief Get the table name
    const std::string& name() const { return name_; }

    /// @brief Get the schema
    const std::vector<ColumnDef>& schema() const { return schema_; }

    /// @brief Number of columns
    size_t column_count() const { return schema_.size(); }

    /// @brief Total number of rows across all row groups
    size_t row_count() const;

    /// @brief Number of row groups
    size_t row_group_count() const { return row_groups_.size(); }

    /// @brief Get row group by index
    RowGroup& row_group(size_t idx) { return *row_groups_[idx]; }
    const RowGroup& row_group(size_t idx) const { return *row_groups_[idx]; }

    /// @brief Get all row groups
    const std::vector<std::unique_ptr<RowGroup>>& row_groups() const { return row_groups_; }

    /// @brief Find column index by name (returns nullopt if not found)
    std::optional<size_t> column_index(const std::string& col_name) const;

    /// @brief Get column type by name
    std::optional<ColumnType> column_type(const std::string& col_name) const;

    /// @brief Insert a row of values
    using Value = RowGroup::Value;
    void insert_row(const std::vector<Value>& values, TxnContext* txn = nullptr, MVCCManager* mvcc = nullptr);

    /// @brief Get the VersionChain for a given row
    VersionChain* version_chain(size_t row_id) const {
        std::shared_lock<std::shared_mutex> lck(table_mtx_);
        if (row_id < version_chains_.size()) return version_chains_[row_id];
        return nullptr;
    }

    /// @brief Insert multiple rows
    void insert_rows(const std::vector<std::vector<Value>>& rows);

    /// @brief Get aggregate column statistics across all row groups
    ColumnStats column_stats(size_t col_idx) const;

private:
    std::string name_;
    std::vector<ColumnDef> schema_;
    std::vector<std::unique_ptr<RowGroup>> row_groups_;
    std::unordered_map<std::string, size_t> column_name_map_;
    std::vector<VersionChain*> version_chains_;

    mutable std::shared_mutex table_mtx_;

    /// @brief Ensure there's a row group with space for insertion
    RowGroup& ensure_writable_row_group();
};

} // namespace columnardb
