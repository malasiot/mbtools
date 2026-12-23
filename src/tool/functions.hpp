#pragma once

#include "parser/expression.hpp"

namespace expression_functions {

Variant concat(Variant args);
Variant upper(Variant args);
Variant lower(Variant args);
Variant substr(Variant args);
Variant matches(Variant args);
Variant num(Variant args);

void populate(EvalContext &context);

} // namespace expression_functions
