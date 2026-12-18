#pragma once

#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "nodle/ast/ast.hpp"
#include "nodle/io/location.hpp"

namespace nodle::codegen {

/**
 * Thrown when a program uses a construct that cannot be translated to C++.
 */
struct CodegenError : public std::runtime_error {
  CodegenError(io::SourceLocation location, const std::string &message)
      : std::runtime_error(message), location(std::move(location)) {}

  io::SourceLocation location;
};

class CheckedTypes;

/**
 * Translates a Nodle program into a C++20 file that can be compiled.
 *
 * @throws CodegenError if the Nodle program is invalid.
 */
std::string to_cpp(const ast::Program &program);

/**
 * Translates the files of the command line, in order, into one C++20 file.
 *
 * With `types`, the types of the program that passed the check: the
 * parameters that are proofs are erased, with the arguments calls give them,
 * and the other types are their checked C++ forms. Without, every type comes
 * from the source.
 *
 * @throws CodegenError if a program cannot be translated.
 */
std::string to_cpp(const std::vector<const ast::Program *> &programs,
                   const CheckedTypes *types = nullptr);

} // namespace nodle::codegen
