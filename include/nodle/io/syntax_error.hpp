#pragma once

#include <optional>
#include <stdexcept>
#include <string>
#include <utility>

#include "nodle/io/location.hpp"

namespace nodle::io {

/**
 * A file that does not lex or parse. `location` is where it goes wrong, or
 * empty when the file has nothing to point at, such as an empty file.
 */
struct SyntaxError : public std::runtime_error {
  SyntaxError(std::optional<SourceLocation> location,
              const std::string &message)
      : std::runtime_error(message), location(std::move(location)) {}

  std::optional<SourceLocation> location;
};

} // namespace nodle::io
