#include <argparse/argparse.hpp>
#include <filesystem>
#include <iostream>
#include <vector>

#include "nodle/io/file.hpp"

#include "nodle/cli/check.hpp"
#include "nodle/cli/codegen.hpp"
#include "nodle/cli/debug_lexer.hpp"
#include "nodle/cli/debug_parser.hpp"
#include "nodle/cli/pipeline.hpp"
#include "nodle/cli/runner.hpp"

// The check runs before codegen, which waits for it under --check.
auto check = std::make_shared<nodle::cli::CheckCLI>();

nodle::cli::Runners runners = {std::make_shared<nodle::cli::DebugLexerCLI>(),
                               std::make_shared<nodle::cli::DebugParserCLI>(),
                               check,
                               std::make_shared<nodle::cli::CodegenCLI>(check)};

int main(int argc, char *argv[]) {
  argparse::ArgumentParser program("Nodle", "1.0.0");

  program.add_argument("files").remaining().help(
      "List of input source files (.nodle)");

  for (auto &runner : runners) {
    runner->pre_argument_parser(program);
  }

  try {
    program.parse_args(argc, argv);
  } catch (const std::exception &err) {
    std::cerr << err.what() << std::endl;
    std::cerr << program;
    exit(1);
  }

  std::vector<nodle::io::SourceFile::Ptr> files;
  if (program.present("files")) {
    auto files_strs = program.get<std::vector<std::string>>("files");

    for (std::string &file : files_strs) {
      files.push_back(std::move(nodle::io::SourceFile::load(file)));
    }
  }

  for (auto &runner : runners) {
    if (!runner->post_argument_parser(program)) {
      return 0;
    }
  }

  if (files.size() == 0) {
    std::cerr << "Error: You must provide at least 1 input file.\n\n";
    std::cerr << program;
    exit(1);
  }

  return nodle::cli::run_pipeline(files, runners) ? 0 : 1;
}
