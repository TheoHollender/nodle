#pragma once

#include "nodle/types/diagnostic.hpp"
#include "nodle/types/environment.hpp"

namespace nodle::types {

/**
 * Reports each cycle among the definitions of `env` (the functions, the
 * properties and the globals of the classes) as an error at the first
 * definition on it:
 *
 *     recursive definitions are not supported: f -> g -> f
 *
 * Without this check, conversion would unfold them forever. Edges come from
 * the values only: a type that mentions `f` does not unfold `f`. Lemmas and
 * axioms have no value, and a class type `C` is opaque, so neither is part
 * of a cycle.
 *
 * @throws ElabError on a field access or a method call `object.name` in a
 * definition: which `C.name` it refers to is only known from the type of
 * `object`, once the checker resolves it.
 */
void check_cycles(const Environment &env, Diagnostics &diagnostics);

} // namespace nodle::types
