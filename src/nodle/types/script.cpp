#include "nodle/types/script.hpp"

#include <algorithm>
#include <cstddef>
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

// The first `use name(...)` of the proof of `lemma`, or null if none.
const ast::Use *find_use(const ast::LemmaDecl &lemma, const std::string &name) {
  const ast::Prove *prove = prove_clause(lemma);
  if (prove == nullptr) {
    return nullptr;
  }
  auto it = std::find_if(prove->proof.begin(), prove->proof.end(),
                         [&](const auto &use) { return use->name == name; });
  return it == prove->proof.end() ? nullptr : it->get();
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

class ScriptBuilder {
public:
  ScriptBuilder(const Environment &env, const Globals &globals, Smt &smt)
      : env_(env), globals_(globals), smt_(smt), checker_(globals) {}

  TmP build(const GlobalEntry &entry) {
    const ast::LemmaDecl &lemma = *entry.lemma;
    const TmP &statement = globals_.at(entry.name).type;

    // The parameters and the hypotheses, as the binders of the proof term.
    std::vector<std::pair<std::string, TmP>> binders;
    TmP type = statement;
    goal_ = checker_.eval(ctx_, statement);
    std::size_t arity = lemma.params.size() + precondition_count(lemma);
    for (std::size_t i = 0; i < arity; i++) {
      const auto *pi = type->as<core::Pi>();
      const auto *pi_value = goal_->as<val::Pi>();
      binders.emplace_back(pi->name, pi->domain);
      type = pi->codomain;
      ctx_ = ctx_.bind(pi_value->name, pi_value->domain);
      goal_ = checker_.normalizer().apply(pi_value->codomain, ctx_.env.back());
    }

    const ast::Prove &prove = *prove_clause(lemma);
    for (const auto &use : prove.proof) {
      step(*use);
    }
    TmP body = checker_.prove(ctx_, goal_);
    if (body == nullptr) {
      fail(prove.goal->source_location,
           "goal not established: " + checker_.show(ctx_, goal_));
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
  Smt &smt_;
  Checker checker_;
  Ctx ctx_;
  ValP goal_;
  std::vector<Step> steps_;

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

  // `let hK: type = term`, a new fact for the steps after it.
  void bind(const TmP &term, const ValP &type) {
    std::string name = "h" + std::to_string(steps_.size() + 1);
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
      if (entries[i].lemma != nullptr && state_[i] == State::New) {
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
    if (const ast::Prove *prove = prove_clause(*env_.globals()[node].lemma)) {
      for (const auto &use : prove->proof) {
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

CheckedGlobal prove_lemma(const GlobalEntry &entry, const Environment &env,
                          const Globals &globals, Smt &smt) {
  TmP value = ScriptBuilder(env, globals, smt).build(entry);
  // The kernel replays each `Oracle` from the hypotheses it lists.
  Tactics tactics;
  tactics.verify = [&smt](const Ctx &ctx, const ValP &goal,
                          const Certificate *cert) {
    return cert != nullptr &&
           smt.prove(ctx, goal, cert).status == SmtResult::Status::Proved;
  };
  return Checker(globals, std::move(tactics))
      .definition(globals.at(entry.name).type, value);
}

std::size_t ProofStats::z3_proofs(const io::SourceFile &file) const {
  auto it = z3_proofs_by_file.find(&file);
  return it == z3_proofs_by_file.end() ? 0 : it->second;
}

ProofStats check_proofs(const Environment &env, Globals &globals,
                        Diagnostics &diagnostics, unsigned rlimit) {
  ProofStats stats;
  Normalizer norm(globals);
  Smt smt(norm, rlimit);
  std::vector<bool> circular = ProofCycles(env, diagnostics).run();
  const auto &entries = env.globals();
  for (std::size_t i = 0; i < entries.size(); i++) {
    const GlobalEntry &entry = entries[i];
    auto it = globals.find(entry.name);
    // An axiom has no proof; a `use axiom()` elsewhere is reported by the
    // environment.
    if (entry.kind != GlobalKind::Lemma || entry.lemma == nullptr ||
        it == globals.end() || circular[i] ||
        find_use(*entry.lemma, "axiom") != nullptr ||
        prove_clause(*entry.lemma) == nullptr) {
      continue;
    }
    try {
      norm.refuel();
      TmP value = prove_lemma(entry, env, globals, smt).value;
      it->second.value = value;
      it->second.transparent = false;
      for (const TmP &sub : subterms(value)) {
        if (sub->as<core::Oracle>() != nullptr) {
          stats.z3_proofs_by_file[entry.location.file().get()]++;
        }
      }
    } catch (const KernelError &err) {
      diagnostics.error(err.location.value_or(entry.location), err.what());
    } catch (const ElabError &err) {
      diagnostics.error(err.location, err.what());
    }
  }
  return stats;
}

} // namespace nodle::types
