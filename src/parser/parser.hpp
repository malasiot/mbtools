#pragma once

#include "expression.hpp"
#include "tokenizer.hpp"

#include <string>

class Parser {
public:
    explicit Parser(const std::string &src): lexer_(src) {}

    ExpressionPtr parse();

private:

    ExpressionPtr parseExpression();
    ExpressionPtr parseAssignment();
    ExpressionPtr parseConditional();
    ExpressionPtr parseLogicalOr();
    ExpressionPtr parseLogicalAnd();
    ExpressionPtr parseEquality();
    ExpressionPtr parseRelational();
    ExpressionPtr parseAdditive();
    ExpressionPtr parseMultiplicative();
    ExpressionPtr parseUnary();
    ExpressionPtr parsePower();
    ExpressionPtr parsePostfix();
    ExpressionPtr parsePrimary();

    template <typename NextTierFn, typename... TokenKinds>
    ExpressionPtr parseLeftAssociative(NextTierFn next_tier, TokenKinds... ops);

    void reportError(const Cursor &c, const std::string &msg);
    
    Tokenizer lexer_ ;
};