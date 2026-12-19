#include "nodle/cli/check.hpp"

#include <cstdlib>
#include <memory>
#include <string>
#include <utility>

#include "nodle/types/cycles.hpp"
#include "nodle/types/diagnostic.hpp"
#include "nodle/types/elaborate.hpp"
#include "nodle/types/environment.hpp"
#include "nodle/types/script.hpp"
#include "nodle/types/smt.hpp"
#include "nodle/types/verify.hpp"

namespace nodle::cli {

void CheckCLI::pre_argument_parser(argparse::ArgumentParser &parser) {
  parser.add_argument("--check")
      .help("Check every file of the command line, together")
      .flag();
  parser.add_argument("--no-check")
      .help("Do not check before generating C++ (the default for now)")
      .flag();
  parser.add_argument("--z3-rlimit")
      .help("The work z3 may spend on each `use z3()`, in z3 resource units")
      .default_value(types::Smt::default_rlimit)
      .scan<'u', unsigned>();
}

bool CheckCLI::post_argument_parser(argparse::ArgumentParser &parser) {
  enabled_ = parser.get<bool>("--check");
  z3_rlimit_ = parser.get<unsigned>("--z3-rlimit");
  if (enabled_ && parser.get<bool>("--no-check")) {
    err_ << "error: options --check and --no-check exclude each other\n";
    std::exit(1);
  }
  if ((parser.get<bool>("--emit-cpp") || parser.present("--output")) && !enabled_) {
    err_ << "error: option --emit-cpp/--output requires option --check\n";
    std::exit(1);
  }
  return true;
}

bool CheckCLI::on_parser(const io::SourceFile::Ptr &file,
                         const ast::Program &program) {
  if (enabled_) {
    files_.emplace_back(file, &program);
  }
  return true;
}

bool CheckCLI::on_finish() {
  if (!enabled_) {
    return true;
  }

  std::vector<const ast::Program *> programs;
  for (const auto &[file, program] : files_) {
    programs.push_back(program);
  }

  types::Environment env;
  types::Diagnostics diagnostics;
  env.add(programs, diagnostics);
  types::Dispatch dispatch = types::overrides_of(env);
  types::Globals globals = types::verify(env, diagnostics, &dispatch);
  types::check_cycles(env, globals, diagnostics);
  types::ProofStats stats =
      types::check_proofs(env, globals, diagnostics, z3_rlimit_);

  for (const types::Diagnostic &diagnostic : diagnostics.all()) {
    err_ << types::to_string(diagnostic);
  }
  for (const auto &[file, program] : files_) {
    std::size_t axioms = env.axiom_count(*file);
    err_ << file->path().string() << ": " << axioms
         << (axioms == 1 ? " axiom" : " axioms");
    std::size_t z3 = stats.z3_proofs(*file);
    if (z3 > 0) {
      err_ << ", " << z3 << (z3 == 1 ? " z3 proof" : " z3 proofs");
    }
    err_ << "\n";
  }

  passed_ = !diagnostics.has_errors();
  if (passed_) {
    types_ =
        std::make_unique<const codegen::CheckedTypes>(codegen::CheckedTypes::of(
            env, std::move(globals), std::move(dispatch.choices),
            std::move(dispatch.tuples)));
  }
  return passed_;
}

} // namespace nodle::cli
