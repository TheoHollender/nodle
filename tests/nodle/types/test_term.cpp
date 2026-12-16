#include <gtest/gtest.h>

#include <limits>
#include <optional>
#include <string>
#include <vector>

#include "nodle/io/file.hpp"
#include "nodle/io/location.hpp"
#include "nodle/types/term.hpp"

using namespace nodle::types;
using nodle::io::SourceFile;
using nodle::io::SourceLocation;

namespace {

TmP var(std::size_t i) { return make(core::Var{i}); }
TmP integer() { return make(core::Int{}); }
TmP lit(long long n) { return make(core::IntLit{n}); }
TmP pi(std::string x, TmP a, TmP b) { return make(core::Pi{x, a, b}); }
TmP lam(std::string x, TmP a, TmP b) { return make(core::Lam{x, a, b}); }
TmP app(TmP f, TmP a) { return make(core::App{f, a}); }

} // namespace

// ==== Printing ====

TEST(TermPrinter, VariablesPrintTheirBinderName) {
  EXPECT_EQ(to_string(lam("x", integer(), var(0))), "(fun (x: int) => x)");
  EXPECT_EQ(to_string(pi("x", integer(), make(core::Le{var(0), lit(3)}))),
            "(forall (x: int). Le(x, 3))");
}

TEST(TermPrinter, FreeVariablesUseTheGivenNames) {
  EXPECT_EQ(
      to_string(make(core::IntArith{IntOp::Add, var(1), var(0)}), {"a", "b"}),
      "(a + b)");
  EXPECT_EQ(to_string(var(2), {"a"}), "#2");
}

TEST(TermPrinter, PiThatIgnoresItsVariablePrintsAsAnArrow) {
  EXPECT_EQ(to_string(pi("", integer(), make(core::Bool{}))), "(int -> bool)");
  EXPECT_EQ(to_string(pi("x", integer(), pi("y", integer(), var(1)))),
            "(forall (x: int). (int -> x))");
}

TEST(TermPrinter, ShadowedNamesArePrimed) {
  EXPECT_EQ(to_string(lam("x", integer(), lam("x", integer(), var(1)))),
            "(fun (x: int) => (fun (x': int) => x))");
  EXPECT_EQ(to_string(lam("x", integer(), var(0)), {"x"}),
            "(fun (x': int) => x')");
}

TEST(TermPrinter, ApplicationsPrintAsCalls) {
  TmP f = make(core::Global{"f"});
  EXPECT_EQ(to_string(app(app(f, lit(1)), lit(2))), "f(1, 2)");
}

TEST(TermPrinter, CoreAndSurfaceComparisonsDiffer) {
  EXPECT_EQ(to_string(make(core::Eq{integer(), lit(1), lit(2)})),
            "Eq(int, 1, 2)");
  EXPECT_EQ(to_string(make(core::IntTest{Cmp::Le, lit(1), lit(2)})),
            "BLe(1, 2)");
  EXPECT_EQ(to_string(make(core::CmpS{Cmp::Le, lit(1), lit(2)})), "(1 <= 2)");
  EXPECT_EQ(to_string(make(core::AndS{make(core::BoolLit{true}),
                                      make(core::BoolLit{false})})),
            "(true and false)");
}

TEST(TermPrinter, LetAndSigmaBindTheirVariable) {
  EXPECT_EQ(to_string(make(core::Let{"y", integer(), lit(1), var(0)})),
            "(let y: int = 1 in y)");
  EXPECT_EQ(to_string(make(
                core::Sigma{"z", integer(), make(core::Lt{lit(0), var(0)})})),
            "(exists (z: int). Lt(0, z))");
}

// ==== Equality and occurrences ====

TEST(TermEquality, IgnoresBinderNamesAndLocations) {
  auto file = SourceFile::from_string("t.nodle", "x");
  TmP located = make(core::Var{0}, SourceLocation(file, 0, 1));

  EXPECT_TRUE(
      same_term(lam("x", integer(), var(0)), lam("y", integer(), located)));
}

TEST(TermEquality, ComparesIndicesLiteralsAndOperators) {
  EXPECT_FALSE(same_term(var(0), var(1)));
  EXPECT_FALSE(same_term(lit(1), lit(2)));
  EXPECT_FALSE(same_term(make(core::IntArith{IntOp::Add, lit(1), lit(2)}),
                         make(core::IntArith{IntOp::Sub, lit(1), lit(2)})));
  EXPECT_FALSE(same_term(make(core::Global{"f"}), make(core::Axiom{"f"})));
  EXPECT_FALSE(same_term(app(var(0), lit(1)), app(var(0), lit(2))));
  EXPECT_TRUE(same_term(app(var(0), lit(1)), app(var(0), lit(1))));
}

TEST(TermOccurrences, IndicesShiftUnderBinders) {
  // fun (x: int) => #1 mentions the outer variable 0.
  TmP t = lam("x", integer(), var(1));
  EXPECT_TRUE(mentions(t, 0));
  EXPECT_FALSE(mentions(t, 1));
  EXPECT_FALSE(mentions(lam("x", integer(), var(0)), 0));

  // The domain is outside the binder.
  EXPECT_TRUE(mentions(pi("x", var(0), integer()), 0));
}

// ==== Folding ====

TEST(TermFolding, ArithmeticOnLiterals) {
  EXPECT_EQ(fold(IntOp::Add, 2, 3), 5);
  EXPECT_EQ(fold(IntOp::Sub, 2, 3), -1);
  EXPECT_EQ(fold(IntOp::Mul, -4, 3), -12);
}

TEST(TermFolding, DivisionRoundsTowardZeroLikeCpp) {
  EXPECT_EQ(fold(IntOp::Div, 7, 2), 3);
  EXPECT_EQ(fold(IntOp::Div, -7, 2), -3);
  EXPECT_EQ(fold(IntOp::Mod, -7, 2), -1);
  EXPECT_EQ(fold(IntOp::Mod, 7, -2), 1);
}

TEST(TermFolding, DivisionByZeroStaysStuck) {
  EXPECT_EQ(fold(IntOp::Div, 1, 0), std::nullopt);
  EXPECT_EQ(fold(IntOp::Mod, 1, 0), std::nullopt);
}

TEST(TermFolding, OverflowStaysStuck) {
  constexpr long long max = std::numeric_limits<long long>::max();
  constexpr long long min = std::numeric_limits<long long>::min();
  EXPECT_EQ(fold(IntOp::Add, max, 1), std::nullopt);
  EXPECT_EQ(fold(IntOp::Sub, min, 1), std::nullopt);
  EXPECT_EQ(fold(IntOp::Mul, max, 2), std::nullopt);
  EXPECT_EQ(fold(IntOp::Div, min, -1), std::nullopt);
  EXPECT_EQ(fold(IntOp::Mod, min, -1), std::nullopt);
  EXPECT_EQ(fold(IntOp::Add, max, 0), max);
}

// ==== Subterms ====

TEST(Subterms, EachNodeComesBeforeItsChildren) {
  // fun (x: int) => f(x)
  TmP f = make(core::Global{"f"});
  TmP body = app(f, var(0));
  TmP term = lam("x", integer(), body);

  std::vector<TmP> all = subterms(term);
  ASSERT_EQ(all.size(), 5u);
  EXPECT_EQ(all[0], term);
  EXPECT_NE(all[1]->as<core::Int>(), nullptr);
  EXPECT_EQ(all[2], body);
  EXPECT_EQ(all[3], f);
  EXPECT_EQ(all[4]->as<core::Var>()->index, 0u);
}

TEST(Subterms, OfALeafIsTheLeaf) {
  TmP leaf = lit(3);
  EXPECT_EQ(subterms(leaf), std::vector<TmP>{leaf});
}
