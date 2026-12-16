#include "nodle/types/diagnostic.hpp"

#include <algorithm>
#include <utility>

namespace nodle::types {

void Diagnostics::error(io::SourceLocation location, std::string message,
                        std::vector<std::string> notes) {
  diagnostics_.push_back({Severity::Error, std::move(location),
                          std::move(message), std::move(notes)});
}

void Diagnostics::warning(io::SourceLocation location, std::string message) {
  diagnostics_.push_back(
      {Severity::Warning, std::move(location), std::move(message)});
}

const std::vector<Diagnostic> &Diagnostics::all() const { return diagnostics_; }

std::size_t Diagnostics::error_count() const {
  return std::count_if(
      diagnostics_.begin(), diagnostics_.end(),
      [](const Diagnostic &d) { return d.severity == Severity::Error; });
}

bool Diagnostics::has_errors() const { return error_count() > 0; }

std::string to_string(const Diagnostic &diagnostic) {
  std::string severity =
      diagnostic.severity == Severity::Error ? "error" : "warning";
  std::string result = severity + ": " + diagnostic.message + "\n" +
                       diagnostic.location.as_debug_string() + "\n";
  for (const std::string &note : diagnostic.notes) {
    result += note + "\n";
  }
  return result;
}

} // namespace nodle::types
