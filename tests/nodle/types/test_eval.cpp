#include <gtest/gtest.h>

#include <climits>
#include <random>
#include <string>
#include <vector>

#include "nodle/types/eval.hpp"
#include "nodle/types/term.hpp"
#include "nodle/types/value.hpp"

using namespace nodle::types;

namespace {

// ==== Term builders ====

TmP var(std::size_t index) { return make(core::Var{index}); }
TmP global(std::string name) { return make(core::Global{std::move(name)}); }
TmP lit(long long n) { return make(core::IntLit{n}); }
TmP boolean(bool b) { return make(core::BoolLit{b}); }
TmP int_type() { return make(core::Int{}); }
TmP nat_type() { return make(core::Nat{}); }
TmP lam(std::string name, TmP domain, TmP body) {
  return make(core::Lam{std::move(name), std::move(domain), std::move(body)});
}
TmP pi(std::string name, TmP domain, TmP codomain) {
  return make(
      core::Pi{std::move(name), std::move(domain), std::move(codomain)});
}
TmP app(TmP fn, TmP arg) {
  return make(core::App{std::move(fn), std::move(arg)});
}
TmP arith(IntOp op, TmP a, TmP b) {
  return make(core::IntArith{op, std::move(a), std::move(b)});
}
TmP add(TmP a, TmP b) { return arith(IntOp::Add, std::move(a), std::move(b)); }
TmP zero() { return make(core::Zero{}); }
TmP succ(TmP n) { return make(core::Succ{std::move(n)}); }
TmP nat(int n) { return n == 0 ? zero() : succ(nat(n - 1)); }
TmP eq(TmP a, TmP b) {
  return make(core::Eq{int_type(), std::move(a), std::move(b)});
}

class Eval : public ::testing::Test {
protected:
  Globals globals_;

  ValP eval(const TmP &t, const Env &env = {}) {
    return Normalizer(globals_).eval(env, t);
  }
  // The normal form of `t`, printed with `names` for its free variables.
  std::string normal(const TmP &t, std::vector<std::string> names = {}) {
    Env env;
    for (std::size_t i = 0; i < names.size(); i++) {
      env.push_back(variable(i));
    }
    return to_string(Normalizer(globals_).normalize(env, t), names);
  }
  bool convertible(const TmP &a, const TmP &b, std::size_t free = 0) {
    Normalizer norm(globals_);
    Env env;
    for (std::size_t i = 0; i < free; i++) {
      env.push_back(variable(i));
    }
    return norm.conv(free, norm.eval(env, a), norm.eval(env, b));
  }
};

} // namespace

// ==== The tests of the plan ====

TEST_F(Eval, BetaAndArithmetic) {
  EXPECT_TRUE(convertible(app(lam("x", int_type(), var(0)), lit(3)), lit(3)));
  EXPECT_TRUE(convertible(add(lit(2), lit(3)), lit(5)));
  EXPECT_FALSE(convertible(add(lit(2), lit(3)), lit(6)));
}

TEST_F(Eval, RingLawsAreNotDefinitional) {
  // x + 0 is not x
  EXPECT_FALSE(convertible(add(var(0), lit(0)), var(0), 1));
  EXPECT_EQ(normal(add(var(0), lit(0)), {"x"}), "(x + 0)");
}

TEST_F(Eval, NatRecComputes) {
  // NatRec (fun _ => int) 10 (fun n acc => acc + 1) (succ (succ zero)) = 12
  TmP motive = lam("n", nat_type(), int_type());
  TmP step = lam("n", nat_type(), lam("acc", int_type(), add(var(0), lit(1))));
  TmP rec = make(core::NatRec{motive, lit(10), step, nat(2)});
  EXPECT_TRUE(convertible(rec, lit(12)));
}

TEST_F(Eval, NatRecSeesThePredecessor) {
  // Doubles: NatRec _ zero (fun n acc => succ (succ acc)) 3 = 6
  TmP motive = lam("n", nat_type(), nat_type());
  TmP step = lam("n", nat_type(), lam("acc", nat_type(), succ(succ(var(0)))));
  EXPECT_TRUE(
      convertible(make(core::NatRec{motive, zero(), step, nat(3)}), nat(6)));
}

TEST_F(Eval, JOnReflIsTheBaseCase) {
  TmP motive = lam("b", int_type(), lam("p", eq(lit(1), var(0)), int_type()));
  TmP j = make(core::J{int_type(), lit(1), motive, lit(42), lit(1),
                       make(core::Refl{lit(1)})});
  EXPECT_TRUE(convertible(j, lit(42)));
}

TEST_F(Eval, PiTypesDifferingInNamesAreConvertible) {
  TmP a = pi("x", int_type(), eq(var(0), var(0)));
  TmP b = pi("y", int_type(), eq(var(0), var(0)));
  EXPECT_TRUE(convertible(a, b));
  EXPECT_FALSE(convertible(a, pi("x", int_type(), eq(var(0), lit(0)))));
}

TEST_F(Eval, TransparentGlobalsUnfoldAndOpaqueOnesDoNot) {
  globals_["three"] = {int_type(), lit(3), true};
  globals_["secret"] = {int_type(), lit(3), false};
  globals_["Point"] = {make(core::Universe{}), nullptr, true};

  EXPECT_TRUE(convertible(global("three"), lit(3)));
  EXPECT_FALSE(convertible(global("secret"), lit(3)));
  EXPECT_TRUE(convertible(global("secret"), global("secret")));
  EXPECT_FALSE(convertible(global("secret"), global("Point")));
  EXPECT_EQ(normal(add(global("three"), global("secret"))), "(3 + secret)");
}

TEST_F(Eval, LoopingDefinitionRunsOutOfFuel) {
  // loop = fun (x: int) => loop(x)
  globals_["loop"] = {pi("x", int_type(), int_type()),
                      lam("x", int_type(), app(global("loop"), var(0))), true};
  Normalizer norm(globals_, 100);
  try {
    norm.eval({}, app(global("loop"), lit(1)));
    FAIL() << "expected a KernelError";
  } catch (const KernelError &err) {
    EXPECT_EQ(std::string(err.what()),
              "conversion fuel exhausted while unfolding `loop`");
  }
  EXPECT_EQ(norm.fuel(), 0u);

  // self = self
  globals_["self"] = {int_type(), global("self"), true};
  EXPECT_THROW(Normalizer(globals_, 100).eval({}, global("self")), KernelError);
}

TEST_F(Eval, DeepRecursionFailsBeforeTheStackOverflows) {
  // With the default fuel, the nesting limit is reached first.
  globals_["loop"] = {pi("x", int_type(), int_type()),
                      lam("x", int_type(), app(global("loop"), var(0))), true};
  Normalizer norm(globals_);
  try {
    norm.eval({}, app(global("loop"), lit(1)));
    FAIL() << "expected a KernelError";
  } catch (const KernelError &err) {
    EXPECT_EQ(std::string(err.what()), "evaluation nests too deeply");
  }
  // The depth is restored, so the normalizer can go on.
  EXPECT_EQ(to_string(norm.normalize({}, add(lit(1), lit(2)))), "3");
}

TEST_F(Eval, EachUnfoldingCostsFuel) {
  globals_["one"] = {int_type(), lit(1), true};
  Normalizer norm(globals_, 10);
  norm.eval({}, add(global("one"), global("one")));
  EXPECT_EQ(norm.fuel(), 8u);
}

// ==== Other computation rules ====

TEST_F(Eval, LetBindsItsValue) {
  // let x = 2 in let y = x + 1 in x * y
  TmP t = make(core::Let{"x", int_type(), lit(2),
                         make(core::Let{"y", int_type(), add(var(0), lit(1)),
                                        arith(IntOp::Mul, var(1), var(0))})});
  EXPECT_EQ(normal(t), "6");
}

TEST_F(Eval, DivisionByZeroAndOverflowStayStuck) {
  EXPECT_EQ(normal(arith(IntOp::Div, lit(7), lit(-2))), "-3");
  EXPECT_EQ(normal(arith(IntOp::Mod, lit(-7), lit(2))), "-1");
  EXPECT_EQ(normal(arith(IntOp::Div, lit(1), lit(0))), "(1 / 0)");
  EXPECT_EQ(normal(add(lit(LLONG_MAX), lit(1))),
            "(" + std::to_string(LLONG_MAX) + " + 1)");
}

TEST_F(Eval, IfTakesOnlyOneBranch) {
  // The other branch would fail: it applies a number.
  TmP bad = app(lit(1), lit(2));
  TmP test = make(core::IntTest{Cmp::Lt, lit(1), lit(2)});
  EXPECT_EQ(normal(make(core::If{test, lit(10), bad})), "10");
  EXPECT_EQ(normal(make(core::If{boolean(false), bad, lit(20)})), "20");
}

TEST_F(Eval, IfOnAVariableIsStuck) {
  TmP t = make(core::If{var(0), lit(1), lit(2)});
  EXPECT_EQ(normal(t, {"b"}), "(if b then 1 else 2)");
}

TEST_F(Eval, PairsAndProjections) {
  TmP pair = make(core::Pair{lit(1), make(core::Pair{lit(2), lit(3)})});
  EXPECT_EQ(normal(make(core::Fst{make(core::Snd{pair})})), "2");
  EXPECT_EQ(normal(make(core::Snd{var(0)}), {"p"}), "Snd(p)");
}

TEST_F(Eval, ToIntCountsSuccessors) {
  EXPECT_EQ(normal(make(core::ToInt{nat(3)})), "3");
  EXPECT_EQ(normal(make(core::ToInt{succ(var(0))}), {"n"}), "(toInt(n) + 1)");
}

TEST_F(Eval, StuckEliminationsQuoteBack) {
  TmP motive = lam("n", nat_type(), int_type());
  TmP step = lam("n", nat_type(), lam("acc", int_type(), var(0)));
  TmP rec = make(core::NatRec{motive, lit(0), step, var(0)});
  EXPECT_EQ(normal(rec, {"n"}),
            "NatRec((fun (n': Nat) => int), 0, (fun (n': Nat) => (fun (acc: "
            "int) => acc)), n)");

  TmP j = make(core::J{int_type(), lit(1), lit(0), lit(5), lit(1), var(0)});
  EXPECT_EQ(normal(j, {"p"}), "J(int, 1, 0, 5, 1, p)");
}

TEST_F(Eval, ClosuresKeepTheirEnvironment) {
  // (fun x => fun y => x - y) 10 3 = 7
  TmP minus = lam("x", int_type(),
                  lam("y", int_type(), arith(IntOp::Sub, var(1), var(0))));
  EXPECT_EQ(normal(app(app(minus, lit(10)), lit(3))), "7");

  // Under a binder, the free variable keeps its meaning.
  TmP partial = app(minus, var(0));
  EXPECT_EQ(normal(partial, {"a"}), "(fun (y: int) => (a - y))");
}

TEST_F(Eval, NeutralsCompareHeadsAndSpines) {
  globals_["f"] = {pi("x", int_type(), int_type()), nullptr, true};
  EXPECT_TRUE(convertible(app(global("f"), add(lit(1), lit(1))),
                          app(global("f"), lit(2))));
  EXPECT_FALSE(convertible(app(global("f"), lit(1)), app(global("f"), lit(2))));
  EXPECT_FALSE(convertible(var(0), var(1), 2));
  EXPECT_FALSE(
      convertible(make(core::Fst{var(0)}), make(core::Snd{var(0)}), 1));
}

TEST_F(Eval, LambdasCompareTheirBodies) {
  TmP id_int = lam("x", int_type(), var(0));
  TmP id_named = lam("y", int_type(), var(0));
  TmP constant = lam("x", int_type(), lit(0));
  EXPECT_TRUE(convertible(id_int, id_named));
  EXPECT_FALSE(convertible(id_int, constant));
}

TEST_F(Eval, SurfaceFormsAreRejected) {
  TmP cmp = make(core::CmpS{Cmp::Le, lit(1), lit(2)});
  EXPECT_THROW(eval(cmp), KernelError);
}

TEST_F(Eval, IllTypedTermsAreRejected) {
  EXPECT_THROW(eval(app(lit(1), lit(2))), KernelError);
  EXPECT_THROW(eval(make(core::Fst{lit(1)})), KernelError);
  EXPECT_THROW(eval(var(0)), KernelError);
}

// ==== eval (quote (eval t)) is eval t ====

namespace {

// Random well-typed terms of type int, bool and Nat, with free int variables.
class RandomTerms {
public:
  explicit RandomTerms(unsigned seed) : rng_(seed) {}

  // Each entry of `scope` is the type of a variable: 'i', 'b' or 'n'.
  TmP integer(int depth, std::string scope) {
    switch (depth <= 0 ? pick(2) : pick(10)) {
    case 0:
      return lit(pick(11) - 5);
    case 1:
      if (auto v = variable('i', scope)) {
        return v;
      }
      return lit(pick(3));
    case 2: {
      static const IntOp ops[] = {IntOp::Add, IntOp::Sub, IntOp::Mul,
                                  IntOp::Div, IntOp::Mod};
      return arith(ops[pick(5)], integer(depth - 1, scope),
                   integer(depth - 1, scope));
    }
    case 3:
      return make(core::If{boolean_term(depth - 1, scope),
                           integer(depth - 1, scope),
                           integer(depth - 1, scope)});
    case 4:
      return make(core::Let{"x", int_type(), integer(depth - 1, scope),
                            integer(depth - 1, scope + "i")});
    case 5:
      return app(lam("y", int_type(), integer(depth - 1, scope + "i")),
                 integer(depth - 1, scope));
    case 6:
      return make(core::Fst{make(
          core::Pair{integer(depth - 1, scope), integer(depth - 1, scope)})});
    case 7:
      return make(core::Snd{make(core::Pair{boolean_term(depth - 1, scope),
                                            integer(depth - 1, scope)})});
    case 8:
      return make(core::ToInt{natural(depth - 1, scope)});
    default: {
      TmP motive = lam("n", nat_type(), int_type());
      TmP step = lam("n", nat_type(),
                     lam("acc", int_type(), integer(depth - 1, scope + "ni")));
      return make(core::NatRec{motive, integer(depth - 1, scope), step,
                               natural(depth - 1, scope)});
    }
    }
  }

  TmP boolean_term(int depth, const std::string &scope) {
    switch (depth <= 0 ? pick(2) : pick(4)) {
    case 0:
      return boolean(pick(2) == 1);
    case 1:
      if (auto v = variable('b', scope)) {
        return v;
      }
      return boolean(true);
    case 2: {
      static const Cmp ops[] = {Cmp::Eq, Cmp::Le, Cmp::Lt};
      return make(core::IntTest{ops[pick(3)], integer(depth - 1, scope),
                                integer(depth - 1, scope)});
    }
    default:
      return make(core::If{boolean_term(depth - 1, scope),
                           boolean_term(depth - 1, scope),
                           boolean_term(depth - 1, scope)});
    }
  }

  TmP natural(int depth, const std::string &scope) {
    switch (depth <= 0 ? 0 : pick(3)) {
    case 0:
      return nat(pick(4));
    case 1:
      if (auto v = variable('n', scope)) {
        return v;
      }
      return zero();
    default:
      return succ(natural(depth - 1, scope));
    }
  }

private:
  std::mt19937 rng_;

  int pick(int n) { return std::uniform_int_distribution<int>(0, n - 1)(rng_); }

  // A random variable of type `kind`, or null if there is none.
  TmP variable(char kind, const std::string &scope) {
    std::vector<std::size_t> indices;
    for (std::size_t i = 0; i < scope.size(); i++) {
      if (scope[scope.size() - 1 - i] == kind) {
        indices.push_back(i);
      }
    }
    if (indices.empty()) {
      return nullptr;
    }
    return var(indices[pick(static_cast<int>(indices.size()))]);
  }
};

} // namespace

TEST_F(Eval, QuoteIsANormalForm) {
  RandomTerms random(462);
  for (int i = 0; i < 500; i++) {
    // Closed terms, and terms under a lambda so that some stay stuck.
    TmP t = i % 2 == 0 ? random.integer(5, "")
                       : lam("a", int_type(), random.integer(5, "i"));
    SCOPED_TRACE(to_string(t));

    Normalizer norm(globals_);
    ValP value = norm.eval({}, t);
    TmP normal_form = norm.quote(0, value);
    ValP again = norm.eval({}, normal_form);
    EXPECT_TRUE(norm.conv(0, value, again));
    EXPECT_TRUE(same_term(norm.quote(0, again), normal_form));
  }
}
