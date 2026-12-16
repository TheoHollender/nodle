#include "nodle/types/script.hpp"

#include <algorithm>
#include <cstddef>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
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
    goal_ = checker_.eval(ctx_, statement);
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
      const auto *pi_value = goal_->as<val::Pi>();
      binders.emplace_back(pi->name, pi->domain);
      type = pi->codomain;
      ctx_ = ctx_.bind(pi_value->name, pi_value->domain);
      goal_ = checker_.normalizer().apply(pi_value->codomain, ctx_.env.back());
    }
    owner_ = entry.owner;
    if (owner_ != nullptr) {
      bind_invariants(*owner_);
    }

    Script script = *script_of(entry);
    TmP body;
    // A failure from here on shows the facts known at that point.
    try {
      for (const auto &use : *script.uses) {
        step(*use);
      }
      body = checker_.prove(ctx_, goal_);
      if (body == nullptr) {
        fail(*script.goal,
             "goal not established: " + checker_.show(ctx_, goal_));
      }
    } catch (const KernelError &err) {
      throw ProofError(err.location, err.what(), context());
    } catch (const ElabError &err) {
      throw ProofError(err.location, err.what(), context());
    }

    for (auto it = steps_.rbegin(); it != steps_.rend(); ++it) {
      body = make(core::Let{it->name, it->type, it->value, body});
    }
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
  Ctx ctx_;
  ValP goal_;
  std::vector<Step> steps_;
  // For a `prove` member: its class.
  const ast::ClassDecl *owner_ = nullptr;
  std::size_t uses_ = 0;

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
    ValP record = ctx_.env[0];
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

  // What is known: each variable and fact of the context with its type, then
  // the goal, as the notes of a diagnostic.
  std::vector<std::string> context() {
    std::vector<std::string> lines;
    if (ctx_.level() == 0) {
      lines.push_back("note: the context is empty");
    } else {
      lines.push_back("note: in this context:");
      for (std::size_t level = 0; level < ctx_.level(); level++) {
        lines.push_back("    " + ctx_.names[level] + ": " +
                        checker_.show(ctx_, ctx_.types[level]));
      }
    }
    lines.push_back("note: the goal is " + checker_.show(ctx_, goal_));
    return lines;
  }

  // The variable at `level`, as a term in the current context.
  TmP var(std::size_t level) const {
    return make(core::Var{ctx_.level() - 1 - level});
  }

  // `let name: type = term`, a new fact for the steps after it. The K-th
  // `use` is named `hK`.
  void bind(const TmP &term, const ValP &type, std::string name = "") {
    if (name.empty()) {
      name = "h" + std::to_string(++uses_);
    }
    ValP value = checker_.eval(ctx_, term);
    steps_.push_back(
        {name, checker_.normalizer().quote(ctx_.level(), type), term});
    ctx_ = ctx_.define(name, type, value);
  }

  // `use z3()`: the current goal, proved by z3 from the facts in context.
  void z3_step(const ast::Use &use) {
    const io::SourceLocation &loc = use.source_location;
    if (!use.args.empty()) {
      fail(loc, "`use z3()` takes no argument");
    }
    SmtResult result = smt_.prove(ctx_, goal_);
    std::string goal = checker_.show(ctx_, goal_);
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
    TmP goal_term = checker_.normalizer().quote(ctx_.level(), goal_);
    bind(make(core::Oracle{goal_term, result.cert}, loc), goal_);
  }

  void step(const ast::Use &use) {
    if (use.name == "z3") {
      z3_step(use);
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

    TmP head = used.kind == GlobalKind::Axiom
                   ? make(core::Axiom{use.name}, loc)
                   : make(core::Global{use.name}, loc);
    Typed fn = checker_.infer(ctx_, head);
    TmP term = fn.term;
    ValP type = fn.type;

    Elaborator elaborator(env_.names(), ctx_.names);
    if (owner_ != nullptr) {
      elaborator.enter_class(*owner_);
    }
    std::string call = use.name + "(";
    for (std::size_t i = 0; i < params; i++) {
      const auto *pi = type->as<val::Pi>();
      TmP arg = checker_.check(ctx_, elaborator.term(*use.args[i]), pi->domain);
      ValP value = checker_.eval(ctx_, arg);
      call += (i == 0 ? "" : ", ") + checker_.show(ctx_, value);
      term = make(core::App{term, arg});
      type = checker_.normalizer().apply(pi->codomain, value);
    }
    call += ")";

    for (std::size_t i = 0; i < precondition_count(*used.lemma); i++) {
      const auto *pi = type->as<val::Pi>();
      TmP proof = checker_.prove(ctx_, pi->domain);
      if (proof == nullptr) {
        fail(loc, "missing precondition " + checker_.show(ctx_, pi->domain) +
                      " for " + call);
      }
      term = make(core::App{term, proof});
      type =
          checker_.normalizer().apply(pi->codomain, checker_.eval(ctx_, proof));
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
