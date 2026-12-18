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

// Levels of the hypotheses z3 actually used (unsat core).
struct Certificate {
  std::vector<std::size_t> hypotheses;
};

struct SmtResult {
  enum class Status { Proved, Refuted, Unknown };

  Status status;
  std::shared_ptr<const Certificate> cert;
  // counterexample if refuted, z3's reason if unknown
  std::string detail;
};

// Unbounded integers, no overflow. Anything z3 can't express becomes a fresh
// constant per normal form; untranslatable hypotheses are just skipped.
class Smt {
public:
  static constexpr unsigned default_rlimit = 10'000'000;

  explicit Smt(Normalizer &norm, unsigned rlimit = default_rlimit);
  ~Smt();
  Smt(const Smt &) = delete;
  Smt &operator=(const Smt &) = delete;

  // With `only`, restricted to those hypotheses (to replay a certificate).
  SmtResult prove(const Ctx &ctx, const ValP &goal,
                  const Certificate *only = nullptr);

private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

} // namespace nodle::types
