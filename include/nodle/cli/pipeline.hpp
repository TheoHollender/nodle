#pragma once

#include <iostream>
#include <vector>

#include "nodle/cli/runner.hpp"
#include "nodle/io/file.hpp"

namespace nodle::cli {

// Lexes and parses every file, calling the runners after each stage, then
// on_finish (only if every file parsed). A runner returning false skips the
// rest for that file. Syntax errors are printed and the other files continue.
bool run_pipeline(const std::vector<io::SourceFile::Ptr> &files,
                  const Runners &runners, std::ostream &err = std::cerr);

} // namespace nodle::cli
