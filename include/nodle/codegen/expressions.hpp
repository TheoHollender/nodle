#pragma once

#include <map>
#include <set>
#include <string>
#include <vector>

#include "nodle/ast/ast.hpp"

namespace nodle::codegen {

/**
 * The names of the classes declared in the program: the only names, besides
 * int and bool, that are C++ types.
 */
using ClassNames = std::set<std::string>;

/**
 * For each callee, whether each of its parameters is erased: a call drops the
 * arguments of the erased ones. The keys are `f` for a function, `C` for the
 * constructor of class `C`, `C.m` for its method `m`, and `.m` for a method
 * `m` called on an object whose class codegen does not know.
 */
struct ErasedParams {
  std::map<std::string, std::vector<bool>> callees;
  // The method names under `.m` whose classes erase different parameters.
  std::set<std::string> ambiguous;
};

/**
 * Where an expression is translated.
 */
struct Scope {
  const ClassNames &classes;
  // Null when nothing is erased.
  const ErasedParams *erased = nullptr;
  // The class whose member is translated; empty outside a class.
  std::string class_name;
  // The parameters and fields in scope, which hide the globals of the same
  // name.
  std::set<std::string> locals;
};

/**
 * Returns the C++ type of a Nodle type.
 *
 * @throws CodegenError if the type has no C++ representation.
 */
std::string cpp_type(const ast::Type &type, const ClassNames &classes);

/**
 * Returns the C++ expression of a given Nodle expression, outside any class
 * and with nothing erased. `classes` gives the parameter types of lambdas.
 *
 * @throws CodegenError if the expression cannot be translated.
 */
std::string cpp_expression(const ast::Expression &expression,
                           const ClassNames &classes);

/**
 * Returns the C++ expression of `expression` in `scope`, where the calls drop
 * their erased arguments. Inside a class, lambdas also capture `this`.
 *
 * @throws CodegenError if the expression cannot be translated.
 */
std::string cpp_expression(const ast::Expression &expression,
                           const Scope &scope);

/**
 * Returns the C++ parameter list of Nodle parameters, without parentheses.
 *
 * @throws CodegenError if a parameter type has no C++ representation.
 */
std::string cpp_parameters(const ast::Params &params,
                           const ClassNames &classes);

} // namespace nodle::codegen
