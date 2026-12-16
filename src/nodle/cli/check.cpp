#include "nodle/cli/check.hpp"

#include <cstdlib>
#include <string>

#include "nodle/types/cycles.hpp"
#include "nodle/types/diagnostic.hpp"
#include "nodle/types/elaborate.hpp"
#include "nodle/types/environment.hpp"
#include "nodle/types/script.hpp"
#include "nodle/types/verify.hpp"

namespace nodle::cli {

void CheckCLI::pre_argument_parser(argparse::ArgumentParser &parser) {
  parser.add_argument("--check")
      .help("Check every file of the command line, together")
      .flag();
  parser.add_argument("--no-check")
      .help("Do not check before generating C++ (the default for now)")
      .flag();
}

bool CheckCLI::post_argument_parser(argparse::ArgumentParser &parser) {
  enabled_ = parser.get<bool>("--check");
  if (enabled_ && parser.get<bool>("--no-check")) {
    err_ << "error: options --check and --no-check exclude each other\n";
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
  types::Globals globals = types::verify(env, diagnostics);
  types::check_cycles(env, globals, diagnostics);
  types::check_proofs(env, globals, diagnostics);

  for (const types::Diagnostic &diagnostic : diagnostics.all()) {
    err_ << types::to_string(diagnostic);
  }
  for (const auto &[file, program] : files_) {
    std::size_t axioms = env.axiom_count(*file);
    err_ << file->path().string() << ": " << axioms
         << (axioms == 1 ? " axiom" : " axioms") << "\n";
  }

  passed_ = !diagnostics.has_errors();
  return passed_;
}

} // namespace nodle::cli
