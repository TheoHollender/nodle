#include <gtest/gtest.h>

#include <string>

#include "nodle/codegen/repr.hpp"
#include "nodle/types/eval.hpp"
#include "nodle/types/term.hpp"

#include "../types/builders.hpp"

using namespace nodle::types;
using namespace nodle::types::build;
using nodle::codegen::ClassNames;
using nodle::codegen::Repr;

namespace {

class ReprTest : public ::testing::Test {
protected:
  // `Point` is a class; `Vec : int -> Type` is not.
  Globals globals_ = {
      {"Point", {type(), nullptr, false}},
      {"Vec", {pi("n", int_type(), type()), nullptr, false}},
      {"LessOrEqual",
       {pi("x", int_type(), pi("y", int_type(), type())),
        lam("x", int_type(), lam("y", int_type(), le(var(1), var(0)))), true}},
  };
  Normalizer norm_{globals_};
  ClassNames classes_ = {"Point"};

  Repr of(const TmP &type) {
    return nodle::codegen::repr(norm_, norm_.eval({}, type), classes_);
  }

  // The C++ type of `type`, which must have one.
  std::string cpp(const TmP &type) {
    Repr result = of(type);
    EXPECT_EQ(result.kind, Repr::Kind::Type) << result.text;
    return result.text;
  }

  bool erased(const TmP &type) { return of(type).erased(); }

  // Why `type` has no C++ type.
  std::string none(const TmP &type) {
    Repr result = of(type);
    EXPECT_EQ(result.kind, Repr::Kind::None) << result.text;
    return result.text;
  }
};

TmP lt(TmP a, TmP b) { return make(core::Lt{std::move(a), std::move(b)}); }
TmP conj(TmP a, TmP b) { return make(core::And{std::move(a), std::move(b)}); }
TmP arrow(TmP a, TmP b) { return pi("_", std::move(a), std::move(b)); }

} // namespace

// ==== Base types ====

TEST_F(ReprTest, IntIsLongLong) { EXPECT_EQ(cpp(int_type()), "long long"); }

TEST_F(ReprTest, BoolIsBool) { EXPECT_EQ(cpp(bool_type()), "bool"); }

TEST_F(ReprTest, NatIsUnsignedLongLong) {
  EXPECT_EQ(cpp(nat_type()), "unsigned long long");
}

TEST_F(ReprTest, AClassIsItsName) { EXPECT_EQ(cpp(global("Point")), "Point"); }

// ==== Proofs ====

TEST_F(ReprTest, EqualitiesAndComparisonsAreErased) {
  EXPECT_TRUE(erased(eq(lit(1), lit(1))));
  EXPECT_TRUE(erased(le(lit(1), lit(2))));
  EXPECT_TRUE(erased(lt(lit(1), lit(2))));
}

TEST_F(ReprTest, AConjunctionOfProofsIsErased) {
  EXPECT_TRUE(erased(conj(le(lit(1), lit(2)), eq(lit(1), lit(1)))));
}

TEST_F(ReprTest, APropertyIsErasedOnceUnfolded) {
  EXPECT_TRUE(erased(app(app(global("LessOrEqual"), lit(1)), lit(2))));
}

TEST_F(ReprTest, AFunctionToAProofIsErased) {
  // forall (x: int). x <= x
  EXPECT_TRUE(erased(pi("x", int_type(), le(var(0), var(0)))));
  // a lemma may quantify over types: forall (A: Type). 1 <= 1
  EXPECT_TRUE(erased(pi("A", type(), le(lit(1), lit(1)))));
}

TEST_F(ReprTest, ATupleOfProofsIsErased) {
  EXPECT_TRUE(erased(tuple_type({le(lit(1), lit(2)), le(lit(2), lit(3))})));
}

// ==== Functions ====

TEST_F(ReprTest, AFunctionIsAStdFunction) {
  EXPECT_EQ(cpp(arrow(int_type(), bool_type())),
            "std::function<bool(long long)>");
}

TEST_F(ReprTest, AProofArgumentOfAFunctionIsErased) {
  // forall (x: int). (0 <= x) -> int
  EXPECT_EQ(cpp(pi("x", int_type(), arrow(le(lit(0), var(0)), int_type()))),
            "std::function<long long(long long)>");
}

TEST_F(ReprTest, ANamedBinderThatIsNotUsedIsAFunction) {
  EXPECT_EQ(cpp(pi("n", int_type(), int_type())),
            "std::function<long long(long long)>");
}

// ==== Refinements and pairs ====

TEST_F(ReprTest, ARefinementIsItsBaseType) {
  // {x: int | 0 <= x}
  EXPECT_EQ(cpp(sigma("x", int_type(), le(lit(0), var(0)))), "long long");
}

TEST_F(ReprTest, AProofThenAValueIsTheValue) {
  EXPECT_EQ(cpp(sigma("p", le(lit(0), lit(1)), bool_type())), "bool");
}

TEST_F(ReprTest, ASigmaOfTwoValuesIsAPair) {
  EXPECT_EQ(cpp(sigma("x", int_type(), bool_type())),
            "std::pair<long long, bool>");
}

TEST_F(ReprTest, ATupleIsAStdTuple) {
  EXPECT_EQ(cpp(tuple_type({int_type(), bool_type(), global("Point")})),
            "std::tuple<long long, bool, Point>");
}

TEST_F(ReprTest, ANestedTupleStaysOneComponent) {
  EXPECT_EQ(
      cpp(tuple_type({tuple_type({int_type(), int_type()}), bool_type()})),
      "std::tuple<std::tuple<long long, long long>, bool>");
}

TEST_F(ReprTest, ATupleOfRefinementsIsATupleOfBaseTypes) {
  EXPECT_EQ(
      cpp(tuple_type({sigma("x", int_type(), le(lit(0), var(0))), int_type()})),
      "std::tuple<long long, long long>");
}

TEST_F(ReprTest, TheProofComponentsOfATupleAreErased) {
  EXPECT_EQ(cpp(tuple_type({int_type(), le(lit(0), lit(1)), bool_type()})),
            "std::tuple<long long, bool>");
}

TEST_F(ReprTest, ATupleWithOneValueLeftIsThatValue) {
  EXPECT_EQ(cpp(tuple_type({le(lit(0), lit(1)), int_type()})), "long long");
}

TEST_F(ReprTest, ATupleWithAComponentWithoutRepresentationHasNone) {
  std::string reason = none(tuple_type({int_type(), type()}));
  EXPECT_NE(reason.find("types are not run-time values"), std::string::npos)
      << reason;
}

// ==== No representation ====

TEST_F(ReprTest, TypeHasNone) {
  EXPECT_EQ(none(type()),
            "type Type has no C++ representation: types are not run-time "
            "values");
}

TEST_F(ReprTest, ATypeThatDependsOnAValueHasNone) {
  // forall (n: int). Vec(n)
  std::string reason = none(pi("n", int_type(), app(global("Vec"), var(0))));
  EXPECT_NE(reason.find("type Vec(n) has no C++ representation"),
            std::string::npos)
      << reason;
}

TEST_F(ReprTest, AGlobalThatIsNotAClassHasNone) {
  std::string reason = none(app(global("Vec"), lit(3)));
  EXPECT_NE(reason.find("has no C++ representation: it is not int, bool"),
            std::string::npos)
      << reason;
}

TEST_F(ReprTest, ATypeVariableHasNone) {
  std::string reason = none(pi("A", type(), var(0)));
  EXPECT_NE(reason.find("type A has no C++ representation: it is a type "
                        "variable"),
            std::string::npos)
      << reason;
}
