#pragma once
/// @file hash_join_operator.hpp
/// @brief Hash join operator — build phase on inner, probe phase on outer.

#include "executor/result_set.hpp"
#include <memory>
#include <string>
#include <vector>
#include <unordered_map>

namespace columnardb {

/// @brief Hash join operator: joins two tables using a hash table
///
/// Build phase: consume the entire inner (right) input and build a hash table on the join key.
/// Probe phase: for each outer (left) tuple, probe the hash table for matches.
class HashJoinOperator : public Operator {
public:
    /// @brief Construct hash join
    /// @param outer Left/outer input
    /// @param inner Right/inner input (build side)
    /// @param outer_col Join column name in outer
    /// @param inner_col Join column name in inner
    HashJoinOperator(std::unique_ptr<Operator> outer,
                     std::unique_ptr<Operator> inner,
                     std::string outer_col,
                     std::string inner_col);

    void open() override;
    bool next(TupleBatch& out) override;
    void close() override;

private:
    std::unique_ptr<Operator> outer_;
    std::unique_ptr<Operator> inner_;
    std::string outer_col_;
    std::string inner_col_;
    size_t outer_col_idx_ = 0;
    size_t inner_col_idx_ = 0;

    /// @brief Hash table: join key → vector of matching inner rows
    std::unordered_map<std::string, std::vector<std::vector<Value>>> hash_table_;

    /// @brief Column metadata from inner side
    std::vector<std::string> inner_col_names_;
    std::vector<ColumnType> inner_col_types_;

    bool built_ = false;
    TupleBatch outer_batch_;
    size_t outer_row_ = 0;
    size_t match_idx_ = 0;
    std::vector<std::vector<Value>>* current_matches_ = nullptr;
    bool outer_exhausted_ = false;

    /// @brief Build the hash table from the inner input
    void build_hash_table();
};

} // namespace columnardb
