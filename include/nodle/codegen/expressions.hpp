#pragma once

#include <map>
#include <set>
#include <string>
#include <vector>

#include "nodle/ast/ast.hpp"
#include "nodle/io/location.hpp"

namespace nodle::codegen {

// Classes are the only names (besides int/bool) that are C++ types.
using ClassNames = std::set<std::string>;

struct Callees {
  // Erased parameters per callee. Keys: `f`, `C` (constructor), `C.m`, and
  // `.m` when the class of the object isn't known.
  std::map<std::string, std::vector<bool>> erased;
  std::set<std::string> ambiguous;
  // e.g. f -> f_base for overridden functions
  std::map<std::string, std::string> names;
  // f_base or f_override_k, per call site
  std::map<io::LocationKey, std::string> targets;
  // Proof components, per tuple literal and per projection (of the tuple it
  // reads). Erased in both.
  std::map<io::LocationKey, std::vector<bool>> tuples;
};

struct Scope {
  const ClassNames &classes;
  const Callees *callees = nullptr;
  std::string class_name;
  // shadow globals with the same name
  std::set<std::string> locals;
};

std::string cpp_type(const ast::Type &type, const ClassNames &classes);

std::string cpp_expression(const ast::Expression &expression,
                           const ClassNames &classes);

// Inside a class, lambdas also capture `this`.
std::string cpp_expression(const ast::Expression &expression,
                           const Scope &scope);

std::string cpp_parameters(const ast::Params &params,
                           const ClassNames &classes);

} // namespace nodle::codegen
