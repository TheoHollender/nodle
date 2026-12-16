#pragma once

#include <set>
#include <string>

#include "nodle/ast/ast.hpp"

namespace nodle::codegen {

/**
 * The names of the classes declared in the program: the only names, besides
 * int, float and bool, that are C++ types.
 */
using ClassNames = std::set<std::string>;

/**
 * Returns the C++ type of a Nodle type.
 *
 * @throws CodegenError if the type has no C++ representation.
 */
std::string cpp_type(const ast::Type &type, const ClassNames &classes);

/**
 * Returns the C++ expression of a given Nodle expression.
 *
 * `classes` gives the parameter types of lambdas. `inside_class` is true for an
 * expression translated inside a class (a method body or a val initializer),
 * where lambdas also capture `this`.
 *
 * @throws CodegenError if the expression cannot be translated.
 */
std::string cpp_expression(const ast::Expression &expression,
                           const ClassNames &classes,
                           bool inside_class = false);

/**
 * Returns the C++ parameter list of Nodle parameters, without parentheses.
 *
 * @throws CodegenError if a parameter type has no C++ representation.
 */
std::string cpp_parameters(const ast::Params &params,
                           const ClassNames &classes);

} // namespace nodle::codegen
