#pragma once

#include <string>
#include <vector>

#include "nodle/codegen/expressions.hpp"
#include "nodle/types/eval.hpp"
#include "nodle/types/value.hpp"

namespace nodle::codegen {

/**
 * The C++ form of a checked type: erased, a C++ type, or none.
 */
struct Repr {
  enum class Kind {
    // A proof: it has no run-time value, and codegen drops it.
    Erased,
    // `text` is the C++ type.
    Type,
    // `text` is why the type has no C++ representation.
    None
  };

  Kind kind;
  std::string text;

  bool erased() const { return kind == Kind::Erased; }
};

/**
 * Whether `type` is a proposition: `Eq`, `Le` or `Lt`, a conjunction or a
 * `Sigma` of propositions, or a `Pi` whose codomain is one.
 *
 * `names` are the names of the variables in scope, innermost last.
 */
bool is_proof(types::Normalizer &norm, const types::ValP &type,
              std::vector<std::string> names = {});

/**
 * The C++ form of `type`:
 *
 * - a proof is erased;
 * - `int` is `long long`, `bool` is `bool`, `Nat` is `unsigned long long`
 *   and a class of `classes` is its name;
 * - a tuple `(A, B, ...)` is `std::tuple<...>`;
 * - a `Pi` whose domain is a proof is its codomain, any other is
 *   `std::function<B(A)>`;
 * - a `Sigma` or a conjunction with one proof side is its other side, as a
 *   refinement `{x: int | x >= 0}` is `long long`, and else a `std::pair`.
 *
 * Any other type, such as `Type` or `Vec(n)`, has none. So has a type whose
 * representation depends on a variable it binds.
 */
Repr repr(types::Normalizer &norm, const types::ValP &type,
          const ClassNames &classes, std::vector<std::string> names = {});

} // namespace nodle::codegen
