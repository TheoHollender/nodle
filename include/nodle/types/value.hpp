#pragma once

#include <cstddef>
#include <memory>
#include <string>
#include <variant>
#include <vector>

#include "nodle/types/term.hpp"

namespace nodle::types {

struct Val;
using ValP = std::shared_ptr<const Val>;

// The values of the free variables of a term: `Var i` is the i-th from the end.
using Env = std::vector<ValP>;

// A term waiting for the value of the variable it binds.
struct Closure {
  Env env;
  TmP body;
};

// What a neutral value is stuck on.
namespace head {

// A variable, by de Bruijn level: 0 is the outermost binder.
struct Var {
  std::size_t level;
};
// An opaque or unknown global.
struct Global {
  std::string name;
};
struct Axiom {
  std::string name;
};
struct Oracle {
  ValP goal;
  std::shared_ptr<const Certificate> cert;
};
// Arithmetic or a test that does not compute: an operand is not a literal, or
// the result is undefined in C++.
struct IntArith {
  IntOp op;
  ValP lhs, rhs;
};
struct IntTest {
  Cmp op;
  ValP lhs, rhs;
};

} // namespace head

using Head = std::variant<head::Var, head::Global, head::Axiom, head::Oracle,
                          head::IntArith, head::IntTest>;

// An elimination waiting for the neutral value it applies to. Its arguments are
// those of the term, in order, without the target: the argument of `App`, the
// branches of `If`, the motive and cases of `NatRec`, all but the proof of `J`.
enum class Elim { App, Fst, Snd, ToInt, If, NatRec, J };

struct Elimination {
  Elim kind;
  std::vector<ValP> args;
};

// Applied from the first entry to the last.
using Spine = std::vector<Elimination>;

// The forms that never compute.
enum class Ctor {
  Universe,
  Int,
  Bool,
  Nat,
  Zero,
  Succ,
  Eq,
  Refl,
  Le,
  Lt,
  And,
  Pair
};

namespace val {

struct Neutral {
  Head head;
  Spine spine;
};
struct Lam {
  std::string name;
  ValP domain;
  Closure body;
};
struct Pi {
  std::string name;
  ValP domain;
  Closure codomain;
};
struct Sigma {
  std::string name;
  ValP fst_type;
  Closure snd_type;
};
struct IntLit {
  long long value;
};
struct BoolLit {
  bool value;
};
// `Succ(n)`, `Eq(A, a, b)`, `Pair(a, b)`, ...: the arguments of the term, in
// order.
struct Con {
  Ctor ctor;
  std::vector<ValP> args;
};

} // namespace val

struct Val {
  using Node = std::variant<val::Neutral, val::Lam, val::Pi, val::Sigma,
                            val::IntLit, val::BoolLit, val::Con>;

  Node node;

  template <typename T> const T *as() const { return std::get_if<T>(&node); }
};

template <typename T> ValP make_val(T node) {
  return std::make_shared<const Val>(Val{Val::Node(std::move(node))});
}

// The variable bound at `level`, as a value.
ValP variable(std::size_t level);

} // namespace nodle::types
