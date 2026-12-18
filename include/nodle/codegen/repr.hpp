#pragma once

#include <string>
#include <vector>

#include "nodle/codegen/expressions.hpp"
#include "nodle/types/eval.hpp"
#include "nodle/types/value.hpp"

namespace nodle::codegen {

struct Repr {
  enum class Kind {
    // proofs, dropped by codegen
    Erased,
    Type,
    // text = reason
    None
  };

  Kind kind;
  std::string text;

  bool erased() const { return kind == Kind::Erased; }
};

bool is_proof(types::Normalizer &norm, const types::ValP &type,
              std::vector<std::string> names = {});

// Proofs are erased, refinements become their base type, tuples std::tuple,
// functions std::function. Type, Vec(n)... have no representation.
Repr repr(types::Normalizer &norm, const types::ValP &type,
          const ClassNames &classes, std::vector<std::string> names = {});

} // namespace nodle::codegen
