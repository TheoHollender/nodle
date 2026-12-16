#pragma once

#include "nodle/types/check.hpp"
#include "nodle/types/diagnostic.hpp"
#include "nodle/types/environment.hpp"

namespace nodle::types {

/**
 * The proof term of the lemma `entry`, whose checked statement is
 * `Π params. Π (p1: pre1) ... goal`:
 *
 *     fun params => fun p1 ... => let h1 = M1 a.. q.. in ... <proof of goal>
 *
 * Each `use M(args)` checks its arguments against the parameters of `M` and
 * finds each precondition of `M` with `Checker::prove` (a hypothesis or a
 * part of one, up to conversion, or `Refl`); the result is bound as `hK`. The
 * goal must then be proved the same way. The term is re-checked by the kernel
 * at the end, so this construction is not trusted.
 *
 * The statements of the lemmas used must be in `globals`.
 *
 * @throws KernelError, or ElabError for an argument that does not elaborate.
 */
CheckedGlobal prove_lemma(const GlobalEntry &entry, const Environment &env,
                          const Globals &globals);

/**
 * Checks the proof of every lemma of `env` with `prove_lemma`, and stores its
 * value in `globals`, opaque. A cycle of `use`s is an error, since a proof
 * only needs the statements of the lemmas it uses. A proof that uses `z3()`
 * is not checked yet: it gets a warning. Either way, the statement of each
 * lemma stays usable.
 */
void check_proofs(const Environment &env, Globals &globals,
                  Diagnostics &diagnostics);

} // namespace nodle::types
