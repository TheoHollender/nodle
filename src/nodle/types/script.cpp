#include "nodle/types/script.hpp"

#include <algorithm>
#include <cstddef>
#include <deque>
#include <functional>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

#include "nodle/types/elaborate.hpp"
#include "nodle/types/smt.hpp"

namespace nodle::types {

namespace {

// The `prove` clause of a lemma, or null if it has none.
const ast::Prove *prove_clause(const ast::LemmaDecl &lemma) {
  for (const auto &member : lemma.statements) {
    if (const auto *prove = dynamic_cast<const ast::Prove *>(member.get())) {
      return prove;
    }
  }
  return nullptr;
}

std::size_t precondition_count(const ast::LemmaDecl &lemma) {
  return std::count_if(
      lemma.statements.begin(), lemma.statements.end(), [](const auto &m) {
        return dynamic_cast<const ast::SuchThat *>(m.get()) != nullptr;
      });
}

// A proof script: its `use`s, and where its goal is stated.
struct Script {
  const ast::Proof *uses = nullptr;
  const io::SourceLocation *goal = nullptr;
};

// The proof of a lemma, of a `prove` member of a class, or of the equivalence
// of an override. Empty if none.
std::optional<Script> script_of(const GlobalEntry &entry) {
  if (entry.overriding != nullptr) {
    return Script{&*entry.overriding->equivalence,
                  &entry.overriding->body->source_location};
  }
  const ast::Prove *prove =
      entry.lemma != nullptr ? prove_clause(*entry.lemma) : entry.proof;
  if (prove == nullptr) {
    return std::nullopt;
  }
  return Script{&prove->proof, &prove->goal->source_location};
}

// Whether `proof` has a `use name(...)`.
bool uses(const ast::Proof &proof, const std::string &name) {
  return std::any_of(proof.begin(), proof.end(),
                     [&](const auto &use) { return use->name == name; });
}

[[noreturn]] void fail(const io::SourceLocation &location,
                       const std::string &message) {
  throw TypeError(location, message);
}

// A `let hK = M args proofs` of the proof term, under the binders before it.
struct Step {
  std::string name;
  TmP type;
  TmP value;
};

// The number of `such that` clauses of `decl`, and of its value fields: its
// parameters and its `val`s without initializer.
std::pair<std::size_t, std::size_t> class_shape(const ast::ClassDecl &decl) {
  std::size_t invariants = 0, values = decl.params.size();
  for (const auto &member : decl.members) {
    invariants += dynamic_cast<const ast::SuchThat *>(member.get()) != nullptr;
    values += dynamic_cast<const ast::ValDecl *>(member.get()) != nullptr;
  }
  return {invariants, values};
}

// `record.index` among `count` fields: `Fst (Snd^index record)`, or
// `Snd^index record` for the last one.
TmP component(TmP record, std::size_t index, std::size_t count) {
  for (std::size_t i = 0; i < index; i++) {
    record = make(core::Snd{record});
  }
  return index + 1 < count ? make(core::Fst{record}) : record;
}

// A goal of a proof script. The script works on the first open goal; a
// `natprove` replaces it with its cases, whose proofs `combine` turns into
// one of the goal.
struct Goal {
  // Where the goal comes from: empty for the statement, `succ`, `succ.zero`...
  std::string label;
  Ctx ctx;
  ValP type;
  // The `let`s of the steps on this goal, after the binders of `ctx`.
  std::vector<Step> steps;
  // Once closed by a fact: its proof, under the steps.
  TmP proof;
  // Once split: its cases, and the proof of the goal from theirs.
  std::vector<std::size_t> cases;
  std::function<TmP(const std::vector<TmP> &)> combine;

  static Goal open(std::string label, Ctx ctx, ValP type) {
    Goal goal;
    goal.label = std::move(label);
    goal.ctx = std::move(ctx);
    goal.type = std::move(type);
    return goal;
  }
};

// The binders that a case of `natprove` adds to the context of its goal, and
// the `fun`s around its proof.
struct Intro {
  Ctx ctx;
  std::vector<std::pair<std::string, TmP>> binders;

  void bind(Normalizer &norm, const std::string &name, const ValP &type) {
    binders.emplace_back(name, norm.quote(ctx.level(), type));
    ctx = ctx.bind(name, type);
  }

  // The last variable bound.
  ValP last() const { return ctx.env.back(); }

  // Binds the parameters of the Π type `type`, `names` in order; returns
  // what remains.
  ValP intro(Normalizer &norm, ValP type,
             const std::vector<std::string> &names) {
    for (const std::string &name : names) {
      const auto *pi = type->as<val::Pi>();
      bind(norm, name, pi->domain);
      type = norm.apply(pi->codomain, last());
    }
    return type;
  }

  TmP wrap(TmP body) const {
    for (auto it = binders.rbegin(); it != binders.rend(); ++it) {
      body = make(core::Lam{it->first, it->second, body});
    }
    return body;
  }
};

class ScriptBuilder {
public:
  // `globals` sees each class as opaque, as the source does; `unfolded` sees
  // its body (see `unfold_classes`).
  ScriptBuilder(const Environment &env, const Globals &globals,
                const Globals &unfolded, Smt &smt)
      : env_(env), globals_(globals), unfolded_(unfolded), smt_(smt),
        checker_(globals) {}

  TmP build(const GlobalEntry &entry) {
    const TmP &statement = globals_.at(entry.name).type;

    // The parameters and the hypotheses, as the binders of the proof term.
    std::vector<std::pair<std::string, TmP>> binders;
    TmP type = statement;
    Ctx ctx;
    ValP goal = checker_.eval(ctx, statement);
    // A lemma binds its parameters and hypotheses, and so does an override;
    // a `prove` member of a class binds `self`, then its invariants.
    std::size_t arity = 1;
    if (entry.lemma != nullptr) {
      arity = entry.lemma->params.size() + precondition_count(*entry.lemma);
    } else if (entry.overriding != nullptr) {
      arity =
          entry.overriding->params.size() + entry.overriding->conditions.size();
    }
    for (std::size_t i = 0; i < arity; i++) {
      const auto *pi = type->as<core::Pi>();
      const auto *pi_value = goal->as<val::Pi>();
      binders.emplace_back(pi->name, pi->domain);
      type = pi->codomain;
      ctx = ctx.bind(pi_value->name, pi_value->domain);
      goal = checker_.normalizer().apply(pi_value->codomain, ctx.env.back());
    }
    goals_.push_back(Goal::open("", ctx, goal));
    open_.push_back(0);
    owner_ = entry.owner;
    if (owner_ != nullptr) {
      bind_invariants(*owner_);
    }

    Script script = *script_of(entry);
    // A failure from here on shows the facts known at that point.
    try {
      for (const auto &use : *script.uses) {
        if (open_.empty()) {
          fail(use->source_location, "no goals left");
        }
        step(*use);
        close_established();
      }
      // The goals left must follow from their facts.
      while (!open_.empty()) {
        Goal &current = goals_[open_.front()];
        current.proof = checker_.prove(current.ctx, current.type);
        if (current.proof == nullptr) {
          fail(*script.goal,
               "goal not established" +
                   (current.label.empty() ? ""
                                          : " (case " + current.label + ")") +
                   ": " + checker_.show(current.ctx, current.type));
        }
        open_.pop_front();
      }
    } catch (const KernelError &err) {
      throw ProofError(err.location, err.what(), context());
    } catch (const ElabError &err) {
      throw ProofError(err.location, err.what(), context());
    }

    TmP body = proof_of(0);
    for (auto it = binders.rbegin(); it != binders.rend(); ++it) {
      body = make(core::Lam{it->first, it->second, body});
    }
    return body;
  }

private:
  const Environment &env_;
  const Globals &globals_;
  const Globals &unfolded_;
  Smt &smt_;
  Checker checker_;
  // Every goal of the script, the statement first; the open ones, in the
  // order the script proves them.
  std::vector<Goal> goals_;
  std::deque<std::size_t> open_;
  // For a `prove` member: its class.
  const ast::ClassDecl *owner_ = nullptr;
  std::size_t uses_ = 0;

  // The goal the steps work on.
  Goal &current() { return goals_[open_.front()]; }

  // Closes the first goals while their facts prove them.
  void close_established() {
    while (!open_.empty()) {
      Goal &goal = current();
      goal.proof = checker_.prove(goal.ctx, goal.type);
      if (goal.proof == nullptr) {
        return;
      }
      open_.pop_front();
    }
  }

  // The proof of the goal `index`, closed: under the binders of its context.
  TmP proof_of(std::size_t index) const {
    const Goal &goal = goals_[index];
    TmP body = goal.proof;
    if (body == nullptr) {
      std::vector<TmP> cases;
      for (std::size_t c : goal.cases) {
        cases.push_back(proof_of(c));
      }
      body = goal.combine(cases);
    }
    for (auto it = goal.steps.rbegin(); it != goal.steps.rend(); ++it) {
      body = make(core::Let{it->name, it->type, it->value, body});
    }
    return body;
  }

  // The lemma that `use` names.
  const GlobalEntry &used_lemma(const ast::Use &use) const {
    const io::SourceLocation &loc = use.source_location;
    const GlobalEntry *used = env_.find(use.name);
    if (used == nullptr) {
      fail(loc, "unknown lemma `" + use.name + "`");
    }
    if (used->lemma == nullptr) {
      fail(loc, "`" + use.name + "` is not a lemma");
    }
    if (globals_.find(use.name) == globals_.end()) {
      fail(loc, "the statement of `" + use.name + "` does not check");
    }
    return *used;
  }

  // The invariants of `self`, the only variable, as the facts `inv1`...: the
  // last components of its record, read with the class unfolded. The opaque
  // view of the class used for the rest cannot see them.
  void bind_invariants(const ast::ClassDecl &owner) {
    auto [invariants, values] = class_shape(owner);
    std::size_t count = values + invariants;
    Normalizer norm(unfolded_);
    ValP record = current().ctx.env[0];
    ValP type = norm.eval({}, make(core::Global{owner.name}));
    for (std::size_t i = 0; i < count; i++) {
      // The type of component i, and of the record of the ones after it.
      ValP field_type = type;
      if (i + 1 < count) {
        const auto *sigma = type->as<val::Sigma>();
        if (sigma == nullptr) {
          throw std::logic_error("a class is not a Sigma of its fields");
        }
        field_type = sigma->fst_type;
        type = norm.apply(sigma->snd_type, norm.fst(record));
        record = norm.snd(record);
      }
      if (i >= values) {
        bind(component(var(0), i, count), field_type,
             "inv" + std::to_string(i - values + 1));
      }
    }
  }

  // What is known: each variable and fact of the context of the current goal
  // with its type, then the goal, as the notes of a diagnostic.
  std::vector<std::string> context() {
    if (open_.empty()) {
      return {"note: every goal is already established"};
    }
    const Goal &goal = current();
    std::vector<std::string> lines;
    if (!goal.label.empty()) {
      lines.push_back("note: in case " + goal.label);
    }
    if (goal.ctx.level() == 0) {
      lines.push_back("note: the context is empty");
    } else {
      lines.push_back("note: in this context:");
      for (std::size_t level = 0; level < goal.ctx.level(); level++) {
        lines.push_back("    " + goal.ctx.names[level] + ": " +
                        checker_.show(goal.ctx, goal.ctx.types[level]));
      }
    }
    lines.push_back("note: the goal is " + checker_.show(goal.ctx, goal.type));
    return lines;
  }

  // The variable at `level`, as a term in the context of the current goal.
  TmP var(std::size_t level) {
    return make(core::Var{current().ctx.level() - 1 - level});
  }

  // `let name: type = term`, a new fact for the steps after it. The K-th
  // `use` is named `hK`.
  void bind(const TmP &term, const ValP &type, std::string name = "") {
    if (name.empty()) {
      name = "h" + std::to_string(++uses_);
    }
    Goal &goal = current();
    ValP value = checker_.eval(goal.ctx, term);
    goal.steps.push_back(
        {name, checker_.normalizer().quote(goal.ctx.level(), type), term});
    goal.ctx = goal.ctx.define(name, type, value);
  }

  // `use z3()`: the current goal, proved by z3 from the facts in context.
  void z3_step(const ast::Use &use) {
    const io::SourceLocation &loc = use.source_location;
    if (!use.args.empty()) {
      fail(loc, "`use z3()` takes no argument");
    }
    const Goal &current_goal = current();
    SmtResult result = smt_.prove(current_goal.ctx, current_goal.type);
    std::string goal = checker_.show(current_goal.ctx, current_goal.type);
    switch (result.status) {
    case SmtResult::Status::Proved:
      break;
    case SmtResult::Status::Refuted:
      fail(loc,
           "z3 could not prove " + goal +
               (result.detail.empty() ? ""
                                      : ": counterexample " + result.detail));
    case SmtResult::Status::Unknown:
      fail(loc, "z3 gave up on " + goal + ": " + result.detail);
    }
    TmP goal_term = checker_.normalizer().quote(current_goal.ctx.level(),
                                                current_goal.type);
    ValP type = current_goal.type;
    bind(make(core::Oracle{goal_term, result.cert}, loc), type);
  }

  // `use natprove(n)`: the current goal by induction on the variable `n`, of
  // type `int` or `Nat`. The facts that mention `n` are reverted, so that each
  // case states them of its own value of `n`. The cases replace the goal:
  //
  // - `zero`: the goal and these facts at `n = 0`;
  // - `succ`: at `n + 1`, from `0 <= n` and `ih`, the goal at `n` under its
  //   facts at `n` (`succ(n)` from `ih` alone for a `Nat`);
  // - `pred`, for an `int` only: at `n - 1`, from `n <= 0` and `ih`.
  void natprove_step(const ast::Use &use) {
    const io::SourceLocation &loc = use.source_location;
    if (use.args.size() != 1) {
      fail(loc, "`use natprove(n)` takes one argument");
    }
    Normalizer &norm = checker_.normalizer();
    std::size_t index = open_.front();
    // Copies: `goals_` grows below.
    Ctx ctx = goals_[index].ctx;
    ValP goal = goals_[index].type;
    std::string label = goals_[index].label;
    std::size_t size = ctx.level();

    // The variable, bound in the context and not defined by a step.
    Elaborator elaborator(env_.names(), ctx.names);
    if (owner_ != nullptr) {
      elaborator.enter_class(*owner_);
    }
    const ast::Expression &arg = *use.args.front();
    Typed typed = checker_.infer(ctx, elaborator.term(arg));
    const auto *v = typed.term->as<core::Var>();
    std::size_t level = v != nullptr ? size - 1 - v->index : 0;
    const auto *bound =
        v != nullptr ? ctx.env[level]->as<val::Neutral>() : nullptr;
    if (bound == nullptr || !bound->spine.empty() ||
        !std::holds_alternative<head::Var>(bound->head) ||
        std::get<head::Var>(bound->head).level != level) {
      fail(arg.source_location, "`natprove` needs a variable of the context");
    }
    const auto *con = typed.type->as<val::Con>();
    if (con == nullptr || (con->ctor != Ctor::Int && con->ctor != Ctor::Nat)) {
      fail(arg.source_location, "`natprove` needs an int or a Nat, got " +
                                    checker_.show(ctx, typed.type));
    }
    bool is_nat = con->ctor == Ctor::Nat;
    std::string name = ctx.names[level];

    // The facts after `n` that mention it, or one of them.
    std::vector<bool> reverted(size, false);
    reverted[level] = true;
    std::vector<std::size_t> facts;
    for (std::size_t i = level + 1; i < size; i++) {
      TmP fact = norm.quote(i, ctx.types[i]);
      for (std::size_t j = 0; j < i && !reverted[i]; j++) {
        reverted[i] = reverted[j] && mentions(fact, i - 1 - j);
      }
      if (reverted[i]) {
        facts.push_back(i);
      }
    }

    // The motive `fun (n) => Π(facts of n). goal of n`, over `ctx`.
    Env env = ctx.env;
    std::size_t depth = size;
    env[level] = variable(depth++);
    std::vector<std::pair<std::string, TmP>> pis;
    std::vector<std::string> fact_names;
    for (std::size_t i : facts) {
      Env prefix(env.begin(), env.begin() + static_cast<std::ptrdiff_t>(i));
      ValP type = norm.eval(prefix, norm.quote(i, ctx.types[i]));
      pis.emplace_back(ctx.names[i], norm.quote(depth, type));
      fact_names.push_back(ctx.names[i]);
      env[i] = variable(depth++);
    }
    TmP body = norm.quote(depth, norm.eval(env, norm.quote(size, goal)));
    for (auto it = pis.rbegin(); it != pis.rend(); ++it) {
      body = make(core::Pi{it->first, it->second, body});
    }
    TmP target_type = norm.quote(size, typed.type);
    TmP motive = make(core::Lam{name, target_type, body}, loc);
    ValP motive_value = norm.eval(ctx.env, motive);

    // In the cases, the reverted variable and facts keep their old values,
    // under names that the script cannot write.
    Ctx base = ctx;
    for (std::size_t i = level; i < size; i++) {
      if (reverted[i]) {
        base.names[i] += "✝";
      }
    }

    // A case: its binders, then the facts at `at(case)`, then its goal.
    std::vector<Intro> intros;
    auto open_case = [&](const std::string &name_of_case, Intro intro,
                         const ValP &at) {
      ValP type = intro.intro(norm, norm.app(motive_value, at), fact_names);
      intros.push_back(intro);
      std::string case_label =
          label.empty() ? name_of_case : label + "." + name_of_case;
      goals_.push_back(Goal::open(case_label, intro.ctx, type));
      return goals_.size() - 1;
    };
    // `k op 1`, for the last variable `k` of `intro`.
    auto shifted = [&](const Intro &intro, IntOp op) {
      return norm.eval(
          intro.ctx.env,
          make(core::IntArith{op, make(core::Var{2}), make(core::IntLit{1})}));
    };
    std::vector<std::size_t> cases;
    if (is_nat) {
      cases.push_back(
          open_case("zero", {base, {}}, make_val(val::Con{Ctor::Zero, {}})));
      Intro succ{base, {}};
      succ.bind(norm, name, typed.type);
      ValP k = succ.last();
      succ.bind(norm, "ih", norm.app(motive_value, k));
      cases.push_back(
          open_case("succ", succ, make_val(val::Con{Ctor::Succ, {k}})));
    } else {
      cases.push_back(open_case("zero", {base, {}}, make_val(val::IntLit{0})));
      for (bool up : {true, false}) {
        Intro intro{base, {}};
        intro.bind(norm, name, typed.type);
        ValP k = intro.last();
        ValP zero = make_val(val::IntLit{0});
        intro.bind(
            norm, up ? "hge" : "hle",
            make_val(val::Con{Ctor::Le, up ? std::vector<ValP>{zero, k}
                                           : std::vector<ValP>{k, zero}}));
        intro.bind(norm, "ih", norm.app(motive_value, k));
        cases.push_back(
            open_case(up ? "succ" : "pred", intro,
                      shifted(intro, up ? IntOp::Add : IntOp::Sub)));
      }
    }

    // `rec motive cases n facts`, over `ctx`.
    Goal &split = goals_[index];
    split.cases = cases;
    split.combine = [intros, motive, is_nat, level, size, facts,
                     loc](const std::vector<TmP> &proofs) {
      auto var_at = [size](std::size_t l) {
        return make(core::Var{size - 1 - l});
      };
      std::vector<TmP> lams;
      for (std::size_t i = 0; i < proofs.size(); i++) {
        lams.push_back(intros[i].wrap(proofs[i]));
      }
      TmP proof;
      if (is_nat) {
        proof =
            make(core::NatRec{motive, lams[0], lams[1], var_at(level)}, loc);
      } else {
        proof = make(core::Global{"builtin.int_induction"}, loc);
        for (const TmP &arg :
             {motive, lams[0], lams[1], lams[2], var_at(level)}) {
          proof = make(core::App{proof, arg}, loc);
        }
      }
      for (std::size_t i : facts) {
        proof = make(core::App{proof, var_at(i)}, loc);
      }
      return proof;
    };
    open_.pop_front();
    open_.insert(open_.begin(), cases.begin(), cases.end());
  }

  // `use rw(h, X)`: from `h: u == v` and the fact `X`, the fact `X` with each
  // `u` replaced by `v`. It takes the name of `X`, which is renamed `X✝`.
  // `use rw(h)`: the current goal becomes the goal with each `u` replaced by
  // `v`. Both are a `J` on `h`, whose motive is the fact or goal with `u`
  // abstracted.
  void rw_step(const ast::Use &use) {
    const io::SourceLocation &loc = use.source_location;
    if (use.args.empty() || use.args.size() > 2) {
      fail(loc, "`use rw(h)` takes an equality and maybe a fact");
    }
    Normalizer &norm = checker_.normalizer();
    std::size_t index = open_.front();
    // Copies: `goals_` grows below.
    Ctx ctx = goals_[index].ctx;
    std::size_t size = ctx.level();
    Elaborator elaborator(env_.names(), ctx.names);
    if (owner_ != nullptr) {
      elaborator.enter_class(*owner_);
    }

    Typed eq = checker_.infer(ctx, elaborator.term(*use.args[0]));
    const auto *eq_con = eq.type->as<val::Con>();
    if (eq_con == nullptr || eq_con->ctor != Ctor::Eq) {
      fail(use.args[0]->source_location,
           "`rw` needs an equality, got " + checker_.show(ctx, eq.type));
    }
    TmP type = norm.quote(size, eq_con->args[0]);
    TmP u = norm.quote(size, eq_con->args[1]);
    TmP v = norm.quote(size, eq_con->args[2]);

    // `fun b (e: from == b) => target with each u as b`, a motive of `J`.
    auto motive = [&](const ValP &target, const TmP &from) {
      std::size_t count = 0;
      TmP body = replace(shift(norm.quote(size, target), 2), shift(u, 2),
                         make(core::Var{1}), count);
      if (count == 0) {
        fail(loc, "`rw` finds no " + to_string(u, ctx.names) + " in " +
                      checker_.show(ctx, target));
      }
      TmP eq_type =
          make(core::Eq{shift(type, 1), shift(from, 1), make(core::Var{0})});
      return make(core::Lam{"b", type, make(core::Lam{"e", eq_type, body})});
    };

    if (use.args.size() == 2) {
      const ast::Expression &arg = *use.args[1];
      Typed fact = checker_.infer(ctx, elaborator.term(arg));
      TmP p = motive(fact.type, u);
      TmP proof = make(core::J{type, u, p, fact.term, v, eq.term}, loc);
      ValP rewritten = norm.app(norm.app(norm.eval(ctx.env, p), eval(ctx, v)),
                                checker_.eval(ctx, eq.term));
      // A fact named in the script keeps its name.
      std::string name;
      if (const auto *var = fact.term->as<core::Var>()) {
        std::size_t level = size - 1 - var->index;
        name = ctx.names[level];
        current().ctx.names[level] += "✝";
      }
      bind(proof, rewritten, name);
      return;
    }

    // The goal `G` from a proof `q` of `G'`, its rewrite: `J` from `v` back
    // to `u`, along `h` reversed.
    const ValP goal = goals_[index].type;
    ValP p = norm.eval(ctx.env, motive(goal, u));
    ValP rewritten =
        norm.app(norm.app(p, eval(ctx, v)), checker_.eval(ctx, eq.term));
    TmP back = motive(goal, v);
    TmP to_u = make(core::Lam{
        "b", type,
        make(core::Lam{
            "e",
            make(core::Eq{shift(type, 1), shift(u, 1), make(core::Var{0})}),
            make(core::Eq{shift(type, 2), make(core::Var{1}), shift(u, 2)})})});
    TmP symmetric =
        make(core::J{type, u, to_u, make(core::Refl{u}), v, eq.term}, loc);
    goals_.push_back(Goal::open(goals_[index].label, ctx, rewritten));
    std::size_t rewrite = goals_.size() - 1;
    Goal &split = goals_[index];
    split.cases = {rewrite};
    split.combine = [type, u, v, back, symmetric,
                     loc](const std::vector<TmP> &proofs) {
      return make(core::J{type, v, back, proofs[0], u, symmetric}, loc);
    };
    open_.front() = rewrite;
  }

  ValP eval(const Ctx &ctx, const TmP &term) {
    return checker_.eval(ctx, term);
  }

  void step(const ast::Use &use) {
    if (use.name == "z3") {
      z3_step(use);
      return;
    }
    if (use.name == "natprove") {
      natprove_step(use);
      return;
    }
    if (use.name == "rw") {
      rw_step(use);
      return;
    }
    if (use.name == "axiom") {
      fail(use.source_location,
           "`use axiom()` is only allowed as the whole proof of a lemma");
    }
    const io::SourceLocation &loc = use.source_location;
    const GlobalEntry &used = used_lemma(use);
    std::size_t params = used.lemma->params.size();
    if (use.args.size() != params) {
      fail(loc, "`" + use.name + "` takes " + std::to_string(params) +
                    (params == 1 ? " argument" : " arguments") + ", got " +
                    std::to_string(use.args.size()));
    }

    const Ctx &ctx = current().ctx;
    TmP head = used.kind == GlobalKind::Axiom
                   ? make(core::Axiom{use.name}, loc)
                   : make(core::Global{use.name}, loc);
    Typed fn = checker_.infer(ctx, head);
    TmP term = fn.term;
    ValP type = fn.type;

    Elaborator elaborator(env_.names(), ctx.names);
    if (owner_ != nullptr) {
      elaborator.enter_class(*owner_);
    }
    std::string call = use.name + "(";
    for (std::size_t i = 0; i < params; i++) {
      const auto *pi = type->as<val::Pi>();
      TmP arg = checker_.check(ctx, elaborator.term(*use.args[i]), pi->domain);
      ValP value = checker_.eval(ctx, arg);
      call += (i == 0 ? "" : ", ") + checker_.show(ctx, value);
      term = make(core::App{term, arg});
      type = checker_.normalizer().apply(pi->codomain, value);
    }
    call += ")";

    for (std::size_t i = 0; i < precondition_count(*used.lemma); i++) {
      const auto *pi = type->as<val::Pi>();
      TmP proof = checker_.prove(ctx, pi->domain);
      if (proof == nullptr) {
        fail(loc, "missing precondition " + checker_.show(ctx, pi->domain) +
                      " for " + call);
      }
      term = make(core::App{term, proof});
      type =
          checker_.normalizer().apply(pi->codomain, checker_.eval(ctx, proof));
    }

    bind(term, type);
  }
};

// The cycles of `use`s among the lemmas of `env`, each reported once.
class ProofCycles {
public:
  ProofCycles(const Environment &env, Diagnostics &diagnostics)
      : env_(env), diagnostics_(diagnostics) {}

  // Reports the cycles; returns the lemmas on one.
  std::vector<bool> run() {
    const auto &entries = env_.globals();
    for (std::size_t i = 0; i < entries.size(); i++) {
      if (script_of(entries[i]) && state_[i] == State::New) {
        visit(i);
      }
    }
    return reported_;
  }

private:
  enum class State { New, OnStack, Done };

  const Environment &env_;
  Diagnostics &diagnostics_;
  std::unordered_map<std::size_t, State> state_;
  std::vector<std::size_t> stack_;
  std::vector<bool> reported_ = std::vector<bool>(env_.globals().size());

  std::size_t index_of(const GlobalEntry *entry) const {
    return static_cast<std::size_t>(entry - env_.globals().data());
  }

  void visit(std::size_t node) {
    state_[node] = State::OnStack;
    stack_.push_back(node);
    if (auto script = script_of(env_.globals()[node])) {
      for (const auto &use : *script->uses) {
        const GlobalEntry *used = env_.find(use->name);
        if (used == nullptr || used->lemma == nullptr) {
          continue;
        }
        std::size_t next = index_of(used);
        if (state_[next] == State::OnStack) {
          report(next);
        } else if (state_[next] == State::New) {
          visit(next);
        }
      }
    }
    stack_.pop_back();
    state_[node] = State::Done;
  }

  void report(std::size_t start) {
    auto from = std::find(stack_.begin(), stack_.end(), start);
    std::vector<std::size_t> cycle(from, stack_.end());
    if (std::any_of(cycle.begin(), cycle.end(),
                    [this](std::size_t n) { return reported_[n]; })) {
      return;
    }
    std::string path;
    for (std::size_t n : cycle) {
      reported_[n] = true;
      path += env_.globals()[n].name + " -> ";
    }
    path += env_.globals()[start].name;
    diagnostics_.error(env_.globals()[start].location,
                       "circular proof: " + path);
  }
};

} // namespace

Globals unfold_classes(const Environment &env, const Globals &globals) {
  Globals unfolded = globals;
  for (const GlobalEntry &entry : env.globals()) {
    auto it = unfolded.find(entry.name);
    if (entry.kind == GlobalKind::Class && it != unfolded.end() &&
        it->second.value != nullptr) {
      it->second.transparent = true;
    }
  }
  return unfolded;
}

CheckedGlobal prove_lemma(const GlobalEntry &entry, const Environment &env,
                          const Globals &globals, const Globals &unfolded,
                          Smt &smt) {
  TmP value = ScriptBuilder(env, globals, unfolded, smt).build(entry);
  // The kernel replays each `Oracle` from the hypotheses it lists.
  Tactics tactics;
  tactics.verify = [&smt](const Ctx &ctx, const ValP &goal,
                          const Certificate *cert) {
    return cert != nullptr &&
           smt.prove(ctx, goal, cert).status == SmtResult::Status::Proved;
  };
  return Checker(unfolded, std::move(tactics))
      .definition(unfolded.at(entry.name).type, value);
}

std::size_t ProofStats::z3_proofs(const io::SourceFile &file) const {
  auto it = z3_proofs_by_file.find(&file);
  return it == z3_proofs_by_file.end() ? 0 : it->second;
}

ProofStats check_proofs(const Environment &env, Globals &globals,
                        Diagnostics &diagnostics, unsigned rlimit) {
  ProofStats stats;
  const auto &entries = env.globals();

  // Only the statements of lemmas are needed, so the copy does not see the
  // proofs stored below.
  Globals unfolded = unfold_classes(env, globals);
  Normalizer norm(unfolded);
  Smt smt(norm, rlimit);
  std::vector<bool> circular = ProofCycles(env, diagnostics).run();
  for (std::size_t i = 0; i < entries.size(); i++) {
    const GlobalEntry &entry = entries[i];
    auto it = globals.find(entry.name);
    // An axiom has no proof. In a lemma, a `use axiom()` that is not the
    // whole proof is reported by the environment.
    std::optional<Script> script = script_of(entry);
    if (entry.kind != GlobalKind::Lemma || !script || it == globals.end() ||
        circular[i] ||
        (entry.lemma != nullptr && uses(*script->uses, "axiom"))) {
      continue;
    }
    try {
      norm.refuel();
      TmP value = prove_lemma(entry, env, globals, unfolded, smt).value;
      it->second.value = value;
      it->second.transparent = false;
      for (const TmP &sub : subterms(value)) {
        if (sub->as<core::Oracle>() != nullptr) {
          stats.z3_proofs_by_file[entry.location.file().get()]++;
        }
      }
    } catch (const ProofError &err) {
      diagnostics.error(err.location.value_or(entry.location), err.what(),
                        err.context);
    } catch (const KernelError &err) {
      diagnostics.error(err.location.value_or(entry.location), err.what());
    } catch (const ElabError &err) {
      diagnostics.error(err.location, err.what());
    }
  }
  return stats;
}

} // namespace nodle::types
