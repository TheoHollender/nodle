#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "nodle/io/file.hpp"
#include "nodle/io/location.hpp"
#include "nodle/types/check.hpp"
#include "nodle/types/smt.hpp"
#include "nodle/types/term.hpp"

#include "builders.hpp"

using namespace nodle::types;
using namespace nodle::types::build;

namespace {

class Check : public ::testing::Test {
protected:
  Globals globals_;
  Tactics tactics_;
  Ctx ctx_;

  Checker checker() { return Checker(globals_, tactics_); }

  // Adds `name: type` to the context, `type` being a term in that context.
  void bind(std::string name, const TmP &type) {
    Checker c = checker();
    ctx_ = ctx_.bind(std::move(name), c.eval(ctx_, c.check_type(ctx_, type)));
  }

  // The inferred type of `t`, printed.
  std::string type_of(const TmP &t) {
    Checker c = checker();
    return c.show(ctx_, c.infer(ctx_, t).type);
  }
  // `t` inferred and elaborated, printed.
  std::string inferred(const TmP &t) {
    return to_string(checker().infer(ctx_, t).term, ctx_.names);
  }
  // `t` checked against `type` and elaborated, printed.
  std::string checked(const TmP &t, const TmP &type) {
    Checker c = checker();
    ValP expected = c.eval(ctx_, c.check_type(ctx_, type));
    return to_string(c.check(ctx_, t, expected), ctx_.names);
  }

  // The message of the TypeError that `f` throws.
  template <typename F> std::string error(F f) {
    try {
      f();
    } catch (const TypeError &err) {
      return err.what();
    }
    return "<no error>";
  }
  std::string infer_error(const TmP &t) {
    return error([&] { type_of(t); });
  }
  std::string check_error(const TmP &t, const TmP &type) {
    return error([&] { checked(t, type); });
  }
};

} // namespace

// ==== One rule per row of the plan ====

TEST_F(Check, VariablesGlobalsAndAxioms) {
  bind("x", int_type());
  EXPECT_EQ(type_of(var(0)), "int");

  globals_["inc"] = {pi("x", int_type(), int_type()),
                     lam("x", int_type(), add(var(0), lit(1)))};
  EXPECT_EQ(type_of(global("inc")), "(int -> int)");

  globals_["Positive"] = {le(lit(0), lit(1)), nullptr, false};
  EXPECT_EQ(type_of(make(core::Axiom{"Positive"})), "Le(0, 1)");

  EXPECT_EQ(infer_error(global("missing")), "unknown global `missing`");
}

TEST_F(Check, TypeAndPi) {
  EXPECT_EQ(type_of(type()), "Type");
  EXPECT_EQ(type_of(pi("x", int_type(), eq(var(0), var(0)))), "Type");
}

TEST_F(Check, LambdaChecksAgainstAPi) {
  TmP inc = lam("x", int_type(), add(var(0), lit(1)));
  EXPECT_EQ(checked(inc, pi("x", int_type(), int_type())),
            "(fun (x: int) => (x + 1))");
  EXPECT_EQ(type_of(inc), "(int -> int)");
}

TEST_F(Check, ApplicationSubstitutesTheArgument) {
  // Vec : Nat -> Type, zeros : Π(n: Nat). Vec n
  globals_["Vec"] = {pi("n", nat_type(), type()), nullptr, false};
  globals_["zeros"] = {pi("n", nat_type(), app(global("Vec"), var(0))), nullptr,
                       false};
  EXPECT_EQ(type_of(app(global("zeros"), nat(2))), "Vec(succ(succ(zero)))");
}

TEST_F(Check, LetBindsTheValue) {
  // let x: int = 2 in (Refl(x) : 2 == x)
  TmP body = make(core::Ann{make(core::Refl{var(0)}), eq(lit(2), var(0))});
  EXPECT_EQ(type_of(make(core::Let{"x", int_type(), lit(2), body})),
            "Eq(int, 2, 2)");
}

TEST_F(Check, ArithmeticAndTests) {
  bind("x", int_type());
  EXPECT_EQ(type_of(make(core::Ann{lit(3), int_type()})), "int");
  EXPECT_EQ(type_of(arith(IntOp::Mul, var(0), lit(2))), "int");
  EXPECT_EQ(type_of(make(core::IntTest{Cmp::Lt, var(0), lit(2)})), "bool");
}

TEST_F(Check, ComparisonsFollowTheExpectedType) {
  bind("x", int_type());
  bind("y", int_type());
  TmP x = var(1), y = var(0);

  EXPECT_EQ(checked(cmp(Cmp::Le, x, y), type()), "Le(x, y)");
  EXPECT_EQ(checked(cmp(Cmp::Lt, x, y), type()), "Lt(x, y)");
  EXPECT_EQ(checked(cmp(Cmp::Eq, x, y), type()), "Eq(int, x, y)");
  EXPECT_EQ(checked(cmp(Cmp::Le, x, y), bool_type()), "BLe(x, y)");
  EXPECT_EQ(type_of(cmp(Cmp::Eq, x, y)), "bool");
  EXPECT_EQ(inferred(cmp(Cmp::Eq, x, y)), "BEq(x, y)");

  TmP both = make(core::AndS{cmp(Cmp::Le, x, y), cmp(Cmp::Lt, y, x)});
  EXPECT_EQ(checked(both, type()), "And(Le(x, y), Lt(y, x))");
  EXPECT_EQ(checked(both, bool_type()),
            "(if BLe(x, y) then BLt(y, x) else false)");
}

TEST_F(Check, IfBranchesHaveOneType) {
  bind("b", bool_type());
  EXPECT_EQ(type_of(make(core::If{var(0), lit(1), lit(2)})), "int");
  EXPECT_EQ(infer_error(make(core::If{var(0), lit(1), boolean(true)})),
            "expected int, got bool");
}

TEST_F(Check, NatAndNatRec) {
  bind("n", nat_type());
  EXPECT_EQ(type_of(succ(var(0))), "Nat");
  EXPECT_EQ(type_of(make(core::ToInt{var(0)})), "int");

  // NatRec (fun _ => int) 0 (fun k acc => acc + 1) n : int
  TmP motive = lam("m", nat_type(), int_type());
  TmP step = lam("k", nat_type(), lam("acc", int_type(), add(var(0), lit(1))));
  EXPECT_EQ(type_of(make(core::NatRec{motive, lit(0), step, var(0)})), "int");
}

TEST_F(Check, NatRecWithADependentMotive) {
  // Vec : Nat -> Type, nil : Vec zero, cons : Π(k: Nat). Vec k -> Vec (succ k)
  globals_["Vec"] = {pi("n", nat_type(), type()), nullptr, false};
  globals_["nil"] = {app(global("Vec"), zero()), nullptr, false};
  globals_["cons"] = {
      pi("k", nat_type(),
         pi("v", app(global("Vec"), var(0)), app(global("Vec"), succ(var(1))))),
      nullptr, false};
  TmP rec =
      make(core::NatRec{global("Vec"), global("nil"), global("cons"), nat(2)});
  EXPECT_EQ(type_of(rec), "Vec(succ(succ(zero)))");
}

TEST_F(Check, EqAndRefl) {
  EXPECT_EQ(type_of(eq(lit(1), lit(2))), "Type");
  EXPECT_EQ(checked(make(core::Refl{lit(5)}), eq(add(lit(2), lit(3)), lit(5))),
            "Refl(5)");
  EXPECT_EQ(type_of(make(core::Refl{lit(5)})), "Eq(int, 5, 5)");
}

TEST_F(Check, JRewritesWithAnEquality) {
  // From h: x == y and px: 0 <= x, J proves 0 <= y.
  bind("x", int_type());
  bind("y", int_type());
  bind("h", eq(var(1), var(0)));
  bind("px", le(lit(0), var(2)));
  TmP motive =
      lam("b", int_type(), lam("p", eq(var(4), var(0)), le(lit(0), var(1))));
  TmP j = make(core::J{int_type(), var(3), motive, var(0), var(2), var(1)});
  EXPECT_EQ(type_of(j), "Le(0, y)");
}

TEST_F(Check, LeLtAndAreTypes) {
  bind("x", int_type());
  EXPECT_EQ(type_of(le(var(0), lit(1))), "Type");
  EXPECT_EQ(type_of(make(
                core::And{le(var(0), lit(1)), make(core::Lt{var(0), lit(2)})})),
            "Type");
}

TEST_F(Check, SigmaPairsAndProjections) {
  // (3, Refl(3)) : Sigma n: int. n == 3
  TmP s = sigma("n", int_type(), eq(var(0), lit(3)));
  EXPECT_EQ(type_of(s), "Type");
  EXPECT_EQ(checked(pair(lit(3), make(core::Refl{lit(3)})), s),
            "Pair(3, Refl(3))");

  bind("p", sigma("x", int_type(), le(lit(0), var(0))));
  EXPECT_EQ(type_of(make(core::Fst{var(0)})), "int");
  EXPECT_EQ(type_of(make(core::Snd{var(0)})), "Le(0, Fst(p))");
}

TEST_F(Check, TuplesAndProjections) {
  // t: (int, bool, int), which is (length, values)
  bind("t", tuple_type({int_type(), bool_type(), int_type()}));
  auto proj = [](std::size_t k) { return make(core::ProjS{var(0), k}); };
  EXPECT_EQ(type_of(tuple_value({lit(1), boolean(true), lit(3)})),
            "And(Eq(int, 3, 3), And(int, And(bool, int)))");
  EXPECT_EQ(inferred(proj(0)), "Fst(Snd(t))");
  EXPECT_EQ(type_of(proj(0)), "int");
  EXPECT_EQ(inferred(proj(1)), "Fst(Snd(Snd(t)))");
  EXPECT_EQ(type_of(proj(1)), "bool");
  EXPECT_EQ(inferred(proj(2)), "Snd(Snd(Snd(t)))");
  EXPECT_EQ(type_of(proj(2)), "int");
  EXPECT_EQ(infer_error(proj(3)),
            "And(Eq(int, 3, 3), And(int, And(bool, int))) has no component 3");

  bind("n", int_type());
  EXPECT_EQ(infer_error(make(core::ProjS{var(0), 0})), "int is not a tuple");
}

TEST_F(Check, ATupleLiteralIsProjectedThroughItsValue) {
  TmP literal = tuple_value({lit(1), boolean(true), lit(3)});
  EXPECT_EQ(type_of(make(core::ProjS{literal, 1})), "bool");
  EXPECT_EQ(
      checker()
          .normalizer()
          .normalize({},
                     checker().infer(ctx_, make(core::ProjS{literal, 2})).term)
          ->as<core::IntLit>()
          ->value,
      3);
}

TEST_F(Check, ANestedTupleIsOneComponent) {
  // t: (int, (bool, int)): t.1 is the inner tuple, not its first value.
  TmP inner = tuple_type({bool_type(), int_type()});
  bind("t", tuple_type({int_type(), inner}));
  EXPECT_EQ(type_of(make(core::ProjS{var(0), 1})),
            "And(Eq(int, 2, 2), And(bool, int))");
  EXPECT_EQ(infer_error(make(core::ProjS{var(0), 2})),
            "And(Eq(int, 2, 2), And(int, And(Eq(int, 2, 2), And(bool, int)))) "
            "has no component 2");
  // (t.1).0 is the bool
  TmP inner_first = make(core::ProjS{make(core::ProjS{var(0), 1}), 0});
  EXPECT_EQ(type_of(inner_first), "bool");
}

TEST_F(Check, ARefinedComponentIsOneComponent) {
  // t: (int, {x: int | 0 <= x}): t.1 is the refinement, and there is no t.2.
  TmP refined = sigma("x", int_type(), le(lit(0), var(0)));
  bind("t", tuple_type({int_type(), refined}));
  EXPECT_EQ(type_of(make(core::ProjS{var(0), 1})),
            "(exists (x: int). Le(0, x))");
  EXPECT_EQ(infer_error(make(core::ProjS{var(0), 2})),
            "And(Eq(int, 2, 2), And(int, (exists (x: int). Le(0, x)))) has "
            "no component 2");
}

TEST_F(Check, APairThatIsNotATupleHasNoProjection) {
  // A plain And, or a length that does not match the values, is not a tuple.
  bind("p", make(core::And{int_type(), bool_type()}));
  EXPECT_EQ(infer_error(make(core::ProjS{var(0), 0})),
            "And(int, bool) is not a tuple");

  TmP three = lit(3);
  bind("q", make(core::And{make(core::Eq{int_type(), three, three}),
                           make(core::And{int_type(), int_type()})}));
  EXPECT_EQ(infer_error(make(core::ProjS{var(0), 0})),
            "And(Eq(int, 3, 3), And(int, int)) is not a tuple");
}

TEST_F(Check, FieldsOfAClass) {
  globals_["C"] = {type(), nullptr, false};
  globals_["C.x"] = {pi("self", global("C"), int_type()), nullptr, false};
  bind("c", global("C"));
  TmP field = make(core::FieldS{var(0), "x"});
  EXPECT_EQ(inferred(field), "C.x(c)");
  EXPECT_EQ(type_of(field), "int");
  EXPECT_EQ(infer_error(make(core::FieldS{var(0), "y"})), "C has no field y");

  bind("n", int_type());
  EXPECT_EQ(infer_error(make(core::FieldS{var(0), "x"})), "int has no field x");
}

TEST_F(Check, OracleNeedsAVerifier) {
  bind("y", int_type());
  auto cert = std::make_shared<const Certificate>();
  TmP oracle = make(core::Oracle{le(lit(0), var(0)), cert});
  EXPECT_EQ(infer_error(oracle), "the certificate does not prove Le(0, y)");
  tactics_.verify = [](const Ctx &, const ValP &, const Certificate *) {
    return true;
  };
  EXPECT_EQ(type_of(oracle), "Le(0, y)");
}

TEST_F(Check, AnOracleWithoutCertificateProvesATrueComparisonOfLiterals) {
  EXPECT_EQ(type_of(make(core::Oracle{le(lit(0), lit(1)), nullptr})),
            "Le(0, 1)");
  EXPECT_EQ(infer_error(make(core::Oracle{le(lit(1), lit(0)), nullptr})),
            "the certificate does not prove Le(1, 0)");
  bind("y", int_type());
  EXPECT_EQ(infer_error(make(core::Oracle{le(lit(0), var(0)), nullptr})),
            "the certificate does not prove Le(0, y)");
}

TEST_F(Check, ATrueComparisonOfLiteralsIsProved) {
  TmP natural = sigma("x", int_type(), le(lit(0), var(0)));
  EXPECT_EQ(checked(lit(5), natural), "Pair(5, Oracle(Le(0, 5)))");
}

TEST_F(Check, AConjunctionIsProvedPartByPart) {
  bind("y", int_type());
  bind("h", le(lit(0), var(0)));
  TmP both = sigma("x", int_type(),
                   make(core::And{le(lit(0), var(0)), le(lit(1), lit(2))}));
  EXPECT_EQ(checked(var(1), both), "Pair(y, Pair(h, Oracle(Le(1, 2))))");
}

// ==== Refinement coercions ====

TEST_F(Check, ARefinementIsUsedAsItsBaseType) {
  bind("x", sigma("x", int_type(), le(lit(0), var(0))));
  EXPECT_EQ(checked(add(var(0), lit(1)), int_type()), "(Fst(x) + 1)");
}

TEST_F(Check, ABaseValueIsPairedWithAHypothesis) {
  bind("y", int_type());
  bind("h", le(lit(0), var(0)));
  TmP natural = sigma("x", int_type(), le(lit(0), var(0)));
  EXPECT_EQ(checked(var(1), natural), "Pair(y, h)");
  EXPECT_EQ(check_error(lit(-1), natural),
            "expected (exists (x: int). Le(0, x)), could not prove Le(0, -1)");
}

TEST_F(Check, HypothesesAreSearchedInsideConjunctions) {
  bind("y", int_type());
  bind("h", make(core::And{le(lit(0), var(0)), le(var(0), lit(10))}));
  TmP small = sigma("x", int_type(), le(var(0), lit(10)));
  EXPECT_EQ(checked(var(1), small), "Pair(y, Snd(h))");
}

TEST_F(Check, ARefinementIsWeakenedThroughItsProof) {
  // x: {int | 0 <= x and x <= 10} used where {int | x <= 10} is expected.
  bind("x", sigma("x", int_type(),
                  make(core::And{le(lit(0), var(0)), le(var(0), lit(10))})));
  TmP small = sigma("x", int_type(), le(var(0), lit(10)));
  EXPECT_EQ(checked(var(0), small), "Pair(Fst(x), Snd(Snd(x)))");
}

TEST_F(Check, ACallToARefinedFunctionPassesAProof) {
  // f : Π(x: {int | 0 <= x}). int
  globals_["f"] = {
      pi("x", sigma("x", int_type(), le(lit(0), var(0))), int_type()), nullptr,
      false};
  bind("y", int_type());
  bind("h", le(lit(0), var(0)));
  EXPECT_EQ(checked(app(global("f"), var(1)), int_type()), "f(Pair(y, h))");
}

TEST_F(Check, AnEqualityBetweenConvertibleSidesIsRefl) {
  bind("y", int_type());
  TmP same = sigma("x", int_type(), eq(var(0), lit(3)));
  EXPECT_EQ(checked(add(lit(1), lit(2)), same), "Pair((1 + 2), Refl(3))");
}

TEST_F(Check, TheProveTacticIsTriedLast) {
  tactics_.prove = [](const Ctx &, const ValP &) {
    return make(core::Axiom{"trust"});
  };
  bind("y", int_type());
  TmP natural = sigma("x", int_type(), le(lit(0), var(0)));
  EXPECT_EQ(checked(var(0), natural), "Pair(y, trust)");
}

// ==== Declarations ====

TEST_F(Check, PropertyIsAFamilyOfTypes) {
  // property NonNegative(x: int): such that 0 <= x
  TmP property = lam("x", int_type(), cmp(Cmp::Le, lit(0), var(0)));
  CheckedGlobal def =
      checker().definition(pi("x", int_type(), type()), property);
  EXPECT_EQ(to_string(def.value), "(fun (x: int) => Le(0, x))");
}

TEST_F(Check, RefinedDefinitionUsesItsParameterAsAnInt) {
  // def pred(x: int) such that 0 < x: int = x - 1
  TmP param = sigma("x", int_type(), cmp(Cmp::Lt, lit(0), var(0)));
  CheckedGlobal def =
      checker().definition(pi("x", param, int_type()),
                           lam("x", param, arith(IntOp::Sub, var(0), lit(1))));
  EXPECT_EQ(to_string(def.type), "((exists (x: int). Lt(0, x)) -> int)");
  EXPECT_EQ(to_string(def.value),
            "(fun (x: (exists (x: int). Lt(0, x))) => (Fst(x) - 1))");
}

TEST_F(Check, EachDefinitionHasTheWholeFuel) {
  // Each definition unfolds `one` once: with one budget for the whole run,
  // the default fuel would run out before the last of them.
  globals_["one"] = {int_type(), lit(1), true};
  Checker c = checker();
  TmP type = eq(global("one"), lit(1));
  TmP proof = make(core::Refl{lit(1)});
  for (std::size_t i = 0; i < Normalizer::default_fuel + 10; i++) {
    c.definition(type, proof);
  }
  EXPECT_EQ(c.normalizer().fuel(), Normalizer::default_fuel - 1);
}

TEST_F(Check, ElaboratedTermsEvaluate) {
  // (fun (x: int) => if x < 3 then x else 3)(5)
  TmP body = make(core::If{cmp(Cmp::Lt, var(0), lit(3)), var(0), lit(3)});
  TmP t = app(lam("x", int_type(), body), lit(5));
  Checker c = checker();
  Typed result = c.infer(ctx_, t);
  EXPECT_EQ(to_string(c.normalizer().normalize({}, result.term)), "3");
}

// ==== Negative tests of the plan, one per message ====

TEST_F(Check, ArgumentOfTheWrongType) {
  globals_["inc"] = {pi("x", int_type(), int_type()), nullptr, false};
  EXPECT_EQ(infer_error(app(global("inc"), boolean(true))),
            "expected int, got bool");
}

TEST_F(Check, TooManyArguments) {
  globals_["inc"] = {pi("x", int_type(), int_type()), nullptr, false};
  EXPECT_EQ(infer_error(app(app(global("inc"), lit(1)), lit(2))),
            "not a function: inc(1) has type int");
}

TEST_F(Check, EqBetweenDifferentTypes) {
  EXPECT_EQ(check_error(cmp(Cmp::Eq, lit(1), boolean(true)), type()),
            "expected int, got bool");
  EXPECT_EQ(infer_error(eq(lit(1), boolean(true))), "expected int, got bool");
}

TEST_F(Check, ReflOnUnequalSides) {
  EXPECT_EQ(check_error(make(core::Refl{lit(1)}), eq(lit(1), lit(2))),
            "Refl(1) does not prove 1 == 2");
}

TEST_F(Check, NatRecMotiveThatIsNotNatToType) {
  TmP step = lam("k", nat_type(), lam("acc", int_type(), var(0)));
  TmP int_motive = lam("n", int_type(), int_type());
  EXPECT_EQ(infer_error(make(core::NatRec{int_motive, lit(0), step, zero()})),
            "parameter n has type int, expected Nat");
  TmP value_motive = lam("n", nat_type(), lit(1));
  EXPECT_EQ(infer_error(make(core::NatRec{value_motive, lit(0), step, zero()})),
            "expected Type, got int");
}

TEST_F(Check, PiDomainThatIsNotAType) {
  EXPECT_EQ(infer_error(pi("x", lit(3), int_type())), "expected Type, got int");
}

TEST_F(Check, LambdaCheckedAgainstANonPi) {
  EXPECT_EQ(check_error(lam("x", int_type(), var(0)), int_type()),
            "expected int, got a function");
}

TEST_F(Check, BoolPlusInt) {
  EXPECT_EQ(infer_error(add(boolean(true), lit(1))), "expected int, got bool");
}

TEST_F(Check, ErrorsCarryTheLocationOfTheTerm) {
  auto file = nodle::io::SourceFile::from_string("test.nodle", "true + 1");
  TmP bad = make(core::BoolLit{true}, nodle::io::SourceLocation(file, 0, 4));
  try {
    checker().infer(ctx_, add(bad, lit(1)));
    FAIL() << "expected a TypeError";
  } catch (const TypeError &err) {
    ASSERT_TRUE(err.location.has_value());
    EXPECT_EQ(err.location->text(), "true");
  }
}
