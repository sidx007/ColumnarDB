/// @file table.cpp
/// @brief Implementation of Table — collection of columns organized into row groups.

#include "storage/table.hpp"
#include <cassert>
#include <stdexcept>

namespace columnardb {

Table::Table(std::string name, std::vector<ColumnDef> schema)
    : name_(std::move(name)), schema_(std::move(schema))
{
    for (size_t i = 0; i < schema_.size(); i++) {
        column_name_map_[schema_[i].name] = i;
    }
}

size_t Table::row_count() const {
    std::shared_lock<std::shared_mutex> rg(table_mtx_);
    size_t total = 0;
    for (auto& rg_ptr : row_groups_) {
        total += rg_ptr->row_count();
    }
    return total;
}

std::optional<size_t> Table::column_index(const std::string& col_name) const {
    auto it = column_name_map_.find(col_name);
    if (it != column_name_map_.end()) return it->second;
    return std::nullopt;
}

std::optional<ColumnType> Table::column_type(const std::string& col_name) const {
    auto idx = column_index(col_name);
    if (!idx) return std::nullopt;
    return schema_[*idx].type;
}

RowGroup& Table::ensure_writable_row_group() {
    if (row_groups_.empty() || row_groups_.back()->is_full()) {
        row_groups_.push_back(std::make_unique<RowGroup>(schema_));
    }
    return *row_groups_.back();
}

void Table::insert_row(const std::vector<Value>& values, TxnContext* txn, MVCCManager* mvcc) {
    std::unique_lock<std::shared_mutex> wg(table_mtx_);
    if (values.size() != schema_.size()) {
        throw std::runtime_error("Column count mismatch in INSERT: expected " +
                                 std::to_string(schema_.size()) + ", got " +
                                 std::to_string(values.size()));
    }
    auto& rg = ensure_writable_row_group();
    rg.append_row(values);

    if (txn && mvcc) {
        uint64_t row_id = version_chains_.size();
        auto* chain = mvcc->create_chain(txn, &row_id, sizeof(row_id));
        version_chains_.push_back(chain);
    } else {
        version_chains_.push_back(nullptr);
    }
}

void Table::insert_rows(const std::vector<std::vector<Value>>& rows) {
    for (auto& row : rows) {
        insert_row(row);
    }
}

ColumnStats Table::column_stats(size_t col_idx) const {
    std::shared_lock<std::shared_mutex> rg(table_mtx_);
    ColumnStats merged;
    for (auto& rg : row_groups_) {
        auto& col = rg->column(col_idx);
        auto& s = col.stats();
        merged.row_count += s.row_count;
        merged.null_count += s.null_count;

        if (s.initialized) {
            if (!merged.initialized) {
                merged.min_value = s.min_value;
                merged.max_value = s.max_value;
                merged.initialized = true;
            } else {
                // Merge min/max based on column type
                switch (schema_[col_idx].type) {
                    case ColumnType::INT32:
                        if (std::get<int32_t>(s.min_value) < std::get<int32_t>(merged.min_value))
                            merged.min_value = s.min_value;
                        if (std::get<int32_t>(s.max_value) > std::get<int32_t>(merged.max_value))
                            merged.max_value = s.max_value;
                        break;
                    case ColumnType::INT64:
                        if (std::get<int64_t>(s.min_value) < std::get<int64_t>(merged.min_value))
                            merged.min_value = s.min_value;
                        if (std::get<int64_t>(s.max_value) > std::get<int64_t>(merged.max_value))
                            merged.max_value = s.max_value;
                        break;
                    case ColumnType::FLOAT64:
                        if (std::get<double>(s.min_value) < std::get<double>(merged.min_value))
                            merged.min_value = s.min_value;
                        if (std::get<double>(s.max_value) > std::get<double>(merged.max_value))
                            merged.max_value = s.max_value;
                        break;
                    case ColumnType::VARCHAR:
                        if (std::get<std::string>(s.min_value) < std::get<std::string>(merged.min_value))
                            merged.min_value = s.min_value;
                        if (std::get<std::string>(s.max_value) > std::get<std::string>(merged.max_value))
                            merged.max_value = s.max_value;
                        break;
                }
            }
        }
    }
    return merged;
}

} // namespace columnardb
