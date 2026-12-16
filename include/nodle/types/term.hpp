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

// Defined by `arith`.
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

} // namespace core

struct Tm {
  using Node =
      std::variant<core::Var, core::Global, core::Axiom, core::Lam, core::App,
                   core::Pi, core::Let, core::Ann, core::Universe, core::Int,
                   core::IntLit, core::IntArith, core::IntTest, core::Bool,
                   core::BoolLit, core::If, core::Nat, core::Zero, core::Succ,
                   core::NatRec, core::ToInt, core::Eq, core::Refl, core::J,
                   core::Le, core::Lt, core::And, core::Sigma, core::Pair,
                   core::Fst, core::Snd, core::Oracle, core::CmpS, core::AndS,
                   core::FieldS, core::ProjS>;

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

} // namespace nodle::types
