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

// A term that does not have the type it needs.
struct TypeError : public KernelError {
  using KernelError::KernelError;
};

// The local variables in scope, outermost first.
struct Ctx {
  std::vector<std::string> names;
  std::vector<ValP> types;
  Env env;

  std::size_t level() const { return env.size(); }

  // `name: type`, bound to a fresh variable.
  Ctx bind(std::string name, ValP type) const;
  // `name: type`, bound to `value`, as in `let`.
  Ctx define(std::string name, ValP type, ValP value) const;
};

// An elaborated term and its type.
struct Typed {
  TmP term;
  ValP type;
};

// A global after checking: its type and its value, elaborated.
struct CheckedGlobal {
  TmP type;
  TmP value;
};

/**
 * The globals of the built-in functions, which `globals` must hold for terms
 * that use them to check: `builtin.println : Π(A: Type). A -> int`, and
 * `builtin.int_induction`, the induction on int that `use natprove` needs:
 *
 *     Π(P: int -> Type). P 0 -> (Π(k: int). 0 <= k -> P k -> P (k + 1))
 *       -> (Π(k: int). k <= 0 -> P k -> P (k - 1)) -> Π(x: int). P x
 *
 * Both are opaque.
 *
 * In the source, `println(v)` takes a value of any printable type: `int`,
 * `bool`, a refinement of one, or a tuple of printable values. The checker
 * reads it as `builtin.println T v`, where `T` is the type of `v`.
 */
void add_builtins(Globals &globals);

/**
 * The overrides of the functions, and the implementation each call uses.
 *
 * At a call `f(args)` with all its parameters, the checker tries the overrides
 * of `f` from the last to the first, and the call uses the first whose
 * conditions it proves without a tactic: from the hypotheses in scope, by
 * `Refl`, or by computing a comparison of literals. The call stays `f(args)`
 * in the kernel, which is sound since `f.override.k` proves that it equals
 * the override there; only the generated code calls the override.
 */
struct Dispatch {
  struct Override {
    // `f.override.k`: `Π params. Π (p1: c1) ... (pm: cm). f(params) == body`.
    std::string lemma;
    std::size_t arity;
  };
  // For each overridden function, its overrides in order.
  std::unordered_map<std::string, std::vector<Override>> overrides;

  struct Choice {
    std::string function;
    // 0 for the original definition, k for `f.override.k`.
    std::size_t implementation;
  };
  // The calls of overridden functions, by the location of the call.
  std::map<io::LocationKey, Choice> choices;
};

// The parts of the checker that come from later steps.
struct Tactics {
  // Proves `goal` when no hypothesis does, such as `arith`. Null on failure.
  std::function<TmP(const Ctx &, const ValP &goal)> prove;
  // Whether the certificate of an `Oracle` proves its goal.
  std::function<bool(const Ctx &, const ValP &goal, const Certificate *)>
      verify;
};

/**
 * Bidirectional type checking. `infer` computes the type of a term and `check`
 * verifies a term against a type. Both return the term elaborated: surface
 * forms resolved and coercions between a refinement and its base type
 * inserted, so that the result only contains core forms.
 *
 * @throws TypeError, or KernelError when evaluation runs out of fuel.
 */
class Checker {
public:
  /**
   * With `dispatch`, the calls of overridden functions are resolved and
   * recorded in it (see `Dispatch`).
   */
  explicit Checker(const Globals &globals, Tactics tactics = {},
                   Dispatch *dispatch = nullptr);

  Typed infer(const Ctx &ctx, const TmP &term);
  TmP check(const Ctx &ctx, const TmP &term, const ValP &type);
  // `term : Type`.
  TmP check_type(const Ctx &ctx, const TmP &term);

  // A proof of `goal`: a hypothesis or a part of one, such as an invariant of
  // a value of a class, `Refl` if `goal` is an equality between convertible
  // sides, a pair of proofs for a conjunction, an `Oracle` without
  // certificate for a true comparison of two literals, or the `prove` tactic.
  // Null if none.
  TmP prove(const Ctx &ctx, const ValP &goal);

  // A global `value : type`, both closed. `value` may be null. The fuel of
  // evaluation is refilled first, so each global has the whole budget.
  CheckedGlobal definition(const TmP &type, const TmP &value);

  ValP eval(const Ctx &ctx, const TmP &term);
  // `type` printed with the names of `ctx`.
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

  // ==== Rules too long to stay in `infer` and `check` ====

  struct LetBinding {
    TmP type;
    TmP value;
    Ctx body;
  };
  LetBinding let_binding(const Ctx &ctx, const core::Let &node);

  // `A` and `B` of `Π(x: A). B` or `Sigma x: A. B`, both types.
  std::pair<TmP, TmP> family(const Ctx &ctx, const std::string &name,
                             const TmP &a, const TmP &b);

  Typed infer_lambda(const Ctx &ctx, const core::Lam &node, const TmP &term);
  Typed infer_application(const Ctx &ctx, const core::App &node,
                          const TmP &term);
  // Records the implementation of `call` if it calls an overridden function
  // with all its parameters.
  void choose(const Ctx &ctx, const TmP &call, const io::SourceLocation &loc);
  // Whether the conditions of the override `lemma` hold for `args`.
  bool conditions_hold(const Ctx &ctx, const std::string &lemma,
                       const std::vector<TmP> &args);
  Typed infer_nat_rec(const Ctx &ctx, const core::NatRec &node,
                      const TmP &term);
  Typed infer_j(const Ctx &ctx, const core::J &node, const TmP &term);
  // `Fst pair`, or `Snd pair` if `second`.
  Typed infer_component(const Ctx &ctx, const TmP &pair, bool second,
                        const TmP &term);
  Typed infer_field(const Ctx &ctx, const core::FieldS &node, const TmP &term);
  // `Prove(fn)`: `fn` applied to a proof of each proposition it still takes.
  Typed infer_proofs(const Ctx &ctx, const core::ProveS &node, const TmP &term);
  Typed infer_projection(const Ctx &ctx, const core::ProjS &node,
                         const TmP &term);
  // The number of components of a tuple of type `type` (see `tuple_type`),
  // or empty if `type` is not a tuple type.
  std::optional<std::size_t> tuple_length(const ValP &type);
  // `println(v)` from the source (see `add_builtins`).
  Typed infer_println(const Ctx &ctx, const TmP &value, const TmP &term);
  bool printable(const ValP &type);
  TmP check_lambda(const Ctx &ctx, const core::Lam &node, const TmP &term,
                   const ValP &expected);

  // ==== Pair types: `And A B` and `Sigma x: A. B` ====

  // The body of `type` if it is a class, whose components may be read but
  // not built: the fields and the proofs of the invariants. Else `type`.
  ValP readable(const ValP &type);
  // The type of the first component, or null if `type` is not a pair type.
  ValP first_type(const ValP &type);
  // The type of the second component, given the value of the first.
  ValP second_type(const ValP &type, const ValP &first);

  // ==== Refinements ====

  // `term : actual` used where `expected` is needed.
  TmP coerce(const Ctx &ctx, const TmP &term, const ValP &actual,
             const ValP &expected, const ValP &shown);
  // `proof : type` proves `goal`, itself or through its components.
  TmP search(const Ctx &ctx, const TmP &proof, const ValP &value,
             const ValP &type, const ValP &goal);
};

} // namespace nodle::types
