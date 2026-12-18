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

struct Certificate;

enum class IntOp { Add, Sub, Mul, Div, Mod };
enum class Cmp { Eq, Le, Lt };

// de Bruijn indices; binder names are only kept for printing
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

// Surface forms, resolved by the checker from the expected type
// (Type -> Eq/Le/Lt/And, Bool -> IntTest/If).
struct CmpS {
  Cmp op;
  TmP lhs, rhs;
};
struct AndS {
  TmP lhs, rhs;
};

struct FieldS {
  TmP object;
  std::string field;
};
struct ProjS {
  TmP tuple;
  std::size_t index;
};

// fn applied to the proofs its type still needs (e.g. class invariants in
// C(args))
struct ProveS {
  TmP fn;
};

} // namespace core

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

// Same semantics as the generated C++ (/ and % round toward zero). Empty on
// div by zero or overflow so the term stays stuck.
std::optional<long long> fold(IntOp op, long long a, long long b);

// Up to binder names and locations.
bool same_term(const TmP &a, const TmP &b);

bool mentions(const TmP &term, std::size_t index);

TmP shift(const TmP &term, std::size_t amount);

// Replaces every occurrence of `pattern` (shifted under binders) by `with`.
TmP replace(const TmP &term, const TmP &pattern, const TmP &with,
            std::size_t &count);

// Pre-order. Subterms under binders keep their own indices.
std::vector<TmP> subterms(const TmP &term);

// `names` are the free variables, innermost last.
std::string to_string(const TmP &term, std::vector<std::string> names = {});

// Tuples: (a, b, c) is Pair(Refl(3), Pair(a, Pair(b, c))). Storing the length
// as Refl(n) lets `t.k` read it from the type even when t is a variable.

TmP tuple_value(const std::vector<TmP> &values,
                const std::optional<io::SourceLocation> &location = {});

TmP tuple_type(const std::vector<TmP> &types,
               const std::optional<io::SourceLocation> &location = {});

} // namespace nodle::types
