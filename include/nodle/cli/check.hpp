#pragma once

#include <iostream>
#include <memory>
#include <utility>
#include <vector>

#include "nodle/ast/ast.hpp"
#include "nodle/cli/runner.hpp"
#include "nodle/codegen/signatures.hpp"
#include "nodle/io/file.hpp"

namespace nodle::cli {

// --check: elaborate + check every file together, proofs included.
// Diagnostics go to `err` so stdout only has the C++.
// --no-check does nothing for now.
struct CheckCLI : public RunnerCLI {
public:
  explicit CheckCLI(std::ostream &err = std::cerr) : err_(err) {}

  void pre_argument_parser(argparse::ArgumentParser &parser) override;
  bool post_argument_parser(argparse::ArgumentParser &parser) override;
  bool on_parser(const io::SourceFile::Ptr &file,
                 const ast::Program &program) override;
  bool on_finish() override;

  bool enabled() const { return enabled_; }

  // only meaningful after on_finish
  bool passed() const { return passed_; }

  // null unless the check passed
  const codegen::CheckedTypes *types() const { return types_.get(); }

private:
  std::ostream &err_;
  bool enabled_ = false;
  bool passed_ = false;
  std::unique_ptr<const codegen::CheckedTypes> types_;
  unsigned z3_rlimit_ = 0;
  std::vector<std::pair<io::SourceFile::Ptr, const ast::Program *>> files_;
};

} // namespace nodle::cli
