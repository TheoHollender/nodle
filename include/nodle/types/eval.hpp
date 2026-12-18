#pragma once

#include <cstddef>
#include <optional>
#include <stdexcept>
#include <string>
#include <unordered_map>

#include "nodle/io/location.hpp"
#include "nodle/types/term.hpp"
#include "nodle/types/value.hpp"

namespace nodle::types {

struct GlobalDef {
  TmP type;
  TmP value;
  // opaque + value = a class seen from outside
  bool transparent = true;
};

using Globals = std::unordered_map<std::string, GlobalDef>;

struct KernelError : public std::runtime_error {
  KernelError(std::optional<io::SourceLocation> location,
              const std::string &message)
      : std::runtime_error(message), location(std::move(location)) {}

  std::optional<io::SourceLocation> location;
};

// NbE: eval / quote / conv (beta, let, delta, iota, literal arithmetic, no
// eta). Each global unfolding costs fuel so recursive definitions can't loop
// forever.
class Normalizer {
public:
  static constexpr std::size_t default_fuel = 10000;
  static constexpr std::size_t max_depth = 1000;

  explicit Normalizer(const Globals &globals, std::size_t fuel = default_fuel);

  ValP eval(const Env &env, const TmP &term);

  ValP apply(const Closure &closure, ValP arg);

  ValP global(const std::string &name,
              const std::optional<io::SourceLocation> &location = {});

  ValP app(const ValP &fn, ValP arg);
  ValP fst(const ValP &pair);
  ValP snd(const ValP &pair);
  ValP nat_rec(const ValP &motive, const ValP &zero, const ValP &succ,
               const ValP &target);

  TmP quote(std::size_t level, const ValP &value);

  bool conv(std::size_t level, const ValP &a, const ValP &b);

  TmP normalize(const Env &env, const TmP &term);

  std::size_t fuel() const { return fuel_; }

  void refuel(std::size_t fuel = default_fuel) { fuel_ = fuel; }

private:
  const Globals &globals_;
  std::size_t fuel_;
  std::size_t depth_ = 0;
  std::unordered_map<std::string, ValP> unfolded_;
};

} // namespace nodle::types
