#pragma once
/// @file aggregate_operator.hpp
/// @brief Hash-based aggregation operator for GROUP BY with running aggregates.

#include "executor/result_set.hpp"
#include <memory>
#include <string>
#include <vector>
#include <unordered_map>

namespace columnardb {

/// @brief Aggregate function type
enum class AggFunc {
    COUNT_STAR,  ///< COUNT(*)
    COUNT,       ///< COUNT(col)
    SUM,         ///< SUM(col)
    AVG,         ///< AVG(col)
    MIN,         ///< MIN(col)
    MAX,         ///< MAX(col)
};

/// @brief Definition of an aggregate computation
struct AggDef {
    AggFunc func;
    std::string column_name;  ///< Source column (empty for COUNT(*))
    std::string alias;        ///< Output column name
    size_t col_idx = 0;       ///< Resolved column index
};

/// @brief Running aggregate state for one group
struct AggState {
    int64_t count = 0;
    double sum = 0.0;
    Value min_val;
    Value max_val;
    bool initialized = false;
};

/// @brief Hash-based aggregate operator (GROUP BY + running SUM/COUNT/AVG/MIN/MAX)
class AggregateOperator : public Operator {
public:
    /// @brief Construct with group-by columns and aggregate definitions
    AggregateOperator(std::unique_ptr<Operator> child,
                      std::vector<std::string> group_by_cols,
                      std::vector<AggDef> agg_defs);

    void open() override;
    bool next(TupleBatch& out) override;
    void close() override;

private:
    std::unique_ptr<Operator> child_;
    std::vector<std::string> group_by_cols_;
    std::vector<AggDef> agg_defs_;
    std::vector<size_t> group_col_indices_;

    /// @brief Hash map: group key → vector of AggState (one per agg def)
    std::unordered_map<std::string, std::vector<AggState>> groups_;
    /// @brief Group key → group values (for output)
    std::unordered_map<std::string, std::vector<Value>> group_values_;

    bool consumed_ = false;
    bool emitted_ = false;

    /// @brief Build group key string from a row
    std::string make_group_key(const TupleBatch& batch, size_t row) const;

    /// @brief Update aggregate state for a group
    void update_agg(AggState& state, const AggDef& def, const Value& val);

    /// @brief Finalize an aggregate (e.g., compute AVG from sum/count)
    Value finalize_agg(const AggState& state, const AggDef& def) const;
};

} // namespace columnardb
