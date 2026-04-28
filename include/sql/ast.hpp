#pragma once
/// @file ast.hpp
/// @brief AST node types for the ColumnarDB SQL parser.

#include <string>
#include <vector>
#include <memory>
#include <variant>
#include <optional>

namespace columnardb {
namespace sql {

// Forward declarations
struct Expr;
struct Stmt;

/// @brief Column reference (possibly qualified: table.column)
struct ColumnRef {
    std::string table;   ///< Table name or alias (empty if unqualified)
    std::string column;  ///< Column name
};

/// @brief Literal value
using LiteralValue = std::variant<int64_t, double, std::string, std::nullptr_t>;

/// @brief Aggregate function call
struct AggregateCall {
    std::string func;    ///< COUNT, SUM, AVG, MIN, MAX
    std::string column;  ///< Column name (empty for COUNT(*))
    bool is_star = false;///< true for COUNT(*)
};

/// @brief Expression node
struct Expr {
    enum class Type {
        COLUMN_REF,
        LITERAL,
        AGGREGATE,
        BINARY_OP,
        UNARY_OP,
        IS_NULL,
        IS_NOT_NULL,
        IN_LIST,
        BETWEEN,
        STAR  // SELECT *
    };

    Type type;

    // Data depending on type
    ColumnRef col_ref;
    LiteralValue literal;
    AggregateCall aggregate;

    std::string op;  // For BINARY_OP: "=", "!=", "<", ">", "<=", ">=", "AND", "OR"
    std::unique_ptr<Expr> left;
    std::unique_ptr<Expr> right;

    // For IN (list)
    std::vector<LiteralValue> in_values;

    // For BETWEEN
    std::unique_ptr<Expr> between_low;
    std::unique_ptr<Expr> between_high;

    // Alias (AS name)
    std::string alias;

    Expr() : type(Type::LITERAL) {}
};

/// @brief ORDER BY specification
struct OrderSpec {
    std::string column;
    bool ascending = true;
};

/// @brief JOIN clause
struct JoinClause {
    std::string table_name;
    std::string alias;
    std::string left_col;   ///< Left table's join column
    std::string right_col;  ///< Right table's join column
};

/// @brief SELECT statement
struct SelectStmt {
    std::vector<std::unique_ptr<Expr>> select_list;  ///< Columns/expressions to select
    std::string from_table;
    std::string from_alias;
    std::optional<JoinClause> join;
    std::unique_ptr<Expr> where_clause;
    std::vector<std::string> group_by;
    std::vector<OrderSpec> order_by;
    std::optional<int64_t> limit;
};

/// @brief INSERT statement
struct InsertStmt {
    std::string table_name;
    std::vector<std::string> columns;
    std::vector<std::vector<LiteralValue>> values; ///< Rows of values
};

/// @brief Column definition in CREATE TABLE
struct ColumnDefSQL {
    std::string name;
    std::string type_name;  ///< INT, BIGINT, DOUBLE, VARCHAR(n)
    int varchar_len = 0;
};

/// @brief CREATE TABLE statement
struct CreateTableStmt {
    std::string table_name;
    std::vector<ColumnDefSQL> columns;
};

/// @brief DROP TABLE statement
struct DropTableStmt {
    std::string table_name;
};

/// @brief Top-level statement
struct Stmt {
    enum class Type { SELECT, INSERT, CREATE_TABLE, DROP_TABLE };
    Type type;

    std::unique_ptr<SelectStmt> select;
    std::unique_ptr<InsertStmt> insert;
    std::unique_ptr<CreateTableStmt> create_table;
    std::unique_ptr<DropTableStmt> drop_table;
};

/// @brief Parse error
struct ParseError {
    std::string message;
    size_t line = 0;
    size_t col = 0;
};

/// @brief Result type for parser (C++17 compatible)
template<typename T, typename E>
struct Result {
    std::unique_ptr<T> value;
    std::optional<E> error;

    bool ok() const { return value != nullptr; }

    static Result ok_result(std::unique_ptr<T> val) {
        Result r;
        r.value = std::move(val);
        return r;
    }

    static Result err_result(E err) {
        Result r;
        r.error = std::move(err);
        return r;
    }
};

} // namespace sql
} // namespace columnardb
