#pragma once

#include <cstdlib>
#include <fstream>
#include <iostream>
#include <optional>
#include <string>
#include <vector>

#include "nodle/cli/runner.hpp"
#include "nodle/codegen/program.hpp"

namespace nodle::cli {

struct CodegenCLI : public RunnerCLI {
private:
  bool print_cpp_ = false;
  std::optional<std::string> output_path_;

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

    std::string code = translate(program);
    if (print_cpp_) {
      std::cout << code;
    }
    if (output_path_) {
      write(*output_path_, code);
    }
    return true;
  }
};

} // namespace nodle::cli
