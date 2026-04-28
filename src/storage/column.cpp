/// @file column.cpp
/// @brief Implementation of typed columnar storage with null bitmap and compression.

#include "storage/column.hpp"
#include <cassert>
#include <algorithm>
#include <unordered_set>
#include <stdexcept>
#include <functional>

namespace columnardb {

Column::Column(std::string name, ColumnType type)
    : name_(std::move(name)), type_(type) {}

size_t Column::size() const {
    if (compression_ == Compression::RLE) {
        switch (type_) {
            case ColumnType::INT32:  return rle_int32_ ? rle_int32_->logical_size() : 0;
            case ColumnType::INT64:  return rle_int64_ ? rle_int64_->logical_size() : 0;
            case ColumnType::FLOAT64: return rle_double_ ? rle_double_->logical_size() : 0;
            case ColumnType::VARCHAR: return rle_string_ ? rle_string_->logical_size() : 0;
        }
    }
    if (compression_ == Compression::DICTIONARY) {
        switch (type_) {
            case ColumnType::INT32:  return dict_int32_ ? dict_int32_->indices.size() : 0;
            case ColumnType::INT64:  return dict_int64_ ? dict_int64_->indices.size() : 0;
            case ColumnType::FLOAT64: return dict_double_ ? dict_double_->indices.size() : 0;
            case ColumnType::VARCHAR: return dict_string_ ? dict_string_->indices.size() : 0;
        }
    }
    switch (type_) {
        case ColumnType::INT32:  return data_int32_.size();
        case ColumnType::INT64:  return data_int64_.size();
        case ColumnType::FLOAT64: return data_double_.size();
        case ColumnType::VARCHAR: return data_string_.size();
    }
    return 0;
}

// ─── Null bitmap helpers ────────────────────────────────────────────

void Column::ensure_bitmap_capacity(size_t row_count) {
    size_t words_needed = (row_count + 63) / 64;
    if (null_bitmap_.size() < words_needed) {
        null_bitmap_.resize(words_needed, 0);
    }
}

void Column::set_valid(size_t row) {
    size_t word = row / 64;
    size_t bit = row % 64;
    null_bitmap_[word] |= (uint64_t(1) << bit);
}

bool Column::is_null(size_t row) const {
    size_t word = row / 64;
    size_t bit = row % 64;
    if (word >= null_bitmap_.size()) return true;
    return !(null_bitmap_[word] & (uint64_t(1) << bit));
}

// ─── Statistics updates ─────────────────────────────────────────────

template<typename T>
void Column::update_stats(const T& value) {
    stats_.row_count++;
    if (!stats_.initialized) {
        stats_.min_value = value;
        stats_.max_value = value;
        stats_.distinct_count = 1;
        stats_.initialized = true;
    } else {
        auto& mn = std::get<T>(stats_.min_value);
        auto& mx = std::get<T>(stats_.max_value);
        if (value < mn) mn = value;
        if (value > mx) mx = value;
    }
}

// ─── Append operations ──────────────────────────────────────────────

void Column::append_int32(int32_t value) {
    assert(type_ == ColumnType::INT32);
    size_t row = data_int32_.size();
    data_int32_.push_back(value);
    ensure_bitmap_capacity(row + 1);
    set_valid(row);
    update_stats(value);
}

void Column::append_int64(int64_t value) {
    assert(type_ == ColumnType::INT64);
    size_t row = data_int64_.size();
    data_int64_.push_back(value);
    ensure_bitmap_capacity(row + 1);
    set_valid(row);
    update_stats(value);
}

void Column::append_double(double value) {
    assert(type_ == ColumnType::FLOAT64);
    size_t row = data_double_.size();
    data_double_.push_back(value);
    ensure_bitmap_capacity(row + 1);
    set_valid(row);
    update_stats(value);
}

void Column::append_string(const std::string& value) {
    assert(type_ == ColumnType::VARCHAR);
    size_t row = data_string_.size();
    data_string_.push_back(value);
    ensure_bitmap_capacity(row + 1);
    set_valid(row);
    update_stats(value);
}

void Column::append_null() {
    size_t row = size();
    switch (type_) {
        case ColumnType::INT32:  data_int32_.push_back(0); break;
        case ColumnType::INT64:  data_int64_.push_back(0); break;
        case ColumnType::FLOAT64: data_double_.push_back(0.0); break;
        case ColumnType::VARCHAR: data_string_.emplace_back(); break;
    }
    ensure_bitmap_capacity(row + 1);
    // Don't set_valid — bit remains 0 (null)
    stats_.null_count++;
    stats_.row_count++;
}

// ─── Get operations ─────────────────────────────────────────────────

int32_t Column::get_int32(size_t row) const {
    if (compression_ == Compression::DICTIONARY && dict_int32_) {
        return dict_int32_->dictionary[dict_int32_->indices[row]];
    }
    if (compression_ == Compression::RLE && rle_int32_) {
        size_t offset = 0;
        for (size_t i = 0; i < rle_int32_->values.size(); i++) {
            offset += rle_int32_->run_lengths[i];
            if (row < offset) return rle_int32_->values[i];
        }
    }
    return data_int32_[row];
}

int64_t Column::get_int64(size_t row) const {
    if (compression_ == Compression::DICTIONARY && dict_int64_) {
        return dict_int64_->dictionary[dict_int64_->indices[row]];
    }
    if (compression_ == Compression::RLE && rle_int64_) {
        size_t offset = 0;
        for (size_t i = 0; i < rle_int64_->values.size(); i++) {
            offset += rle_int64_->run_lengths[i];
            if (row < offset) return rle_int64_->values[i];
        }
    }
    return data_int64_[row];
}

double Column::get_double(size_t row) const {
    if (compression_ == Compression::DICTIONARY && dict_double_) {
        return dict_double_->dictionary[dict_double_->indices[row]];
    }
    if (compression_ == Compression::RLE && rle_double_) {
        size_t offset = 0;
        for (size_t i = 0; i < rle_double_->values.size(); i++) {
            offset += rle_double_->run_lengths[i];
            if (row < offset) return rle_double_->values[i];
        }
    }
    return data_double_[row];
}

const std::string& Column::get_string(size_t row) const {
    if (compression_ == Compression::DICTIONARY && dict_string_) {
        return dict_string_->dictionary[dict_string_->indices[row]];
    }
    // RLE for strings would need static empty — use uncompressed path
    return data_string_[row];
}

// ─── Raw access ─────────────────────────────────────────────────────

const int32_t* Column::raw_int32() const {
    return data_int32_.data();
}

const int64_t* Column::raw_int64() const {
    return data_int64_.data();
}

const double* Column::raw_double() const {
    return data_double_.data();
}

const uint64_t* Column::null_bitmap() const {
    return null_bitmap_.data();
}

uint64_t* Column::null_bitmap_mut() {
    return null_bitmap_.data();
}

// ─── Compression ────────────────────────────────────────────────────

template<typename T>
static std::unique_ptr<RLEData<T>> build_rle(const std::vector<T>& data) {
    auto rle = std::make_unique<RLEData<T>>();
    if (data.empty()) return rle;
    T current = data[0];
    uint32_t count = 1;
    for (size_t i = 1; i < data.size(); i++) {
        if (data[i] == current) {
            count++;
        } else {
            rle->values.push_back(current);
            rle->run_lengths.push_back(count);
            current = data[i];
            count = 1;
        }
    }
    rle->values.push_back(current);
    rle->run_lengths.push_back(count);
    return rle;
}

template<typename T>
static std::unique_ptr<DictionaryData<T>> build_dict(const std::vector<T>& data) {
    auto dict = std::make_unique<DictionaryData<T>>();
    for (auto& val : data) {
        auto it = dict->lookup_map.find(val);
        if (it == dict->lookup_map.end()) {
            uint32_t idx = static_cast<uint32_t>(dict->dictionary.size());
            dict->dictionary.push_back(val);
            dict->lookup_map[val] = idx;
            dict->indices.push_back(idx);
        } else {
            dict->indices.push_back(it->second);
        }
    }
    return dict;
}

template<typename T>
static std::vector<T> decode_rle(const RLEData<T>& rle) {
    std::vector<T> out;
    out.reserve(rle.logical_size());
    for (size_t i = 0; i < rle.values.size(); i++) {
        for (uint32_t j = 0; j < rle.run_lengths[i]; j++) {
            out.push_back(rle.values[i]);
        }
    }
    return out;
}

template<typename T>
static std::vector<T> decode_dict(const DictionaryData<T>& dict) {
    std::vector<T> out;
    out.reserve(dict.indices.size());
    for (auto idx : dict.indices) {
        out.push_back(dict.dictionary[idx]);
    }
    return out;
}

void Column::compress_rle() {
    if (compression_ != Compression::NONE) return;
    switch (type_) {
        case ColumnType::INT32:  rle_int32_ = build_rle(data_int32_); break;
        case ColumnType::INT64:  rle_int64_ = build_rle(data_int64_); break;
        case ColumnType::FLOAT64: rle_double_ = build_rle(data_double_); break;
        case ColumnType::VARCHAR: rle_string_ = build_rle(data_string_); break;
    }
    compression_ = Compression::RLE;
}

void Column::compress_dictionary() {
    if (compression_ != Compression::NONE) return;
    switch (type_) {
        case ColumnType::INT32:  dict_int32_ = build_dict(data_int32_); break;
        case ColumnType::INT64:  dict_int64_ = build_dict(data_int64_); break;
        case ColumnType::FLOAT64: dict_double_ = build_dict(data_double_); break;
        case ColumnType::VARCHAR: dict_string_ = build_dict(data_string_); break;
    }
    compression_ = Compression::DICTIONARY;
}

void Column::decompress() {
    if (compression_ == Compression::RLE) {
        switch (type_) {
            case ColumnType::INT32:  if (rle_int32_) data_int32_ = decode_rle(*rle_int32_); rle_int32_.reset(); break;
            case ColumnType::INT64:  if (rle_int64_) data_int64_ = decode_rle(*rle_int64_); rle_int64_.reset(); break;
            case ColumnType::FLOAT64: if (rle_double_) data_double_ = decode_rle(*rle_double_); rle_double_.reset(); break;
            case ColumnType::VARCHAR: if (rle_string_) data_string_ = decode_rle(*rle_string_); rle_string_.reset(); break;
        }
    } else if (compression_ == Compression::DICTIONARY) {
        switch (type_) {
            case ColumnType::INT32:  if (dict_int32_) data_int32_ = decode_dict(*dict_int32_); dict_int32_.reset(); break;
            case ColumnType::INT64:  if (dict_int64_) data_int64_ = decode_dict(*dict_int64_); dict_int64_.reset(); break;
            case ColumnType::FLOAT64: if (dict_double_) data_double_ = decode_dict(*dict_double_); dict_double_.reset(); break;
            case ColumnType::VARCHAR: if (dict_string_) data_string_ = decode_dict(*dict_string_); dict_string_.reset(); break;
        }
    }
    compression_ = Compression::NONE;
}

} // namespace columnardb
