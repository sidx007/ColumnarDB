/// @file test_sql_parser.cpp
/// @brief Tests for the SQL lexer and parser.

#include "test_framework.hpp"
#include "sql/lexer.hpp"
#include "sql/parser.hpp"

using namespace columnardb;
using namespace columnardb::sql;
using namespace columnardb::test;

// ─── Lexer Tests ────────────────────────────────────────────────────

TEST_CASE(lexer_select_simple) {
    Lexer lex("SELECT id, name FROM users");
    auto tokens = lex.tokenize();
    ASSERT_GE(tokens.size(), 6u);
    ASSERT_EQ(tokens[0].type, TokenType::KW_SELECT);
    ASSERT_EQ(tokens[1].type, TokenType::IDENTIFIER);
    ASSERT_EQ(tokens[2].type, TokenType::COMMA);
    ASSERT_EQ(tokens[3].type, TokenType::IDENTIFIER);
    ASSERT_EQ(tokens[4].type, TokenType::KW_FROM);
    ASSERT_EQ(tokens[5].type, TokenType::IDENTIFIER);
}

TEST_CASE(lexer_operators) {
    Lexer lex("a = 1 AND b != 2 AND c < 3 AND d >= 4");
    auto tokens = lex.tokenize();
    ASSERT_EQ(tokens[1].type, TokenType::OP_EQ);
    ASSERT_EQ(tokens[5].type, TokenType::OP_NE);
    ASSERT_EQ(tokens[9].type, TokenType::OP_LT);
    ASSERT_EQ(tokens[13].type, TokenType::OP_GE);
}

TEST_CASE(lexer_string_literal) {
    Lexer lex("'hello world'");
    auto tok = lex.next_token();
    ASSERT_EQ(tok.type, TokenType::STRING_LITERAL);
    ASSERT_EQ(tok.value, std::string("hello world"));
}

TEST_CASE(lexer_number_literals) {
    Lexer lex("42 3.14");
    auto t1 = lex.next_token();
    ASSERT_EQ(t1.type, TokenType::INTEGER_LITERAL);
    ASSERT_EQ(t1.value, std::string("42"));

    auto t2 = lex.next_token();
    ASSERT_EQ(t2.type, TokenType::FLOAT_LITERAL);
    ASSERT_EQ(t2.value, std::string("3.14"));
}

TEST_CASE(lexer_keywords) {
    Lexer lex("SELECT FROM WHERE INSERT INTO VALUES CREATE DROP TABLE JOIN ON GROUP BY ORDER LIMIT");
    auto tokens = lex.tokenize();
    ASSERT_EQ(tokens[0].type, TokenType::KW_SELECT);
    ASSERT_EQ(tokens[1].type, TokenType::KW_FROM);
    ASSERT_EQ(tokens[2].type, TokenType::KW_WHERE);
    ASSERT_EQ(tokens[3].type, TokenType::KW_INSERT);
    ASSERT_EQ(tokens[4].type, TokenType::KW_INTO);
}

// ─── Parser Tests ───────────────────────────────────────────────────

TEST_CASE(parse_select_simple) {
    Parser parser("SELECT name, age FROM users");
    auto result = parser.parse();
    ASSERT_TRUE(result.ok());
    ASSERT_EQ(result.value->type, Stmt::Type::SELECT);
    auto& sel = *result.value->select;
    ASSERT_EQ(sel.from_table, std::string("users"));
    ASSERT_EQ(sel.select_list.size(), 2u);
}

TEST_CASE(parse_select_star) {
    Parser parser("SELECT * FROM products");
    auto result = parser.parse();
    ASSERT_TRUE(result.ok());
    ASSERT_EQ(result.value->select->select_list.size(), 1u);
    ASSERT_EQ(result.value->select->select_list[0]->type, Expr::Type::STAR);
}

TEST_CASE(parse_select_where) {
    Parser parser("SELECT name FROM users WHERE age > 25");
    auto result = parser.parse();
    ASSERT_TRUE(result.ok());
    auto& sel = *result.value->select;
    ASSERT_TRUE(sel.where_clause != nullptr);
    ASSERT_EQ(sel.where_clause->type, Expr::Type::BINARY_OP);
    ASSERT_EQ(sel.where_clause->op, std::string(">"));
}

TEST_CASE(parse_select_where_and) {
    Parser parser("SELECT * FROM t WHERE a > 1 AND b < 10");
    auto result = parser.parse();
    ASSERT_TRUE(result.ok());
    auto& wc = *result.value->select->where_clause;
    ASSERT_EQ(wc.type, Expr::Type::BINARY_OP);
    ASSERT_EQ(wc.op, std::string("AND"));
}

TEST_CASE(parse_select_aggregate) {
    Parser parser("SELECT COUNT(*), SUM(amount) FROM orders");
    auto result = parser.parse();
    ASSERT_TRUE(result.ok());
    auto& sel = *result.value->select;
    ASSERT_EQ(sel.select_list.size(), 2u);
    ASSERT_EQ(sel.select_list[0]->type, Expr::Type::AGGREGATE);
    ASSERT_TRUE(sel.select_list[0]->aggregate.is_star);
    ASSERT_EQ(sel.select_list[1]->aggregate.column, std::string("amount"));
}

TEST_CASE(parse_select_group_by) {
    Parser parser("SELECT dept, COUNT(*) FROM employees GROUP BY dept");
    auto result = parser.parse();
    ASSERT_TRUE(result.ok());
    auto& sel = *result.value->select;
    ASSERT_EQ(sel.group_by.size(), 1u);
    ASSERT_EQ(sel.group_by[0], std::string("dept"));
}

TEST_CASE(parse_select_order_by) {
    Parser parser("SELECT * FROM t ORDER BY name ASC, age DESC");
    auto result = parser.parse();
    ASSERT_TRUE(result.ok());
    auto& sel = *result.value->select;
    ASSERT_EQ(sel.order_by.size(), 2u);
    ASSERT_TRUE(sel.order_by[0].ascending);
    ASSERT_FALSE(sel.order_by[1].ascending);
}

TEST_CASE(parse_select_limit) {
    Parser parser("SELECT * FROM t LIMIT 10");
    auto result = parser.parse();
    ASSERT_TRUE(result.ok());
    ASSERT_TRUE(result.value->select->limit.has_value());
    ASSERT_EQ(*result.value->select->limit, 10);
}

TEST_CASE(parse_select_join) {
    Parser parser("SELECT o.id FROM orders JOIN users ON o.user_id = u.id");
    auto result = parser.parse();
    ASSERT_TRUE(result.ok());
    auto& sel = *result.value->select;
    ASSERT_TRUE(sel.join.has_value());
    ASSERT_EQ(sel.join->table_name, std::string("users"));
}

TEST_CASE(parse_insert) {
    Parser parser("INSERT INTO users (id, name) VALUES (1, 'Alice')");
    auto result = parser.parse();
    ASSERT_TRUE(result.ok());
    ASSERT_EQ(result.value->type, Stmt::Type::INSERT);
    auto& ins = *result.value->insert;
    ASSERT_EQ(ins.table_name, std::string("users"));
    ASSERT_EQ(ins.columns.size(), 2u);
    ASSERT_EQ(ins.values.size(), 1u);
    ASSERT_EQ(ins.values[0].size(), 2u);
}

TEST_CASE(parse_create_table) {
    Parser parser("CREATE TABLE products (id INT, name VARCHAR(100), price DOUBLE)");
    auto result = parser.parse();
    ASSERT_TRUE(result.ok());
    ASSERT_EQ(result.value->type, Stmt::Type::CREATE_TABLE);
    auto& ct = *result.value->create_table;
    ASSERT_EQ(ct.table_name, std::string("products"));
    ASSERT_EQ(ct.columns.size(), 3u);
    ASSERT_EQ(ct.columns[0].type_name, std::string("INT"));
    ASSERT_EQ(ct.columns[1].type_name, std::string("VARCHAR"));
    ASSERT_EQ(ct.columns[1].varchar_len, 100);
    ASSERT_EQ(ct.columns[2].type_name, std::string("DOUBLE"));
}

TEST_CASE(parse_drop_table) {
    Parser parser("DROP TABLE users");
    auto result = parser.parse();
    ASSERT_TRUE(result.ok());
    ASSERT_EQ(result.value->type, Stmt::Type::DROP_TABLE);
    ASSERT_EQ(result.value->drop_table->table_name, std::string("users"));
}

TEST_CASE(parse_between) {
    Parser parser("SELECT * FROM t WHERE age BETWEEN 18 AND 65");
    auto result = parser.parse();
    ASSERT_TRUE(result.ok());
    auto& wc = *result.value->select->where_clause;
    ASSERT_EQ(wc.type, Expr::Type::BETWEEN);
}

TEST_CASE(parse_in_list) {
    Parser parser("SELECT * FROM t WHERE status IN (1, 2, 3)");
    auto result = parser.parse();
    ASSERT_TRUE(result.ok());
    auto& wc = *result.value->select->where_clause;
    ASSERT_EQ(wc.type, Expr::Type::IN_LIST);
    ASSERT_EQ(wc.in_values.size(), 3u);
}

TEST_CASE(parse_is_null) {
    Parser parser("SELECT * FROM t WHERE name IS NULL");
    auto result = parser.parse();
    ASSERT_TRUE(result.ok());
    ASSERT_EQ(result.value->select->where_clause->type, Expr::Type::IS_NULL);
}

TEST_CASE(parse_is_not_null) {
    Parser parser("SELECT * FROM t WHERE name IS NOT NULL");
    auto result = parser.parse();
    ASSERT_TRUE(result.ok());
    ASSERT_EQ(result.value->select->where_clause->type, Expr::Type::IS_NOT_NULL);
}

TEST_CASE(parse_error_malformed) {
    Parser parser("SELECTT * FORM users");
    auto result = parser.parse();
    ASSERT_FALSE(result.ok());
    ASSERT_TRUE(result.error.has_value());
}

TEST_CASE(parse_case_insensitive) {
    Parser parser("select id from users where age > 25");
    auto result = parser.parse();
    ASSERT_TRUE(result.ok());
}

TEST_CASE(parse_with_alias) {
    Parser parser("SELECT COUNT(*) AS total FROM users");
    auto result = parser.parse();
    ASSERT_TRUE(result.ok());
    ASSERT_EQ(result.value->select->select_list[0]->alias, std::string("total"));
}

int main() {
    return run_all_tests("SQL Parser");
}
