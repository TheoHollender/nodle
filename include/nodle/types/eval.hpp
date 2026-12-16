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
  // Null for a global without a body.
  TmP value;
  // An opaque global with a value is a class seen from outside: the checker
  // only reads its body for the components of a value of the class.
  bool transparent = true;
};

using Globals = std::unordered_map<std::string, GlobalDef>;

// Out of fuel, or a term that is not well typed.
struct KernelError : public std::runtime_error {
  KernelError(std::optional<io::SourceLocation> location,
              const std::string &message)
      : std::runtime_error(message), location(std::move(location)) {}

  std::optional<io::SourceLocation> location;
};

/**
 * Normalization by evaluation. `eval` computes the value of a term, `quote`
 * reads a value back as a term in normal form, and `conv` decides definitional
 * equality: β, let, δ for transparent globals, ι for `NatRec`, `J`, `If`,
 * `Fst`, `Snd` and `ToInt`, and arithmetic on literals. There is no η.
 *
 * Every unfolding of a global costs one unit of fuel, so that a recursive
 * definition fails instead of looping. Nested evaluations are bounded too, so
 * that a deep recursion fails before the C++ stack overflows.
 *
 * @throws KernelError when the fuel runs out, evaluation nests too deeply or
 * the term is ill typed.
 */
class Normalizer {
public:
  static constexpr std::size_t default_fuel = 10000;
  static constexpr std::size_t max_depth = 1000;

  explicit Normalizer(const Globals &globals, std::size_t fuel = default_fuel);

  ValP eval(const Env &env, const TmP &term);

  // The body of `closure` with its variable bound to `arg`.
  ValP apply(const Closure &closure, ValP arg);

  // The value of a global: its body if it is transparent, else a neutral.
  ValP global(const std::string &name,
              const std::optional<io::SourceLocation> &location = {});

  ValP app(const ValP &fn, ValP arg);
  ValP fst(const ValP &pair);
  ValP snd(const ValP &pair);
  ValP nat_rec(const ValP &motive, const ValP &zero, const ValP &succ,
               const ValP &target);

  // `level` is the number of variables in scope.
  TmP quote(std::size_t level, const ValP &value);

  // Whether the normal forms of `a` and `b` are equal up to bound names.
  bool conv(std::size_t level, const ValP &a, const ValP &b);

  TmP normalize(const Env &env, const TmP &term);

  std::size_t fuel() const { return fuel_; }

  // Sets the fuel back to `fuel`, so that each top-level check gets its own
  // budget instead of sharing one over the whole run.
  void refuel(std::size_t fuel = default_fuel) { fuel_ = fuel; }

private:
  const Globals &globals_;
  std::size_t fuel_;
  std::size_t depth_ = 0;
  std::unordered_map<std::string, ValP> unfolded_;
};

} // namespace nodle::types
