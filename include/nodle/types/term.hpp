#pragma once

#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "nodle/io/location.hpp"

namespace nodle::types {

struct Tm;
using TmP = std::shared_ptr<const Tm>;

// Defined in smt.hpp: what an `Oracle` was proved from.
struct Certificate;

enum class IntOp { Add, Sub, Mul, Div, Mod };
enum class Cmp { Eq, Le, Lt };

// Core terms, with de Bruijn indices. A binder's name is only for printing.
namespace core {

struct Var {
  std::size_t index;
};
struct Global {
  std::string name;
};
struct Axiom {
  std::string name;
};
struct Lam {
  std::string name;
  TmP domain, body;
};
struct App {
  TmP fn, arg;
};
struct Pi {
  std::string name;
  TmP domain, codomain;
};
struct Let {
  std::string name;
  TmP type, value, body;
};
struct Ann {
  TmP term, type;
};

struct Universe {};

struct Int {};
struct IntLit {
  long long value;
};
struct IntArith {
  IntOp op;
  TmP lhs, rhs;
};
// BEq, BLe, BLt: boolean tests on integers.
struct IntTest {
  Cmp op;
  TmP lhs, rhs;
};

struct Bool {};
struct BoolLit {
  bool value;
};
struct If {
  TmP cond, then_branch, else_branch;
};

struct Nat {};
struct Zero {};
struct Succ {
  TmP pred;
};
struct NatRec {
  TmP motive, zero, succ, target;
};
struct ToInt {
  TmP nat;
};

struct Eq {
  TmP type, lhs, rhs;
};
struct Refl {
  TmP term;
};
// J A a P d b p
struct J {
  TmP type, from, motive, base, to, proof;
};

struct Le {
  TmP lhs, rhs;
};
struct Lt {
  TmP lhs, rhs;
};

struct And {
  TmP lhs, rhs;
};
struct Sigma {
  std::string name;
  TmP fst_type, snd_type;
};
struct Pair {
  TmP fst, snd;
};
struct Fst {
  TmP pair;
};
struct Snd {
  TmP pair;
};

struct Oracle {
  TmP goal;
  std::shared_ptr<const Certificate> cert;
};

// Surface forms left by the elaborator. The checker resolves them from the
// expected type: against `Type` they become `Eq`, `Le`, `Lt` or `And`, against
// `Bool` they become `IntTest` or `If`.
struct CmpS {
  Cmp op;
  TmP lhs, rhs;
};
struct AndS {
  TmP lhs, rhs;
};

// Resolved from the type of the object: `object.field` on a class `C` is
// `C.field object`, and `tuple.index` is a chain of `Fst` and `Snd`.
struct FieldS {
  TmP object;
  std::string field;
};
struct ProjS {
  TmP tuple;
  std::size_t index;
};

// `fn` applied to a proof of each proposition its type still takes, which the
// checker finds: a constructor call `C(args)` leaves the proofs of the
// invariants of `C` out.
struct ProveS {
  TmP fn;
};

} // namespace core

// `std::visit(overloaded{[](const A &) {...}, [](const B &) {...}}, v)` is a
// `match` with one case per lambda.
template <typename... Cases> struct overloaded : Cases... {
  using Cases::operator()...;
};

struct Tm {
  using Node =
      std::variant<core::Var, core::Global, core::Axiom, core::Lam, core::App,
                   core::Pi, core::Let, core::Ann, core::Universe, core::Int,
                   core::IntLit, core::IntArith, core::IntTest, core::Bool,
                   core::BoolLit, core::If, core::Nat, core::Zero, core::Succ,
                   core::NatRec, core::ToInt, core::Eq, core::Refl, core::J,
                   core::Le, core::Lt, core::And, core::Sigma, core::Pair,
                   core::Fst, core::Snd, core::Oracle, core::CmpS, core::AndS,
                   core::FieldS, core::ProjS, core::ProveS>;

  Node node;
  std::optional<io::SourceLocation> location;

  template <typename T> const T *as() const { return std::get_if<T>(&node); }
};

template <typename T>
TmP make(T node, std::optional<io::SourceLocation> location = std::nullopt) {
  return std::make_shared<const Tm>(
      Tm{Tm::Node(std::move(node)), std::move(location)});
}

/**
 * `a op b` on literals, as the generated C++ computes it: `/` and `%` round
 * toward zero. Empty on division by zero and on overflow, where C++ is
 * undefined, so that the term stays stuck.
 */
std::optional<long long> fold(IntOp op, long long a, long long b);

/**
 * Structural equality, up to binder names and locations.
 */
bool same_term(const TmP &a, const TmP &b);

/**
 * Whether the variable `index` occurs free in `term`.
 */
bool mentions(const TmP &term, std::size_t index);

/**
 * `term` with its free variables shifted up by `amount`, as under `amount`
 * more binders.
 */
TmP shift(const TmP &term, std::size_t amount);

/**
 * `term` with each subterm structurally equal to `pattern` replaced by
 * `with`, both over the free variables of `term` and shifted under its
 * binders. `count` grows by one per replacement.
 */
TmP replace(const TmP &term, const TmP &pattern, const TmP &with,
            std::size_t &count);

/**
 * Every subterm of `term`, `term` itself first, each before its children, in
 * the order the children are stored. Subterms under a binder keep their
 * indices, relative to that binder.
 */
std::vector<TmP> subterms(const TmP &term);

/**
 * Prints `term`, where `names` are the names of the free variables, innermost
 * last. A variable with no name prints as `#index`.
 */
std::string to_string(const TmP &term, std::vector<std::string> names = {});

// ==== Tuples ====
//
// A tuple of n components is the pair (length, values). The length is the
// proof `Refl(n)`, so that the type `Eq(int, n, n)` carries n: `t.k` reads it
// from the type of `t` even when `t` is a variable, and codegen erases it like
// any proof. The values are nested to the right:
//
//     (a, b, c)  is  Pair(Refl(3), Pair(a, Pair(b, c)))
//     (A, B, C)  is  And(Eq(int, 3, 3), And(A, And(B, C)))
//
// Since the length is stored, a nested tuple stays one component, and so does
// a component whose type is itself a pair type, such as a refinement.

/**
 * The tuple of `values`, which must not be empty.
 */
TmP tuple_value(const std::vector<TmP> &values,
                const std::optional<io::SourceLocation> &location = {});

/**
 * The type of the tuples whose components have the types `types`, which must
 * not be empty.
 */
TmP tuple_type(const std::vector<TmP> &types,
               const std::optional<io::SourceLocation> &location = {});

} // namespace nodle::types
