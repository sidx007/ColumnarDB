/// @file parser.cpp
/// @brief Recursive-descent SQL parser implementation.

#include "sql/parser.hpp"
#include <stdexcept>
#include <algorithm>
#include <cctype>

namespace columnardb {
namespace sql {

Parser::Parser(const std::string& sql) : lexer_(sql) {
    current_ = lexer_.next_token();
}

Token Parser::consume() {
    Token tok = current_;
    current_ = lexer_.next_token();
    return tok;
}

bool Parser::check(TokenType type) const {
    return current_.type == type;
}

bool Parser::match(TokenType type) {
    if (check(type)) {
        consume();
        return true;
    }
    return false;
}

Token Parser::expect(TokenType type, const char* context) {
    if (!check(type)) {
        std::string msg = "Expected ";
        msg += token_type_name(type);
        if (context[0]) { msg += " in "; msg += context; }
        msg += ", got ";
        msg += token_type_name(current_.type);
        msg += " '";
        msg += current_.value;
        msg += "'";
        throw std::runtime_error(msg);
    }
    return consume();
}

ParseError Parser::error(const std::string& msg) const {
    return {msg, current_.line, current_.col};
}

Result<Stmt, ParseError> Parser::parse() {
    try {
        auto stmt = parse_statement();
        // Optional semicolon
        match(TokenType::SEMICOLON);
        return Result<Stmt, ParseError>::ok_result(std::move(stmt));
    } catch (const std::runtime_error& e) {
        return Result<Stmt, ParseError>::err_result({e.what(), current_.line, current_.col});
    }
}

std::unique_ptr<Stmt> Parser::parse_statement() {
    if (check(TokenType::KW_SELECT)) return parse_select_stmt();
    if (check(TokenType::KW_INSERT)) return parse_insert_stmt();
    if (check(TokenType::KW_CREATE)) return parse_create_stmt();
    if (check(TokenType::KW_DROP)) return parse_drop_stmt();
    throw std::runtime_error("Expected SELECT, INSERT, CREATE, or DROP");
}

// Helper: convert to Stmt wrapper
std::unique_ptr<Stmt> Parser::parse_select_stmt() {
    auto select = parse_select();
    auto stmt = std::make_unique<Stmt>();
    stmt->type = Stmt::Type::SELECT;
    stmt->select = std::move(select);
    return stmt;
}

std::unique_ptr<Stmt> Parser::parse_insert_stmt() {
    auto insert = parse_insert();
    auto stmt = std::make_unique<Stmt>();
    stmt->type = Stmt::Type::INSERT;
    stmt->insert = std::move(insert);
    return stmt;
}

std::unique_ptr<Stmt> Parser::parse_create_stmt() {
    auto create = parse_create_table();
    auto stmt = std::make_unique<Stmt>();
    stmt->type = Stmt::Type::CREATE_TABLE;
    stmt->create_table = std::move(create);
    return stmt;
}

std::unique_ptr<Stmt> Parser::parse_drop_stmt() {
    auto drop = parse_drop_table();
    auto stmt = std::make_unique<Stmt>();
    stmt->type = Stmt::Type::DROP_TABLE;
    stmt->drop_table = std::move(drop);
    return stmt;
}

// ─── SELECT ─────────────────────────────────────────────────────────

std::unique_ptr<SelectStmt> Parser::parse_select() {
    expect(TokenType::KW_SELECT, "SELECT");
    auto select = std::make_unique<SelectStmt>();

    // Select list
    do {
        select->select_list.push_back(parse_select_item());
    } while (match(TokenType::COMMA));

    // FROM
    expect(TokenType::KW_FROM, "SELECT");
    select->from_table = expect(TokenType::IDENTIFIER, "FROM clause").value;

    // Optional alias
    if (match(TokenType::KW_AS)) {
        select->from_alias = expect(TokenType::IDENTIFIER, "table alias").value;
    } else if (check(TokenType::IDENTIFIER) &&
               current_.value != "WHERE" && current_.value != "JOIN" &&
               current_.value != "GROUP" && current_.value != "ORDER" &&
               current_.value != "LIMIT") {
        // Implicit alias (no AS keyword) — but be careful not to consume keywords
        std::string upper = current_.value;
        std::transform(upper.begin(), upper.end(), upper.begin(),
                       [](unsigned char c) { return std::toupper(c); });
        if (upper != "WHERE" && upper != "JOIN" && upper != "GROUP" &&
            upper != "ORDER" && upper != "LIMIT") {
            select->from_alias = consume().value;
        }
    }

    // Optional JOIN
    if (check(TokenType::KW_JOIN)) {
        select->join = parse_join();
    }

    // Optional WHERE
    if (match(TokenType::KW_WHERE)) {
        select->where_clause = parse_expr();
    }

    // Optional GROUP BY
    if (match(TokenType::KW_GROUP)) {
        expect(TokenType::KW_BY, "GROUP BY");
        do {
            select->group_by.push_back(expect(TokenType::IDENTIFIER, "GROUP BY").value);
        } while (match(TokenType::COMMA));
    }

    // Optional ORDER BY
    if (match(TokenType::KW_ORDER)) {
        expect(TokenType::KW_BY, "ORDER BY");
        do {
            select->order_by.push_back(parse_order_spec());
        } while (match(TokenType::COMMA));
    }

    // Optional LIMIT
    if (match(TokenType::KW_LIMIT)) {
        auto tok = expect(TokenType::INTEGER_LITERAL, "LIMIT");
        select->limit = std::stoll(tok.value);
    }

    return select;
}

// ─── INSERT ─────────────────────────────────────────────────────────

std::unique_ptr<InsertStmt> Parser::parse_insert() {
    expect(TokenType::KW_INSERT, "INSERT");
    expect(TokenType::KW_INTO, "INSERT INTO");
    auto insert = std::make_unique<InsertStmt>();
    insert->table_name = expect(TokenType::IDENTIFIER, "INSERT INTO").value;

    // Column list
    expect(TokenType::LPAREN, "column list");
    do {
        insert->columns.push_back(expect(TokenType::IDENTIFIER, "column name").value);
    } while (match(TokenType::COMMA));
    expect(TokenType::RPAREN, "column list");

    // VALUES
    expect(TokenType::KW_VALUES, "INSERT");

    // Multiple value tuples
    do {
        expect(TokenType::LPAREN, "values");
        std::vector<LiteralValue> row;
        do {
            row.push_back(parse_literal_value());
        } while (match(TokenType::COMMA));
        expect(TokenType::RPAREN, "values");
        insert->values.push_back(std::move(row));
    } while (match(TokenType::COMMA));

    return insert;
}

// ─── CREATE TABLE ───────────────────────────────────────────────────

std::unique_ptr<CreateTableStmt> Parser::parse_create_table() {
    expect(TokenType::KW_CREATE, "CREATE");
    expect(TokenType::KW_TABLE, "CREATE TABLE");
    auto create = std::make_unique<CreateTableStmt>();
    create->table_name = expect(TokenType::IDENTIFIER, "table name").value;

    expect(TokenType::LPAREN, "column definitions");
    do {
        create->columns.push_back(parse_column_def());
    } while (match(TokenType::COMMA));
    expect(TokenType::RPAREN, "column definitions");

    return create;
}

// ─── DROP TABLE ─────────────────────────────────────────────────────

std::unique_ptr<DropTableStmt> Parser::parse_drop_table() {
    expect(TokenType::KW_DROP, "DROP");
    expect(TokenType::KW_TABLE, "DROP TABLE");
    auto drop = std::make_unique<DropTableStmt>();
    drop->table_name = expect(TokenType::IDENTIFIER, "table name").value;
    return drop;
}

// ─── Expressions ────────────────────────────────────────────────────

std::unique_ptr<Expr> Parser::parse_expr() {
    return parse_or_expr();
}

std::unique_ptr<Expr> Parser::parse_or_expr() {
    auto left = parse_and_expr();
    while (match(TokenType::KW_OR)) {
        auto expr = std::make_unique<Expr>();
        expr->type = Expr::Type::BINARY_OP;
        expr->op = "OR";
        expr->left = std::move(left);
        expr->right = parse_and_expr();
        left = std::move(expr);
    }
    return left;
}

std::unique_ptr<Expr> Parser::parse_and_expr() {
    auto left = parse_comparison();
    while (match(TokenType::KW_AND)) {
        auto expr = std::make_unique<Expr>();
        expr->type = Expr::Type::BINARY_OP;
        expr->op = "AND";
        expr->left = std::move(left);
        expr->right = parse_comparison();
        left = std::move(expr);
    }
    return left;
}

std::unique_ptr<Expr> Parser::parse_comparison() {
    auto left = parse_primary();

    // IS NULL / IS NOT NULL
    if (match(TokenType::KW_IS)) {
        if (match(TokenType::KW_NOT)) {
            expect(TokenType::KW_NULL, "IS NOT NULL");
            auto expr = std::make_unique<Expr>();
            expr->type = Expr::Type::IS_NOT_NULL;
            expr->left = std::move(left);
            return expr;
        }
        expect(TokenType::KW_NULL, "IS NULL");
        auto expr = std::make_unique<Expr>();
        expr->type = Expr::Type::IS_NULL;
        expr->left = std::move(left);
        return expr;
    }

    // BETWEEN
    if (match(TokenType::KW_BETWEEN)) {
        auto expr = std::make_unique<Expr>();
        expr->type = Expr::Type::BETWEEN;
        expr->left = std::move(left);
        expr->between_low = parse_primary();
        expect(TokenType::KW_AND, "BETWEEN ... AND");
        expr->between_high = parse_primary();
        return expr;
    }

    // IN (list)
    if (match(TokenType::KW_IN)) {
        auto expr = std::make_unique<Expr>();
        expr->type = Expr::Type::IN_LIST;
        expr->left = std::move(left);
        expect(TokenType::LPAREN, "IN list");
        do {
            expr->in_values.push_back(parse_literal_value());
        } while (match(TokenType::COMMA));
        expect(TokenType::RPAREN, "IN list");
        return expr;
    }

    // Comparison operators
    std::string op;
    if (check(TokenType::OP_EQ)) op = "=";
    else if (check(TokenType::OP_NE)) op = "!=";
    else if (check(TokenType::OP_LT)) op = "<";
    else if (check(TokenType::OP_GT)) op = ">";
    else if (check(TokenType::OP_LE)) op = "<=";
    else if (check(TokenType::OP_GE)) op = ">=";

    if (!op.empty()) {
        consume();
        auto expr = std::make_unique<Expr>();
        expr->type = Expr::Type::BINARY_OP;
        expr->op = op;
        expr->left = std::move(left);
        expr->right = parse_primary();
        return expr;
    }

    return left;
}

bool Parser::is_aggregate_keyword() const {
    return check(TokenType::KW_COUNT) || check(TokenType::KW_SUM) ||
           check(TokenType::KW_AVG) || check(TokenType::KW_MIN) ||
           check(TokenType::KW_MAX);
}

std::unique_ptr<Expr> Parser::parse_primary() {
    // Aggregate functions
    if (is_aggregate_keyword()) {
        auto expr = std::make_unique<Expr>();
        expr->type = Expr::Type::AGGREGATE;
        expr->aggregate.func = consume().value;
        expect(TokenType::LPAREN, "aggregate function");
        if (match(TokenType::OP_STAR)) {
            expr->aggregate.is_star = true;
        } else {
            expr->aggregate.column = expect(TokenType::IDENTIFIER, "aggregate column").value;
        }
        expect(TokenType::RPAREN, "aggregate function");
        return expr;
    }

    // Parenthesized expression
    if (match(TokenType::LPAREN)) {
        auto expr = parse_expr();
        expect(TokenType::RPAREN, "parenthesized expression");
        return expr;
    }

    // Literal values
    if (check(TokenType::INTEGER_LITERAL)) {
        auto expr = std::make_unique<Expr>();
        expr->type = Expr::Type::LITERAL;
        expr->literal = std::stoll(consume().value);
        return expr;
    }
    if (check(TokenType::FLOAT_LITERAL)) {
        auto expr = std::make_unique<Expr>();
        expr->type = Expr::Type::LITERAL;
        expr->literal = std::stod(consume().value);
        return expr;
    }
    if (check(TokenType::STRING_LITERAL)) {
        auto expr = std::make_unique<Expr>();
        expr->type = Expr::Type::LITERAL;
        expr->literal = consume().value;
        return expr;
    }
    if (match(TokenType::KW_NULL)) {
        auto expr = std::make_unique<Expr>();
        expr->type = Expr::Type::LITERAL;
        expr->literal = nullptr;
        return expr;
    }

    // Star
    if (check(TokenType::OP_STAR)) {
        consume();
        auto expr = std::make_unique<Expr>();
        expr->type = Expr::Type::STAR;
        return expr;
    }

    // Column reference (possibly qualified: table.column)
    if (check(TokenType::IDENTIFIER)) {
        auto expr = std::make_unique<Expr>();
        expr->type = Expr::Type::COLUMN_REF;
        expr->col_ref.column = consume().value;

        // Check for table.column
        if (match(TokenType::DOT)) {
            expr->col_ref.table = expr->col_ref.column;
            expr->col_ref.column = expect(TokenType::IDENTIFIER, "column reference").value;
        }
        return expr;
    }

    throw std::runtime_error("Unexpected token: " + current_.value);
}

std::unique_ptr<Expr> Parser::parse_select_item() {
    auto expr = parse_primary();

    // Optional alias
    if (match(TokenType::KW_AS)) {
        expr->alias = expect(TokenType::IDENTIFIER, "column alias").value;
    }

    return expr;
}

ColumnRef Parser::parse_column_ref() {
    ColumnRef ref;
    ref.column = expect(TokenType::IDENTIFIER, "column reference").value;
    if (match(TokenType::DOT)) {
        ref.table = ref.column;
        ref.column = expect(TokenType::IDENTIFIER, "column reference").value;
    }
    return ref;
}

LiteralValue Parser::parse_literal_value() {
    if (check(TokenType::INTEGER_LITERAL)) {
        return std::stoll(consume().value);
    }
    if (check(TokenType::FLOAT_LITERAL)) {
        return std::stod(consume().value);
    }
    if (check(TokenType::STRING_LITERAL)) {
        return consume().value;
    }
    if (match(TokenType::KW_NULL)) {
        return nullptr;
    }
    throw std::runtime_error("Expected literal value, got: " + current_.value);
}

ColumnDefSQL Parser::parse_column_def() {
    ColumnDefSQL def;
    def.name = expect(TokenType::IDENTIFIER, "column definition").value;

    // Type
    if (check(TokenType::KW_INT) || check(TokenType::KW_INTEGER)) {
        def.type_name = "INT";
        consume();
    } else if (check(TokenType::KW_BIGINT)) {
        def.type_name = "BIGINT";
        consume();
    } else if (check(TokenType::KW_DOUBLE) || check(TokenType::KW_FLOAT)) {
        def.type_name = "DOUBLE";
        consume();
    } else if (check(TokenType::KW_VARCHAR)) {
        def.type_name = "VARCHAR";
        consume();
        if (match(TokenType::LPAREN)) {
            def.varchar_len = std::stoi(expect(TokenType::INTEGER_LITERAL, "VARCHAR length").value);
            expect(TokenType::RPAREN, "VARCHAR length");
        } else {
            def.varchar_len = 255;
        }
    } else {
        throw std::runtime_error("Expected column type, got: " + current_.value);
    }

    return def;
}

OrderSpec Parser::parse_order_spec() {
    OrderSpec spec;
    spec.column = expect(TokenType::IDENTIFIER, "ORDER BY").value;
    if (match(TokenType::KW_DESC)) {
        spec.ascending = false;
    } else {
        match(TokenType::KW_ASC); // Optional ASC
    }
    return spec;
}

JoinClause Parser::parse_join() {
    expect(TokenType::KW_JOIN, "JOIN");
    JoinClause join;
    join.table_name = expect(TokenType::IDENTIFIER, "JOIN table").value;

    if (match(TokenType::KW_AS)) {
        join.alias = expect(TokenType::IDENTIFIER, "JOIN alias").value;
    }

    expect(TokenType::KW_ON, "JOIN ON");

    // Parse: t1.col = t2.col
    auto ref1 = parse_column_ref();
    expect(TokenType::OP_EQ, "JOIN condition");
    auto ref2 = parse_column_ref();

    join.left_col = ref1.column;
    join.right_col = ref2.column;

    return join;
}

} // namespace sql
} // namespace columnardb
