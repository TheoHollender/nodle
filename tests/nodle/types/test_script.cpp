#include <gtest/gtest.h>

#include <memory>
#include <string>
#include <vector>

#include "nodle/ast/ast.hpp"
#include "nodle/io/file.hpp"
#include "nodle/lexer/lexer.hpp"
#include "nodle/parser/parser.hpp"
#include "nodle/types/diagnostic.hpp"
#include "nodle/types/environment.hpp"
#include "nodle/types/eval.hpp"
#include "nodle/types/script.hpp"
#include "nodle/types/verify.hpp"

using namespace nodle::types;
using nodle::io::SourceFile;

namespace {

// Transitivity of <=, taken as an axiom so that the proofs below do not
// depend on z3.
const std::string le_trans = "lemma LeTrans(a: int, b: int, c: int):\n"
                             "    such that (a <= b)\n"
                             "    such that (b <= c)\n"
                             "    prove (a <= c) with proof\n"
                             "        use axiom()\n";

class Script : public ::testing::Test {
protected:
  Environment env_;
  Diagnostics diagnostics_;
  Globals globals_;
  std::vector<std::unique_ptr<nodle::ast::Program>> programs_;

  // Checks `sources` together, as files on the command line.
  ProofStats stats_;

  void check_sources(const std::vector<std::string> &sources,
                     unsigned rlimit = Smt::default_rlimit) {
    std::vector<const nodle::ast::Program *> programs;
    for (std::size_t i = 0; i < sources.size(); i++) {
      auto file = SourceFile::from_string(
          "file" + std::to_string(i + 1) + ".nodle", sources[i]);
      auto tokens = nodle::lexer::Lexer().lex(file);
      programs_.push_back(nodle::parser::Parser().parse(
          std::make_shared<nodle::parser::ParserContext>(std::move(tokens))));
      programs.push_back(programs_.back().get());
    }
    env_.add(programs, diagnostics_);
    globals_ = verify(env_, diagnostics_);
    stats_ = check_proofs(env_, globals_, diagnostics_, rlimit);
  }

  void check_source(const std::string &source) { check_sources({source}); }

  std::vector<std::string> messages() const {
    std::vector<std::string> result;
    for (const Diagnostic &d : diagnostics_.all()) {
      result.push_back(d.message);
    }
    return result;
  }
};

using Messages = std::vector<std::string>;

// `a <= d` from three steps, with `use LeTrans` in `proof`.
std::string le_trans_four(const std::string &proof) {
  return "lemma LeTransFour(a: int, b: int, c: int, d: int):\n"
         "    such that (a <= b)\n"
         "    such that (b <= c)\n"
         "    such that (c <= d)\n"
         "    prove (a <= d) with proof\n" +
         proof;
}

} // namespace

TEST_F(Script, EachUseAddsAFactThatTheNextOneUses) {
  check_source(le_trans + le_trans_four("        use LeTrans(a, b, c);\n"
                                        "        use LeTrans(a, c, d)\n"));

  EXPECT_EQ(messages(), Messages{});
  ASSERT_NE(globals_["LeTransFour"].value, nullptr);
  EXPECT_FALSE(globals_["LeTransFour"].transparent);
  EXPECT_EQ(to_string(globals_["LeTransFour"].value),
            "(fun (a: int) => (fun (b: int) => (fun (c: int) => (fun (d: int) "
            "=> (fun (p1: Le(a, b)) => (fun (p2: Le(b, c)) => (fun (p3: Le(c, "
            "d)) => (let h1: Le(a, c) = LeTrans(a, b, c, p1, p2) in (let h2: "
            "Le(a, d) = LeTrans(a, c, d, h1, p3) in h2)))))))))");
}

TEST_F(Script, AnArgumentIsAnExpressionOverTheParameters) {
  check_source(le_trans + "lemma Shift(a: int, b: int):\n"
                          "    such that (a <= b)\n"
                          "    such that (b <= a + 1)\n"
                          "    prove (a <= a + 1) with proof\n"
                          "        use LeTrans(a, b, a + 1)\n");

  EXPECT_EQ(messages(), Messages{});
  EXPECT_NE(globals_["Shift"].value, nullptr);
}

TEST_F(Script, AnUnknownLemmaIsAnError) {
  check_source(le_trans_four("        use Nope(a, d)\n"));

  EXPECT_EQ(messages(), Messages{"unknown lemma `Nope`"});
  EXPECT_EQ(diagnostics_.all()[0].location.text(), "use Nope(a, d)");
  // The statement is still usable.
  EXPECT_EQ(globals_.count("LeTransFour"), 1u);
  EXPECT_EQ(globals_["LeTransFour"].value, nullptr);
}

TEST_F(Script, OnlyALemmaCanBeUsed) {
  check_source("def f(x: int): int = x\n" +
               le_trans_four("        use f(a)\n"));

  EXPECT_EQ(messages(), Messages{"`f` is not a lemma"});
}

TEST_F(Script, AUseNeedsOneArgumentPerParameter) {
  check_source(le_trans + le_trans_four("        use LeTrans(a, c)\n"));

  EXPECT_EQ(messages(), Messages{"`LeTrans` takes 3 arguments, got 2"});
}

TEST_F(Script, AnArgumentIsCheckedAgainstItsParameter) {
  check_source(le_trans + le_trans_four("        use LeTrans(a, true, d)\n"));

  EXPECT_EQ(messages(), Messages{"expected int, got bool"});
  EXPECT_EQ(diagnostics_.all()[0].location.text(), "true");
}

TEST_F(Script, APreconditionMustBeInTheContext) {
  // b <= d is not a hypothesis: it only follows from two of them.
  check_source(le_trans + le_trans_four("        use LeTrans(a, b, d)\n"));

  EXPECT_EQ(messages(),
            Messages{"missing precondition Le(b, d) for LeTrans(a, b, d)"});
  EXPECT_EQ(diagnostics_.all()[0].location.text(), "use LeTrans(a, b, d)");
}

TEST_F(Script, TheUsesMustEstablishTheGoal) {
  check_source(le_trans + le_trans_four("        use LeTrans(a, b, c)\n"));

  EXPECT_EQ(messages(), Messages{"goal not established: Le(a, d)"});
  EXPECT_EQ(diagnostics_.all()[0].location.text(), "(a <= d)");
}

TEST_F(Script, ALemmaOfAnotherFileCanBeUsed) {
  // In either order on the command line.
  check_sources({le_trans_four("        use LeTrans(a, b, c);\n"
                               "        use LeTrans(a, c, d)\n"),
                 le_trans});

  EXPECT_EQ(messages(), Messages{});
  EXPECT_NE(globals_["LeTransFour"].value, nullptr);
}

TEST_F(Script, ACycleOfUsesIsAnError) {
  check_source("lemma A(x: int):\n"
               "    prove (x <= x) with proof\n"
               "        use B(x)\n"
               "lemma B(x: int):\n"
               "    prove (x <= x) with proof\n"
               "        use A(x)\n");

  EXPECT_EQ(messages(), Messages{"circular proof: A -> B -> A"});
  EXPECT_EQ(globals_["A"].value, nullptr);
  EXPECT_EQ(globals_["B"].value, nullptr);
}

TEST_F(Script, ALemmaCannotUseItself) {
  check_source("lemma Bad(x: int):\n"
               "    prove (0 == 1) with proof\n"
               "        use Bad(x)\n");

  EXPECT_EQ(messages(), Messages{"circular proof: Bad -> Bad"});
}

TEST_F(Script, Z3ProvesTheGoalFromTheHypotheses) {
  check_source("lemma LeTrans(a: int, b: int, c: int):\n"
               "    such that (a <= b)\n"
               "    such that (b <= c)\n"
               "    prove (a <= c) with proof\n"
               "        use z3()\n");

  EXPECT_EQ(messages(), Messages{});
  EXPECT_EQ(to_string(globals_["LeTrans"].value),
            "(fun (a: int) => (fun (b: int) => (fun (c: int) => (fun (p1: "
            "Le(a, b)) => (fun (p2: Le(b, c)) => (let h1: Le(a, c) = "
            "Oracle(Le(a, c)) in h1))))))");
  EXPECT_EQ(stats_.z3_proofs(*env_.find("LeTrans")->location.file()), 1u);
}

TEST_F(Script, Z3UsesTheFactsOfTheUsesBeforeIt) {
  // a * c <= b * c needs (b - a) * c >= 0, which z3 does not find alone.
  check_source("lemma MulNonneg(a: int, b: int):\n"
               "    such that (a >= 0)\n"
               "    such that (b >= 0)\n"
               "    prove (a * b >= 0) with proof\n"
               "        use axiom()\n"
               "lemma MulRightMono(a: int, b: int, c: int):\n"
               "    such that (b - a >= 0)\n"
               "    such that (c >= 0)\n"
               "    prove (a * c <= b * c) with proof\n"
               "        use MulNonneg(b - a, c);\n"
               "        use z3()\n");

  EXPECT_EQ(messages(), Messages{});
  EXPECT_NE(globals_["MulRightMono"].value, nullptr);
}

TEST_F(Script, AFalseGoalGetsACounterexample) {
  check_source("lemma L(a: int):\n"
               "    such that (a + 1 == 3)\n"
               "    prove (a == 3) with proof\n"
               "        use z3()\n");

  EXPECT_EQ(messages(), Messages{"z3 could not prove Eq(int, a, 3): "
                                 "counterexample a = 2"});
  EXPECT_EQ(diagnostics_.all()[0].location.text(), "use z3()");
  EXPECT_EQ(globals_["L"].value, nullptr);
}

TEST_F(Script, Z3TakesNoArgument) {
  check_source("lemma L(a: int):\n"
               "    prove (a <= a) with proof\n"
               "        use z3(a)\n");

  EXPECT_EQ(messages(), Messages{"`use z3()` takes no argument"});
}

TEST_F(Script, Z3CanGiveUp) {
  check_sources({"lemma L(n: int):\n"
                 "    such that (n >= 1)\n"
                 "    prove (n * n * n >= n) with proof\n"
                 "        use z3()\n"},
                /*rlimit=*/1);

  ASSERT_EQ(messages().size(), 1u);
  EXPECT_EQ(messages()[0].rfind("z3 gave up on Le(n, ", 0), 0u)
      << messages()[0];
}

TEST_F(Script, TheStatementOfAZ3LemmaIsUsable) {
  check_source("lemma LeRefl(a: int):\n"
               "    prove (a <= a) with proof\n"
               "        use z3()\n"
               "lemma Uses(a: int):\n"
               "    prove (a <= a) with proof\n"
               "        use LeRefl(a)\n");

  EXPECT_EQ(messages(), Messages{});
  EXPECT_NE(globals_["Uses"].value, nullptr);
  EXPECT_EQ(stats_.z3_proofs(*env_.find("LeRefl")->location.file()), 1u);
}

TEST_F(Script, AnEqualityGoalIsProvedByComputation) {
  check_source(le_trans + "lemma Two(a: int):\n"
                          "    such that (a <= 1)\n"
                          "    such that (1 <= 2)\n"
                          "    prove (1 + 1 == 2) with proof\n"
                          "        use LeTrans(a, 1, 2)\n");

  EXPECT_EQ(messages(), Messages{});
}

// ---- `prove` members of classes ----------------------------------------

// `such that` clauses order the fields; `proof` proves x <= z from them.
std::string sorted(const std::string &proof) {
  return "class Sorted(x: int, y: int, z: int):\n"
         "    val sum: int = x + y + z\n"
         "    such that (x <= y)\n"
         "    such that (y <= z)\n"
         "    prove (x <= z) with proof\n" +
         proof;
}

TEST_F(Script, AProveMemberUsesTheInvariantsOfItsClass) {
  check_source(le_trans + sorted("        use LeTrans(x, y, z)\n"));

  EXPECT_EQ(messages(), Messages{});
  ASSERT_EQ(globals_.count("Sorted.prove.1"), 1u);
  EXPECT_EQ(to_string(globals_["Sorted.prove.1"].type),
            "(forall (self: Sorted). Le(Sorted.x(self), Sorted.z(self)))");
  EXPECT_NE(globals_["Sorted.prove.1"].value, nullptr);
}

TEST_F(Script, AProveMemberCanUseZ3) {
  check_source(sorted("        use z3()\n"));

  EXPECT_EQ(messages(), Messages{});
  EXPECT_NE(globals_["Sorted.prove.1"].value, nullptr);
}

TEST_F(Script, AProveMemberSeesTheOtherMembers) {
  check_source("class Sorted(x: int, y: int):\n"
               "    val sum: int = x + y\n"
               "    such that (0 <= x)\n"
               "    such that (x <= y)\n"
               "    prove (y <= sum) with proof\n"
               "        use z3()\n");

  EXPECT_EQ(messages(), Messages{});
  EXPECT_NE(globals_["Sorted.prove.1"].value, nullptr);
}

TEST_F(Script, AProveMemberWithoutTheFactsIsAnError) {
  check_source(le_trans + "class Pair(x: int, y: int):\n"
                          "    such that (x <= y)\n"
                          "    prove (y <= x) with proof\n"
                          "        use LeTrans(y, x, y)\n");

  ASSERT_EQ(messages().size(), 1u);
  EXPECT_EQ(messages()[0].rfind("missing precondition ", 0), 0u)
      << messages()[0];
  EXPECT_EQ(globals_["Pair.prove.1"].value, nullptr);
}

TEST_F(Script, AProveMemberCannotAssumeAnAxiom) {
  check_source(sorted("        use axiom()\n"));

  EXPECT_EQ(messages(),
            Messages{"`use axiom()` is only allowed as the whole proof of a "
                     "lemma"});
}

TEST_F(Script, ALemmaCanUseTheFieldsOfAClassParameter) {
  // The fact `p.x <= 2` has the normal form `Le(Fst(p), 2)`.
  check_source(le_trans + "class P(x: int):\n"
                          "    val y: int = x\n"
                          "lemma L(p: P):\n"
                          "    such that (p.x <= 1)\n"
                          "    such that (1 <= 2)\n"
                          "    prove (p.x <= 2) with proof\n"
                          "        use LeTrans(p.x, 1, 2)\n");

  EXPECT_EQ(messages(), Messages{});
  EXPECT_NE(globals_["L"].value, nullptr);
}

// ---- Equivalence proofs of overrides ------------------------------------

// `sum` and an override of it for x == 0, whose equivalence is `proof`.
std::string sum_override(const std::string &proof) {
  return "def sum(x: int, y: int): int = x + y\n"
         "override def sum(x: int, y: int): int =\n"
         "    such that (x == 0)\n"
         "    y\n"
         "prove equivalence\n" +
         proof;
}

TEST_F(Script, AnEquivalenceIsProvedUnderTheConditionsOfTheOverride) {
  check_source(sum_override("    use z3()\n"));

  EXPECT_EQ(messages(), Messages{});
  EXPECT_NE(globals_["sum.override.1"].value, nullptr);
}

TEST_F(Script, AnEquivalenceUsesLemmas) {
  // `sum(x, y)` unfolds to `x + y`, which AddZero gives from x == 0.
  check_source("lemma AddZero(x: int, y: int):\n"
               "    such that (x == 0)\n"
               "    prove (x + y == y) with proof\n"
               "        use z3()\n" +
               sum_override("    use AddZero(x, y)\n"));

  EXPECT_EQ(messages(), Messages{});
  EXPECT_NE(globals_["sum.override.1"].value, nullptr);
}

TEST_F(Script, AnEquivalenceThatDoesNotFollowIsAnError) {
  check_source("lemma ZeroIsNeutral(y: int):\n"
               "    prove (0 + y == y) with proof\n"
               "        use z3()\n" +
               sum_override("    use ZeroIsNeutral(y)\n"));

  ASSERT_EQ(messages().size(), 1u);
  EXPECT_EQ(messages()[0].rfind("goal not established: Eq(int, ", 0), 0u)
      << messages()[0];
  // At the body of the override.
  EXPECT_EQ(diagnostics_.all()[0].location.text(), "y");
}

TEST_F(Script, AWrongOverrideIsAnError) {
  check_source("def sum(x: int, y: int): int = x + y\n"
               "override def sum(x: int, y: int): int =\n"
               "    such that (x == 0)\n"
               "    x + 1\n"
               "prove equivalence\n"
               "    use z3()\n");

  ASSERT_EQ(messages().size(), 1u);
  EXPECT_EQ(messages()[0].rfind("z3 could not prove Eq(int, ", 0), 0u)
      << messages()[0];
}

TEST_F(Script, TheBodyOfAnOverrideIsChecked) {
  check_source("def sum(x: int, y: int): int = x + y\n"
               "override def sum(x: int, y: int): int =\n"
               "    such that (x == 0)\n"
               "    true\n"
               "prove equivalence\n"
               "    use z3()\n");

  EXPECT_EQ(messages(), Messages{"expected int, got bool"});
  EXPECT_EQ(diagnostics_.all()[0].location.text(), "true");
}

// ---- What a failing proof shows ------------------------------------------

TEST_F(Script, AGoalThatIsNotEstablishedShowsTheContext) {
  check_source("lemma ZeroIsNeutral(y: int):\n"
               "    prove (0 + y == y) with proof\n"
               "        use z3()\n" +
               sum_override("    use ZeroIsNeutral(y)\n"));

  ASSERT_EQ(diagnostics_.all().size(), 1u);
  EXPECT_EQ(diagnostics_.all()[0].notes,
            (std::vector<std::string>{
                "note: in this context:",
                "    x: int",
                "    y: int",
                "    p1: Eq(int, x, 0)",
                "    h1: Eq(int, (0 + y), y)",
                "note: the goal is Eq(int, (x + y), y)",
            }));
}

TEST_F(Script, AMissingPreconditionShowsTheContextBeforeTheUse) {
  check_source(le_trans + le_trans_four("        use LeTrans(a, b, c);\n"
                                        "        use LeTrans(a, b, d)\n"));

  ASSERT_EQ(diagnostics_.all().size(), 1u);
  EXPECT_EQ(diagnostics_.all()[0].notes, (std::vector<std::string>{
                                             "note: in this context:",
                                             "    a: int",
                                             "    b: int",
                                             "    c: int",
                                             "    d: int",
                                             "    p1: Le(a, b)",
                                             "    p2: Le(b, c)",
                                             "    p3: Le(c, d)",
                                             "    h1: Le(a, c)",
                                             "note: the goal is Le(a, d)",
                                         }));
}

TEST_F(Script, AnEmptyContextIsSaid) {
  check_source("lemma L():\n"
               "    prove (0 <= 1) with proof\n"
               "        use Nope()\n");

  ASSERT_EQ(diagnostics_.all().size(), 1u);
  EXPECT_EQ(diagnostics_.all()[0].notes,
            (std::vector<std::string>{"note: the context is empty",
                                      "note: the goal is Le(0, 1)"}));
}

// ==== natprove ====

TEST_F(Script, NatproveOnANatHasAZeroAndASuccCase) {
  // z3 sees `toInt(n)` as opaque: only induction proves it. The zero case
  // computes to `0 <= 0` and closes at once, so `use z3()` is for `succ`.
  check_source("lemma NatNonneg(n: Nat):\n"
               "    prove (toInt(n) >= 0) with proof\n"
               "        use natprove(n);\n"
               "        use z3()\n");

  EXPECT_EQ(messages(), Messages{});
  ASSERT_NE(globals_["NatNonneg"].value, nullptr);
  EXPECT_NE(to_string(globals_["NatNonneg"].value).find("NatRec("),
            std::string::npos);
}

TEST_F(Script, NatproveOnAnIntHasZeroSuccAndPredCases) {
  check_source("lemma Twice(x: int, y: int):\n"
               "    such that (y == x + x)\n"
               "    prove (y - x == x) with proof\n"
               "        use natprove(x);\n"
               "        use z3();\n"
               "        use z3();\n"
               "        use z3()\n");

  EXPECT_EQ(messages(), Messages{});
  ASSERT_NE(globals_["Twice"].value, nullptr);
  EXPECT_NE(to_string(globals_["Twice"].value).find("builtin.int_induction"),
            std::string::npos);
}

TEST_F(Script, NatproveRewritesTheFactsOfTheVariableInEachCase) {
  check_source("lemma Twice(x: int, y: int):\n"
               "    such that (y == x + x)\n"
               "    prove (y - x == x) with proof\n"
               "        use natprove(x);\n"
               "        use z3()\n");

  ASSERT_EQ(diagnostics_.all().size(), 1u);
  EXPECT_EQ(messages(),
            Messages{"goal not established (case succ): Eq(int, (y - (x + "
                     "1)), (x + 1))"});
  EXPECT_EQ(diagnostics_.all()[0].notes,
            (std::vector<std::string>{
                "note: in case succ",
                "note: in this context:",
                "    x\u271d: int",
                "    y: int",
                "    p1\u271d: Eq(int, y, (x\u271d + x\u271d))",
                "    x: int",
                "    hge: Le(0, x)",
                "    ih: (Eq(int, y, (x + x)) -> Eq(int, (y - x), x))",
                "    p1: Eq(int, y, ((x + 1) + (x + 1)))",
                "note: the goal is Eq(int, (y - (x + 1)), (x + 1))",
            }));
}

TEST_F(Script, NatproveDoesNotProveAFalseStatement) {
  // Not every int is >= 0: the case `pred` fails.
  check_source("lemma Bad(x: int):\n"
               "    prove (x >= 0) with proof\n"
               "        use natprove(x);\n"
               "        use z3();\n"
               "        use z3()\n");

  ASSERT_EQ(messages().size(), 1u);
  EXPECT_EQ(messages()[0].rfind("z3 could not prove Le(0, (x - 1))", 0), 0u)
      << messages()[0];
  EXPECT_EQ(globals_["Bad"].value, nullptr);
}

TEST_F(Script, NatproveCanBeNested) {
  check_source("lemma AddNonneg(a: Nat, b: Nat):\n"
               "    prove (toInt(a) + toInt(b) >= 0) with proof\n"
               "        use natprove(a);\n"
               "        use natprove(b);\n"
               "        use z3();\n"
               "        use z3()\n");

  EXPECT_EQ(messages(), Messages{});
  EXPECT_NE(globals_["AddNonneg"].value, nullptr);
}

TEST_F(Script, AStepAfterTheLastGoalIsAnError) {
  check_source("lemma NatNonneg(n: Nat):\n"
               "    prove (toInt(n) >= 0) with proof\n"
               "        use natprove(n);\n"
               "        use z3();\n"
               "        use z3()\n");

  EXPECT_EQ(messages(), Messages{"no goals left"});
  EXPECT_EQ(diagnostics_.all()[0].location.text(), "use z3()");
}

TEST_F(Script, NatproveNeedsOneVariableOfTypeIntOrNat) {
  check_source("lemma A(x: int):\n"
               "    prove (x == x) with proof\n"
               "        use natprove(x + 1)\n"
               "lemma B(x: bool):\n"
               "    prove (x == x) with proof\n"
               "        use natprove(x)\n"
               "lemma C(x: int):\n"
               "    prove (x == x) with proof\n"
               "        use natprove()\n");

  EXPECT_EQ(messages(), (Messages{"`natprove` needs a variable of the context",
                                  "`natprove` needs an int or a Nat, got bool",
                                  "`use natprove(n)` takes one argument"}));
}

// ==== rw ====

TEST_F(Script, RwRewritesAFactUnderItsName) {
  check_source("lemma RwFact(x: int, y: int, z: int):\n"
               "    such that (x == y)\n"
               "    such that (x + x <= z)\n"
               "    prove (y + y <= z) with proof\n"
               "        use rw(p1, p2)\n");

  EXPECT_EQ(messages(), Messages{});
  EXPECT_EQ(to_string(globals_["RwFact"].value),
            "(fun (x: int) => (fun (y: int) => (fun (z: int) => (fun (p1: "
            "Eq(int, x, y)) => (fun (p2: Le((x + x), z)) => (let p2': Le((y + "
            "y), z) = J(int, x, (fun (b: int) => (fun (e: Eq(int, x, b)) => "
            "Le((b + b), z))), p2, y, p1) in p2'))))))");
}

TEST_F(Script, RwWithoutAFactRewritesTheGoal) {
  check_source("lemma RwGoal(x: int, y: int, z: int):\n"
               "    such that (x == y)\n"
               "    such that (y + 1 <= z)\n"
               "    prove (x + 1 <= z) with proof\n"
               "        use rw(p1)\n");

  EXPECT_EQ(messages(), Messages{});
  EXPECT_NE(globals_["RwGoal"].value, nullptr);
}

TEST_F(Script, RwReplacesEveryOccurrence) {
  // As in examples/demo/Sum.nodle, without a lemma for transitivity: the
  // goal becomes `x == 0`, which is `p1`.
  check_source("lemma AddZero(x: int, y: int):\n"
               "    such that (y == 0)\n"
               "    prove (x + y == x) with proof\n"
               "        use z3()\n"
               "lemma Both(x: int, y: int):\n"
               "    such that (x == 0)\n"
               "    such that (y == 0)\n"
               "    prove (x + y == 0) with proof\n"
               "        use AddZero(x, y);\n"
               "        use rw(h1)\n");

  EXPECT_EQ(messages(), Messages{});
  EXPECT_NE(globals_["Both"].value, nullptr);
}

TEST_F(Script, TheGoalLeftByRwIsShownWhenNotEstablished) {
  check_source("lemma L(x: int, y: int):\n"
               "    such that (x == y)\n"
               "    prove (x <= x + 1) with proof\n"
               "        use rw(p1);\n"
               "        use Nope()\n");

  ASSERT_EQ(diagnostics_.all().size(), 1u);
  EXPECT_EQ(diagnostics_.all()[0].notes.back(),
            "note: the goal is Le(y, (y + 1))");
}

TEST_F(Script, RwNeedsAnEqualityWhoseLeftSideOccurs) {
  check_source("lemma A(x: int, y: int):\n"
               "    such that (x <= y)\n"
               "    prove (y <= y) with proof\n"
               "        use rw(p1)\n"
               "lemma B(x: int, y: int):\n"
               "    such that (x == y)\n"
               "    prove (y <= y) with proof\n"
               "        use rw(p1)\n"
               "lemma C(x: int):\n"
               "    prove (x <= x) with proof\n"
               "        use rw()\n");

  EXPECT_EQ(messages(),
            (Messages{"`rw` needs an equality, got Le(x, y)",
                      "`rw` finds no x in Le(y, y)",
                      "`use rw(h)` takes an equality and maybe a fact"}));
}
