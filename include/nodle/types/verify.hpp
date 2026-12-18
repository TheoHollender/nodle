#pragma once

#include "nodle/types/check.hpp"
#include "nodle/types/diagnostic.hpp"
#include "nodle/types/environment.hpp"
#include "nodle/types/eval.hpp"

namespace nodle::types {

// Checks all types first (everything opaque), then the values in order, so a
// body only unfolds globals checked before it and recursion can't loop.
// Classes stay opaque except for C.mk and the projections.
Globals verify(const Environment &env, Diagnostics &diagnostics,
               Dispatch *dispatch = nullptr);

Dispatch overrides_of(const Environment &env);

} // namespace nodle::types
