#pragma once

#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "nodle/codegen/expressions.hpp"
#include "nodle/codegen/repr.hpp"
#include "nodle/io/location.hpp"
#include "nodle/types/check.hpp"
#include "nodle/types/environment.hpp"
#include "nodle/types/eval.hpp"

namespace nodle::codegen {

/**
 * The C++ form of the parameters of a global and of its result.
 */
struct Signature {
  std::vector<Repr> params;
  Repr result;

  // Whether each parameter is erased.
  std::vector<bool> erased() const;
};

/**
 * What the checker knows of the globals, for codegen: once the check passed,
 * the parameters that are proofs are erased, and the other types come from
 * the checked types rather than from the source.
 */
class CheckedTypes {
public:
  using Calls = std::map<io::LocationKey, types::Dispatch::Choice>;

  CheckedTypes(types::Globals globals, ClassNames classes, Calls calls = {});

  /**
   * The checked globals of `env`, with the classes it declares, and the
   * implementation each call of an overridden function uses.
   */
  static CheckedTypes of(const types::Environment &env, types::Globals globals,
                         Calls calls = {});

  /**
   * The signature of global `name` with `arity` parameters: the domains of
   * the first `arity` `Pi`s of its type, and the rest of the type. Empty if
   * the global was not checked, or its type has fewer `Pi`s.
   */
  std::optional<Signature> signature(const std::string &name,
                                     std::size_t arity) const;

  const ClassNames &classes() const { return classes_; }

  /**
   * The implementation each call of an overridden function uses, by the
   * location of the call.
   */
  const Calls &calls() const { return calls_; }

private:
  types::Globals globals_;
  ClassNames classes_;
  Calls calls_;
};

} // namespace nodle::codegen
