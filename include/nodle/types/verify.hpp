#pragma once

#include "nodle/types/check.hpp"
#include "nodle/types/diagnostic.hpp"
#include "nodle/types/environment.hpp"
#include "nodle/types/eval.hpp"

namespace nodle::types {

/**
 * Checks every global of `env` with the kernel, and returns the kernel's
 * table of globals:
 *
 * 1. the types, in order: once checked, a global is known with its type and
 *    no value, so it is opaque;
 * 2. the values, in order, each against its type. A definition or a property
 *    then becomes transparent, so a body only unfolds the globals checked
 *    before it and a recursive definition cannot make the checker loop. A
 *    class `C` stays opaque, but `C.mk` and its projections are checked with
 *    `C` unfolded to the `Sigma` of its fields.
 *
 * With `dispatch`, which `overrides_of(env)` fills, every call of an
 * overridden function records the implementation it uses.
 *
 * A failure is an error at the location of the term that fails, else at the
 * declaration. That global then stays opaque, and the others are still
 * checked.
 */
Globals verify(const Environment &env, Diagnostics &diagnostics,
               Dispatch *dispatch = nullptr);

/**
 * The overrides of the functions of `env`, in order, with no call resolved
 * yet.
 */
Dispatch overrides_of(const Environment &env);

} // namespace nodle::types
