#pragma once
/// @file scan_operator.hpp
/// @brief Sequential scan operator — iterates RowGroups with optional SIMD acceleration.

#include "executor/result_set.hpp"
#include "storage/table.hpp"
#include <vector>
#include <string>

namespace columnardb {

struct TxnContext;
class MVCCManager;

/// @brief Sequential scan operator: iterates row groups of a table
class SeqScanOperator : public Operator {
public:
    /// @brief Construct scan operator for a table
    /// @param table Table to scan
    /// @param columns Column names to project (empty = all columns)
    SeqScanOperator(const Table& table, std::vector<std::string> columns = {},
                    TxnContext* txn = nullptr, MVCCManager* mvcc = nullptr);

    void open() override;
    bool next(TupleBatch& out) override;
    void close() override;

private:
    const Table& table_;
    std::vector<std::string> columns_;
    std::vector<size_t> col_indices_;
    size_t current_rg_ = 0;
    size_t current_row_ = 0;
    bool opened_ = false;
    TxnContext* txn_ = nullptr;
    MVCCManager* mvcc_ = nullptr;
    static constexpr size_t BATCH_SIZE = 1024;
};

/// @brief Index scan operator: uses B+ tree to fetch specific rows
class IndexScanOperator : public Operator {
public:
    /// @brief Construct index scan with pre-computed row IDs
    IndexScanOperator(const Table& table, std::vector<std::string> columns,
                      std::vector<uint64_t> row_ids,
                      TxnContext* txn = nullptr, MVCCManager* mvcc = nullptr);

    void open() override;
    bool next(TupleBatch& out) override;
    void close() override;

private:
    const Table& table_;
    std::vector<std::string> columns_;
    std::vector<size_t> col_indices_;
    std::vector<uint64_t> row_ids_;
    size_t current_pos_ = 0;
    bool opened_ = false;
    TxnContext* txn_ = nullptr;
    MVCCManager* mvcc_ = nullptr;
    static constexpr size_t BATCH_SIZE = 1024;
};

} // namespace columnardb
