/// @file scan_operator.cpp
/// @brief Implementation of sequential scan and index scan operators.

#include "executor/scan_operator.hpp"
#include <algorithm>

namespace columnardb {

// ═══════════════════════════════════════════════════════════════════
// SeqScanOperator
// ═══════════════════════════════════════════════════════════════════

SeqScanOperator::SeqScanOperator(const Table& table, std::vector<std::string> columns,
                                 TxnContext* txn, MVCCManager* mvcc)
    : table_(table), columns_(std::move(columns)), txn_(txn), mvcc_(mvcc) {}

void SeqScanOperator::open() {
    current_rg_ = 0;
    current_row_ = 0;

    // Resolve column indices
    col_indices_.clear();
    if (columns_.empty()) {
        // All columns
        for (size_t i = 0; i < table_.schema().size(); i++) {
            col_indices_.push_back(i);
            columns_.push_back(table_.schema()[i].name);
        }
    } else {
        for (auto& name : columns_) {
            auto idx = table_.column_index(name);
            if (idx) col_indices_.push_back(*idx);
        }
    }
    opened_ = true;
}

bool SeqScanOperator::next(TupleBatch& out) {
    if (!opened_) return false;

    out.column_names = columns_;
    out.column_types.clear();
    for (auto idx : col_indices_) {
        out.column_types.push_back(table_.schema()[idx].type);
    }
    out.columns.resize(columns_.size());
    for (auto& col : out.columns) col.clear();
    out.row_count = 0;

    while (current_rg_ < table_.row_group_count() && out.row_count < BATCH_SIZE) {
        auto& rg = table_.row_group(current_rg_);

        while (current_row_ < rg.row_count() && out.row_count < BATCH_SIZE) {
            uint64_t global_row_id = current_rg_ * ROW_GROUP_SIZE + current_row_;
            if (txn_ && mvcc_) {
                auto* chain = table_.version_chain(global_row_id);
                if (chain) {
                    void* visible = mvcc_->read(txn_, *chain);
                    if (!visible) {
                        current_row_++;
                        continue;
                    }
                }
            }
            for (size_t c = 0; c < col_indices_.size(); c++) {
                auto& col = rg.column(col_indices_[c]);
                if (col.is_null(current_row_)) {
                    out.columns[c].push_back(nullptr);
                } else {
                    switch (col.type()) {
                        case ColumnType::INT32:
                            out.columns[c].push_back(col.get_int32(current_row_));
                            break;
                        case ColumnType::INT64:
                            out.columns[c].push_back(col.get_int64(current_row_));
                            break;
                        case ColumnType::FLOAT64:
                            out.columns[c].push_back(col.get_double(current_row_));
                            break;
                        case ColumnType::VARCHAR:
                            out.columns[c].push_back(col.get_string(current_row_));
                            break;
                    }
                }
            }
            out.row_count++;
            current_row_++;
        }

        if (current_row_ >= rg.row_count()) {
            current_rg_++;
            current_row_ = 0;
        }
    }

    return out.row_count > 0;
}

void SeqScanOperator::close() {
    opened_ = false;
}

// ═══════════════════════════════════════════════════════════════════
// IndexScanOperator
// ═══════════════════════════════════════════════════════════════════

IndexScanOperator::IndexScanOperator(const Table& table, std::vector<std::string> columns,
                                     std::vector<uint64_t> row_ids,
                                     TxnContext* txn, MVCCManager* mvcc)
    : table_(table), columns_(std::move(columns)), row_ids_(std::move(row_ids)), txn_(txn), mvcc_(mvcc) {}

void IndexScanOperator::open() {
    current_pos_ = 0;
    col_indices_.clear();
    for (auto& name : columns_) {
        auto idx = table_.column_index(name);
        if (idx) col_indices_.push_back(*idx);
    }
    // Sort row IDs for sequential access pattern
    std::sort(row_ids_.begin(), row_ids_.end());
    opened_ = true;
}

bool IndexScanOperator::next(TupleBatch& out) {
    if (!opened_) return false;

    out.column_names = columns_;
    out.column_types.clear();
    for (auto idx : col_indices_) {
        out.column_types.push_back(table_.schema()[idx].type);
    }
    out.columns.resize(columns_.size());
    for (auto& col : out.columns) col.clear();
    out.row_count = 0;

    while (current_pos_ < row_ids_.size() && out.row_count < BATCH_SIZE) {
        uint64_t row_id = row_ids_[current_pos_];

        if (txn_ && mvcc_) {
            auto* chain = table_.version_chain(row_id);
            if (chain) {
                void* visible = mvcc_->read(txn_, *chain);
                if (!visible) {
                    current_pos_++;
                    continue;
                }
            }
        }

        // Find which row group and offset
        size_t rg_idx = row_id / ROW_GROUP_SIZE;
        size_t offset = row_id % ROW_GROUP_SIZE;

        if (rg_idx < table_.row_group_count()) {
            auto& rg = table_.row_group(rg_idx);
            if (offset < rg.row_count()) {
                for (size_t c = 0; c < col_indices_.size(); c++) {
                    auto& col = rg.column(col_indices_[c]);
                    if (col.is_null(offset)) {
                        out.columns[c].push_back(nullptr);
                    } else {
                        switch (col.type()) {
                            case ColumnType::INT32:
                                out.columns[c].push_back(col.get_int32(offset));
                                break;
                            case ColumnType::INT64:
                                out.columns[c].push_back(col.get_int64(offset));
                                break;
                            case ColumnType::FLOAT64:
                                out.columns[c].push_back(col.get_double(offset));
                                break;
                            case ColumnType::VARCHAR:
                                out.columns[c].push_back(col.get_string(offset));
                                break;
                        }
                    }
                }
                out.row_count++;
            }
        }
        current_pos_++;
    }

    return out.row_count > 0;
}

void IndexScanOperator::close() {
    opened_ = false;
}

} // namespace columnardb
