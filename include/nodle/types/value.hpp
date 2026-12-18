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

// Var i is the i-th from the end
using Env = std::vector<ValP>;

struct Closure {
  Env env;
  TmP body;
};

namespace head {

// de Bruijn level, 0 = outermost
struct Var {
  std::size_t level;
};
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
// stuck: an operand isn't a literal, or the result is UB in C++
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

// args = the term's arguments without the target
enum class Elim { App, Fst, Snd, ToInt, If, NatRec, J };

struct Elimination {
  Elim kind;
  std::vector<ValP> args;
};

using Spine = std::vector<Elimination>;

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

ValP variable(std::size_t level);

} // namespace nodle::types
