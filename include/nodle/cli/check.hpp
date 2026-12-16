#pragma once

#include <iostream>
#include <utility>
#include <vector>

#include "nodle/ast/ast.hpp"
#include "nodle/cli/runner.hpp"
#include "nodle/io/file.hpp"

namespace nodle::cli {

/**
 * `--check`: elaborates every file of the command line together, then checks
 * that no definition is recursive. The diagnostics and the number of axioms
 * of each file go to `err`, so that standard output only holds C++.
 *
 * `--no-check` is accepted and does nothing yet: codegen only checks under
 * `--check` until the checker covers the examples.
 */
struct CheckCLI : public RunnerCLI {
public:
  explicit CheckCLI(std::ostream &err = std::cerr) : err_(err) {}

  void pre_argument_parser(argparse::ArgumentParser &parser) override;
  bool post_argument_parser(argparse::ArgumentParser &parser) override;
  bool on_parser(const io::SourceFile::Ptr &file,
                 const ast::Program &program) override;
  bool on_finish() override;

  /**
   * Whether `--check` was given.
   */
  bool enabled() const { return enabled_; }

  /**
   * Whether the check ran and found no error. Meaningful after `on_finish`.
   */
  bool passed() const { return passed_; }

private:
  std::ostream &err_;
  bool enabled_ = false;
  bool passed_ = false;
  std::vector<std::pair<io::SourceFile::Ptr, const ast::Program *>> files_;
};

} // namespace nodle::cli
