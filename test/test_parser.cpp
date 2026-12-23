#include "parser.hpp"

#include <iostream>

using namespace std ;

const char *expr1 = "x = length('te\nst' + 'data\\ntools') + 3*(exp(-2.3) + 4)/2";

void test_tokenizer(const std::string &expr) {
    Tokenizer tok(expr) ;

    while ( tok.hasNext() ) {
        Token t = tok.next() ;
        cout << t.toString() << ' ' << t.begin_.line_ << ':' << t.begin_.column_ << endl ;
    }
}

bool parseFails(const std::string &expr) {
    try {
        Parser(expr).parse();
    } catch (const ParseException &) {
        return true;
    }
    return false;
}

int main(int argc, char *argv[]) {
    test_tokenizer(expr1) ;

    EvalContext context;
    context.identifiers_["double"] = Variant(Variant::Function(
        [](Variant args) {
            return Variant(args.at(static_cast<unsigned int>(0))
                               .toSignedInteger() * 2);
        }));
    context.identifiers_["mask"] = Variant(int64_t{0x0f});
    context.tags_.add("name", "value");

    try {
        auto assignment = Parser("answer = double(3 + 2)").parse();
        if (assignment->eval(context).toSignedInteger() != 10 ||
            context.output_["answer"].toSignedInteger() != 10) {
            return 1;
        }

        if (!parseFails("(double)(3)") || !parseFails("3(4)") ||
            !parseFails("double(3)(4)")) {
            return 1;
        }

        try {
            Parser("mask()").parse()->eval(context);
            return 1;
        } catch (const std::runtime_error &) {
        }

        auto conditional = Parser("true ? double(5) : 0").parse();
        if (conditional->eval(context).toSignedInteger() != 10) return 1;

        auto logical = Parser("1 < 2 && 2 == 2").parse();
        if (!logical->eval(context).toBoolean()) return 1;

        auto string_membership =
            Parser("'motorway' in ['motorway', 'trunk']").parse();
        if (!string_membership->eval(context).toBoolean()) return 1;

        auto expression_membership =
            Parser("1 + 1 in [1, 2 * 1]").parse();
        if (!expression_membership->eval(context).toBoolean()) return 1;

        auto missing_membership =
            Parser("'residential' in ['motorway', 'trunk']").parse();
        if (missing_membership->eval(context).toBoolean()) return 1;

        auto empty_membership = Parser("1 in []").parse();
        if (empty_membership->eval(context).toBoolean()) return 1;

        auto inverted_mask = Parser("~(mask + 0)").parse();
        if (inverted_mask->eval(context).toSignedInteger() != ~int64_t{0x0f}) {
            return 1;
        }

        auto existing_tag = Parser("~name").parse();
        if (!existing_tag->eval(context).toBoolean()) return 1;

        auto missing_tag = Parser("~missing").parse();
        if (missing_tag->eval(context).toBoolean()) return 1;

        auto short_circuit = Parser("false && missing()").parse();
        if (short_circuit->eval(context).toBoolean()) return 1;

        auto tag = Parser("@name").parse();
        if (tag->eval(context).toString() != "value") return 1;

        return 0;
    } catch (const ParseException &error) {
        std::cerr << error.what() << '\n';
        return 1;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}