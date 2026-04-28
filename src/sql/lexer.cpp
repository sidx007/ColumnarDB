/// @file lexer.cpp
/// @brief SQL tokenizer implementation.

#include "sql/lexer.hpp"
#include <algorithm>
#include <cctype>
#include <unordered_map>

namespace columnardb {
namespace sql {

const char* token_type_name(TokenType type) {
    switch (type) {
        case TokenType::KW_SELECT: return "SELECT";
        case TokenType::KW_FROM: return "FROM";
        case TokenType::KW_WHERE: return "WHERE";
        case TokenType::KW_INSERT: return "INSERT";
        case TokenType::KW_INTO: return "INTO";
        case TokenType::KW_VALUES: return "VALUES";
        case TokenType::KW_CREATE: return "CREATE";
        case TokenType::KW_DROP: return "DROP";
        case TokenType::KW_TABLE: return "TABLE";
        case TokenType::KW_JOIN: return "JOIN";
        case TokenType::KW_ON: return "ON";
        case TokenType::KW_AS: return "AS";
        case TokenType::KW_GROUP: return "GROUP";
        case TokenType::KW_BY: return "BY";
        case TokenType::KW_ORDER: return "ORDER";
        case TokenType::KW_ASC: return "ASC";
        case TokenType::KW_DESC: return "DESC";
        case TokenType::KW_LIMIT: return "LIMIT";
        case TokenType::KW_AND: return "AND";
        case TokenType::KW_OR: return "OR";
        case TokenType::KW_NOT: return "NOT";
        case TokenType::KW_NULL: return "NULL";
        case TokenType::KW_IS: return "IS";
        case TokenType::KW_IN: return "IN";
        case TokenType::KW_BETWEEN: return "BETWEEN";
        case TokenType::KW_INT: return "INT";
        case TokenType::KW_BIGINT: return "BIGINT";
        case TokenType::KW_DOUBLE: return "DOUBLE";
        case TokenType::KW_VARCHAR: return "VARCHAR";
        case TokenType::KW_FLOAT: return "FLOAT";
        case TokenType::KW_INTEGER: return "INTEGER";
        case TokenType::KW_COUNT: return "COUNT";
        case TokenType::KW_SUM: return "SUM";
        case TokenType::KW_AVG: return "AVG";
        case TokenType::KW_MIN: return "MIN";
        case TokenType::KW_MAX: return "MAX";
        case TokenType::IDENTIFIER: return "IDENTIFIER";
        case TokenType::INTEGER_LITERAL: return "INTEGER";
        case TokenType::FLOAT_LITERAL: return "FLOAT";
        case TokenType::STRING_LITERAL: return "STRING";
        case TokenType::OP_EQ: return "=";
        case TokenType::OP_NE: return "!=";
        case TokenType::OP_LT: return "<";
        case TokenType::OP_GT: return ">";
        case TokenType::OP_LE: return "<=";
        case TokenType::OP_GE: return ">=";
        case TokenType::OP_STAR: return "*";
        case TokenType::LPAREN: return "(";
        case TokenType::RPAREN: return ")";
        case TokenType::COMMA: return ",";
        case TokenType::SEMICOLON: return ";";
        case TokenType::DOT: return ".";
        case TokenType::END_OF_INPUT: return "EOF";
        case TokenType::ERROR: return "ERROR";
    }
    return "UNKNOWN";
}

static const std::unordered_map<std::string, TokenType>& keyword_map() {
    static std::unordered_map<std::string, TokenType> map = {
        {"SELECT", TokenType::KW_SELECT}, {"FROM", TokenType::KW_FROM},
        {"WHERE", TokenType::KW_WHERE}, {"INSERT", TokenType::KW_INSERT},
        {"INTO", TokenType::KW_INTO}, {"VALUES", TokenType::KW_VALUES},
        {"CREATE", TokenType::KW_CREATE}, {"DROP", TokenType::KW_DROP},
        {"TABLE", TokenType::KW_TABLE}, {"JOIN", TokenType::KW_JOIN},
        {"ON", TokenType::KW_ON}, {"AS", TokenType::KW_AS},
        {"GROUP", TokenType::KW_GROUP}, {"BY", TokenType::KW_BY},
        {"ORDER", TokenType::KW_ORDER}, {"ASC", TokenType::KW_ASC},
        {"DESC", TokenType::KW_DESC}, {"LIMIT", TokenType::KW_LIMIT},
        {"AND", TokenType::KW_AND}, {"OR", TokenType::KW_OR},
        {"NOT", TokenType::KW_NOT}, {"NULL", TokenType::KW_NULL},
        {"IS", TokenType::KW_IS}, {"IN", TokenType::KW_IN},
        {"BETWEEN", TokenType::KW_BETWEEN},
        {"INT", TokenType::KW_INT}, {"BIGINT", TokenType::KW_BIGINT},
        {"DOUBLE", TokenType::KW_DOUBLE}, {"VARCHAR", TokenType::KW_VARCHAR},
        {"FLOAT", TokenType::KW_FLOAT}, {"INTEGER", TokenType::KW_INTEGER},
        {"COUNT", TokenType::KW_COUNT}, {"SUM", TokenType::KW_SUM},
        {"AVG", TokenType::KW_AVG}, {"MIN", TokenType::KW_MIN},
        {"MAX", TokenType::KW_MAX},
    };
    return map;
}

Lexer::Lexer(const std::string& input) : input_(input) {}

char Lexer::current() const {
    if (pos_ >= input_.size()) return '\0';
    return input_[pos_];
}

void Lexer::advance() {
    if (current() == '\n') {
        line_++;
        col_ = 1;
    } else {
        col_++;
    }
    pos_++;
}

bool Lexer::at_end() const {
    return pos_ >= input_.size();
}

void Lexer::skip_whitespace() {
    while (!at_end() && std::isspace(static_cast<unsigned char>(current()))) {
        advance();
    }
    // Skip line comments (-- ...)
    if (!at_end() && current() == '-' && pos_ + 1 < input_.size() && input_[pos_ + 1] == '-') {
        while (!at_end() && current() != '\n') advance();
        skip_whitespace();
    }
}

TokenType Lexer::classify_keyword(const std::string& word) {
    std::string upper = word;
    std::transform(upper.begin(), upper.end(), upper.begin(),
                   [](unsigned char c) { return std::toupper(c); });
    auto& map = keyword_map();
    auto it = map.find(upper);
    if (it != map.end()) return it->second;
    return TokenType::IDENTIFIER;
}

Token Lexer::read_identifier() {
    size_t start_line = line_, start_col = col_;
    std::string value;
    while (!at_end() && (std::isalnum(static_cast<unsigned char>(current())) || current() == '_')) {
        value += current();
        advance();
    }
    TokenType type = classify_keyword(value);
    // Preserve original case for identifiers, uppercase for keywords
    if (type != TokenType::IDENTIFIER) {
        std::transform(value.begin(), value.end(), value.begin(),
                       [](unsigned char c) { return std::toupper(c); });
    }
    return {type, value, start_line, start_col};
}

Token Lexer::read_number() {
    size_t start_line = line_, start_col = col_;
    std::string value;
    bool is_float = false;

    while (!at_end() && std::isdigit(static_cast<unsigned char>(current()))) {
        value += current();
        advance();
    }
    if (!at_end() && current() == '.') {
        is_float = true;
        value += current();
        advance();
        while (!at_end() && std::isdigit(static_cast<unsigned char>(current()))) {
            value += current();
            advance();
        }
    }

    return {is_float ? TokenType::FLOAT_LITERAL : TokenType::INTEGER_LITERAL,
            value, start_line, start_col};
}

Token Lexer::read_string() {
    size_t start_line = line_, start_col = col_;
    advance(); // skip opening quote
    std::string value;
    while (!at_end() && current() != '\'') {
        if (current() == '\\') {
            advance();
            if (!at_end()) { value += current(); advance(); }
        } else {
            value += current();
            advance();
        }
    }
    if (!at_end()) advance(); // skip closing quote
    return {TokenType::STRING_LITERAL, value, start_line, start_col};
}

Token Lexer::next_token() {
    if (peeked_) {
        peeked_ = false;
        return peeked_token_;
    }

    skip_whitespace();
    if (at_end()) return {TokenType::END_OF_INPUT, "", line_, col_};

    size_t start_line = line_, start_col = col_;
    char c = current();

    // Single-char tokens
    switch (c) {
        case '(': advance(); return {TokenType::LPAREN, "(", start_line, start_col};
        case ')': advance(); return {TokenType::RPAREN, ")", start_line, start_col};
        case ',': advance(); return {TokenType::COMMA, ",", start_line, start_col};
        case ';': advance(); return {TokenType::SEMICOLON, ";", start_line, start_col};
        case '.': advance(); return {TokenType::DOT, ".", start_line, start_col};
        case '*': advance(); return {TokenType::OP_STAR, "*", start_line, start_col};
        case '=': advance(); return {TokenType::OP_EQ, "=", start_line, start_col};
        default: break;
    }

    // Multi-char operators
    if (c == '<') {
        advance();
        if (!at_end() && current() == '=') {
            advance();
            return {TokenType::OP_LE, "<=", start_line, start_col};
        }
        if (!at_end() && current() == '>') {
            advance();
            return {TokenType::OP_NE, "<>", start_line, start_col};
        }
        return {TokenType::OP_LT, "<", start_line, start_col};
    }
    if (c == '>') {
        advance();
        if (!at_end() && current() == '=') {
            advance();
            return {TokenType::OP_GE, ">=", start_line, start_col};
        }
        return {TokenType::OP_GT, ">", start_line, start_col};
    }
    if (c == '!' && pos_ + 1 < input_.size() && input_[pos_ + 1] == '=') {
        advance(); advance();
        return {TokenType::OP_NE, "!=", start_line, start_col};
    }

    // String literal
    if (c == '\'') return read_string();

    // Number
    if (std::isdigit(static_cast<unsigned char>(c))) return read_number();

    // Identifier/keyword
    if (std::isalpha(static_cast<unsigned char>(c)) || c == '_') return read_identifier();

    // Unknown character
    advance();
    return {TokenType::ERROR, std::string(1, c), start_line, start_col};
}

Token Lexer::peek_token() {
    if (!peeked_) {
        peeked_token_ = next_token();
        peeked_ = true;
    }
    return peeked_token_;
}

std::vector<Token> Lexer::tokenize() {
    std::vector<Token> tokens;
    while (true) {
        Token tok = next_token();
        tokens.push_back(tok);
        if (tok.type == TokenType::END_OF_INPUT || tok.type == TokenType::ERROR) break;
    }
    return tokens;
}

} // namespace sql
} // namespace columnardb
