#include "expression.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace {

bool isTruthy(const Variant &value) {
    switch (value.type()) {
    case Variant::Type::Undefined:
    case Variant::Type::Null:
        return false;
    case Variant::Type::Boolean:
        return value.toBoolean();
    case Variant::Type::SignedInteger:
        return value.toSignedInteger() != 0;
    case Variant::Type::UnsignedInteger:
        return value.toUnsignedInteger() != 0;
    case Variant::Type::Float:
        return value.toFloat() != 0.0;
    case Variant::Type::String:
        return !value.toString().empty();
    case Variant::Type::Object:
    case Variant::Type::Array:
        return value.length() != 0;
    case Variant::Type::Function:
        return true;
    }
    return false;
}

void requireNumbers(const Variant &left, const Variant &right) {
    if (!left.isNumber() || !right.isNumber()) {
        throw std::runtime_error("arithmetic operator requires numeric operands");
    }
}

int64_t toInteger(const Variant &value) {
    if (value.type() == Variant::Type::SignedInteger) {
        return value.toSignedInteger();
    }
    if (value.type() == Variant::Type::UnsignedInteger &&
        value.toUnsignedInteger() <=
            static_cast<uint64_t>(std::numeric_limits<int64_t>::max())) {
        return static_cast<int64_t>(value.toUnsignedInteger());
    }
    else if ( value.type() == Variant::Type::Float ) {
        return static_cast<int64_t>(std::round(value.toFloat()));
    }
    throw std::runtime_error("operator requires signed integer operands");
}

int64_t checkedAdd(int64_t left, int64_t right) {
    const auto min = std::numeric_limits<int64_t>::min();
    const auto max = std::numeric_limits<int64_t>::max();
    if ((right > 0 && left > max - right) ||
        (right < 0 && left < min - right)) {
        throw std::overflow_error("integer addition overflow");
    }
    return left + right;
}

int64_t checkedSubtract(int64_t left, int64_t right) {
    const auto min = std::numeric_limits<int64_t>::min();
    const auto max = std::numeric_limits<int64_t>::max();
    if ((right < 0 && left > max + right) ||
        (right > 0 && left < min + right)) {
        throw std::overflow_error("integer subtraction overflow");
    }
    return left - right;
}

int64_t checkedMultiply(int64_t left, int64_t right) {
    const auto min = std::numeric_limits<int64_t>::min();
    const auto max = std::numeric_limits<int64_t>::max();
    if (left == 0 || right == 0) return 0;
    if ((left == -1 && right == min) || (right == -1 && left == min) ||
        (left > 0 && right > 0 && left > max / right) ||
        (left > 0 && right < 0 && right < min / left) ||
        (left < 0 && right > 0 && left < min / right) ||
        (left < 0 && right < 0 && left < max / right)) {
        throw std::overflow_error("integer multiplication overflow");
    }
    return left * right;
}

bool lessThan(const Variant &left, const Variant &right);

bool equalValues(const Variant &left, const Variant &right) {
    if (left.isNumber() && right.isNumber()) {
        if (left.type() != Variant::Type::Float &&
            right.type() != Variant::Type::Float) {
            return !lessThan(left, right) && !lessThan(right, left);
        }
        return left.toFloat() == right.toFloat();
    }
    if (left.type() != right.type()) return false;

    switch (left.type()) {
    case Variant::Type::Undefined:
    case Variant::Type::Null:
        return true;
    case Variant::Type::Boolean:
        return left.toBoolean() == right.toBoolean();
    case Variant::Type::String:
        return left.toString() == right.toString();
    case Variant::Type::Object:
    case Variant::Type::Array:
        return left.toJSON() == right.toJSON();
    case Variant::Type::Function:
        return false;
    case Variant::Type::UnsignedInteger:
    case Variant::Type::SignedInteger:
    case Variant::Type::Float:
        return left.toFloat() == right.toFloat();
    }
    return false;
}

bool lessThan(const Variant &left, const Variant &right) {
    if (left.isNumber() && right.isNumber()) {
        const auto left_type = left.type();
        const auto right_type = right.type();
        if (left_type == Variant::Type::SignedInteger &&
            right_type == Variant::Type::SignedInteger) {
            return left.toSignedInteger() < right.toSignedInteger();
        }
        if (left_type == Variant::Type::UnsignedInteger &&
            right_type == Variant::Type::UnsignedInteger) {
            return left.toUnsignedInteger() < right.toUnsignedInteger();
        }
        if (left_type == Variant::Type::SignedInteger &&
            right_type == Variant::Type::UnsignedInteger) {
            const int64_t lhs = left.toSignedInteger();
            return lhs < 0 ||
                static_cast<uint64_t>(lhs) < right.toUnsignedInteger();
        }
        if (left_type == Variant::Type::UnsignedInteger &&
            right_type == Variant::Type::SignedInteger) {
            const int64_t rhs = right.toSignedInteger();
            return rhs >= 0 &&
                left.toUnsignedInteger() < static_cast<uint64_t>(rhs);
        }
        return left.toFloat() < right.toFloat();
    }
    if (left.isString() && right.isString()) {
        return left.toString() < right.toString();
    }
    throw std::runtime_error("comparison requires two numbers or two strings");
}

bool lessThanOrEqual(const Variant &left, const Variant &right) {
    if (left.isNumber() && right.isNumber()) {
        return lessThan(left, right) || equalValues(left, right);
    }
    if (left.isString() && right.isString()) {
        return left.toString() <= right.toString();
    }
    throw std::runtime_error("comparison requires two numbers or two strings");
}

Variant evaluateArithmetic(Token::Type op, const Variant &left,
                          const Variant &right) {
    if (op == Token::PLUS &&
        (left.isString() || right.isString())) {
        return Variant(left.toString() + right.toString());
    }

    requireNumbers(left, right);

    if (op == Token::DIV) {
        if (right.toFloat() == 0.0) {
            throw std::runtime_error("division by zero");
        }
        return Variant(left.toFloat() / right.toFloat());
    }
    if (op == Token::POWER) {
        return Variant(std::pow(left.toFloat(), right.toFloat()));
    }
    if (op == Token::MOD) {
        const int64_t lhs = toInteger(left);
        const int64_t rhs = toInteger(right);
        if (rhs == 0) throw std::runtime_error("modulo by zero");
        if (lhs == std::numeric_limits<int64_t>::min() && rhs == -1) {
            throw std::overflow_error("integer modulo overflow");
        }
        return Variant(lhs % rhs);
    }

    if (left.type() != Variant::Type::Float &&
        right.type() != Variant::Type::Float) {
        const int64_t lhs = toInteger(left);
        const int64_t rhs = toInteger(right);
        switch (op) {
        case Token::PLUS:
            return Variant(checkedAdd(lhs, rhs));
        case Token::MINUS:
            return Variant(checkedSubtract(lhs, rhs));
        case Token::MULT:
            return Variant(checkedMultiply(lhs, rhs));
        default:
            break;
        }
    }

    switch (op) {
    case Token::PLUS:
        return Variant(left.toFloat() + right.toFloat());
    case Token::MINUS:
        return Variant(left.toFloat() - right.toFloat());
    case Token::MULT:
        return Variant(left.toFloat() * right.toFloat());
    default:
        throw std::runtime_error("unsupported arithmetic operator");
    }
}

} // namespace

Variant LiteralExpression::eval(EvalContext &) const {
    return value_;
}

Variant ArrayExpression::eval(EvalContext &ctx) const {
    Variant::Array values;
    values.reserve(elements_.size());
    for (const auto &element : elements_) {
        values.push_back(element->eval(ctx));
    }
    return Variant(std::move(values));
}

Variant IdentifierExpression::eval(EvalContext &ctx) const {
    const auto it = ctx.identifiers_.find(name_);
    return it == ctx.identifiers_.end() ? Variant{} : it->second;
}

Variant TagExpression::eval(EvalContext &ctx) const {
    const std::string key = expr_ ? expr_->eval(ctx).toString() : key_;
    return ctx.tags_.contains(key) ? Variant(ctx.tags_[key]) : Variant{};
}

Variant UnaryExpression::eval(EvalContext &ctx) const {
    if (op_ == Token::TILDE) {
        const auto *identifier =
            dynamic_cast<const IdentifierExpression *>(right_.get());
        if (identifier) {
            return Variant(ctx.tags_.contains(identifier->name_));
        }
    }

    const Variant value = right_->eval(ctx);
    switch (op_) {
    case Token::PLUS:
        if (!value.isNumber()) {
            throw std::runtime_error("unary '+' requires a numeric operand");
        }
        return value;
    case Token::MINUS:
        if (!value.isNumber()) {
            throw std::runtime_error("unary '-' requires a numeric operand");
        }
        if (value.type() == Variant::Type::Float) {
            return Variant(-value.toFloat());
        }
        {
            const int64_t integer = toInteger(value);
            if (integer == std::numeric_limits<int64_t>::min()) {
                throw std::overflow_error("integer negation overflow");
            }
            return Variant(-integer);
        }
    case Token::NOT:
        return Variant(!isTruthy(value));
    case Token::TILDE:
        return Variant(~toInteger(value));
    default:
        throw std::runtime_error("unsupported unary operator");
    }
}

Variant BinaryExpression::eval(EvalContext &ctx) const {
    if (op_ == Token::ASSIGN) {
        const auto *identifier = dynamic_cast<const IdentifierExpression *>(left_.get());
        if (!identifier) {
            throw std::runtime_error("left side of assignment must be an identifier");
        }
        Variant value = right_->eval(ctx);
        ctx.output_[identifier->name_] = value;
        return value;
    }

    const Variant left = left_->eval(ctx);
    if (op_ == Token::AND && !isTruthy(left)) return Variant(false);
    if (op_ == Token::OR && isTruthy(left)) return Variant(true);

    const Variant right = right_->eval(ctx);
    switch (op_) {
    case Token::AND:
        return Variant(isTruthy(left) && isTruthy(right));
    case Token::OR:
        return Variant(isTruthy(left) || isTruthy(right));
    case Token::EQUALS:
        return Variant(equalValues(left, right));
    case Token::NOT_EQUALS:
        return Variant(!equalValues(left, right));
    case Token::LESS:
        return Variant(lessThan(left, right));
    case Token::LESS_OR_EQUAL:
        return Variant(lessThanOrEqual(left, right));
    case Token::GREATER:
        return Variant(lessThan(right, left));
    case Token::GREATER_OR_EQUAL:
        return Variant(lessThanOrEqual(right, left));
    case Token::IN:
        if (!right.isArray()) {
            throw std::runtime_error("'in' requires an array on the right side");
        }
        return Variant(std::any_of(right.begin(), right.end(),
            [&left](const Variant &element) {
                return equalValues(left, element);
            }));
    case Token::PLUS:
    case Token::MINUS:
    case Token::MULT:
    case Token::DIV:
    case Token::MOD:
    case Token::POWER:
        return evaluateArithmetic(op_, left, right);
    default:
        throw std::runtime_error("unsupported binary operator");
    }
}

Variant TernaryExpression::eval(EvalContext &ctx) const {
    return isTruthy(condition_->eval(ctx))
        ? then_branch_->eval(ctx)
        : else_branch_->eval(ctx);
}

Variant CallExpr::eval(EvalContext &ctx) const {
    const auto function = ctx.identifiers_.find(name_);
    if (function == ctx.identifiers_.end() ||
        function->second.type() != Variant::Type::Function) {
        throw std::runtime_error("unknown function: " + name_);
    }

    Variant::Array arguments;
    arguments.reserve(args_.size());
    for (const auto &argument : args_) {
        arguments.push_back(argument->eval(ctx));
    }
    return function->second.invoke(Variant(std::move(arguments)));
}
