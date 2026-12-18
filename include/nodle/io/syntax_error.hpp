#pragma once

#include <optional>
#include <stdexcept>
#include <string>
#include <utility>

#include "nodle/io/location.hpp"

namespace nodle::io {

// `location` is empty when there's nothing to point at (e.g. empty file).
struct SyntaxError : public std::runtime_error {
  SyntaxError(std::optional<SourceLocation> location,
              const std::string &message)
      : std::runtime_error(message), location(std::move(location)) {}

  std::optional<SourceLocation> location;
};

} // namespace nodle::io
