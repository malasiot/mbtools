#include "parser.hpp"

#include <memory>
#include <utility>
#include <vector>

ExpressionPtr Parser::parse() {
    ExpressionPtr expression = parseExpression();
    if (lexer_.peek().type_ != Token::END) {
        reportError(lexer_.peek().begin_, "Unexpected trailing token after expression");
    }
    return expression;
}

ExpressionPtr Parser::parseExpression() {
    return parseAssignment();
}

template <typename NextTierFn, typename... TokenKinds>
ExpressionPtr Parser::parseLeftAssociative(NextTierFn next_tier, TokenKinds... ops) {
    ExpressionPtr left = (this->*next_tier)();
    if (!left) return nullptr;

    while (((lexer_.peek().type_ == ops) || ...)) {
        Token op = lexer_.next();
        ExpressionPtr right = (this->*next_tier)();
        if (!right) return nullptr;
        left = std::make_unique<BinaryExpression>(
            std::move(left), op.type_, std::move(right));
    }
    return left;
}

ExpressionPtr Parser::parseAssignment() {
    ExpressionPtr left = parseConditional();
    if (!left) return nullptr;

    if (lexer_.peek().type_ == Token::ASSIGN) {
        Token op = lexer_.next();
        ExpressionPtr right = parseAssignment();
        if (!right) return nullptr;
        return std::make_unique<BinaryExpression>(
            std::move(left), op.type_, std::move(right));
    }
    return left;
}

ExpressionPtr Parser::parseConditional() {
    ExpressionPtr condition = parseLogicalOr();
    if (!condition || !lexer_.match(Token::QUESTION)) return condition;

    ExpressionPtr then_expression = parseExpression();
    if (!lexer_.expect(Token::COLON)) {
        reportError(lexer_.peek().begin_, "Expected ':' in conditional expression");
    }
    ExpressionPtr else_expression = parseConditional();
    if (!then_expression || !else_expression) return nullptr;

    return std::make_unique<TernaryExpression>(
        std::move(condition), std::move(then_expression), std::move(else_expression));
}

ExpressionPtr Parser::parseLogicalOr() {
    return parseLeftAssociative(&Parser::parseLogicalAnd, Token::OR);
}

ExpressionPtr Parser::parseLogicalAnd() {
    return parseLeftAssociative(&Parser::parseEquality, Token::AND);
}

ExpressionPtr Parser::parseEquality() {
    return parseLeftAssociative(&Parser::parseRelational,
                                Token::EQUALS, Token::NOT_EQUALS);
}

ExpressionPtr Parser::parseRelational() {
    return parseLeftAssociative(&Parser::parseAdditive,
                                Token::LESS, Token::LESS_OR_EQUAL,
                                Token::GREATER, Token::GREATER_OR_EQUAL,
                                Token::IN);
}

ExpressionPtr Parser::parseAdditive() {
    return parseLeftAssociative(&Parser::parseMultiplicative,
                                Token::PLUS, Token::MINUS);
}

ExpressionPtr Parser::parseMultiplicative() {
    return parseLeftAssociative(&Parser::parseUnary,
                                Token::MULT, Token::DIV, Token::MOD);
}

ExpressionPtr Parser::parseUnary() {
    const Token::Type type = lexer_.peek().type_;
    if (type == Token::MINUS || type == Token::PLUS ||
        type == Token::NOT || type == Token::TILDE) {
        Token op = lexer_.next();
        ExpressionPtr right = parseUnary();
        if (!right) return nullptr;
        return std::make_unique<UnaryExpression>(op.type_, std::move(right));
    }
    return parsePower();
}

ExpressionPtr Parser::parsePower() {
    ExpressionPtr left = parsePostfix();
    if (!left || !lexer_.match(Token::POWER)) return left;

    ExpressionPtr right = parseUnary();
    if (!right) return nullptr;
    return std::make_unique<BinaryExpression>(
        std::move(left), Token::POWER, std::move(right));
}

ExpressionPtr Parser::parsePostfix() {
    const Token token = lexer_.peek();
    if (token.type_ != Token::NAME || lexer_.peek(1).type_ != Token::LPAREN) {
        return parsePrimary();
    }

    lexer_.next();
    lexer_.next();

    std::vector<ExpressionPtr> arguments;
    if (lexer_.peek().type_ != Token::RPAREN) {
        do {
            ExpressionPtr argument = parseAssignment();
            if (!argument) return nullptr;
            arguments.push_back(std::move(argument));
        } while (lexer_.match(Token::COMMA));
    }
    if (!lexer_.expect(Token::RPAREN)) {
        reportError(lexer_.peek().begin_, "Expected ')' after argument list");
    }
    return std::make_unique<CallExpr>(token.val_.toString(), std::move(arguments));
}

ExpressionPtr Parser::parsePrimary() {
    Token token = lexer_.peek();

    if (lexer_.match(Token::AT)) {
        if (lexer_.match(Token::LPAREN)) {
            ExpressionPtr inner = parseExpression();
            if (!lexer_.expect(Token::RPAREN)) {
                reportError(lexer_.peek().begin_, "Expected ')' after '@('");
            }
            return inner ? std::make_unique<TagExpression>(std::move(inner)) : nullptr;
        }

        Token identifier = lexer_.peek();
        if (lexer_.expect(Token::NAME, identifier)) {
            return std::make_unique<TagExpression>(identifier.val_.toString());
        }
        reportError(lexer_.peek().begin_, "Expected identifier or '(' after '@'");
    }

    if (token.type_ == Token::INTEGER || token.type_ == Token::FLOAT ||
        token.type_ == Token::STRING || token.type_ == Token::BOOLEAN) {
        return std::make_unique<LiteralExpression>(lexer_.next().val_);
    }

    if (token.type_ == Token::NAME) {
        lexer_.next();
        return std::make_unique<IdentifierExpression>(token.val_.toString());
    }

    if (lexer_.match(Token::LBRACKET)) {
        std::vector<ExpressionPtr> elements;
        if (lexer_.peek().type_ != Token::RBRACKET) {
            do {
                ExpressionPtr element = parseAssignment();
                if (!element) return nullptr;
                elements.push_back(std::move(element));
            } while (lexer_.match(Token::COMMA));
        }
        if (!lexer_.expect(Token::RBRACKET)) {
            reportError(lexer_.peek().begin_, "Expected ']' after array elements");
        }
        return std::make_unique<ArrayExpression>(std::move(elements));
    }

    if (lexer_.match(Token::LPAREN)) {
        ExpressionPtr inner = parseExpression();
        if (!lexer_.expect(Token::RPAREN)) {
            reportError(lexer_.peek().begin_, "Expected ')' after expression");
        }
        return inner;
    }

    reportError(token.begin_, "Expected expression");
    return nullptr;
}

void Parser::reportError(const Cursor &cursor, const std::string &message) {
    throw ParseException(message, cursor.line_, cursor.column_);
}
