#pragma once

#include <string_view>

namespace nodle::codegen {

/**
 * Returns the header of all generated files from nodle.
 */
std::string_view cpp_prelude();

} // namespace nodle::codegen
