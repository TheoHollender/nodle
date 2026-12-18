#pragma once

#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "nodle/ast/ast.hpp"
#include "nodle/io/location.hpp"

namespace nodle::codegen {

struct CodegenError : public std::runtime_error {
  CodegenError(io::SourceLocation location, const std::string &message)
      : std::runtime_error(message), location(std::move(location)) {}

  io::SourceLocation location;
};

class CheckedTypes;

std::string to_cpp(const ast::Program &program);

// All files into one C++ file. With `types`, proof parameters (and the
// matching arguments) are erased and types come from the checker.
std::string to_cpp(const std::vector<const ast::Program *> &programs,
                   const CheckedTypes *types = nullptr);

} // namespace nodle::codegen
