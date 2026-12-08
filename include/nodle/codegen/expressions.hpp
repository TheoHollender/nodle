#pragma once

#include <string>

#include "nodle/ast/ast.hpp"

namespace nodle::codegen {

/**
 * Returns the C++ type of a Nodle type.
 */
std::string cpp_type(const ast::Type &type);

/**
 * Returns the C++ expression of a given Nodle expression.
 */
std::string cpp_expression(const ast::Expression &expression);

/**
 * Returns the C++ parameter list of Nodle parameters, without parentheses.
 */
std::string cpp_parameters(const ast::Params &params);

} // namespace nodle::codegen
