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

/**
 * A proof script that fails at one of its steps or at its goal. `context`
 * shows what was known there: one line per fact, then the goal.
 */
struct ProofError : public TypeError {
  ProofError(std::optional<io::SourceLocation> location,
             const std::string &message, std::vector<std::string> context)
      : TypeError(std::move(location), message), context(std::move(context)) {}

  std::vector<std::string> context;
};

/**
 * `globals` with the body of every class visible. Proofs are checked against
 * it in the end: a fact about `p.x` has the normal form `Fst(p)`, which only
 * has a type if the class of `p` unfolds to its `Sigma`. Proofs are erased,
 * so this exposes nothing to programs.
 */
Globals unfold_classes(const Environment &env, const Globals &globals);

/**
 * The proof term of the lemma `entry`, whose checked statement is
 * `Π params. Π (p1: pre1) ... goal`:
 *
 *     fun params => fun p1 ... => let h1 = M1 a.. q.. in ... <proof of goal>
 *
 * For the lemma `C.prove.k` of a `prove` member of a class `C`, whose
 * statement is `Π(self: C). goal`, the binder is `self`, followed by a `let`
 * per invariant of `C`, taken from `self`. Its expressions see the members of
 * `C` by name.
 *
 * Each `use M(args)` checks its arguments against the parameters of `M` and
 * finds each precondition of `M` with `Checker::prove` (a hypothesis or a
 * part of one, up to conversion, or `Refl`); the result is bound as `hK`.
 * `use z3()` proves the current goal with `smt`, as an `Oracle` that lists
 * the hypotheses it used, also bound as `hK`. The goal must then be proved
 * like a precondition. The term is re-checked by the kernel at the end, which
 * replays each `Oracle`, so this construction is not trusted.
 *
 * The statements of the lemmas used must be in `globals`. The script is read
 * with `globals`, where classes are opaque as in the source, and the term is
 * checked with `unfolded`, from `unfold_classes`.
 *
 * @throws ProofError when a step or the goal fails once the parameters are
 * bound, KernelError otherwise.
 */
CheckedGlobal prove_lemma(const GlobalEntry &entry, const Environment &env,
                          const Globals &globals, const Globals &unfolded,
                          Smt &smt);

struct ProofStats {
  std::unordered_map<const io::SourceFile *, std::size_t> z3_proofs_by_file;

  // The number of `use z3()` steps in the checked proofs of `file`.
  std::size_t z3_proofs(const io::SourceFile &file) const;
};

/**
 * Checks the proof of every lemma of `env` with `prove_lemma`, including the
 * `prove` members of classes, and stores its
 * value in `globals`, opaque. A cycle of `use`s is an error, since a proof
 * only needs the statements of the lemmas it uses. The statement of each
 * lemma stays usable, whether its proof checks or not. `rlimit` bounds the
 * work of z3 on each goal.
 */
ProofStats check_proofs(const Environment &env, Globals &globals,
                        Diagnostics &diagnostics,
                        unsigned rlimit = Smt::default_rlimit);

} // namespace nodle::types
