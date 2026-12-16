#pragma once

#include <cstddef>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "nodle/types/check.hpp"
#include "nodle/types/eval.hpp"
#include "nodle/types/value.hpp"

namespace nodle::types {

/**
 * What an `Oracle` was proved from: the levels of the hypotheses of its
 * context that z3 used, outermost first.
 */
struct Certificate {
  std::vector<std::size_t> hypotheses;
};

struct SmtResult {
  enum class Status { Proved, Refuted, Unknown };

  Status status;
  // Proved: the hypotheses used.
  std::shared_ptr<const Certificate> cert;
  // Refuted: values of the variables of the context that falsify the goal,
  // such as `a = 1, b = 0`; may be empty. Unknown: why z3 gave up.
  std::string detail;
};

/**
 * Asks z3 whether the facts of a context imply a goal.
 *
 * Integers are unbounded: overflow is not modelled. `/` and `%` round toward
 * zero, as in the generated C++. A subterm that z3 cannot express, such as
 * `f(x)` for an opaque `f` or a field of a class, becomes one fresh constant
 * per normal form. A hypothesis that does not translate is left out, which is
 * sound: z3 then knows less.
 */
class Smt {
public:
  static constexpr unsigned default_rlimit = 10'000'000;

  explicit Smt(Normalizer &norm, unsigned rlimit = default_rlimit);
  ~Smt();
  Smt(const Smt &) = delete;
  Smt &operator=(const Smt &) = delete;

  /**
   * Whether the facts of `ctx` imply `goal`: z3 is asked whether the facts
   * and the negation of the goal are unsatisfiable. With `only`, just the
   * hypotheses it lists are used, to replay a certificate. Results are
   * cached.
   */
  SmtResult prove(const Ctx &ctx, const ValP &goal,
                  const Certificate *only = nullptr);

private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

} // namespace nodle::types
