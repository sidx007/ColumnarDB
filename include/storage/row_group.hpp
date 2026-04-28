#pragma once
/// @file row_group.hpp
/// @brief Row group — a chunk of rows stored in columnar format.

#include "storage/column.hpp"
#include <vector>
#include <memory>

namespace columnardb {

/// @brief Maximum rows per row group (64K for cache-friendly scans)
constexpr size_t ROW_GROUP_SIZE = 65536;

/// @brief A row group is a fixed-size chunk of rows stored in columnar format.
///
/// Each row group contains up to ROW_GROUP_SIZE rows, with each column stored
/// contiguously for cache-friendly sequential scans.
class RowGroup {
public:
    /// @brief Construct a row group with the given schema
    explicit RowGroup(const std::vector<ColumnDef>& schema);

    /// @brief Number of rows in this row group
    size_t row_count() const { return row_count_; }

    /// @brief Is this row group full?
    bool is_full() const { return row_count_ >= ROW_GROUP_SIZE; }

    /// @brief Number of columns
    size_t column_count() const { return columns_.size(); }

    /// @brief Get column by index
    Column& column(size_t idx) { return columns_[idx]; }
    const Column& column(size_t idx) const { return columns_[idx]; }

    /// @brief Get column by name (returns nullptr if not found)
    Column* column_by_name(const std::string& name);
    const Column* column_by_name(const std::string& name) const;

    /// @brief Append a row of values (variant vector, one per column)
    using Value = std::variant<int32_t, int64_t, double, std::string, std::nullptr_t>;
    void append_row(const std::vector<Value>& values);

    /// @brief Increment row count (used internally during column appends)
    void increment_row_count() { row_count_++; }

private:
    std::vector<Column> columns_;
    size_t row_count_ = 0;
};

} // namespace columnardb
