#pragma once

#include <iostream>
#include <vector>

#include "nodle/cli/runner.hpp"
#include "nodle/io/file.hpp"

namespace nodle::cli {

/**
 * Lexes and parses each file in order, calling the runners after each stage,
 * then calls `on_finish` on every runner.
 *
 * For a given file and stage, the runners are called in order until one of
 * them returns false; the remaining runners and stages are then skipped for
 * that file. Every parsed program stays alive until all the `on_finish` calls
 * have returned, so runners may keep references to programs of earlier files.
 *
 * A file that does not lex or parse is reported to `err` with its location,
 * and the other files still go through the stages, so that every syntax error
 * is reported. No `on_finish` is called then, since later stages may need the
 * files that failed.
 *
 * @param files the source files, in command-line order
 * @param runners the runners, in the order they must be called
 * @param err where syntax errors are printed
 * @return whether every file parsed and every runner's `on_finish` returned
 * true.
 */
bool run_pipeline(const std::vector<io::SourceFile::Ptr> &files,
                  const Runners &runners, std::ostream &err = std::cerr);

} // namespace nodle::cli
