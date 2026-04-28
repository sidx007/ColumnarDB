/// @file filter_operator.cpp
/// @brief Implementation of filter, projection, and limit operators.

#include "executor/filter_operator.hpp"
#include <algorithm>
#include <cassert>

namespace columnardb {

// ═══════════════════════════════════════════════════════════════════
// Value comparison helpers
// ═══════════════════════════════════════════════════════════════════

namespace {

template<typename T>
bool compare_values(const T& a, const T& b, CompOp op) {
    switch (op) {
        case CompOp::EQ: return a == b;
        case CompOp::NE: return a != b;
        case CompOp::LT: return a < b;
        case CompOp::GT: return a > b;
        case CompOp::LE: return a <= b;
        case CompOp::GE: return a >= b;
    }
    return false;
}

} // anonymous namespace

// ═══════════════════════════════════════════════════════════════════
// FilterOperator
// ═══════════════════════════════════════════════════════════════════

FilterOperator::FilterOperator(std::unique_ptr<Operator> child, Predicate pred)
    : child_(std::move(child)), logic_(LogicOp::AND)
{
    predicates_.push_back(std::move(pred));
}

FilterOperator::FilterOperator(std::unique_ptr<Operator> child,
                               std::vector<Predicate> preds, LogicOp logic)
    : child_(std::move(child)), predicates_(std::move(preds)), logic_(logic) {}

void FilterOperator::open() {
    child_->open();
}

bool FilterOperator::evaluate(const Predicate& pred, const Value& val) const {
    // NULL handling: NULL compared with anything is false
    if (std::holds_alternative<std::nullptr_t>(val)) return false;
    if (std::holds_alternative<std::nullptr_t>(pred.value)) return false;

    return std::visit([&](auto&& pred_val) -> bool {
        using PT = std::decay_t<decltype(pred_val)>;
        if constexpr (std::is_same_v<PT, std::nullptr_t>) {
            return false;
        } else {
            if (auto* v = std::get_if<PT>(&val)) {
                return compare_values(*v, pred_val, pred.op);
            }
            // Type coercion: int32 vs int64
            if constexpr (std::is_same_v<PT, int64_t>) {
                if (auto* v = std::get_if<int32_t>(&val)) {
                    return compare_values(static_cast<int64_t>(*v), pred_val, pred.op);
                }
            }
            if constexpr (std::is_same_v<PT, int32_t>) {
                if (auto* v = std::get_if<int64_t>(&val)) {
                    return compare_values(*v, static_cast<int64_t>(pred_val), pred.op);
                }
            }
            // int to double coercion
            if constexpr (std::is_same_v<PT, double>) {
                if (auto* v = std::get_if<int32_t>(&val)) {
                    return compare_values(static_cast<double>(*v), pred_val, pred.op);
                }
                if (auto* v = std::get_if<int64_t>(&val)) {
                    return compare_values(static_cast<double>(*v), pred_val, pred.op);
                }
            }
            return false;
        }
    }, pred.value);
}

bool FilterOperator::evaluate_row(const TupleBatch& batch, size_t row) const {
    if (logic_ == LogicOp::AND) {
        for (auto& pred : predicates_) {
            if (!evaluate(pred, batch.columns[pred.col_idx][row])) return false;
        }
        return true;
    } else {
        for (auto& pred : predicates_) {
            if (evaluate(pred, batch.columns[pred.col_idx][row])) return true;
        }
        return false;
    }
}

bool FilterOperator::next(TupleBatch& out) {
    while (true) {
        if (!child_->next(input_batch_)) return false;

        // Resolve predicate column indices
        for (auto& pred : predicates_) {
            for (size_t i = 0; i < input_batch_.column_names.size(); i++) {
                if (input_batch_.column_names[i] == pred.column_name) {
                    pred.col_idx = i;
                    break;
                }
            }
        }

        out.column_names = input_batch_.column_names;
        out.column_types = input_batch_.column_types;
        out.columns.resize(input_batch_.column_names.size());
        for (auto& col : out.columns) col.clear();
        out.row_count = 0;

        for (size_t r = 0; r < input_batch_.row_count; r++) {
            if (evaluate_row(input_batch_, r)) {
                for (size_t c = 0; c < input_batch_.columns.size(); c++) {
                    out.columns[c].push_back(input_batch_.columns[c][r]);
                }
                out.row_count++;
            }
        }

        if (out.row_count > 0) return true;
    }
}

void FilterOperator::close() {
    child_->close();
}

// ═══════════════════════════════════════════════════════════════════
// ProjectionOperator
// ═══════════════════════════════════════════════════════════════════

ProjectionOperator::ProjectionOperator(std::unique_ptr<Operator> child,
                                       std::vector<std::string> columns)
    : child_(std::move(child)), columns_(std::move(columns)) {}

void ProjectionOperator::open() {
    child_->open();
}

bool ProjectionOperator::next(TupleBatch& out) {
    if (!child_->next(input_batch_)) return false;

    // Resolve column indices on first call
    if (col_indices_.empty()) {
        for (auto& name : columns_) {
            for (size_t i = 0; i < input_batch_.column_names.size(); i++) {
                if (input_batch_.column_names[i] == name) {
                    col_indices_.push_back(i);
                    break;
                }
            }
        }
    }

    out.column_names = columns_;
    out.column_types.clear();
    for (auto idx : col_indices_) {
        out.column_types.push_back(input_batch_.column_types[idx]);
    }
    out.columns.resize(columns_.size());
    for (auto& col : out.columns) col.clear();
    out.row_count = input_batch_.row_count;

    for (size_t c = 0; c < col_indices_.size(); c++) {
        out.columns[c] = input_batch_.columns[col_indices_[c]];
    }

    return true;
}

void ProjectionOperator::close() {
    child_->close();
}

// ═══════════════════════════════════════════════════════════════════
// LimitOperator
// ═══════════════════════════════════════════════════════════════════

LimitOperator::LimitOperator(std::unique_ptr<Operator> child, size_t limit)
    : child_(std::move(child)), limit_(limit) {}

void LimitOperator::open() {
    emitted_ = 0;
    child_->open();
}

bool LimitOperator::next(TupleBatch& out) {
    if (emitted_ >= limit_) return false;

    TupleBatch input;
    if (!child_->next(input)) return false;

    size_t remaining = limit_ - emitted_;
    size_t to_emit = std::min(input.row_count, remaining);

    out.column_names = input.column_names;
    out.column_types = input.column_types;
    out.columns.resize(input.columns.size());
    for (auto& col : out.columns) col.clear();
    out.row_count = 0;

    for (size_t r = 0; r < to_emit; r++) {
        for (size_t c = 0; c < input.columns.size(); c++) {
            out.columns[c].push_back(input.columns[c][r]);
        }
        out.row_count++;
    }

    emitted_ += to_emit;
    return out.row_count > 0;
}

void LimitOperator::close() {
    child_->close();
}

} // namespace columnardb
