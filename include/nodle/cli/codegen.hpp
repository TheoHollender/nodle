#pragma once

#include <cstdlib>
#include <fstream>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "nodle/cli/check.hpp"
#include "nodle/cli/runner.hpp"
#include "nodle/codegen/program.hpp"

namespace nodle::cli {

/**
 * `-Ec` and `-o`: translates the files of the command line into one C++ file,
 * in `on_finish`. Under `--check`, only if the check of all files passed, and
 * with the checked types, so that proofs are erased; `check` must then run
 * before this runner.
 */
struct CodegenCLI : public RunnerCLI {
public:
  explicit CodegenCLI(std::shared_ptr<const CheckCLI> check = nullptr)
      : check_(std::move(check)) {}

private:
  std::shared_ptr<const CheckCLI> check_;
  bool print_cpp_ = false;
  std::optional<std::string> output_path_;
  // The programs of the files, in command-line order.
  std::vector<const nodle::ast::Program *> programs_;

  bool waits_for_check() const { return check_ && check_->enabled(); }

  void emit(const nodle::codegen::CheckedTypes *types) const {
    std::string code = translate(types);
    if (print_cpp_) {
      std::cout << code;
    }
    if (output_path_) {
      write(*output_path_, code);
    }
  }

  std::string translate(const nodle::codegen::CheckedTypes *types) const {
    try {
      return nodle::codegen::to_cpp(programs_, types);
    } catch (const nodle::codegen::CodegenError &err) {
      std::cerr << "error: " << err.what() << "\n"
                << err.location.as_debug_string() << "\n";
      std::exit(1);
    }
  }

  static void write(const std::string &path, const std::string &code) {
    std::ofstream out(path);
    out << code;
    if (!out) {
      std::cerr << "error: could not write to " << path << "\n";
      std::exit(1);
    }
  }

public:
  void pre_argument_parser(argparse::ArgumentParser &parser) override {
    parser.add_argument("-Ec", "--emit-cpp")
        .help("Translate the program to C++ and print it on standard output")
        .flag();
    parser.add_argument("-o", "--output")
        .help("Translate the program to C++ and write it to the given file")
        .metavar("FILE");
  };

  bool post_argument_parser(argparse::ArgumentParser &parser) override {
    print_cpp_ = parser.get<bool>("-Ec");
    output_path_ = parser.present("-o");
    return true;
  };

  bool on_parser(const nodle::io::SourceFile::Ptr &,
                 const nodle::ast::Program &program) override {
    programs_.push_back(&program);
    return true;
  }

  bool on_finish() override {
    if ((!print_cpp_ && !output_path_) || programs_.empty()) {
      return true;
    }
    if (!waits_for_check()) {
      emit(nullptr);
    } else if (check_->passed()) {
      emit(check_->types());
    }
    return true;
  }
};

} // namespace nodle::cli
