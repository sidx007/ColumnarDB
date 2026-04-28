/// @file row_group.cpp
/// @brief Implementation of row group — a chunk of rows stored in columnar format.

#include "storage/row_group.hpp"
#include <cassert>
#include <stdexcept>

namespace columnardb {

RowGroup::RowGroup(const std::vector<ColumnDef>& schema) {
    columns_.reserve(schema.size());
    for (auto& def : schema) {
        columns_.emplace_back(def.name, def.type);
    }
}

Column* RowGroup::column_by_name(const std::string& name) {
    for (auto& col : columns_) {
        if (col.name() == name) return &col;
    }
    return nullptr;
}

const Column* RowGroup::column_by_name(const std::string& name) const {
    for (auto& col : columns_) {
        if (col.name() == name) return &col;
    }
    return nullptr;
}

void RowGroup::append_row(const std::vector<Value>& values) {
    assert(values.size() == columns_.size());
    if (is_full()) {
        throw std::runtime_error("RowGroup is full");
    }

    for (size_t i = 0; i < values.size(); i++) {
        std::visit([&](auto&& v) {
            using T = std::decay_t<decltype(v)>;
            if constexpr (std::is_same_v<T, std::nullptr_t>) {
                columns_[i].append_null();
            } else if constexpr (std::is_same_v<T, int32_t>) {
                columns_[i].append_int32(v);
            } else if constexpr (std::is_same_v<T, int64_t>) {
                columns_[i].append_int64(v);
            } else if constexpr (std::is_same_v<T, double>) {
                columns_[i].append_double(v);
            } else if constexpr (std::is_same_v<T, std::string>) {
                columns_[i].append_string(v);
            }
        }, values[i]);
    }
    row_count_++;
}

} // namespace columnardb
