#pragma once
/// @file filter_operator.hpp
/// @brief Predicate filter operator for the volcano execution engine.

#include "executor/result_set.hpp"
#include <memory>
#include <string>
#include <functional>

namespace columnardb {

/// @brief Comparison operator enum
enum class CompOp {
    EQ,   ///< =
    NE,   ///< !=
    LT,   ///< <
    GT,   ///< >
    LE,   ///< <=
    GE,   ///< >=
};

/// @brief A single filter predicate: column OP value
struct Predicate {
    std::string column_name;
    CompOp op;
    Value value;
    size_t col_idx = 0;  ///< Resolved column index (set during open)
};

/// @brief Logical combination of predicates
enum class LogicOp { AND, OR };

/// @brief Filter operator: applies predicates to filter tuples from child operator
class FilterOperator : public Operator {
public:
    /// @brief Construct with a single predicate
    FilterOperator(std::unique_ptr<Operator> child, Predicate pred);

    /// @brief Construct with multiple predicates combined with AND/OR
    FilterOperator(std::unique_ptr<Operator> child, std::vector<Predicate> preds,
                   LogicOp logic = LogicOp::AND);

    void open() override;
    bool next(TupleBatch& out) override;
    void close() override;

private:
    std::unique_ptr<Operator> child_;
    std::vector<Predicate> predicates_;
    LogicOp logic_;
    TupleBatch input_batch_;

    /// @brief Evaluate a predicate on a value
    bool evaluate(const Predicate& pred, const Value& val) const;

    /// @brief Evaluate all predicates on a row
    bool evaluate_row(const TupleBatch& batch, size_t row) const;
};

/// @brief Projection operator: selects specific columns from tuples
class ProjectionOperator : public Operator {
public:
    ProjectionOperator(std::unique_ptr<Operator> child, std::vector<std::string> columns);

    void open() override;
    bool next(TupleBatch& out) override;
    void close() override;

private:
    std::unique_ptr<Operator> child_;
    std::vector<std::string> columns_;
    std::vector<size_t> col_indices_;
    TupleBatch input_batch_;
};

/// @brief Limit operator: returns at most N rows
class LimitOperator : public Operator {
public:
    LimitOperator(std::unique_ptr<Operator> child, size_t limit);

    void open() override;
    bool next(TupleBatch& out) override;
    void close() override;

private:
    std::unique_ptr<Operator> child_;
    size_t limit_;
    size_t emitted_ = 0;
};

} // namespace columnardb
