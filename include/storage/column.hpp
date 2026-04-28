#pragma once
/// @file column.hpp
/// @brief Typed columnar storage with null bitmap, compression, and statistics.

#include <cstddef>
#include <cstdint>
#include <string>
#include <variant>
#include <vector>
#include <optional>
#include <algorithm>
#include <limits>
#include <unordered_map>
#include <memory>

namespace columnardb {

/// @brief Column data types
enum class ColumnType : uint8_t {
    INT32,
    INT64,
    FLOAT64,
    VARCHAR
};

/// @brief String representation of column type
inline const char* column_type_name(ColumnType t) {
    switch (t) {
        case ColumnType::INT32:   return "INT";
        case ColumnType::INT64:   return "BIGINT";
        case ColumnType::FLOAT64: return "DOUBLE";
        case ColumnType::VARCHAR: return "VARCHAR";
    }
    return "UNKNOWN";
}

/// @brief Parse column type from string
inline std::optional<ColumnType> parse_column_type(const std::string& s) {
    if (s == "INT" || s == "INT32" || s == "INTEGER") return ColumnType::INT32;
    if (s == "BIGINT" || s == "INT64") return ColumnType::INT64;
    if (s == "DOUBLE" || s == "FLOAT64" || s == "FLOAT") return ColumnType::FLOAT64;
    if (s.substr(0, 7) == "VARCHAR") return ColumnType::VARCHAR;
    return std::nullopt;
}

/// @brief Compression mode for a column
enum class Compression : uint8_t {
    NONE,
    RLE,
    DICTIONARY
};

/// @brief Column statistics maintained during inserts
struct ColumnStats {
    std::variant<int32_t, int64_t, double, std::string> min_value;
    std::variant<int32_t, int64_t, double, std::string> max_value;
    uint64_t null_count = 0;
    uint64_t distinct_count = 0;
    uint64_t row_count = 0;
    bool initialized = false;
};

/// @brief RLE-encoded data: pairs of (value, run_length)
template<typename T>
struct RLEData {
    std::vector<T> values;
    std::vector<uint32_t> run_lengths;

    /// @brief Total number of logical elements
    size_t logical_size() const {
        size_t total = 0;
        for (auto rl : run_lengths) total += rl;
        return total;
    }
};

/// @brief Dictionary-encoded data: dictionary + indices
template<typename T>
struct DictionaryData {
    std::vector<T> dictionary;                     ///< Unique values
    std::vector<uint32_t> indices;                 ///< Index into dictionary per row
    std::unordered_map<T, uint32_t> lookup_map;    ///< Value → dictionary index (for building)
};

/// @brief Typed columnar storage with null bitmap and statistics
class Column {
public:
    /// @brief Construct a column with the given name and type
    Column(std::string name, ColumnType type);

    /// @brief Get the column name
    const std::string& name() const { return name_; }

    /// @brief Get the column type
    ColumnType type() const { return type_; }

    /// @brief Get current compression mode
    Compression compression() const { return compression_; }

    /// @brief Get column statistics
    const ColumnStats& stats() const { return stats_; }

    /// @brief Number of rows in this column
    size_t size() const;

    // ─── Insertion ──────────────────────────────────────────────
    /// @brief Append an int32 value
    void append_int32(int32_t value);
    /// @brief Append an int64 value
    void append_int64(int64_t value);
    /// @brief Append a double value
    void append_double(double value);
    /// @brief Append a string value
    void append_string(const std::string& value);
    /// @brief Append a null value
    void append_null();

    // ─── Access ─────────────────────────────────────────────────
    /// @brief Check if row is null
    bool is_null(size_t row) const;
    /// @brief Get int32 value at row (undefined if null)
    int32_t get_int32(size_t row) const;
    /// @brief Get int64 value at row
    int64_t get_int64(size_t row) const;
    /// @brief Get double value at row
    double get_double(size_t row) const;
    /// @brief Get string value at row
    const std::string& get_string(size_t row) const;

    // ─── Raw access for SIMD ────────────────────────────────────
    /// @brief Get raw int32 data pointer (for SIMD kernels)
    const int32_t* raw_int32() const;
    /// @brief Get raw int64 data pointer
    const int64_t* raw_int64() const;
    /// @brief Get raw double data pointer
    const double* raw_double() const;
    /// @brief Get null bitmap pointer
    const uint64_t* null_bitmap() const;
    /// @brief Get mutable null bitmap pointer
    uint64_t* null_bitmap_mut();

    // ─── Compression ────────────────────────────────────────────
    /// @brief Compress column data using RLE encoding
    void compress_rle();
    /// @brief Compress column data using dictionary encoding
    void compress_dictionary();
    /// @brief Decompress back to NONE
    void decompress();

private:
    std::string name_;
    ColumnType type_;
    Compression compression_ = Compression::NONE;
    ColumnStats stats_;

    // Raw uncompressed data
    std::vector<int32_t> data_int32_;
    std::vector<int64_t> data_int64_;
    std::vector<double> data_double_;
    std::vector<std::string> data_string_;

    // Null bitmap: bit i set means row i is NOT null
    std::vector<uint64_t> null_bitmap_;

    // Compressed data (active when compression_ != NONE)
    std::unique_ptr<RLEData<int32_t>> rle_int32_;
    std::unique_ptr<RLEData<int64_t>> rle_int64_;
    std::unique_ptr<RLEData<double>> rle_double_;
    std::unique_ptr<RLEData<std::string>> rle_string_;

    std::unique_ptr<DictionaryData<int32_t>> dict_int32_;
    std::unique_ptr<DictionaryData<int64_t>> dict_int64_;
    std::unique_ptr<DictionaryData<double>> dict_double_;
    std::unique_ptr<DictionaryData<std::string>> dict_string_;

    /// @brief Ensure null bitmap has enough words for row_count rows
    void ensure_bitmap_capacity(size_t row_count);

    /// @brief Set bit in null bitmap (bit set = NOT null)
    void set_valid(size_t row);

    /// @brief Update statistics after inserting a value
    template<typename T>
    void update_stats(const T& value);
};

/// @brief Schema column definition
struct ColumnDef {
    std::string name;
    ColumnType type;
    size_t varchar_len = 0;  // Only for VARCHAR(n)
};

} // namespace columnardb
