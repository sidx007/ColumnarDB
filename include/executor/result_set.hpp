#pragma once
/// @file result_set.hpp
/// @brief Query result materialization — columnar batch tuples and result sets.

#include "storage/column.hpp"
#include <variant>
#include <vector>
#include <string>
#include <sstream>
#include <iomanip>
#include <iostream>

namespace columnardb {

/// @brief A single value in a result tuple
using Value = std::variant<int32_t, int64_t, double, std::string, std::nullptr_t>;

/// @brief A batch of tuples (columnar vectorized execution batch)
struct TupleBatch {
    std::vector<std::string> column_names;
    std::vector<ColumnType> column_types;
    std::vector<std::vector<Value>> columns; ///< columns[col_idx][row_idx]
    size_t row_count = 0;

    /// @brief Add a row to the batch
    void add_row(const std::vector<Value>& row) {
        if (columns.empty()) {
            columns.resize(row.size());
        }
        for (size_t i = 0; i < row.size(); i++) {
            columns[i].push_back(row[i]);
        }
        row_count++;
    }

    /// @brief Get a value at (row, col)
    const Value& get(size_t row, size_t col) const {
        return columns[col][row];
    }

    /// @brief Clear the batch
    void clear() {
        for (auto& col : columns) col.clear();
        row_count = 0;
    }
};

/// @brief Convert a Value to string for display
inline std::string value_to_string(const Value& v) {
    return std::visit([](auto&& val) -> std::string {
        using T = std::decay_t<decltype(val)>;
        if constexpr (std::is_same_v<T, std::nullptr_t>) {
            return "NULL";
        } else if constexpr (std::is_same_v<T, std::string>) {
            return val;
        } else if constexpr (std::is_same_v<T, double>) {
            std::ostringstream oss;
            oss << std::fixed << std::setprecision(2) << val;
            return oss.str();
        } else {
            return std::to_string(val);
        }
    }, v);
}

/// @brief Query result set — the final output of a query execution
struct ResultSet {
    std::vector<std::string> column_names;
    std::vector<ColumnType> column_types;
    std::vector<std::vector<Value>> rows; ///< rows[row_idx][col_idx]
    std::string message;  ///< For DDL/DML results (e.g., "Table created")
    bool success = true;
    std::string error;

    /// @brief Number of result rows
    size_t row_count() const { return rows.size(); }

    /// @brief Number of columns
    size_t col_count() const { return column_names.size(); }

    /// @brief Print result set as formatted table
    void print(std::ostream& os = std::cout) const {
        if (!success) {
            os << "ERROR: " << error << "\n";
            return;
        }
        if (!message.empty()) {
            os << message << "\n";
            return;
        }
        if (column_names.empty()) return;

        // Calculate column widths
        std::vector<size_t> widths(column_names.size());
        for (size_t i = 0; i < column_names.size(); i++) {
            widths[i] = column_names[i].size();
        }
        for (auto& row : rows) {
            for (size_t i = 0; i < row.size(); i++) {
                widths[i] = std::max(widths[i], value_to_string(row[i]).size());
            }
        }

        // Header
        os << "+";
        for (auto w : widths) os << std::string(w + 2, '-') << "+";
        os << "\n| ";
        for (size_t i = 0; i < column_names.size(); i++) {
            os << std::left << std::setw(widths[i]) << column_names[i] << " | ";
        }
        os << "\n+";
        for (auto w : widths) os << std::string(w + 2, '-') << "+";
        os << "\n";

        // Rows
        for (auto& row : rows) {
            os << "| ";
            for (size_t i = 0; i < row.size(); i++) {
                os << std::left << std::setw(widths[i]) << value_to_string(row[i]) << " | ";
            }
            os << "\n";
        }

        os << "+";
        for (auto w : widths) os << std::string(w + 2, '-') << "+";
        os << "\n" << rows.size() << " row(s)\n";
    }
};

/// @brief Volcano-model operator interface
struct Operator {
    virtual ~Operator() = default;
    /// @brief Initialize the operator
    virtual void open() = 0;
    /// @brief Get next tuple batch; returns false on end-of-stream
    virtual bool next(TupleBatch& out) = 0;
    /// @brief Close the operator and release resources
    virtual void close() = 0;
};

} // namespace columnardb
