#pragma once
#include "tokenizer.hpp"
#include "dictionary.hpp"

#include <memory>
#include <string>
#include <utility>
#include <vector>

struct EvalContext {
    Dictionary tags_ ;
    std::map<std::string, Variant> identifiers_ ;
    std::map<std::string, Variant> output_ ;
};


struct Expression {
    virtual ~Expression() = default;
    virtual Variant eval(EvalContext &ctx) const = 0;

    Variant eval(const EvalContext &ctx) const {
        EvalContext copy = ctx;
        return eval(copy);
    }
};

using ExpressionPtr = std::unique_ptr<Expression>;

// Literals & Identifiers: 42, 3.14, 'str', foo
struct LiteralExpression : Expression {
  
    Variant value_;

    explicit LiteralExpression(const Variant &val) : value_(val) {}

    Variant eval(EvalContext &ctx) const override;
};

struct ArrayExpression : Expression {
    using Expression::eval;
    std::vector<ExpressionPtr> elements_;

    explicit ArrayExpression(std::vector<ExpressionPtr> elements)
        : elements_(std::move(elements)) {}
    Variant eval(EvalContext &ctx) const override;
};

struct IdentifierExpression : Expression {
  
    std::string name_;
    explicit IdentifierExpression(std::string name) : name_(std::move(name)) {}

    Variant eval(EvalContext &ctx) const override;
};

// custom @identifier and @(expr) syntax
struct TagExpression : Expression {

    std::string key_ ;
    ExpressionPtr expr_ ;

    explicit TagExpression(ExpressionPtr expr) : expr_(std::move(expr)) {}
    explicit TagExpression(const std::string &key) : key_(key) {}

    Variant eval(EvalContext &ctx) const override;

};

// Unary prefix: -x, !flag, ~mask, ++i
struct UnaryExpression : Expression {
    using Expression::eval;
    Token::Type op_;
    ExpressionPtr right_;
    
    UnaryExpression(Token::Type op, ExpressionPtr right) : op_(op), right_(std::move(right)) {}
    Variant eval(EvalContext &ctx) const override;
};

// Binary infix: a + b, x == y, a && b, x = 5
struct BinaryExpression : Expression {
    using Expression::eval;
    ExpressionPtr left_, right_;
    Token::Type op_;

    BinaryExpression(ExpressionPtr l, Token::Type op, ExpressionPtr r): 
        left_(std::move(l)), op_(op), right_(std::move(r)) {}
    Variant eval(EvalContext &ctx) const override;
};

// Ternary conditional: cond ? then_expr : else_expr
struct TernaryExpression : Expression {
    using Expression::eval;
    ExpressionPtr condition_, then_branch_, else_branch_ ;

    TernaryExpression(ExpressionPtr c, ExpressionPtr t, ExpressionPtr e)
        : condition_(std::move(c)), then_branch_(std::move(t)), else_branch_(std::move(e)) {}
    Variant eval(EvalContext &ctx) const override;
};

// Function call: fn(a, b)
struct CallExpr : Expression {
    using Expression::eval;
    std::string name_;
    std::vector<ExpressionPtr> args_;
    CallExpr(std::string name, std::vector<ExpressionPtr> args)
        : name_(std::move(name)), args_(std::move(args)) {}
    Variant eval(EvalContext &ctx) const override;
};