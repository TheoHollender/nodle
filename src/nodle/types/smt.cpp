#include "nodle/types/smt.hpp"

#include <z3++.h>

#include <algorithm>
#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "nodle/types/term.hpp"

namespace nodle::types {

namespace {

// A term that z3 cannot express.
struct Untranslatable {};

/**
 * Translates quoted terms over a context to z3, for one query. `depth` is the
 * number of binders between the context and the term: a variable bound by one
 * of them is untranslatable.
 */
class Translator {
public:
  Translator(z3::context &c, const Ctx &ctx) : c_(c), ctx_(ctx) {
    for (std::size_t l = 0; l < ctx.level(); l++) {
      names_.push_back(ctx.names[l] + "@" + std::to_string(l));
    }
  }

  z3::expr prop(const TmP &t, std::size_t depth) {
    if (const auto *n = t->as<core::Eq>()) {
      if (n->type->as<core::Int>() != nullptr) {
        return integer(n->lhs, depth) == integer(n->rhs, depth);
      }
      if (n->type->as<core::Bool>() != nullptr) {
        return boolean(n->lhs, depth) == boolean(n->rhs, depth);
      }
    } else if (const auto *n = t->as<core::Le>()) {
      return integer(n->lhs, depth) <= integer(n->rhs, depth);
    } else if (const auto *n = t->as<core::Lt>()) {
      return integer(n->lhs, depth) < integer(n->rhs, depth);
    } else if (const auto *n = t->as<core::And>()) {
      return prop(n->lhs, depth) && prop(n->rhs, depth);
    } else if (const auto *n = t->as<core::Pi>();
               n != nullptr && !mentions(n->codomain, 0)) {
      return z3::implies(prop(n->domain, depth), prop(n->codomain, depth + 1));
    }
    throw Untranslatable{};
  }

  // The values of the variables of the context in `model`, outermost first.
  std::string counterexample(const z3::model &model) const {
    std::string result;
    for (const auto &[level, var] : vars_) {
      z3::expr value = model.eval(var, true);
      std::string shown;
      std::int64_t number = 0;
      if (value.is_numeral_i64(number)) {
        shown = std::to_string(number);
      } else if (value.is_true() || value.is_false()) {
        shown = value.is_true() ? "true" : "false";
      } else {
        shown = value.to_string();
      }
      result +=
          (result.empty() ? "" : ", ") + ctx_.names[level] + " = " + shown;
    }
    return result;
  }

private:
  z3::context &c_;
  const Ctx &ctx_;
  // The names of the variables of the context, unique.
  std::vector<std::string> names_;
  std::map<std::size_t, z3::expr> vars_;
  std::map<std::string, z3::expr> opaque_;

  z3::expr integer(const TmP &t, std::size_t depth) {
    if (const auto *n = t->as<core::IntLit>()) {
      return c_.int_val(static_cast<std::int64_t>(n->value));
    }
    if (const auto *n = t->as<core::Var>()) {
      return var(level(n->index, depth), true);
    }
    if (const auto *n = t->as<core::IntArith>()) {
      z3::expr a = integer(n->lhs, depth);
      z3::expr b = integer(n->rhs, depth);
      switch (n->op) {
      case IntOp::Add:
        return a + b;
      case IntOp::Sub:
        return a - b;
      case IntOp::Mul:
        return a * b;
      case IntOp::Div:
        return quotient(a, b);
      case IntOp::Mod:
        return a - b * quotient(a, b);
      }
    }
    if (const auto *n = t->as<core::If>()) {
      return z3::ite(boolean(n->cond, depth), integer(n->then_branch, depth),
                     integer(n->else_branch, depth));
    }
    return opaque(t, depth, true);
  }

  z3::expr boolean(const TmP &t, std::size_t depth) {
    if (const auto *n = t->as<core::BoolLit>()) {
      return c_.bool_val(n->value);
    }
    if (const auto *n = t->as<core::Var>()) {
      return var(level(n->index, depth), false);
    }
    if (const auto *n = t->as<core::IntTest>()) {
      z3::expr a = integer(n->lhs, depth);
      z3::expr b = integer(n->rhs, depth);
      switch (n->op) {
      case Cmp::Eq:
        return a == b;
      case Cmp::Le:
        return a <= b;
      case Cmp::Lt:
        return a < b;
      }
    }
    if (const auto *n = t->as<core::If>()) {
      return z3::ite(boolean(n->cond, depth), boolean(n->then_branch, depth),
                     boolean(n->else_branch, depth));
    }
    return opaque(t, depth, false);
  }

  // `a / b` rounded toward zero, as in C++; z3's `div` rounds down for a
  // positive divisor. By zero it is unspecified, as C++ is undefined there.
  static z3::expr quotient(const z3::expr &a, const z3::expr &b) {
    z3::expr abs_a = z3::ite(a >= 0, a, -a);
    z3::expr abs_b = z3::ite(b >= 0, b, -b);
    z3::expr q = abs_a / abs_b;
    return z3::ite((a >= 0) == (b >= 0), q, -q);
  }

  std::size_t level(std::size_t index, std::size_t depth) const {
    if (index < depth) {
      throw Untranslatable{};
    }
    return ctx_.level() - 1 - (index - depth);
  }

  z3::expr var(std::size_t level, bool is_int) {
    auto it = vars_.find(level);
    if (it == vars_.end()) {
      const char *name = names_[level].c_str();
      it =
          vars_
              .emplace(level, is_int ? c_.int_const(name) : c_.bool_const(name))
              .first;
    }
    return it->second;
  }

  // One constant per normal form: two terms with the same normal form have
  // the same value.
  z3::expr opaque(const TmP &t, std::size_t depth, bool is_int) {
    for (std::size_t i = 0; i < depth; i++) {
      if (mentions(t, i)) {
        throw Untranslatable{};
      }
    }
    std::vector<std::string> scope = names_;
    scope.resize(names_.size() + depth, "_");
    std::string key = (is_int ? "int " : "bool ") + to_string(t, scope);
    auto it = opaque_.find(key);
    if (it == opaque_.end()) {
      std::string name = "opaque!" + std::to_string(opaque_.size());
      it = opaque_
               .emplace(key, is_int ? c_.int_const(name.c_str())
                                    : c_.bool_const(name.c_str()))
               .first;
    }
    return it->second;
  }
};

} // namespace

struct Smt::Impl {
  Normalizer &norm;
  unsigned rlimit;
  z3::context context;
  std::unordered_map<std::string, SmtResult> cache;

  Impl(Normalizer &norm, unsigned rlimit) : norm(norm), rlimit(rlimit) {}

  // The facts that the hypothesis `value : type` at `level` gives: itself if
  // it translates, else those of its parts if it is a pair.
  void collect(Translator &translator, const Ctx &ctx, std::size_t level,
               const ValP &value, const ValP &type,
               std::vector<std::pair<std::size_t, z3::expr>> &facts) {
    if (const auto *sigma = type->as<val::Sigma>()) {
      ValP first = norm.fst(value);
      collect(translator, ctx, level, first, sigma->fst_type, facts);
      collect(translator, ctx, level, norm.snd(value),
              norm.apply(sigma->snd_type, first), facts);
      return;
    }
    if (const auto *con = type->as<val::Con>();
        con != nullptr && con->ctor == Ctor::And) {
      collect(translator, ctx, level, norm.fst(value), con->args[0], facts);
      collect(translator, ctx, level, norm.snd(value), con->args[1], facts);
      return;
    }
    try {
      facts.emplace_back(level,
                         translator.prop(norm.quote(ctx.level(), type), 0));
    } catch (const Untranslatable &) {
    }
  }
};

Smt::Smt(Normalizer &norm, unsigned rlimit)
    : impl_(std::make_unique<Impl>(norm, rlimit)) {}

Smt::~Smt() = default;

SmtResult Smt::prove(const Ctx &ctx, const ValP &goal,
                     const Certificate *only) {
  using Status = SmtResult::Status;
  z3::context &c = impl_->context;
  Translator translator(c, ctx);

  std::vector<std::pair<std::size_t, z3::expr>> facts;
  for (std::size_t level = 0; level < ctx.level(); level++) {
    if (only != nullptr &&
        std::find(only->hypotheses.begin(), only->hypotheses.end(), level) ==
            only->hypotheses.end()) {
      continue;
    }
    impl_->collect(translator, ctx, level, ctx.env[level], ctx.types[level],
                   facts);
  }

  z3::expr target = c.bool_val(true);
  try {
    target = translator.prop(impl_->norm.quote(ctx.level(), goal), 0);
  } catch (const Untranslatable &) {
    return {Status::Unknown, nullptr, "z3 cannot express the goal"};
  }

  std::string key;
  for (const auto &[level, fact] : facts) {
    key += std::to_string(level) + ": " + fact.to_string() + "\n";
  }
  key += "|- " + target.to_string();
  if (auto it = impl_->cache.find(key); it != impl_->cache.end()) {
    return it->second;
  }

  SmtResult result;
  try {
    z3::solver solver(c);
    z3::params params(c);
    params.set("rlimit", impl_->rlimit);
    solver.set(params);
    for (std::size_t k = 0; k < facts.size(); k++) {
      solver.add(facts[k].second, ("h" + std::to_string(k)).c_str());
    }
    solver.add(!target);

    switch (solver.check()) {
    case z3::unsat: {
      auto cert = std::make_shared<Certificate>();
      z3::expr_vector core = solver.unsat_core();
      for (unsigned i = 0; i < core.size(); i++) {
        std::size_t k = std::stoul(core[i].decl().name().str().substr(1));
        cert->hypotheses.push_back(facts[k].first);
      }
      std::sort(cert->hypotheses.begin(), cert->hypotheses.end());
      cert->hypotheses.erase(
          std::unique(cert->hypotheses.begin(), cert->hypotheses.end()),
          cert->hypotheses.end());
      result = {Status::Proved, std::move(cert), ""};
      break;
    }
    case z3::sat:
      result = {Status::Refuted, nullptr,
                translator.counterexample(solver.get_model())};
      break;
    case z3::unknown:
      result = {Status::Unknown, nullptr, solver.reason_unknown()};
      break;
    }
  } catch (const z3::exception &err) {
    result = {Status::Unknown, nullptr, err.msg()};
  }
  impl_->cache.emplace(std::move(key), result);
  return result;
}

} // namespace nodle::types
