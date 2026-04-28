#pragma once
/// @file parser.hpp
/// @brief Recursive-descent SQL parser for the ColumnarDB SQL subset.

#include "sql/lexer.hpp"
#include "sql/ast.hpp"
#include <memory>

namespace columnardb {
namespace sql {

/// @brief Hand-written recursive-descent parser for a SQL subset.
class Parser {
public:
    /// @brief Construct parser from SQL string
    explicit Parser(const std::string& sql);

    /// @brief Parse the SQL string into an AST
    Result<Stmt, ParseError> parse();

private:
    Lexer lexer_;
    Token current_;

    /// @brief Consume current token and advance
    Token consume();

    /// @brief Expect a specific token type; error if mismatch
    Token expect(TokenType type, const char* context = "");

    /// @brief Check if current token is of a given type
    bool check(TokenType type) const;

    /// @brief Check if current token matches and consume if so
    bool match(TokenType type);

    /// @brief Create a parse error at current position
    ParseError error(const std::string& msg) const;

    // ─── Statement parsers ──────────────────────────────────────
    std::unique_ptr<Stmt> parse_statement();
    std::unique_ptr<Stmt> parse_select_stmt();
    std::unique_ptr<Stmt> parse_insert_stmt();
    std::unique_ptr<Stmt> parse_create_stmt();
    std::unique_ptr<Stmt> parse_drop_stmt();
    std::unique_ptr<SelectStmt> parse_select();
    std::unique_ptr<InsertStmt> parse_insert();
    std::unique_ptr<CreateTableStmt> parse_create_table();
    std::unique_ptr<DropTableStmt> parse_drop_table();

    // ─── Expression parsers ─────────────────────────────────────
    std::unique_ptr<Expr> parse_expr();
    std::unique_ptr<Expr> parse_or_expr();
    std::unique_ptr<Expr> parse_and_expr();
    std::unique_ptr<Expr> parse_comparison();
    std::unique_ptr<Expr> parse_primary();
    std::unique_ptr<Expr> parse_select_item();

    // ─── Helpers ────────────────────────────────────────────────
    ColumnRef parse_column_ref();
    LiteralValue parse_literal_value();
    ColumnDefSQL parse_column_def();
    OrderSpec parse_order_spec();
    JoinClause parse_join();

    /// @brief Check if token is an aggregate keyword
    bool is_aggregate_keyword() const;
};

} // namespace sql
} // namespace columnardb
