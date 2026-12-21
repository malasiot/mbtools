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
int main(int argc, char *argv[]) {
    test_tokenizer(expr1) ;

    EvalContext context;
    context.identifiers_["double"] = Variant(Variant::Function(
        [](const Variant &args) {
            return Variant(args.at(0).toSignedInteger() * 2);
        }));
    context.identifiers_["mask"] = Variant(int64_t{0x0f});
    context.tags_.add("name", "value");

    try {
        auto assignment = Parser("answer = double(3 + 2)").parse();
        if (assignment->eval(context).toSignedInteger() != 10 ||
            context.identifiers_["answer"].toSignedInteger() != 10) {
            return 1;
        }

        auto conditional = Parser("true ? answer : 0").parse();
        if (conditional->eval(context).toSignedInteger() != 10) return 1;

        auto logical = Parser("1 < 2 && 2 == 2").parse();
        if (!logical->eval(context).toBoolean()) return 1;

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