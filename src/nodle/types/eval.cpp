#include "nodle/types/eval.hpp"

using namespace nodle;
using namespace nodle::types;

ValP nodle::types::variable(std::size_t level) {
  return make_val(val::Neutral{head::Var{level}, {}});
}

namespace {

// `std::visit(overloaded{[](const A &) {...}, [](const B &) {...}}, v)` is a
// `match` with one case per lambda.
template <typename... Cases> struct overloaded : Cases... {
  using Cases::operator()...;
};

// Only reached on a term that is not well typed.
[[noreturn]] void ill_typed(const std::string &message) {
  throw KernelError(std::nullopt, message);
}

ValP neutral(Head head) { return make_val(val::Neutral{std::move(head), {}}); }

ValP integer(long long value) { return make_val(val::IntLit{value}); }

ValP con(Ctor ctor, std::vector<ValP> args = {}) {
  return make_val(val::Con{ctor, std::move(args)});
}

// The arguments of `v` if it is built by `ctor`, else null.
const std::vector<ValP> *args_of(const ValP &v, Ctor ctor) {
  const auto *c = v->as<val::Con>();
  return c != nullptr && c->ctor == ctor ? &c->args : nullptr;
}

// `n` with one more elimination applied to it.
ValP push(const val::Neutral &n, Elim kind, std::vector<ValP> args = {}) {
  Spine spine = n.spine;
  spine.push_back({kind, std::move(args)});
  return make_val(val::Neutral{n.head, std::move(spine)});
}

// ==== Computation rules ====

ValP int_arith(IntOp op, ValP a, ValP b) {
  const auto *x = a->as<val::IntLit>();
  const auto *y = b->as<val::IntLit>();
  if (x != nullptr && y != nullptr) {
    if (auto result = fold(op, x->value, y->value)) {
      return integer(*result);
    }
  }
  return neutral(head::IntArith{op, std::move(a), std::move(b)});
}

bool compare(Cmp op, long long a, long long b) {
  switch (op) {
  case Cmp::Eq:
    return a == b;
  case Cmp::Le:
    return a <= b;
  case Cmp::Lt:
    return a < b;
  }
  return false;
}

ValP int_test(Cmp op, ValP a, ValP b) {
  const auto *x = a->as<val::IntLit>();
  const auto *y = b->as<val::IntLit>();
  if (x != nullptr && y != nullptr) {
    return make_val(val::BoolLit{compare(op, x->value, y->value)});
  }
  return neutral(head::IntTest{op, std::move(a), std::move(b)});
}

// `toInt(succ(n))` is `toInt(n) + 1`, computed without recursion.
ValP to_int(ValP n) {
  long long succs = 0;
  while (const auto *pred = args_of(n, Ctor::Succ)) {
    n = pred->front();
    succs++;
  }
  if (args_of(n, Ctor::Zero) != nullptr) {
    return integer(succs);
  }
  const auto *stuck = n->as<val::Neutral>();
  if (stuck == nullptr) {
    ill_typed("toInt of a value that is not a Nat");
  }
  ValP result = push(*stuck, Elim::ToInt);
  for (; succs > 0; succs--) {
    result = int_arith(IntOp::Add, result, integer(1));
  }
  return result;
}

// ==== Reading back ====

TmP rebuild(Ctor ctor, const std::vector<TmP> &a) {
  switch (ctor) {
  case Ctor::Universe:
    return make(core::Universe{});
  case Ctor::Int:
    return make(core::Int{});
  case Ctor::Bool:
    return make(core::Bool{});
  case Ctor::Nat:
    return make(core::Nat{});
  case Ctor::Zero:
    return make(core::Zero{});
  case Ctor::Succ:
    return make(core::Succ{a[0]});
  case Ctor::Eq:
    return make(core::Eq{a[0], a[1], a[2]});
  case Ctor::Refl:
    return make(core::Refl{a[0]});
  case Ctor::Le:
    return make(core::Le{a[0], a[1]});
  case Ctor::Lt:
    return make(core::Lt{a[0], a[1]});
  case Ctor::And:
    return make(core::And{a[0], a[1]});
  case Ctor::Pair:
    return make(core::Pair{a[0], a[1]});
  }
  ill_typed("unknown constructor");
}

TmP eliminate(Elim kind, TmP t, const std::vector<TmP> &a) {
  switch (kind) {
  case Elim::App:
    return make(core::App{t, a[0]});
  case Elim::Fst:
    return make(core::Fst{t});
  case Elim::Snd:
    return make(core::Snd{t});
  case Elim::ToInt:
    return make(core::ToInt{t});
  case Elim::If:
    return make(core::If{t, a[0], a[1]});
  case Elim::NatRec:
    return make(core::NatRec{a[0], a[1], a[2], t});
  case Elim::J:
    return make(core::J{a[0], a[1], a[2], a[3], a[4], t});
  }
  ill_typed("unknown elimination");
}

} // namespace

Normalizer::Normalizer(const Globals &globals, std::size_t fuel)
    : globals_(globals), fuel_(fuel) {}

// ==== eval ====

ValP Normalizer::eval(const Env &env, const TmP &term) {
  if (depth_ >= max_depth) {
    throw KernelError(term->location, "evaluation nests too deeply");
  }
  struct Nested {
    std::size_t &depth;
    explicit Nested(std::size_t &d) : depth(++d) {}
    Nested(const Nested &) = delete;
    Nested &operator=(const Nested &) = delete;
    ~Nested() { depth--; }
  } nested(depth_);

  auto ev = [&](const TmP &t) { return eval(env, t); };
  auto close = [&](const TmP &body) { return Closure{env, body}; };
  // The checker replaces the surface forms before anything is evaluated.
  auto surface = [&](const auto &) -> ValP {
    throw KernelError(term->location,
                      "surface form reached the kernel: " + to_string(term));
  };

  return std::visit(
      overloaded{
          [&](const core::Var &n) -> ValP {
            if (n.index >= env.size()) {
              throw KernelError(term->location,
                                "unbound variable #" + std::to_string(n.index));
            }
            return env[env.size() - 1 - n.index];
          },
          [&](const core::Global &n) { return global(n.name, term->location); },
          [&](const core::Axiom &n) { return neutral(head::Axiom{n.name}); },
          [&](const core::Lam &n) {
            return make_val(val::Lam{n.name, ev(n.domain), close(n.body)});
          },
          [&](const core::App &n) { return app(ev(n.fn), ev(n.arg)); },
          [&](const core::Pi &n) {
            return make_val(val::Pi{n.name, ev(n.domain), close(n.codomain)});
          },
          [&](const core::Let &n) {
            Env extended = env;
            extended.push_back(ev(n.value));
            return eval(extended, n.body);
          },
          [&](const core::Ann &n) { return ev(n.term); },
          [&](const core::Universe &) { return con(Ctor::Universe); },

          [&](const core::Int &) { return con(Ctor::Int); },
          [&](const core::IntLit &n) { return integer(n.value); },
          [&](const core::IntArith &n) {
            return int_arith(n.op, ev(n.lhs), ev(n.rhs));
          },
          [&](const core::IntTest &n) {
            return int_test(n.op, ev(n.lhs), ev(n.rhs));
          },

          [&](const core::Bool &) { return con(Ctor::Bool); },
          [&](const core::BoolLit &n) {
            return make_val(val::BoolLit{n.value});
          },
          // Only the branch taken is evaluated.
          [&](const core::If &n) -> ValP {
            ValP cond = ev(n.cond);
            if (const auto *b = cond->as<val::BoolLit>()) {
              return ev(b->value ? n.then_branch : n.else_branch);
            }
            if (const auto *stuck = cond->as<val::Neutral>()) {
              return push(*stuck, Elim::If,
                          {ev(n.then_branch), ev(n.else_branch)});
            }
            ill_typed("if on a value that is not a bool");
          },

          [&](const core::Nat &) { return con(Ctor::Nat); },
          [&](const core::Zero &) { return con(Ctor::Zero); },
          [&](const core::Succ &n) { return con(Ctor::Succ, {ev(n.pred)}); },
          [&](const core::NatRec &n) {
            return nat_rec(ev(n.motive), ev(n.zero), ev(n.succ), ev(n.target));
          },
          [&](const core::ToInt &n) { return to_int(ev(n.nat)); },

          [&](const core::Eq &n) {
            return con(Ctor::Eq, {ev(n.type), ev(n.lhs), ev(n.rhs)});
          },
          [&](const core::Refl &n) { return con(Ctor::Refl, {ev(n.term)}); },
          [&](const core::J &n) -> ValP {
            ValP proof = ev(n.proof);
            if (args_of(proof, Ctor::Refl) != nullptr) {
              return ev(n.base);
            }
            if (const auto *stuck = proof->as<val::Neutral>()) {
              return push(
                  *stuck, Elim::J,
                  {ev(n.type), ev(n.from), ev(n.motive), ev(n.base), ev(n.to)});
            }
            ill_typed("J on a value that is not an equality proof");
          },

          [&](const core::Le &n) {
            return con(Ctor::Le, {ev(n.lhs), ev(n.rhs)});
          },
          [&](const core::Lt &n) {
            return con(Ctor::Lt, {ev(n.lhs), ev(n.rhs)});
          },
          [&](const core::And &n) {
            return con(Ctor::And, {ev(n.lhs), ev(n.rhs)});
          },
          [&](const core::Sigma &n) {
            return make_val(
                val::Sigma{n.name, ev(n.fst_type), close(n.snd_type)});
          },
          [&](const core::Pair &n) {
            return con(Ctor::Pair, {ev(n.fst), ev(n.snd)});
          },
          [&](const core::Fst &n) { return fst(ev(n.pair)); },
          [&](const core::Snd &n) { return snd(ev(n.pair)); },

          [&](const core::Oracle &n) {
            return neutral(head::Oracle{ev(n.goal), n.cert});
          },
          [&](const core::CmpS &n) { return surface(n); },
          [&](const core::AndS &n) { return surface(n); },
          [&](const core::FieldS &n) { return surface(n); },
          [&](const core::ProjS &n) { return surface(n); },
      },
      term->node);
}

ValP Normalizer::apply(const Closure &closure, ValP arg) {
  Env env = closure.env;
  env.push_back(std::move(arg));
  return eval(env, closure.body);
}

ValP Normalizer::global(const std::string &name,
                        const std::optional<io::SourceLocation> &location) {
  auto it = globals_.find(name);
  if (it == globals_.end() || !it->second.transparent ||
      it->second.value == nullptr) {
    return neutral(head::Global{name});
  }
  if (fuel_ == 0) {
    throw KernelError(location, "conversion fuel exhausted while unfolding `" +
                                    name + "`");
  }
  fuel_--;
  if (auto cached = unfolded_.find(name); cached != unfolded_.end()) {
    return cached->second;
  }
  ValP value = eval({}, it->second.value);
  unfolded_.emplace(name, value);
  return value;
}

// ==== Eliminations ====

ValP Normalizer::app(const ValP &fn, ValP arg) {
  if (const auto *lam = fn->as<val::Lam>()) {
    return apply(lam->body, std::move(arg));
  }
  if (const auto *stuck = fn->as<val::Neutral>()) {
    return push(*stuck, Elim::App, {std::move(arg)});
  }
  ill_typed("application of a value that is not a function");
}

ValP Normalizer::fst(const ValP &pair) {
  if (const auto *p = args_of(pair, Ctor::Pair)) {
    return (*p)[0];
  }
  if (const auto *stuck = pair->as<val::Neutral>()) {
    return push(*stuck, Elim::Fst);
  }
  ill_typed("Fst of a value that is not a pair");
}

ValP Normalizer::snd(const ValP &pair) {
  if (const auto *p = args_of(pair, Ctor::Pair)) {
    return (*p)[1];
  }
  if (const auto *stuck = pair->as<val::Neutral>()) {
    return push(*stuck, Elim::Snd);
  }
  ill_typed("Snd of a value that is not a pair");
}

ValP Normalizer::nat_rec(const ValP &motive, const ValP &zero, const ValP &succ,
                         const ValP &target) {
  if (args_of(target, Ctor::Zero) != nullptr) {
    return zero;
  }
  if (const auto *pred = args_of(target, Ctor::Succ)) {
    ValP n = pred->front();
    return app(app(succ, n), nat_rec(motive, zero, succ, n));
  }
  if (const auto *stuck = target->as<val::Neutral>()) {
    return push(*stuck, Elim::NatRec, {motive, zero, succ});
  }
  ill_typed("NatRec on a value that is not a Nat");
}

// ==== quote and conv ====

TmP Normalizer::quote(std::size_t level, const ValP &value) {
  auto q = [&](const ValP &v) { return quote(level, v); };
  auto qs = [&](const std::vector<ValP> &vs) {
    std::vector<TmP> ts;
    for (const ValP &v : vs) {
      ts.push_back(q(v));
    }
    return ts;
  };
  // The body of a closure, with its variable bound to a fresh one.
  auto under = [&](const Closure &c) {
    return quote(level + 1, apply(c, variable(level)));
  };

  auto head = overloaded{
      [&](const head::Var &h) {
        if (h.level >= level) {
          ill_typed("variable at level " + std::to_string(h.level) +
                    " is out of scope");
        }
        return make(core::Var{level - 1 - h.level});
      },
      [&](const head::Global &h) { return make(core::Global{h.name}); },
      [&](const head::Axiom &h) { return make(core::Axiom{h.name}); },
      [&](const head::Oracle &h) {
        return make(core::Oracle{q(h.goal), h.cert});
      },
      [&](const head::IntArith &h) {
        return make(core::IntArith{h.op, q(h.lhs), q(h.rhs)});
      },
      [&](const head::IntTest &h) {
        return make(core::IntTest{h.op, q(h.lhs), q(h.rhs)});
      },
  };

  return std::visit(
      overloaded{
          [&](const val::Neutral &n) {
            TmP t = std::visit(head, n.head);
            for (const Elimination &e : n.spine) {
              t = eliminate(e.kind, t, qs(e.args));
            }
            return t;
          },
          [&](const val::Lam &n) {
            return make(core::Lam{n.name, q(n.domain), under(n.body)});
          },
          [&](const val::Pi &n) {
            return make(core::Pi{n.name, q(n.domain), under(n.codomain)});
          },
          [&](const val::Sigma &n) {
            return make(core::Sigma{n.name, q(n.fst_type), under(n.snd_type)});
          },
          [&](const val::IntLit &n) { return make(core::IntLit{n.value}); },
          [&](const val::BoolLit &n) { return make(core::BoolLit{n.value}); },
          [&](const val::Con &n) { return rebuild(n.ctor, qs(n.args)); },
      },
      value->node);
}

// Evaluation is eager and there is no η, so two values are convertible exactly
// when their normal forms are equal up to bound names.
bool Normalizer::conv(std::size_t level, const ValP &a, const ValP &b) {
  return a == b || same_term(quote(level, a), quote(level, b));
}

TmP Normalizer::normalize(const Env &env, const TmP &term) {
  return quote(env.size(), eval(env, term));
}
