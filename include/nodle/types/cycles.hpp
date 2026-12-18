#pragma once

#include "nodle/types/diagnostic.hpp"
#include "nodle/types/environment.hpp"
#include "nodle/types/eval.hpp"

namespace nodle::types {

// Recursive definitions would make conversion unfold forever, so each cycle is
// reported once and the globals on it are made opaque.
void check_cycles(const Environment &env, Globals &globals,
                  Diagnostics &diagnostics);

} // namespace nodle::types
