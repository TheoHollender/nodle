#pragma once

#include <stdexcept>
#include <string>
#include <utility>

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

/**
 * Translates a Nodle program into a C++20 file that can be compiled.
 *
 * @throws CodegenError if the Nodle program is invalid.
 */
std::string to_cpp(const ast::Program &program);

} // namespace nodle::codegen
