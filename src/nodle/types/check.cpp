#include "nodle/types/check.hpp"

using namespace nodle;
using namespace nodle::types;

using Location = std::optional<io::SourceLocation>;

namespace {

[[noreturn]] void fail(const Location &location, const std::string &message) {
  throw TypeError(location, message);
}

ValP con(Ctor ctor, std::vector<ValP> args = {}) {
  return make_val(val::Con{ctor, std::move(args)});
}

// The arguments of `v` if it is built by `ctor`, else null.
const std::vector<ValP> *args_of(const ValP &v, Ctor ctor) {
  const auto *c = v->as<val::Con>();
  return c != nullptr && c->ctor == ctor ? &c->args : nullptr;
}

bool is(const ValP &v, Ctor ctor) { return args_of(v, ctor) != nullptr; }

// Whether `goal` is a true comparison `Le` or `Lt` of two literals, which
// computation proves.
bool decide(const ValP &goal) {
  const auto *le = args_of(goal, Ctor::Le);
  const auto *lt = args_of(goal, Ctor::Lt);
  const auto *args = le != nullptr ? le : lt;
  if (args == nullptr) {
    return false;
  }
  const auto *a = (*args)[0]->as<val::IntLit>();
  const auto *b = (*args)[1]->as<val::IntLit>();
  if (a == nullptr || b == nullptr) {
    return false;
  }
  return le != nullptr ? a->value <= b->value : a->value < b->value;
}

// Whether `type` is a proposition that `prove` may establish: an equality, a
// comparison, or a conjunction of propositions.
bool proposition(const ValP &type) {
  if (const auto *both = args_of(type, Ctor::And)) {
    return proposition((*both)[0]) && proposition((*both)[1]);
  }
  return is(type, Ctor::Eq) || is(type, Ctor::Le) || is(type, Ctor::Lt);
}

ValP universe() { return con(Ctor::Universe); }
ValP integer() { return con(Ctor::Int); }
ValP boolean() { return con(Ctor::Bool); }
ValP nat() { return con(Ctor::Nat); }

// ==== The types of the arguments of `NatRec` and `J` ====

TmP var(std::size_t index) { return make(core::Var{index}); }

// `Π(name: domain). codomain`, where `codomain` is a term over `env`.
ValP pi(std::string name, ValP domain, Env env, TmP codomain) {
  return make_val(
      val::Pi{std::move(name), std::move(domain), {std::move(env), codomain}});
}

// `Nat -> Type`, the type of a `NatRec` motive.
ValP motive_type() { return pi("n", nat(), {}, make(core::Universe{})); }

// `Π(k: Nat). P k -> P (succ k)`, the type of the successor case of `NatRec`.
ValP step_type(const ValP &motive) {
  // Under `k`, the environment is [P, k].
  TmP pk = make(core::App{var(1), var(0)});
  TmP p_succ_k = make(core::App{var(2), make(core::Succ{var(1)})});
  return pi("k", nat(), {motive}, make(core::Pi{"ih", pk, p_succ_k}));
}

// `Π(b: A). Eq A a b -> Type`, the type of a `J` motive.
ValP j_motive_type(const ValP &type, const ValP &from) {
  // Under `b`, the environment is [A, a, b].
  TmP eq = make(core::Eq{var(2), var(1), var(0)});
  return pi("b", type, {type, from},
            make(core::Pi{"p", eq, make(core::Universe{})}));
}

} // namespace

// ==== Built-ins ====

void nodle::types::add_builtins(Globals &globals) {
  // Π(A: Type). A -> int
  TmP type = make(core::Pi{"A", make(core::Universe{}),
                           make(core::Pi{"value", var(0), make(core::Int{})})});
  globals["builtin.println"] = {type, nullptr, false};

  // Induction on int, from 0 up and down:
  //   Π(P: int -> Type). P 0
  //     -> (Π(k: int). 0 <= k -> P k -> P (k + 1))
  //     -> (Π(k: int). k <= 0 -> P k -> P (k - 1))
  //     -> Π(x: int). P x
  auto lit = [](long long v) { return make(core::IntLit{v}); };
  auto app = [](TmP fn, TmP arg) {
    return make(core::App{std::move(fn), std::move(arg)});
  };
  // `P` is `Var(p)` outside of `k`, and one more under each binder.
  auto step = [&](std::size_t p, IntOp op, bool up) {
    TmP cond =
        up ? make(core::Le{lit(0), var(0)}) : make(core::Le{var(0), lit(0)});
    TmP next = app(var(p + 3), make(core::IntArith{op, var(2), lit(1)}));
    return make(core::Pi{
        "k", make(core::Int{}),
        make(core::Pi{"h", cond,
                      make(core::Pi{"ih", app(var(p + 2), var(1)), next})})});
  };
  TmP all = make(core::Pi{"x", make(core::Int{}), app(var(4), var(0))});
  TmP down = make(core::Pi{"pred", step(2, IntOp::Sub, false), all});
  TmP up = make(core::Pi{"succ", step(1, IntOp::Add, true), down});
  TmP zero = make(core::Pi{"zero", app(var(0), lit(0)), up});
  TmP motive = make(core::Pi{"x", make(core::Int{}), make(core::Universe{})});
  globals["builtin.int_induction"] = {make(core::Pi{"P", motive, zero}),
                                      nullptr, false};
}

// ==== Context ====

Ctx Ctx::bind(std::string name, ValP type) const {
  ValP fresh = variable(level());
  return define(std::move(name), std::move(type), std::move(fresh));
}

Ctx Ctx::define(std::string name, ValP type, ValP value) const {
  Ctx inner = *this;
  inner.names.push_back(std::move(name));
  inner.types.push_back(std::move(type));
  inner.env.push_back(std::move(value));
  return inner;
}

Checker::Checker(const Globals &globals, Tactics tactics, Dispatch *dispatch)
    : globals_(globals), norm_(globals), tactics_(std::move(tactics)),
      dispatch_(dispatch) {}

ValP Checker::eval(const Ctx &ctx, const TmP &term) {
  return norm_.eval(ctx.env, term);
}

std::string Checker::show(const Ctx &ctx, const ValP &type) {
  return to_string(norm_.quote(ctx.level(), type), ctx.names);
}

bool Checker::conv(const Ctx &ctx, const ValP &a, const ValP &b) {
  return norm_.conv(ctx.level(), a, b);
}

ValP Checker::global_type(const std::string &name, const Location &location) {
  auto it = globals_.find(name);
  if (it == globals_.end()) {
    fail(location, "unknown global `" + name + "`");
  }
  return norm_.eval({}, it->second.type);
}

// ==== infer ====

Typed Checker::infer(const Ctx &ctx, const TmP &term) {
  const Location &loc = term->location;
  auto at = [&](auto node) { return make(std::move(node), loc); };
  auto has = [&](const TmP &t, const ValP &type) {
    return check(ctx, t, type);
  };
  auto ints = [&](const TmP &a, const TmP &b) {
    return std::pair{has(a, integer()), has(b, integer())};
  };

  return std::visit(
      overloaded{
          // ---- Variables and globals ----
          [&](const core::Var &n) -> Typed {
            if (n.index >= ctx.level()) {
              fail(loc, "unbound variable #" + std::to_string(n.index));
            }
            return {term, ctx.types[ctx.level() - 1 - n.index]};
          },
          [&](const core::Global &n) -> Typed {
            return {term, global_type(n.name, loc)};
          },
          [&](const core::Axiom &n) -> Typed {
            return {term, global_type(n.name, loc)};
          },

          // ---- Functions ----
          [&](const core::Pi &n) -> Typed {
            auto [domain, codomain] = family(ctx, n.name, n.domain, n.codomain);
            return {at(core::Pi{n.name, domain, codomain}), universe()};
          },
          [&](const core::Lam &n) { return infer_lambda(ctx, n, term); },
          [&](const core::App &n) { return infer_application(ctx, n, term); },
          [&](const core::Let &n) -> Typed {
            LetBinding let = let_binding(ctx, n);
            Typed body = infer(let.body, n.body);
            return {at(core::Let{n.name, let.type, let.value, body.term}),
                    body.type};
          },
          [&](const core::Ann &n) -> Typed {
            TmP type = check_type(ctx, n.type);
            ValP tv = eval(ctx, type);
            return {at(core::Ann{has(n.term, tv), type}), tv};
          },

          // ---- The base types ----
          [&](const core::Universe &) -> Typed { return {term, universe()}; },
          [&](const core::Int &) -> Typed { return {term, universe()}; },
          [&](const core::Bool &) -> Typed { return {term, universe()}; },
          [&](const core::Nat &) -> Typed { return {term, universe()}; },

          // ---- int ----
          [&](const core::IntLit &) -> Typed { return {term, integer()}; },
          [&](const core::IntArith &n) -> Typed {
            auto [lhs, rhs] = ints(n.lhs, n.rhs);
            return {at(core::IntArith{n.op, lhs, rhs}), integer()};
          },
          [&](const core::IntTest &n) -> Typed {
            auto [lhs, rhs] = ints(n.lhs, n.rhs);
            return {at(core::IntTest{n.op, lhs, rhs}), boolean()};
          },
          [&](const core::Le &n) -> Typed {
            auto [lhs, rhs] = ints(n.lhs, n.rhs);
            return {at(core::Le{lhs, rhs}), universe()};
          },
          [&](const core::Lt &n) -> Typed {
            auto [lhs, rhs] = ints(n.lhs, n.rhs);
            return {at(core::Lt{lhs, rhs}), universe()};
          },

          // ---- bool ----
          [&](const core::BoolLit &) -> Typed { return {term, boolean()}; },
          [&](const core::If &n) -> Typed {
            TmP cond = has(n.cond, boolean());
            Typed then_branch = infer(ctx, n.then_branch);
            TmP else_branch = has(n.else_branch, then_branch.type);
            return {at(core::If{cond, then_branch.term, else_branch}),
                    then_branch.type};
          },

          // ---- Nat ----
          [&](const core::Zero &) -> Typed { return {term, nat()}; },
          [&](const core::Succ &n) -> Typed {
            return {at(core::Succ{has(n.pred, nat())}), nat()};
          },
          [&](const core::ToInt &n) -> Typed {
            return {at(core::ToInt{has(n.nat, nat())}), integer()};
          },
          [&](const core::NatRec &n) { return infer_nat_rec(ctx, n, term); },

          // ---- Equality ----
          [&](const core::Eq &n) -> Typed {
            TmP type = check_type(ctx, n.type);
            ValP tv = eval(ctx, type);
            return {at(core::Eq{type, has(n.lhs, tv), has(n.rhs, tv)}),
                    universe()};
          },
          [&](const core::Refl &n) -> Typed {
            Typed a = infer(ctx, n.term);
            ValP av = eval(ctx, a.term);
            return {at(core::Refl{a.term}), con(Ctor::Eq, {a.type, av, av})};
          },
          [&](const core::J &n) { return infer_j(ctx, n, term); },

          // ---- Pairs ----
          [&](const core::And &n) -> Typed {
            return {
                at(core::And{check_type(ctx, n.lhs), check_type(ctx, n.rhs)}),
                universe()};
          },
          [&](const core::Sigma &n) -> Typed {
            auto [fst_type, snd_type] =
                family(ctx, n.name, n.fst_type, n.snd_type);
            return {at(core::Sigma{n.name, fst_type, snd_type}), universe()};
          },
          [&](const core::Pair &n) -> Typed {
            Typed a = infer(ctx, n.fst);
            Typed b = infer(ctx, n.snd);
            return {at(core::Pair{a.term, b.term}),
                    con(Ctor::And, {a.type, b.type})};
          },
          [&](const core::Fst &n) {
            return infer_component(ctx, n.pair, false, term);
          },
          [&](const core::Snd &n) {
            return infer_component(ctx, n.pair, true, term);
          },

          // ---- Proofs from a certificate ----
          [&](const core::Oracle &n) -> Typed {
            TmP goal = check_type(ctx, n.goal);
            ValP gv = eval(ctx, goal);
            bool proved =
                n.cert == nullptr
                    ? decide(gv)
                    : tactics_.verify && tactics_.verify(ctx, gv, n.cert.get());
            if (!proved) {
              fail(loc, "the certificate does not prove " + show(ctx, gv));
            }
            return {at(core::Oracle{goal, n.cert}), gv};
          },

          // ---- Surface forms ----
          // A comparison or a conjunction with no expected type is a test.
          [&](const core::CmpS &) -> Typed {
            return {check(ctx, term, boolean()), boolean()};
          },
          [&](const core::AndS &) -> Typed {
            return {check(ctx, term, boolean()), boolean()};
          },
          [&](const core::FieldS &n) { return infer_field(ctx, n, term); },
          [&](const core::ProjS &n) { return infer_projection(ctx, n, term); },
          [&](const core::ProveS &n) { return infer_proofs(ctx, n, term); },
      },
      term->node);
}

// ==== check ====

TmP Checker::check(const Ctx &ctx, const TmP &term, const ValP &expected) {
  const Location &loc = term->location;
  auto at = [&](auto node) { return make(std::move(node), loc); };
  // Any other form: infer its type and convert it to `expected`.
  auto by_inference = [&] {
    Typed actual = infer(ctx, term);
    return coerce(ctx, actual.term, actual.type, expected, actual.type);
  };

  return std::visit(
      overloaded{
          [&](const core::Lam &n) {
            return check_lambda(ctx, n, term, expected);
          },
          [&](const core::Pair &n) -> TmP {
            ValP first = first_type(expected);
            if (first == nullptr) {
              return by_inference();
            }
            TmP fst = check(ctx, n.fst, first);
            ValP second = second_type(expected, eval(ctx, fst));
            return at(core::Pair{fst, check(ctx, n.snd, second)});
          },
          [&](const core::Refl &n) -> TmP {
            const auto *eq = args_of(expected, Ctor::Eq);
            if (eq == nullptr) {
              return by_inference();
            }
            const ValP &type = (*eq)[0], &lhs = (*eq)[1], &rhs = (*eq)[2];
            TmP a = check(ctx, n.term, type);
            ValP av = eval(ctx, a);
            if (!conv(ctx, av, lhs) || !conv(ctx, av, rhs)) {
              fail(loc, "Refl(" + to_string(a, ctx.names) +
                            ") does not prove " + show(ctx, lhs) +
                            " == " + show(ctx, rhs));
            }
            return at(core::Refl{a});
          },
          [&](const core::If &n) {
            return at(core::If{check(ctx, n.cond, boolean()),
                               check(ctx, n.then_branch, expected),
                               check(ctx, n.else_branch, expected)});
          },
          [&](const core::Let &n) {
            LetBinding let = let_binding(ctx, n);
            return at(core::Let{n.name, let.type, let.value,
                                check(let.body, n.body, expected)});
          },
          // A comparison is a proposition against `Type` and a test against
          // `bool`.
          [&](const core::CmpS &n) -> TmP {
            if (is(expected, Ctor::Universe) && n.op == Cmp::Eq) {
              Typed lhs = infer(ctx, n.lhs);
              TmP rhs = check(ctx, n.rhs, lhs.type);
              TmP type = norm_.quote(ctx.level(), lhs.type);
              return at(core::Eq{type, lhs.term, rhs});
            }
            if (is(expected, Ctor::Universe)) {
              TmP lhs = check(ctx, n.lhs, integer());
              TmP rhs = check(ctx, n.rhs, integer());
              return n.op == Cmp::Le ? at(core::Le{lhs, rhs})
                                     : at(core::Lt{lhs, rhs});
            }
            if (is(expected, Ctor::Bool)) {
              return at(core::IntTest{n.op, check(ctx, n.lhs, integer()),
                                      check(ctx, n.rhs, integer())});
            }
            return by_inference();
          },
          [&](const core::AndS &n) -> TmP {
            if (is(expected, Ctor::Universe)) {
              return at(
                  core::And{check_type(ctx, n.lhs), check_type(ctx, n.rhs)});
            }
            if (is(expected, Ctor::Bool)) {
              return at(core::If{check(ctx, n.lhs, expected),
                                 check(ctx, n.rhs, expected),
                                 at(core::BoolLit{false})});
            }
            return by_inference();
          },
          [&](const auto &) { return by_inference(); },
      },
      term->node);
}

TmP Checker::check_type(const Ctx &ctx, const TmP &term) {
  return check(ctx, term, universe());
}

// ==== Rules too long to stay in `infer` and `check` ====

Checker::LetBinding Checker::let_binding(const Ctx &ctx,
                                         const core::Let &node) {
  TmP type = check_type(ctx, node.type);
  ValP tv = eval(ctx, type);
  TmP value = check(ctx, node.value, tv);
  return {type, value, ctx.define(node.name, tv, eval(ctx, value))};
}

std::pair<TmP, TmP> Checker::family(const Ctx &ctx, const std::string &name,
                                    const TmP &a, const TmP &b) {
  TmP domain = check_type(ctx, a);
  return {domain, check_type(ctx.bind(name, eval(ctx, domain)), b)};
}

Typed Checker::infer_lambda(const Ctx &ctx, const core::Lam &node,
                            const TmP &term) {
  TmP domain = check_type(ctx, node.domain);
  ValP dv = eval(ctx, domain);
  Ctx inner = ctx.bind(node.name, dv);
  Typed body = infer(inner, node.body);
  TmP codomain = norm_.quote(inner.level(), body.type);
  return {make(core::Lam{node.name, domain, body.term}, term->location),
          pi(node.name, dv, ctx.env, codomain)};
}

Typed Checker::infer_application(const Ctx &ctx, const core::App &node,
                                 const TmP &term) {
  // The elaborator leaves `println(v)` as a call to a global `println` that
  // only exists in the source.
  if (const auto *g = node.fn->as<core::Global>();
      g != nullptr && g->name == "println" && globals_.count("println") == 0) {
    return infer_println(ctx, node.arg, term);
  }
  Typed fn = infer(ctx, node.fn);
  const auto *p = fn.type->as<val::Pi>();
  if (p == nullptr) {
    fail(term->location, "not a function: " + to_string(fn.term, ctx.names) +
                             " has type " + show(ctx, fn.type));
  }
  TmP arg = check(ctx, node.arg, p->domain);
  Typed result{make(core::App{fn.term, arg}, term->location),
               norm_.apply(p->codomain, eval(ctx, arg))};
  if (dispatch_ != nullptr && term->location) {
    choose(ctx, result.term, *term->location);
  }
  return result;
}

void Checker::choose(const Ctx &ctx, const TmP &call,
                     const io::SourceLocation &loc) {
  std::vector<TmP> args;
  TmP head = call;
  while (const auto *app = head->as<core::App>()) {
    args.insert(args.begin(), app->arg);
    head = app->fn;
  }
  const auto *fn = head->as<core::Global>();
  if (fn == nullptr) {
    return;
  }
  auto it = dispatch_->overrides.find(fn->name);
  if (it == dispatch_->overrides.end() ||
      it->second.front().arity != args.size()) {
    return;
  }
  const auto &overrides = it->second;
  std::size_t chosen = 0;
  for (std::size_t k = overrides.size(); k > 0; k--) {
    if (conditions_hold(ctx, overrides[k - 1].lemma, args)) {
      chosen = k;
      break;
    }
  }
  dispatch_->choices[io::key_of(loc)] = {fn->name, chosen};
}

bool Checker::conditions_hold(const Ctx &ctx, const std::string &lemma,
                              const std::vector<TmP> &args) {
  auto it = globals_.find(lemma);
  if (it == globals_.end() || it->second.type == nullptr) {
    return false;
  }
  ValP type = norm_.eval({}, it->second.type);
  for (const TmP &arg : args) {
    const auto *p = type->as<val::Pi>();
    if (p == nullptr) {
      return false;
    }
    type = norm_.apply(p->codomain, eval(ctx, arg));
  }
  // Without a tactic: a call only takes an override whose conditions are
  // obvious.
  Tactics tactics = std::exchange(tactics_, Tactics{});
  bool hold = true;
  while (const auto *p = type->as<val::Pi>()) {
    TmP proof = prove(ctx, p->domain);
    if (proof == nullptr) {
      hold = false;
      break;
    }
    type = norm_.apply(p->codomain, eval(ctx, proof));
  }
  tactics_ = std::move(tactics);
  return hold;
}

Typed Checker::infer_nat_rec(const Ctx &ctx, const core::NatRec &node,
                             const TmP &term) {
  TmP motive = check(ctx, node.motive, motive_type());
  ValP p = eval(ctx, motive);
  TmP zero = check(ctx, node.zero, norm_.app(p, con(Ctor::Zero)));
  TmP succ = check(ctx, node.succ, step_type(p));
  TmP target = check(ctx, node.target, nat());
  return {make(core::NatRec{motive, zero, succ, target}, term->location),
          norm_.app(p, eval(ctx, target))};
}

Typed Checker::infer_j(const Ctx &ctx, const core::J &node, const TmP &term) {
  TmP type = check_type(ctx, node.type);
  ValP a_type = eval(ctx, type);
  TmP from = check(ctx, node.from, a_type);
  ValP a = eval(ctx, from);
  TmP motive = check(ctx, node.motive, j_motive_type(a_type, a));
  ValP p = eval(ctx, motive);
  ValP base_type = norm_.app(norm_.app(p, a), con(Ctor::Refl, {a}));
  TmP base = check(ctx, node.base, base_type);
  TmP to = check(ctx, node.to, a_type);
  ValP b = eval(ctx, to);
  TmP proof = check(ctx, node.proof, con(Ctor::Eq, {a_type, a, b}));
  return {make(core::J{type, from, motive, base, to, proof}, term->location),
          norm_.app(norm_.app(p, b), eval(ctx, proof))};
}

Typed Checker::infer_component(const Ctx &ctx, const TmP &pair, bool second,
                               const TmP &term) {
  const Location &loc = term->location;
  Typed p = infer(ctx, pair);
  p.type = readable(p.type);
  ValP first = first_type(p.type);
  if (first == nullptr) {
    fail(loc, show(ctx, p.type) + " is not a pair");
  }
  if (!second) {
    return {make(core::Fst{p.term}, loc), first};
  }
  ValP first_value = norm_.fst(eval(ctx, p.term));
  return {make(core::Snd{p.term}, loc), second_type(p.type, first_value)};
}

// `object.name` on a class `C` is `C.name object`.
Typed Checker::infer_field(const Ctx &ctx, const core::FieldS &node,
                           const TmP &term) {
  const Location &loc = term->location;
  Typed object = infer(ctx, node.object);
  const auto *n = object.type->as<val::Neutral>();
  const auto *c = n != nullptr && n->spine.empty()
                      ? std::get_if<head::Global>(&n->head)
                      : nullptr;
  if (c == nullptr || globals_.count(c->name + "." + node.field) == 0) {
    fail(loc, show(ctx, object.type) + " has no field " + node.field);
  }
  TmP member = make(core::Global{c->name + "." + node.field}, loc);
  return infer(ctx, make(core::App{member, object.term}, loc));
}

// `C(args)` is `C.mk args`, then a proof of each invariant, unless the call
// gives them.
Typed Checker::infer_proofs(const Ctx &ctx, const core::ProveS &node,
                            const TmP &term) {
  const Location &loc = term->location;
  Typed fn = infer(ctx, node.fn);
  while (const auto *p = fn.type->as<val::Pi>()) {
    if (!proposition(p->domain)) {
      break;
    }
    TmP proof = prove(ctx, p->domain);
    if (proof == nullptr) {
      fail(loc, "could not prove " + show(ctx, p->domain) +
                    ", which the call needs");
    }
    fn = {make(core::App{fn.term, proof}, loc),
          norm_.apply(p->codomain, eval(ctx, proof))};
  }
  return fn;
}

// A tuple `e` of `n` components is `(Refl(n), values)` (see `tuple_value`).
// Component `k` is `Fst (Snd^k values)`, or `Snd^k values` for the last one,
// where `values` is `Snd e`. The length is read from the type of `e`, so a
// component that is itself a tuple or a refinement stays one component.
Typed Checker::infer_projection(const Ctx &ctx, const core::ProjS &node,
                                const TmP &term) {
  const Location &loc = term->location;
  Typed tuple = infer(ctx, node.tuple);

  std::optional<std::size_t> length = tuple_length(tuple.type);
  if (!length) {
    fail(loc, show(ctx, tuple.type) + " is not a tuple");
  }
  if (node.index >= *length) {
    fail(loc, show(ctx, tuple.type) + " has no component " +
                  std::to_string(node.index));
  }

  // The values, then one step to the right per component before `k`.
  ValP value = eval(ctx, tuple.term);
  ValP type = second_type(tuple.type, norm_.fst(value));
  value = norm_.snd(value);
  TmP result = make(core::Snd{tuple.term}, loc);
  for (std::size_t i = 0; i < node.index; i++) {
    type = second_type(type, norm_.fst(value));
    value = norm_.snd(value);
    result = make(core::Snd{result}, loc);
  }
  if (node.index + 1 < *length) {
    return {make(core::Fst{result}, loc), first_type(type)};
  }
  return {result, type};
}

Typed Checker::infer_println(const Ctx &ctx, const TmP &value,
                             const TmP &term) {
  Typed v = infer(ctx, value);
  if (!printable(v.type)) {
    fail(term->location, "cannot print a value of type " + show(ctx, v.type));
  }
  TmP println = make(core::Global{"builtin.println"}, term->location);
  TmP type = norm_.quote(ctx.level(), v.type);
  return {
      make(core::App{make(core::App{println, type}), v.term}, term->location),
      integer()};
}

bool Checker::printable(const ValP &type) {
  if (is(type, Ctor::Int) || is(type, Ctor::Bool)) {
    return true;
  }
  // A refinement is printed as its value, which is all the C++ keeps.
  if (const auto *s = type->as<val::Sigma>()) {
    return printable(s->fst_type);
  }
  std::optional<std::size_t> length = tuple_length(type);
  if (!length) {
    return false;
  }
  ValP values = (*args_of(type, Ctor::And))[1];
  for (std::size_t i = 1; i < *length; i++) {
    const auto &both = *args_of(values, Ctor::And);
    if (!printable(both[0])) {
      return false;
    }
    values = both[1];
  }
  return printable(values);
}

std::optional<std::size_t> Checker::tuple_length(const ValP &type) {
  // `tuple_type` builds `And(Eq(int, n, n), values)`, with `values` nested
  // `And`s.
  const auto *tuple = args_of(type, Ctor::And);
  const auto *eq = tuple == nullptr ? nullptr : args_of((*tuple)[0], Ctor::Eq);
  if (eq == nullptr || !is((*eq)[0], Ctor::Int)) {
    return std::nullopt;
  }
  const auto *lhs = (*eq)[1]->as<val::IntLit>();
  const auto *rhs = (*eq)[2]->as<val::IntLit>();
  if (lhs == nullptr || rhs == nullptr || lhs->value != rhs->value ||
      lhs->value < 1) {
    return std::nullopt;
  }
  // The values must have the shape the length announces.
  ValP values = (*tuple)[1];
  for (long long i = 1; i < lhs->value; i++) {
    if (const auto *both = args_of(values, Ctor::And)) {
      values = (*both)[1];
    } else {
      return std::nullopt;
    }
  }
  return static_cast<std::size_t>(lhs->value);
}

TmP Checker::check_lambda(const Ctx &ctx, const core::Lam &node,
                          const TmP &term, const ValP &expected) {
  const Location &loc = term->location;
  const auto *p = expected->as<val::Pi>();
  if (p == nullptr) {
    fail(loc, "expected " + show(ctx, expected) + ", got a function");
  }
  TmP domain = check_type(ctx, node.domain);
  ValP dv = eval(ctx, domain);
  if (!conv(ctx, dv, p->domain)) {
    fail(loc, "parameter " + node.name + " has type " + show(ctx, dv) +
                  ", expected " + show(ctx, p->domain));
  }
  ValP codomain = norm_.apply(p->codomain, variable(ctx.level()));
  TmP body = check(ctx.bind(node.name, dv), node.body, codomain);
  return make(core::Lam{node.name, domain, body}, loc);
}

// ==== Pair types ====

ValP Checker::readable(const ValP &type) {
  const auto *n = type->as<val::Neutral>();
  const auto *c = n != nullptr && n->spine.empty()
                      ? std::get_if<head::Global>(&n->head)
                      : nullptr;
  if (c == nullptr) {
    return type;
  }
  auto it = globals_.find(c->name);
  if (it == globals_.end() || it->second.transparent ||
      it->second.value == nullptr) {
    return type;
  }
  return norm_.eval({}, it->second.value);
}

ValP Checker::first_type(const ValP &type) {
  if (const auto *both = args_of(type, Ctor::And)) {
    return (*both)[0];
  }
  if (const auto *s = type->as<val::Sigma>()) {
    return s->fst_type;
  }
  return nullptr;
}

ValP Checker::second_type(const ValP &type, const ValP &first) {
  if (const auto *both = args_of(type, Ctor::And)) {
    return (*both)[1];
  }
  return norm_.apply(type->as<val::Sigma>()->snd_type, first);
}

// ==== Refinements ====

// `{x: T | P}` is `Sigma x: T. P`. Given one where a `T` is expected, use its
// first component; given a `T` where one is expected, pair it with a proof.
TmP Checker::coerce(const Ctx &ctx, const TmP &term, const ValP &actual,
                    const ValP &expected, const ValP &shown) {
  const Location &loc = term->location;
  if (conv(ctx, actual, expected)) {
    return term;
  }
  if (const auto *s = expected->as<val::Sigma>();
      s != nullptr && conv(ctx, actual, s->fst_type)) {
    ValP goal = norm_.apply(s->snd_type, eval(ctx, term));
    TmP proof = prove(ctx, goal);
    if (proof == nullptr) {
      fail(loc, "expected " + show(ctx, expected) + ", could not prove " +
                    show(ctx, goal));
    }
    return make(core::Pair{term, proof}, loc);
  }
  if (const auto *s = actual->as<val::Sigma>()) {
    return coerce(ctx, make(core::Fst{term}, loc), s->fst_type, expected,
                  shown);
  }
  fail(loc, "expected " + show(ctx, expected) + ", got " + show(ctx, shown));
}

TmP Checker::prove(const Ctx &ctx, const ValP &goal) {
  for (std::size_t i = ctx.level(); i-- > 0;) {
    TmP hypothesis = var(ctx.level() - 1 - i);
    if (TmP proof = search(ctx, hypothesis, ctx.env[i], ctx.types[i], goal)) {
      return proof;
    }
  }
  if (const auto *eq = args_of(goal, Ctor::Eq);
      eq != nullptr && conv(ctx, (*eq)[1], (*eq)[2])) {
    return make(core::Refl{norm_.quote(ctx.level(), (*eq)[1])});
  }
  if (const auto *both = args_of(goal, Ctor::And)) {
    TmP lhs = prove(ctx, (*both)[0]);
    TmP rhs = lhs != nullptr ? prove(ctx, (*both)[1]) : nullptr;
    if (rhs != nullptr) {
      return make(core::Pair{lhs, rhs});
    }
  }
  if (decide(goal)) {
    return make(core::Oracle{norm_.quote(ctx.level(), goal), nullptr});
  }
  return tactics_.prove ? tactics_.prove(ctx, goal) : nullptr;
}

TmP Checker::search(const Ctx &ctx, const TmP &proof, const ValP &value,
                    const ValP &type, const ValP &goal) {
  if (conv(ctx, type, goal)) {
    return proof;
  }
  if (ValP body = readable(type); body != type) {
    return search(ctx, proof, value, body, goal);
  }
  ValP first = first_type(type);
  if (first == nullptr) {
    return nullptr;
  }
  ValP first_value = norm_.fst(value);
  if (TmP found =
          search(ctx, make(core::Fst{proof}), first_value, first, goal)) {
    return found;
  }
  return search(ctx, make(core::Snd{proof}), norm_.snd(value),
                second_type(type, first_value), goal);
}

// ==== Globals ====

CheckedGlobal Checker::definition(const TmP &type, const TmP &value) {
  // Each global gets the whole fuel: the bound is per definition, not per run.
  norm_.refuel();
  Ctx empty;
  TmP checked_type = check_type(empty, type);
  if (value == nullptr) {
    return {checked_type, nullptr};
  }
  return {checked_type, check(empty, value, eval(empty, checked_type))};
}
