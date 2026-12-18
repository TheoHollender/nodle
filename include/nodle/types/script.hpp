#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "nodle/io/file.hpp"
#include "nodle/types/check.hpp"
#include "nodle/types/diagnostic.hpp"
#include "nodle/types/environment.hpp"
#include "nodle/types/smt.hpp"

namespace nodle::types {

// `context` lists the facts and the goal at the point of failure.
struct ProofError : public TypeError {
  ProofError(std::optional<io::SourceLocation> location,
             const std::string &message, std::vector<std::string> context)
      : TypeError(std::move(location), message), context(std::move(context)) {}

  std::vector<std::string> context;
};

// Proofs are checked with class bodies visible, so that `p.x` (= Fst(p)) has
// a type. Fine since proofs are erased.
Globals unfold_classes(const Environment &env, const Globals &globals);

// Builds the proof term of a lemma from its `use` script and checks it.
// Steps work on the first open goal: lemma uses, z3(), natprove(n), rw(h[, X]).
// The final term goes through the kernel again, so this part isn't trusted.
CheckedGlobal prove_lemma(const GlobalEntry &entry, const Environment &env,
                          const Globals &globals, const Globals &unfolded,
                          Smt &smt);

struct ProofStats {
  std::unordered_map<const io::SourceFile *, std::size_t> z3_proofs_by_file;

  std::size_t z3_proofs(const io::SourceFile &file) const;
};

// A use cycle is an error. Statements stay usable even if a proof fails.
ProofStats check_proofs(const Environment &env, Globals &globals,
                        Diagnostics &diagnostics,
                        unsigned rlimit = Smt::default_rlimit);

} // namespace nodle::types
