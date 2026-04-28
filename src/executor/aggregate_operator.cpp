/// @file aggregate_operator.cpp
/// @brief Implementation of hash-based aggregation operator.

#include "executor/aggregate_operator.hpp"
#include <cassert>
#include <sstream>
#include <limits>
#include <cmath>

namespace columnardb {

AggregateOperator::AggregateOperator(std::unique_ptr<Operator> child,
                                     std::vector<std::string> group_by_cols,
                                     std::vector<AggDef> agg_defs)
    : child_(std::move(child))
    , group_by_cols_(std::move(group_by_cols))
    , agg_defs_(std::move(agg_defs)) {}

void AggregateOperator::open() {
    child_->open();
    groups_.clear();
    group_values_.clear();
    consumed_ = false;
    emitted_ = false;
}

std::string AggregateOperator::make_group_key(const TupleBatch& batch, size_t row) const {
    if (group_col_indices_.empty()) return "__all__";
    std::ostringstream oss;
    for (size_t i = 0; i < group_col_indices_.size(); i++) {
        if (i > 0) oss << "|";
        oss << value_to_string(batch.columns[group_col_indices_[i]][row]);
    }
    return oss.str();
}

void AggregateOperator::update_agg(AggState& state, const AggDef& def, const Value& val) {
    bool is_null = std::holds_alternative<std::nullptr_t>(val);

    if (def.func == AggFunc::COUNT_STAR) {
        state.count++;
        return;
    }

    if (is_null) return;

    state.count++;

    double numeric_val = 0.0;
    if (auto* v = std::get_if<int32_t>(&val)) numeric_val = *v;
    else if (auto* v = std::get_if<int64_t>(&val)) numeric_val = static_cast<double>(*v);
    else if (auto* v = std::get_if<double>(&val)) numeric_val = *v;

    switch (def.func) {
        case AggFunc::COUNT:
            break;
        case AggFunc::SUM:
        case AggFunc::AVG:
            state.sum += numeric_val;
            break;
        case AggFunc::MIN:
            if (!state.initialized) {
                state.min_val = val;
                state.initialized = true;
            } else {
                double curr_min = 0.0;
                if (auto* v = std::get_if<int32_t>(&state.min_val)) curr_min = *v;
                else if (auto* v = std::get_if<int64_t>(&state.min_val)) curr_min = static_cast<double>(*v);
                else if (auto* v = std::get_if<double>(&state.min_val)) curr_min = *v;
                if (numeric_val < curr_min) state.min_val = val;
            }
            break;
        case AggFunc::MAX:
            if (!state.initialized) {
                state.max_val = val;
                state.initialized = true;
            } else {
                double curr_max = 0.0;
                if (auto* v = std::get_if<int32_t>(&state.max_val)) curr_max = *v;
                else if (auto* v = std::get_if<int64_t>(&state.max_val)) curr_max = static_cast<double>(*v);
                else if (auto* v = std::get_if<double>(&state.max_val)) curr_max = *v;
                if (numeric_val > curr_max) state.max_val = val;
            }
            break;
        default:
            break;
    }
}

Value AggregateOperator::finalize_agg(const AggState& state, const AggDef& def) const {
    switch (def.func) {
        case AggFunc::COUNT_STAR:
        case AggFunc::COUNT:
            return static_cast<int64_t>(state.count);
        case AggFunc::SUM:
            return state.sum;
        case AggFunc::AVG:
            if (state.count == 0) return nullptr;
            return state.sum / static_cast<double>(state.count);
        case AggFunc::MIN:
            if (!state.initialized) return nullptr;
            return state.min_val;
        case AggFunc::MAX:
            if (!state.initialized) return nullptr;
            return state.max_val;
    }
    return nullptr;
}

bool AggregateOperator::next(TupleBatch& out) {
    if (emitted_) return false;

    if (!consumed_) {
        TupleBatch batch;
        bool first = true;
        while (child_->next(batch)) {
            if (first) {
                for (auto& gb : group_by_cols_) {
                    for (size_t i = 0; i < batch.column_names.size(); i++) {
                        if (batch.column_names[i] == gb) {
                            group_col_indices_.push_back(i);
                            break;
                        }
                    }
                }
                for (auto& agg : agg_defs_) {
                    if (!agg.column_name.empty()) {
                        for (size_t i = 0; i < batch.column_names.size(); i++) {
                            if (batch.column_names[i] == agg.column_name) {
                                agg.col_idx = i;
                                break;
                            }
                        }
                    }
                }
                first = false;
            }

            for (size_t r = 0; r < batch.row_count; r++) {
                std::string key = make_group_key(batch, r);

                auto& states = groups_[key];
                if (states.empty()) {
                    states.resize(agg_defs_.size());
                    auto& gvals = group_values_[key];
                    for (auto idx : group_col_indices_) {
                        gvals.push_back(batch.columns[idx][r]);
                    }
                }

                for (size_t a = 0; a < agg_defs_.size(); a++) {
                    Value val = nullptr;
                    if (!agg_defs_[a].column_name.empty()) {
                        val = batch.columns[agg_defs_[a].col_idx][r];
                    }
                    update_agg(states[a], agg_defs_[a], val);
                }
            }
        }
        consumed_ = true;
    }

    out.column_names.clear();
    out.column_types.clear();
    out.columns.clear();
    out.row_count = 0;

    for (auto& gb : group_by_cols_) {
        out.column_names.push_back(gb);
        out.column_types.push_back(ColumnType::VARCHAR);
    }
    for (auto& agg : agg_defs_) {
        out.column_names.push_back(agg.alias.empty() ? agg.column_name : agg.alias);
        if (agg.func == AggFunc::COUNT || agg.func == AggFunc::COUNT_STAR) {
            out.column_types.push_back(ColumnType::INT64);
        } else {
            out.column_types.push_back(ColumnType::FLOAT64);
        }
    }

    out.columns.resize(out.column_names.size());

    for (auto& [key, states] : groups_) {
        size_t col = 0;
        if (group_values_.count(key)) {
            for (auto& val : group_values_[key]) {
                out.columns[col++].push_back(val);
            }
        }
        for (size_t a = 0; a < agg_defs_.size(); a++) {
            out.columns[col++].push_back(finalize_agg(states[a], agg_defs_[a]));
        }
        out.row_count++;
    }

    emitted_ = true;
    return out.row_count > 0;
}

void AggregateOperator::close() {
    child_->close();
    groups_.clear();
    group_values_.clear();
}

} // namespace columnardb
