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
  // Lines printed after the location, such as the facts known where a proof
  // fails.
  std::vector<std::string> notes = {};
};

/**
 * The diagnostics of a run, in the order they were reported. Nothing is
 * printed here: a CLI prints them with `to_string`.
 */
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

/**
 * `error: <message>` or `warning: <message>` on one line, then the location
 * as `io::SourceLocation::as_debug_string` prints it, then each note on its own
 * line.
 */
std::string to_string(const Diagnostic &diagnostic);

} // namespace nodle::types
