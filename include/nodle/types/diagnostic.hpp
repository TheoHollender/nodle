#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "nodle/io/location.hpp"

namespace nodle::types {

enum class Severity { Error, Warning };

struct Diagnostic {
  Severity severity;
  io::SourceLocation location;
  std::string message;
  std::vector<std::string> notes = {};
};

class Diagnostics {
public:
  void error(io::SourceLocation location, std::string message,
             std::vector<std::string> notes = {});
  void warning(io::SourceLocation location, std::string message);

  const std::vector<Diagnostic> &all() const;
  std::size_t error_count() const;
  bool has_errors() const;

private:
  std::vector<Diagnostic> diagnostics_;
};

std::string to_string(const Diagnostic &diagnostic);

} // namespace nodle::types
