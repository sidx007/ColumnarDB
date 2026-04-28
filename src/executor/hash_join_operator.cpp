/// @file hash_join_operator.cpp
/// @brief Implementation of hash join operator.

#include "executor/hash_join_operator.hpp"
#include <sstream>

namespace columnardb {

HashJoinOperator::HashJoinOperator(std::unique_ptr<Operator> outer,
                                   std::unique_ptr<Operator> inner,
                                   std::string outer_col, std::string inner_col)
    : outer_(std::move(outer)), inner_(std::move(inner))
    , outer_col_(std::move(outer_col)), inner_col_(std::move(inner_col)) {}

void HashJoinOperator::open() {
    inner_->open();
    outer_->open();
    built_ = false;
    outer_exhausted_ = false;
    outer_row_ = 0;
    match_idx_ = 0;
    current_matches_ = nullptr;
    outer_batch_.row_count = 0;
}

void HashJoinOperator::build_hash_table() {
    TupleBatch batch;
    while (inner_->next(batch)) {
        if (inner_col_names_.empty()) {
            inner_col_names_ = batch.column_names;
            inner_col_types_ = batch.column_types;
            for (size_t i = 0; i < batch.column_names.size(); i++) {
                if (batch.column_names[i] == inner_col_) {
                    inner_col_idx_ = i;
                    break;
                }
            }
        }
        for (size_t r = 0; r < batch.row_count; r++) {
            std::string key = value_to_string(batch.columns[inner_col_idx_][r]);
            std::vector<Value> row;
            for (size_t c = 0; c < batch.columns.size(); c++) {
                row.push_back(batch.columns[c][r]);
            }
            hash_table_[key].push_back(std::move(row));
        }
    }
    built_ = true;
}

bool HashJoinOperator::next(TupleBatch& out) {
    if (!built_) build_hash_table();
    
    out.column_names.clear();
    out.column_types.clear();
    out.columns.clear();
    out.row_count = 0;

    while (true) {
        // Try to emit from current matches
        if (current_matches_ && match_idx_ < current_matches_->size()) {
            if (out.column_names.empty()) {
                // Build output schema: outer cols + inner cols (minus join col)
                for (auto& n : outer_batch_.column_names) out.column_names.push_back(n);
                for (auto& t : outer_batch_.column_types) out.column_types.push_back(t);
                for (size_t i = 0; i < inner_col_names_.size(); i++) {
                    if (i != inner_col_idx_) {
                        out.column_names.push_back(inner_col_names_[i]);
                        out.column_types.push_back(inner_col_types_[i]);
                    }
                }
                out.columns.resize(out.column_names.size());
            }

            while (match_idx_ < current_matches_->size() && out.row_count < 1024) {
                size_t col = 0;
                for (size_t c = 0; c < outer_batch_.columns.size(); c++) {
                    out.columns[col++].push_back(outer_batch_.columns[c][outer_row_]);
                }
                auto& inner_row = (*current_matches_)[match_idx_];
                for (size_t i = 0; i < inner_row.size(); i++) {
                    if (i != inner_col_idx_) {
                        out.columns[col++].push_back(inner_row[i]);
                    }
                }
                out.row_count++;
                match_idx_++;
            }
            if (out.row_count > 0) return true;
        }

        // Advance outer row
        outer_row_++;
        match_idx_ = 0;
        current_matches_ = nullptr;

        // Need more outer tuples?
        while (outer_row_ >= outer_batch_.row_count) {
            if (outer_exhausted_) return out.row_count > 0;
            if (!outer_->next(outer_batch_)) {
                outer_exhausted_ = true;
                return out.row_count > 0;
            }
            // Resolve outer join col
            for (size_t i = 0; i < outer_batch_.column_names.size(); i++) {
                if (outer_batch_.column_names[i] == outer_col_) {
                    outer_col_idx_ = i;
                    break;
                }
            }
            outer_row_ = 0;
        }

        // Probe hash table
        std::string key = value_to_string(outer_batch_.columns[outer_col_idx_][outer_row_]);
        auto it = hash_table_.find(key);
        if (it != hash_table_.end()) {
            current_matches_ = &it->second;
            match_idx_ = 0;
        }
    }
}

void HashJoinOperator::close() {
    outer_->close();
    inner_->close();
    hash_table_.clear();
}

} // namespace columnardb
