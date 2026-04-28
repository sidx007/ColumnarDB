#pragma once
/// @file lexer.hpp
/// @brief SQL tokenizer for the ColumnarDB SQL subset.

#include <string>
#include <vector>
#include <cstddef>

namespace columnardb {
namespace sql {

/// @brief Token types for the SQL lexer
enum class TokenType {
    // Keywords
    KW_SELECT, KW_FROM, KW_WHERE, KW_INSERT, KW_INTO, KW_VALUES,
    KW_CREATE, KW_DROP, KW_TABLE, KW_JOIN, KW_ON, KW_AS,
    KW_GROUP, KW_BY, KW_ORDER, KW_ASC, KW_DESC, KW_LIMIT,
    KW_AND, KW_OR, KW_NOT, KW_NULL, KW_IS, KW_IN, KW_BETWEEN,
    KW_INT, KW_BIGINT, KW_DOUBLE, KW_VARCHAR, KW_FLOAT, KW_INTEGER,
    KW_COUNT, KW_SUM, KW_AVG, KW_MIN, KW_MAX,

    // Literals and identifiers
    IDENTIFIER,
    INTEGER_LITERAL,
    FLOAT_LITERAL,
    STRING_LITERAL,

    // Operators
    OP_EQ,      // =
    OP_NE,      // != or <>
    OP_LT,      // <
    OP_GT,      // >
    OP_LE,      // <=
    OP_GE,      // >=
    OP_STAR,    // *

    // Punctuation
    LPAREN,     // (
    RPAREN,     // )
    COMMA,      // ,
    SEMICOLON,  // ;
    DOT,        // .

    // Special
    END_OF_INPUT,
    ERROR
};

/// @brief String representation of a token type
const char* token_type_name(TokenType type);

/// @brief A single token
struct Token {
    TokenType type;
    std::string value;
    size_t line;
    size_t col;
};

/// @brief SQL tokenizer
class Lexer {
public:
    /// @brief Construct a lexer for the given SQL input
    explicit Lexer(const std::string& input);

    /// @brief Tokenize the entire input
    std::vector<Token> tokenize();

    /// @brief Get the next token
    Token next_token();

    /// @brief Peek at the next token without consuming it
    Token peek_token();

private:
    std::string input_;
    size_t pos_ = 0;
    size_t line_ = 1;
    size_t col_ = 1;
    bool peeked_ = false;
    Token peeked_token_;

    /// @brief Skip whitespace and comments
    void skip_whitespace();

    /// @brief Read an identifier or keyword
    Token read_identifier();

    /// @brief Read a numeric literal
    Token read_number();

    /// @brief Read a string literal (single-quoted)
    Token read_string();

    /// @brief Get current character
    char current() const;

    /// @brief Advance position
    void advance();

    /// @brief Check if at end of input
    bool at_end() const;

    /// @brief Check if a string is a keyword
    static TokenType classify_keyword(const std::string& word);
};

} // namespace sql
} // namespace columnardb
