#pragma once

#include <cstddef>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "nodle/io/location.hpp"
#include "nodle/types/eval.hpp"
#include "nodle/types/term.hpp"
#include "nodle/types/value.hpp"

namespace nodle::types {

struct TypeError : public KernelError {
  using KernelError::KernelError;
};

// Local variables, outermost first.
struct Ctx {
  std::vector<std::string> names;
  std::vector<ValP> types;
  Env env;

  std::size_t level() const { return env.size(); }

  Ctx bind(std::string name, ValP type) const;
  Ctx define(std::string name, ValP type, ValP value) const;
};

struct Typed {
  TmP term;
  ValP type;
};

struct CheckedGlobal {
  TmP type;
  TmP value;
};

// builtin.println : Pi(A: Type). A -> int
// builtin.int_induction : induction on int both ways, used by natprove
void add_builtins(Globals &globals);

// Overrides of each function, and which one each call ended up using.
// The kernel still sees `f(args)`; f.override.k proves it's equal to the
// override, so only codegen actually calls the override.
struct Dispatch {
  struct Override {
    // f.override.k : Pi params. Pi conditions. f(params) == body
    std::string lemma;
    std::size_t arity;
  };
  std::unordered_map<std::string, std::vector<Override>> overrides;

  struct Choice {
    std::string function;
    // 0 = original definition, k = f.override.k
    std::size_t implementation;
  };
  std::map<io::LocationKey, Choice> choices;

  // The component types of a tuple, `level` variables deep, so codegen can
  // erase the components that are proofs.
  struct Tuple {
    std::size_t level;
    std::vector<ValP> components;
  };
  // Per tuple literal, and per projection (the tuple it reads).
  std::map<io::LocationKey, Tuple> tuples;
};

struct Tactics {
  std::function<TmP(const Ctx &, const ValP &goal)> prove;
  std::function<bool(const Ctx &, const ValP &goal, const Certificate *)>
      verify;
};

// Bidirectional checker. infer/check return the elaborated term (surface forms
// resolved, refinement coercions inserted).
class Checker {
public:
  explicit Checker(const Globals &globals, Tactics tactics = {},
                   Dispatch *dispatch = nullptr);

  Typed infer(const Ctx &ctx, const TmP &term);
  TmP check(const Ctx &ctx, const TmP &term, const ValP &type);
  TmP check_type(const Ctx &ctx, const TmP &term);

  // Tries hypotheses (and their components), Refl, literal comparisons, then
  // the `prove` tactic. Null if nothing works.
  TmP prove(const Ctx &ctx, const ValP &goal);

  // Refuels first so every global gets the full budget.
  CheckedGlobal definition(const TmP &type, const TmP &value);

  ValP eval(const Ctx &ctx, const TmP &term);
  std::string show(const Ctx &ctx, const ValP &type);

  Normalizer &normalizer() { return norm_; }

private:
  const Globals &globals_;
  Normalizer norm_;
  Tactics tactics_;
  Dispatch *dispatch_;

  bool conv(const Ctx &ctx, const ValP &a, const ValP &b);
  ValP global_type(const std::string &name,
                   const std::optional<io::SourceLocation> &location);

  struct LetBinding {
    TmP type;
    TmP value;
    Ctx body;
  };
  LetBinding let_binding(const Ctx &ctx, const core::Let &node);

  std::pair<TmP, TmP> family(const Ctx &ctx, const std::string &name,
                             const TmP &a, const TmP &b);

  Typed infer_lambda(const Ctx &ctx, const core::Lam &node, const TmP &term);
  Typed infer_application(const Ctx &ctx, const core::App &node,
                          const TmP &term);
  void choose(const Ctx &ctx, const TmP &call, const io::SourceLocation &loc);
  bool conditions_hold(const Ctx &ctx, const std::string &lemma,
                       const std::vector<TmP> &args);
  Typed infer_nat_rec(const Ctx &ctx, const core::NatRec &node,
                      const TmP &term);
  Typed infer_j(const Ctx &ctx, const core::J &node, const TmP &term);
  Typed infer_component(const Ctx &ctx, const TmP &pair, bool second,
                        const TmP &term);
  Typed infer_field(const Ctx &ctx, const core::FieldS &node, const TmP &term);
  Typed infer_proofs(const Ctx &ctx, const core::ProveS &node, const TmP &term);
  Typed infer_projection(const Ctx &ctx, const core::ProjS &node,
                         const TmP &term);
  std::optional<std::size_t> tuple_length(const ValP &type);
  void record_tuple(const Ctx &ctx, const TmP &term, const ValP &type);
  Typed infer_println(const Ctx &ctx, const TmP &value, const TmP &term);
  bool printable(const ValP &type);
  TmP check_lambda(const Ctx &ctx, const core::Lam &node, const TmP &term,
                   const ValP &expected);

  // A class unfolds to its Sigma here (read-only access to fields/invariants).
  ValP readable(const ValP &type);
  ValP first_type(const ValP &type);
  ValP second_type(const ValP &type, const ValP &first);

  TmP coerce(const Ctx &ctx, const TmP &term, const ValP &actual,
             const ValP &expected, const ValP &shown);
  TmP search(const Ctx &ctx, const TmP &proof, const ValP &value,
             const ValP &type, const ValP &goal);
};

} // namespace nodle::types
