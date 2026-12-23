#include "functions.hpp"

#include <algorithm>
#include <cctype>
#include <regex>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace expression_functions {
namespace {

void requireArray(const Variant &args, const std::string &name) {
    if (!args.isArray()) {
        throw std::runtime_error(name + " function expects an argument list");
    }
}

} // namespace

Variant concat(Variant args) {
    requireArray(args, "concat");
    std::string result;
    for (const auto &argument : args) {
        result += argument.as<std::string>();
    }
    return Variant(std::move(result));
}

Variant upper(Variant args) {
    requireArray(args, "upper");
    if (args.length() != 1) {
        throw std::runtime_error("upper function expects exactly one argument.");
    }
    std::string result = args.at(static_cast<unsigned int>(0)).as<std::string>();
    std::transform(result.begin(), result.end(), result.begin(),
        [](unsigned char character) {
            return static_cast<char>(std::toupper(character));
        });
    return Variant(std::move(result));
}

Variant lower(Variant args) {
    requireArray(args, "lower");
    if (args.length() != 1) {
        throw std::runtime_error("lower function expects exactly one argument.");
    }
    std::string result = args.at(static_cast<unsigned int>(0)).as<std::string>();
    std::transform(result.begin(), result.end(), result.begin(),
        [](unsigned char character) {
            return static_cast<char>(std::tolower(character));
        });
    return Variant(std::move(result));
}

Variant substr(Variant args) {
    requireArray(args, "substr");
    if (args.length() < 2) {
        throw std::runtime_error("substr function expects at least 2 arguments.");
    }

    const std::string source =
        args.at(static_cast<unsigned int>(0)).as<std::string>();
    const int start = args.at(static_cast<unsigned int>(1)).as<int>();
    const size_t length = args.length() >= 3
        ? args.at(static_cast<unsigned int>(2)).as<int>()
        : std::string::npos;
    if (start < 0 || start >= static_cast<int>(source.size())) {
        return Variant();
    }
    return Variant(source.substr(static_cast<size_t>(start), length));
}

Variant matches(Variant args) {
    requireArray(args, "matches");
    if (args.length() != 2) {
        throw std::runtime_error("matches function expects exactly two arguments");
    }
    return Variant(std::regex_match(
        args.at(static_cast<unsigned int>(0)).toString(),
        std::regex(args.at(static_cast<unsigned int>(1)).toString())));
}

Variant num(Variant args) {
    requireArray(args, "num");
    if (args.length() != 1) {
        throw std::runtime_error("num function expects exactly one argument.");
    }
    return Variant(args.at(static_cast<unsigned int>(0)).toFloat());
}

Variant::Function makeHasMatchingKey(const Dictionary &tags) {
    std::vector<std::string> keys = tags.keys();

    return [keys = std::move(keys)](Variant args) {
        requireArray(args, "has_matching_key");
        if (args.length() != 1) {
            throw std::runtime_error(
                "has_matching_key function expects exactly one argument");
        }
        const std::regex pattern(
            args.at(static_cast<unsigned int>(0)).toString());
        return Variant(std::any_of(keys.begin(), keys.end(),
            [&pattern](const std::string &key) {
                return std::regex_match(key, pattern);
            }));
    };
}

void populate(EvalContext &context) {
    context.identifiers_["concat"] = Variant(Variant::Function(concat));
    context.identifiers_["upper"] = Variant(Variant::Function(upper));
    context.identifiers_["lower"] = Variant(Variant::Function(lower));
    context.identifiers_["substr"] = Variant(Variant::Function(substr));
    context.identifiers_["matches"] = Variant(Variant::Function(matches));
    context.identifiers_["num"] = Variant(Variant::Function(num));
    context.identifiers_["has_matching_key"] =
        Variant(makeHasMatchingKey(context.tags_));
}

} // namespace expression_functions
