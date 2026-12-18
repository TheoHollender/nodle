#include "nodle/types/term.hpp"

#include <algorithm>
#include <limits>
#include <stdexcept>
#include <type_traits>

using namespace nodle::types;

namespace {

struct Child {
  TmP term;
  std::size_t binds;
};

// ==== Children of each node ====

using Children = std::vector<Child>;

Children children_of(const core::Lam &n) {
  return {{n.domain, 0}, {n.body, 1}};
}
Children children_of(const core::Pi &n) {
  return {{n.domain, 0}, {n.codomain, 1}};
}
Children children_of(const core::Sigma &n) {
  return {{n.fst_type, 0}, {n.snd_type, 1}};
}
Children children_of(const core::Let &n) {
  return {{n.type, 0}, {n.value, 0}, {n.body, 1}};
}
Children children_of(const core::App &n) { return {{n.fn, 0}, {n.arg, 0}}; }
Children children_of(const core::Ann &n) { return {{n.term, 0}, {n.type, 0}}; }
Children children_of(const core::IntArith &n) {
  return {{n.lhs, 0}, {n.rhs, 0}};
}
Children children_of(const core::IntTest &n) {
  return {{n.lhs, 0}, {n.rhs, 0}};
}
Children children_of(const core::If &n) {
  return {{n.cond, 0}, {n.then_branch, 0}, {n.else_branch, 0}};
}
Children children_of(const core::Succ &n) { return {{n.pred, 0}}; }
Children children_of(const core::NatRec &n) {
  return {{n.motive, 0}, {n.zero, 0}, {n.succ, 0}, {n.target, 0}};
}
Children children_of(const core::ToInt &n) { return {{n.nat, 0}}; }
Children children_of(const core::Eq &n) {
  return {{n.type, 0}, {n.lhs, 0}, {n.rhs, 0}};
}
Children children_of(const core::Refl &n) { return {{n.term, 0}}; }
Children children_of(const core::J &n) {
  return {{n.type, 0}, {n.from, 0}, {n.motive, 0},
          {n.base, 0}, {n.to, 0},   {n.proof, 0}};
}
Children children_of(const core::Le &n) { return {{n.lhs, 0}, {n.rhs, 0}}; }
Children children_of(const core::Lt &n) { return {{n.lhs, 0}, {n.rhs, 0}}; }
Children children_of(const core::And &n) { return {{n.lhs, 0}, {n.rhs, 0}}; }
Children children_of(const core::Pair &n) { return {{n.fst, 0}, {n.snd, 0}}; }
Children children_of(const core::Fst &n) { return {{n.pair, 0}}; }
Children children_of(const core::Snd &n) { return {{n.pair, 0}}; }
Children children_of(const core::Oracle &n) { return {{n.goal, 0}}; }
Children children_of(const core::CmpS &n) { return {{n.lhs, 0}, {n.rhs, 0}}; }
Children children_of(const core::AndS &n) { return {{n.lhs, 0}, {n.rhs, 0}}; }
Children children_of(const core::FieldS &n) { return {{n.object, 0}}; }
Children children_of(const core::ProjS &n) { return {{n.tuple, 0}}; }
Children children_of(const core::ProveS &n) { return {{n.fn, 0}}; }

template <typename T, typename... Ts>
constexpr bool is_one_of = (std::is_same_v<T, Ts> || ...);

template <typename Leaf> Children children_of(const Leaf &) {
  static_assert(is_one_of<Leaf, core::Var, core::Global, core::Axiom,
                          core::Universe, core::Int, core::IntLit, core::Bool,
                          core::BoolLit, core::Nat, core::Zero>,
                "children_of: a node with children has no overload");
  return {};
}

Children children(const Tm &term) {
  return std::visit([](const auto &n) { return children_of(n); }, term.node);
}

// ==== Data of each node, other than its children ====

bool same_data(const core::Var &a, const core::Var &b) {
  return a.index == b.index;
}
bool same_data(const core::Global &a, const core::Global &b) {
  return a.name == b.name;
}
bool same_data(const core::Axiom &a, const core::Axiom &b) {
  return a.name == b.name;
}
bool same_data(const core::IntLit &a, const core::IntLit &b) {
  return a.value == b.value;
}
bool same_data(const core::BoolLit &a, const core::BoolLit &b) {
  return a.value == b.value;
}
bool same_data(const core::IntArith &a, const core::IntArith &b) {
  return a.op == b.op;
}
bool same_data(const core::IntTest &a, const core::IntTest &b) {
  return a.op == b.op;
}
bool same_data(const core::CmpS &a, const core::CmpS &b) {
  return a.op == b.op;
}
bool same_data(const core::Oracle &a, const core::Oracle &b) {
  return a.cert == b.cert;
}
bool same_data(const core::FieldS &a, const core::FieldS &b) {
  return a.field == b.field;
}
bool same_data(const core::ProjS &a, const core::ProjS &b) {
  return a.index == b.index;
}
template <typename T> bool same_data(const T &, const T &) { return true; }

// `a` and `b` hold the same kind of node.
bool same_data(const Tm &a, const Tm &b) {
  return std::visit(
      [&b](const auto &x) {
        return same_data(x, std::get<std::decay_t<decltype(x)>>(b.node));
      },
      a.node);
}

// ==== Printing ====

const char *symbol(IntOp op) {
  switch (op) {
  case IntOp::Add:
    return "+";
  case IntOp::Sub:
    return "-";
  case IntOp::Mul:
    return "*";
  case IntOp::Div:
    return "/";
  case IntOp::Mod:
    return "%";
  }
  return "?";
}

const char *symbol(Cmp op) {
  switch (op) {
  case Cmp::Eq:
    return "==";
  case Cmp::Le:
    return "<=";
  case Cmp::Lt:
    return "<";
  }
  return "?";
}

const char *test_name(Cmp op) {
  switch (op) {
  case Cmp::Eq:
    return "BEq";
  case Cmp::Le:
    return "BLe";
  case Cmp::Lt:
    return "BLt";
  }
  return "?";
}

class Printer {
public:
  explicit Printer(std::vector<std::string> names) : names_(std::move(names)) {}

  std::string print(const TmP &term) {
    if (term == nullptr) {
      return "<null>";
    }
    return std::visit([this](const auto &n) { return print(n); }, term->node);
  }

private:
  std::vector<std::string> names_;

  std::string infix(const TmP &lhs, const std::string &op, const TmP &rhs) {
    return "(" + print(lhs) + " " + op + " " + print(rhs) + ")";
  }

  std::string call(const std::string &head, std::vector<TmP> args) {
    std::string out = head + "(";
    for (std::size_t i = 0; i < args.size(); i++) {
      out += (i > 0 ? ", " : "") + print(args[i]);
    }
    return out + ")";
  }

  // A name not already in scope, so that every variable prints unambiguously.
  std::string fresh(const std::string &name) {
    std::string result = name.empty() ? "_" : name;
    while (std::find(names_.begin(), names_.end(), result) != names_.end()) {
      result += "'";
    }
    return result;
  }

  template <typename F> std::string under(const std::string &name, F body) {
    names_.push_back(name);
    std::string out = body();
    names_.pop_back();
    return out;
  }

  std::string binder(const std::string &keyword, const std::string &name,
                     const TmP &type, const std::string &separator,
                     const TmP &body) {
    std::string x = fresh(name);
    std::string head = keyword + " (" + x + ": " + print(type) + ")";
    return "(" + head + separator + under(x, [&] { return print(body); }) + ")";
  }

  std::string print(const core::Var &n) {
    if (n.index < names_.size()) {
      return names_[names_.size() - 1 - n.index];
    }
    return "#" + std::to_string(n.index);
  }
  std::string print(const core::Global &n) { return n.name; }
  std::string print(const core::Axiom &n) { return n.name; }
  std::string print(const core::Lam &n) {
    return binder("fun", n.name, n.domain, " => ", n.body);
  }
  std::string print(const core::App &n) {
    std::vector<TmP> args{n.arg};
    TmP head = n.fn;
    while (const auto *app = head->as<core::App>()) {
      args.insert(args.begin(), app->arg);
      head = app->fn;
    }
    return call(print(head), args);
  }
  std::string print(const core::Pi &n) {
    if (!mentions(n.codomain, 0)) {
      return "(" + print(n.domain) + " -> " +
             under("_", [&] { return print(n.codomain); }) + ")";
    }
    return binder("forall", n.name, n.domain, ". ", n.codomain);
  }
  std::string print(const core::Let &n) {
    std::string x = fresh(n.name);
    return "(let " + x + ": " + print(n.type) + " = " + print(n.value) +
           " in " + under(x, [&] { return print(n.body); }) + ")";
  }
  std::string print(const core::Ann &n) { return infix(n.term, ":", n.type); }
  std::string print(const core::Universe &) { return "Type"; }
  std::string print(const core::Int &) { return "int"; }
  std::string print(const core::IntLit &n) { return std::to_string(n.value); }
  std::string print(const core::IntArith &n) {
    return infix(n.lhs, symbol(n.op), n.rhs);
  }
  std::string print(const core::IntTest &n) {
    return call(test_name(n.op), {n.lhs, n.rhs});
  }
  std::string print(const core::Bool &) { return "bool"; }
  std::string print(const core::BoolLit &n) {
    return n.value ? "true" : "false";
  }
  std::string print(const core::If &n) {
    return "(if " + print(n.cond) + " then " + print(n.then_branch) + " else " +
           print(n.else_branch) + ")";
  }
  std::string print(const core::Nat &) { return "Nat"; }
  std::string print(const core::Zero &) { return "zero"; }
  std::string print(const core::Succ &n) { return call("succ", {n.pred}); }
  std::string print(const core::NatRec &n) {
    return call("NatRec", {n.motive, n.zero, n.succ, n.target});
  }
  std::string print(const core::ToInt &n) { return call("toInt", {n.nat}); }
  std::string print(const core::Eq &n) {
    return call("Eq", {n.type, n.lhs, n.rhs});
  }
  std::string print(const core::Refl &n) { return call("Refl", {n.term}); }
  std::string print(const core::J &n) {
    return call("J", {n.type, n.from, n.motive, n.base, n.to, n.proof});
  }
  std::string print(const core::Le &n) { return call("Le", {n.lhs, n.rhs}); }
  std::string print(const core::Lt &n) { return call("Lt", {n.lhs, n.rhs}); }
  std::string print(const core::And &n) { return call("And", {n.lhs, n.rhs}); }
  std::string print(const core::Sigma &n) {
    return binder("exists", n.name, n.fst_type, ". ", n.snd_type);
  }
  std::string print(const core::Pair &n) {
    return call("Pair", {n.fst, n.snd});
  }
  std::string print(const core::Fst &n) { return call("Fst", {n.pair}); }
  std::string print(const core::Snd &n) { return call("Snd", {n.pair}); }
  std::string print(const core::Oracle &n) { return call("Oracle", {n.goal}); }
  std::string print(const core::CmpS &n) {
    return infix(n.lhs, symbol(n.op), n.rhs);
  }
  std::string print(const core::AndS &n) { return infix(n.lhs, "and", n.rhs); }
  std::string print(const core::FieldS &n) {
    return print(n.object) + "." + n.field;
  }
  std::string print(const core::ProjS &n) {
    return print(n.tuple) + "." + std::to_string(n.index);
  }
  std::string print(const core::ProveS &n) { return call("Prove", {n.fn}); }
};

} // namespace

std::optional<long long> nodle::types::fold(IntOp op, long long a,
                                            long long b) {
  long long result = 0;
  auto unless = [&result](bool overflow) -> std::optional<long long> {
    return overflow ? std::nullopt : std::optional(result);
  };
  switch (op) {
  case IntOp::Add:
    return unless(__builtin_add_overflow(a, b, &result));
  case IntOp::Sub:
    return unless(__builtin_sub_overflow(a, b, &result));
  case IntOp::Mul:
    return unless(__builtin_mul_overflow(a, b, &result));
  case IntOp::Div:
  case IntOp::Mod:
    if (b == 0 || (a == std::numeric_limits<long long>::min() && b == -1)) {
      return std::nullopt;
    }
    return op == IntOp::Div ? a / b : a % b;
  }
  return std::nullopt;
}

bool nodle::types::same_term(const TmP &a, const TmP &b) {
  if (a == b) {
    return true;
  }
  if (a == nullptr || b == nullptr || a->node.index() != b->node.index() ||
      !same_data(*a, *b)) {
    return false;
  }
  Children xs = children(*a), ys = children(*b);
  for (std::size_t i = 0; i < xs.size(); i++) {
    if (!same_term(xs[i].term, ys[i].term)) {
      return false;
    }
  }
  return true;
}

bool nodle::types::mentions(const TmP &term, std::size_t index) {
  if (term == nullptr) {
    return false;
  }
  if (const auto *var = term->as<core::Var>()) {
    return var->index == index;
  }
  for (const Child &child : children(*term)) {
    if (mentions(child.term, index + child.binds)) {
      return true;
    }
  }
  return false;
}

std::vector<TmP> nodle::types::subterms(const TmP &term) {
  std::vector<TmP> result;
  std::vector<TmP> pending = {term};
  while (!pending.empty()) {
    TmP next = std::move(pending.back());
    pending.pop_back();
    if (next == nullptr) {
      continue;
    }
    Children xs = children(*next);
    for (auto it = xs.rbegin(); it != xs.rend(); ++it) {
      pending.push_back(it->term);
    }
    result.push_back(std::move(next));
  }
  return result;
}

std::string nodle::types::to_string(const TmP &term,
                                    std::vector<std::string> names) {
  return Printer(std::move(names)).print(term);
}

namespace {

// `Node(x1, Node(x2, ... xn))`.
template <typename Node>
TmP nest_right(const std::vector<TmP> &xs,
               const std::optional<nodle::io::SourceLocation> &location) {
  if (xs.empty()) {
    throw std::logic_error("a tuple has at least one component");
  }
  TmP result = xs.back();
  for (auto it = xs.rbegin() + 1; it != xs.rend(); ++it) {
    result = make(Node{*it, result}, location);
  }
  return result;
}

TmP length_literal(std::size_t n,
                   const std::optional<nodle::io::SourceLocation> &location) {
  return make(core::IntLit{static_cast<long long>(n)}, location);
}

} // namespace

TmP nodle::types::tuple_value(
    const std::vector<TmP> &values,
    const std::optional<io::SourceLocation> &location) {
  TmP length =
      make(core::Refl{length_literal(values.size(), location)}, location);
  return make(core::Pair{length, nest_right<core::Pair>(values, location)},
              location);
}

TmP nodle::types::tuple_type(
    const std::vector<TmP> &types,
    const std::optional<io::SourceLocation> &location) {
  TmP n = length_literal(types.size(), location);
  TmP length = make(core::Eq{make(core::Int{}, location), n, n}, location);
  return make(core::And{length, nest_right<core::And>(types, location)},
              location);
}

// ==== Rewriting ====

namespace {

// `term` with each child `c`, under `binds` more binders, replaced by
// `f(c, binds)`.
template <typename F> TmP map_children(const TmP &term, F &&f) {
  auto m = [&](const TmP &child, std::size_t binds = 0) {
    return f(child, binds);
  };
  Tm::Node node = std::visit(
      overloaded{
          [&](const core::Lam &n) -> Tm::Node {
            return core::Lam{n.name, m(n.domain), m(n.body, 1)};
          },
          [&](const core::Pi &n) -> Tm::Node {
            return core::Pi{n.name, m(n.domain), m(n.codomain, 1)};
          },
          [&](const core::Sigma &n) -> Tm::Node {
            return core::Sigma{n.name, m(n.fst_type), m(n.snd_type, 1)};
          },
          [&](const core::Let &n) -> Tm::Node {
            return core::Let{n.name, m(n.type), m(n.value), m(n.body, 1)};
          },
          [&](const core::App &n) -> Tm::Node {
            return core::App{m(n.fn), m(n.arg)};
          },
          [&](const core::Ann &n) -> Tm::Node {
            return core::Ann{m(n.term), m(n.type)};
          },
          [&](const core::IntArith &n) -> Tm::Node {
            return core::IntArith{n.op, m(n.lhs), m(n.rhs)};
          },
          [&](const core::IntTest &n) -> Tm::Node {
            return core::IntTest{n.op, m(n.lhs), m(n.rhs)};
          },
          [&](const core::If &n) -> Tm::Node {
            return core::If{m(n.cond), m(n.then_branch), m(n.else_branch)};
          },
          [&](const core::Succ &n) -> Tm::Node {
            return core::Succ{m(n.pred)};
          },
          [&](const core::NatRec &n) -> Tm::Node {
            return core::NatRec{m(n.motive), m(n.zero), m(n.succ), m(n.target)};
          },
          [&](const core::ToInt &n) -> Tm::Node {
            return core::ToInt{m(n.nat)};
          },
          [&](const core::Eq &n) -> Tm::Node {
            return core::Eq{m(n.type), m(n.lhs), m(n.rhs)};
          },
          [&](const core::Refl &n) -> Tm::Node {
            return core::Refl{m(n.term)};
          },
          [&](const core::J &n) -> Tm::Node {
            return core::J{m(n.type), m(n.from), m(n.motive),
                           m(n.base), m(n.to),   m(n.proof)};
          },
          [&](const core::Le &n) -> Tm::Node {
            return core::Le{m(n.lhs), m(n.rhs)};
          },
          [&](const core::Lt &n) -> Tm::Node {
            return core::Lt{m(n.lhs), m(n.rhs)};
          },
          [&](const core::And &n) -> Tm::Node {
            return core::And{m(n.lhs), m(n.rhs)};
          },
          [&](const core::Pair &n) -> Tm::Node {
            return core::Pair{m(n.fst), m(n.snd)};
          },
          [&](const core::Fst &n) -> Tm::Node { return core::Fst{m(n.pair)}; },
          [&](const core::Snd &n) -> Tm::Node { return core::Snd{m(n.pair)}; },
          [&](const core::Oracle &n) -> Tm::Node {
            return core::Oracle{m(n.goal), n.cert};
          },
          [&](const core::CmpS &n) -> Tm::Node {
            return core::CmpS{n.op, m(n.lhs), m(n.rhs)};
          },
          [&](const core::AndS &n) -> Tm::Node {
            return core::AndS{m(n.lhs), m(n.rhs)};
          },
          [&](const core::FieldS &n) -> Tm::Node {
            return core::FieldS{m(n.object), n.field};
          },
          [&](const core::ProjS &n) -> Tm::Node {
            return core::ProjS{m(n.tuple), n.index};
          },
          [&](const core::ProveS &n) -> Tm::Node {
            return core::ProveS{m(n.fn)};
          },
          // The leaves: no child.
          [&](const auto &leaf) -> Tm::Node { return leaf; },
      },
      term->node);
  return std::make_shared<const Tm>(Tm{std::move(node), term->location});
}

TmP shift_from(const TmP &term, std::size_t amount, std::size_t cutoff) {
  if (const auto *v = term->as<core::Var>()) {
    return v->index < cutoff
               ? term
               : make(core::Var{v->index + amount}, term->location);
  }
  return map_children(term, [&](const TmP &child, std::size_t binds) {
    return shift_from(child, amount, cutoff + binds);
  });
}

} // namespace

TmP nodle::types::shift(const TmP &term, std::size_t amount) {
  return amount == 0 ? term : shift_from(term, amount, 0);
}

TmP nodle::types::replace(const TmP &term, const TmP &pattern, const TmP &with,
                          std::size_t &count) {
  if (same_term(term, pattern)) {
    count++;
    return with;
  }
  return map_children(term, [&](const TmP &child, std::size_t binds) {
    return replace(child, shift(pattern, binds), shift(with, binds), count);
  });
}
