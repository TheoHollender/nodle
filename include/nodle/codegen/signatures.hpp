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

struct Signature {
  std::vector<Repr> params;
  Repr result;

  std::vector<bool> erased() const;
};

// Types as the checker sees them, for codegen (proof parameters are erased).
class CheckedTypes {
public:
  using Calls = std::map<io::LocationKey, types::Dispatch::Choice>;
  using Tuples = std::map<io::LocationKey, types::Dispatch::Tuple>;

  CheckedTypes(types::Globals globals, ClassNames classes, Calls calls = {},
               Tuples tuples = {});

  static CheckedTypes of(const types::Environment &env, types::Globals globals,
                         Calls calls = {}, Tuples tuples = {});

  // Empty if the global wasn't checked or has fewer than `arity` Pis.
  std::optional<Signature> signature(const std::string &name,
                                     std::size_t arity) const;

  const ClassNames &classes() const { return classes_; }

  const Calls &calls() const { return calls_; }

  // Per tuple literal and per projection: which components are proofs.
  std::map<io::LocationKey, std::vector<bool>> erased_components() const;

private:
  types::Globals globals_;
  ClassNames classes_;
  Calls calls_;
  Tuples tuples_;
};

} // namespace nodle::codegen
