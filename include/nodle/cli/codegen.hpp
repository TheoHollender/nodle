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
 * `-Ec` and `-o`: translates each file to C++. Under `--check`, the C++ is
 * only emitted in `on_finish`, after the check of all files, and only if it
 * passed; `check` must then be called before this runner.
 */
struct CodegenCLI : public RunnerCLI {
public:
  explicit CodegenCLI(std::shared_ptr<const CheckCLI> check = nullptr)
      : check_(std::move(check)) {}

private:
  std::shared_ptr<const CheckCLI> check_;
  bool print_cpp_ = false;
  std::optional<std::string> output_path_;
  // The programs held back until the check has run.
  std::vector<const nodle::ast::Program *> waiting_;

  bool waits_for_check() const { return check_ && check_->enabled(); }

  void emit(const nodle::ast::Program &program) const {
    std::string code = translate(program);
    if (print_cpp_) {
      std::cout << code;
    }
    if (output_path_) {
      write(*output_path_, code);
    }
  }

  static std::string translate(const nodle::ast::Program &program) {
    try {
      return nodle::codegen::to_cpp(program);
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

    auto files = parser.present<std::vector<std::string>>("files");
    if (output_path_ && files && files->size() > 1) {
      std::cerr << "error: option --output/-o takes a single input file\n";
      std::exit(1);
    }
    return true;
  };

  bool on_parser(const nodle::io::SourceFile::Ptr &,
                 const nodle::ast::Program &program) override {
    if (!print_cpp_ && !output_path_) {
      return true;
    }
    if (waits_for_check()) {
      waiting_.push_back(&program);
    } else {
      emit(program);
    }
    return true;
  }

  bool on_finish() override {
    if (waits_for_check() && check_->passed()) {
      for (const nodle::ast::Program *program : waiting_) {
        emit(*program);
      }
    }
    return true;
  }
};

} // namespace nodle::cli
