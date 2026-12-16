#pragma once

#include "nodle/types/diagnostic.hpp"
#include "nodle/types/environment.hpp"
#include "nodle/types/eval.hpp"

namespace nodle::types {

/**
 * Reports each cycle among the transparent globals of `globals`, the table
 * that `verify` returns, once, as an error at the first declaration on it:
 *
 *     recursive definitions are not supported: f -> C.m -> f
 *
 * Without this check, conversion would unfold them forever. Edges come from
 * the checked values, where a field access or a method call is already
 * `C.name object`. Lemmas and axioms have no value and a class type `C` is
 * opaque, so neither is part of a cycle.
 *
 * Every global on a cycle is made opaque, so that what is checked after this
 * cannot unfold it forever.
 */
void check_cycles(const Environment &env, Globals &globals,
                  Diagnostics &diagnostics);

} // namespace nodle::types
