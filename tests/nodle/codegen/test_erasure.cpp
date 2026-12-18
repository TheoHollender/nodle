// Codegen after the check: the parameters that are proofs are erased, with the
// arguments that calls give them.
#include <gtest/gtest.h>

#include <memory>
#include <string>
#include <vector>

#include "nodle/codegen/program.hpp"
#include "nodle/codegen/signatures.hpp"
#include "nodle/types/cycles.hpp"
#include "nodle/types/diagnostic.hpp"
#include "nodle/types/environment.hpp"
#include "nodle/types/script.hpp"
#include "nodle/types/smt.hpp"
#include "nodle/types/verify.hpp"

#include "../parser/grammar/test_helper.hpp"

using nodle::codegen::CheckedTypes;
using nodle::codegen::CodegenError;
using nodle::codegen::to_cpp;

namespace {

// The C++ of `source` after it passed the check, as the CLI does under
// `--check`.
std::string checked_cpp(const std::string &source) {
  std::unique_ptr<nodle::ast::Program> program =
      parser_test::parse_source(source);
  std::vector<const nodle::ast::Program *> programs = {program.get()};

  nodle::types::Environment env;
  nodle::types::Diagnostics diagnostics;
  env.add(programs, diagnostics);
  nodle::types::Dispatch dispatch = nodle::types::overrides_of(env);
  nodle::types::Globals globals =
      nodle::types::verify(env, diagnostics, &dispatch);
  nodle::types::check_cycles(env, globals, diagnostics);
  nodle::types::check_proofs(env, globals, diagnostics,
                             nodle::types::Smt::default_rlimit);
  std::string report;
  for (const auto &diagnostic : diagnostics.all()) {
    report += nodle::types::to_string(diagnostic);
  }
  EXPECT_FALSE(diagnostics.has_errors()) << report;

  CheckedTypes types =
      CheckedTypes::of(env, std::move(globals), std::move(dispatch.choices),
                       std::move(dispatch.tuples));
  return to_cpp(programs, &types);
}

// The code inside `namespace nodle_program`, without the blank lines around.
std::string user_code(const std::string &source) {
  const std::string code = checked_cpp(source);
  const std::string begin = "namespace nodle_program {\n";
  const std::string end = "} // namespace nodle_program\n";

  auto from = code.find(begin) + begin.size();
  std::string inside = code.substr(from, code.find(end) - from);
  auto first = inside.find_first_not_of('\n');
  auto last = inside.find_last_not_of('\n');
  return inside.substr(first, last - first + 1) + "\n";
}

bool contains(const std::string &text, const std::string &part) {
  return text.find(part) != std::string::npos;
}

const std::string kLemmas = "lemma L12():\n"
                            "  prove (1 <= 2) with proof use z3()\n"
                            "lemma L35():\n"
                            "  prove (3 <= 5) with proof use z3()\n";

} // namespace

// ==== Functions ====

TEST(CppErasure, AProofParameterAndItsArgumentAreErased) {
  EXPECT_EQ(user_code(kLemmas + "def raw(x: int, h: x <= 5): int = x\n"
                                "def main(): int = raw(3, L35())\n"),
            R"(long long raw(long long x);
long long main();

long long raw(long long x) {
  return x;
}

long long main() {
  return raw(3LL);
}
)");
}

TEST(CppErasure, AParameterWhoseTypeIsAPropertyIsErased) {
  std::string code =
      user_code(kLemmas + "property LessOrEqual(x: int, y: int):\n"
                          "  such that (x <= y)\n"
                          "def width(x: int, y: int, h: LessOrEqual(x, y)): "
                          "int = y - x\n"
                          "def main(): int = width(1, 2, L12())\n");
  EXPECT_TRUE(contains(code, "long long width(long long x, long long y) {"))
      << code;
  EXPECT_TRUE(contains(code, "return width(1LL, 2LL);")) << code;
}

TEST(CppErasure, ARefinedParameterIsItsBaseType) {
  EXPECT_EQ(user_code("def pred(n: int): int =\n"
                      "  such that (n >= 1)\n"
                      "  n - 1\n"),
            R"(long long pred(long long n);

long long pred(long long n) {
  return (n - 1LL);
}
)");
}

TEST(CppErasure, AFunctionThatReturnsAProofIsErased) {
  std::string code = user_code(kLemmas + "def p(): 1 <= 2 = L12()\n"
                                         "def f(): int = 1\n");
  EXPECT_FALSE(contains(code, " p(")) << code;
  EXPECT_TRUE(contains(code, "long long f()")) << code;
}

TEST(CppErasure, AParameterHidesTheGlobalOfTheSameName) {
  // `raw` the parameter takes one argument, which must stay
  std::string code =
      user_code("def raw(x: int, h: x <= 5): int = x\n"
                "def apply(raw: int -> int, x: int): int = raw(x)\n");
  EXPECT_TRUE(contains(code, "return raw(x);")) << code;
}

TEST(CppErasure, ALambdaParameterHidesTheGlobalOfTheSameName) {
  std::string code = user_code(
      "def raw(x: int, h: x <= 5): int = x\n"
      "def f(): (int -> int) -> int = fun (raw: int -> int) => raw(1)\n");
  EXPECT_TRUE(contains(code, "return raw(1LL);")) << code;
}

// ==== Tuples ====

TEST(CppErasure, TheProofComponentsOfATupleAreErased) {
  std::string code =
      user_code(kLemmas + "def t(): (int, 1 <= 2, bool) = (3, L12(), true)\n");
  EXPECT_TRUE(contains(code, "std::tuple<long long, bool> t() {\n"
                             "  return std::make_tuple(3LL, true);\n"))
      << code;
}

TEST(CppErasure, ATupleWithOneValueLeftIsThatValue) {
  std::string code =
      user_code(kLemmas + "def t(): (1 <= 2, int) = (L12(), 3)\n");
  EXPECT_TRUE(contains(code, "long long t() {\n  return 3LL;\n")) << code;
}

TEST(CppErasure, AVariableThatIsAProofIsErasedFromATuple) {
  std::string code =
      user_code("def keep(x: int, h: x <= 5): (int, x <= 5, bool) = "
                "(x, h, true)\n");
  EXPECT_TRUE(contains(code, "std::tuple<long long, bool> keep(long long x) {\n"
                             "  return std::make_tuple(x, true);\n"))
      << code;
}

TEST(CppErasure, ATupleParameterLosesItsProofComponents) {
  std::string code = user_code("def f(p: (int, 1 <= 2, bool)): int = 1\n");
  EXPECT_TRUE(contains(code, "long long f(std::tuple<long long, bool> p)"))
      << code;
}

TEST(CppErasure, ATupleWithoutProofsIsUnchanged) {
  std::string code = user_code("def t(x: int): (int, bool) = (x, true)\n");
  EXPECT_TRUE(contains(code, "return std::make_tuple(x, true);")) << code;
}

// ==== Classes ====

TEST(CppErasure, AProofFieldIsErasedFromTheStructAndItsConstructor) {
  EXPECT_EQ(user_code(kLemmas +
                      "class Interval(lo: int, hi: int, "
                      "ok: lo <= hi):\n"
                      "  val size: int = hi - lo\n"
                      "def main(): int = Interval(1, 2, L12()).size\n"),
            R"(struct Interval;

long long main();

struct Interval {
  long long lo;
  long long hi;
  long long size;

  Interval(long long lo, long long hi) : lo(lo), hi(hi), size((hi - lo)) {}
};

long long main() {
  return Interval(1LL, 2LL).size;
}
)");
}

TEST(CppErasure, TheProofOfAnInvariantIsErasedFromConstructorCalls) {
  std::string code = user_code(kLemmas + "class Range(lo: int, hi: int):\n"
                                         "  such that (lo <= hi)\n"
                                         "def main(): int = Range(1, 2, "
                                         "L12()).hi\n");
  EXPECT_TRUE(contains(code, "Range(long long lo, long long hi)")) << code;
  EXPECT_TRUE(contains(code, "return Range(1LL, 2LL).hi;")) << code;
}

TEST(CppErasure, AValWithoutInitializerIsAConstructorArgument) {
  std::string code = user_code(kLemmas + "class Account(owner: int):\n"
                                         "  val balance: int\n"
                                         "  val doubled: int = balance * 2\n"
                                         "  such that (balance <= 5)\n"
                                         "def main(): int = Account(7, 3, "
                                         "L35()).doubled\n");
  EXPECT_TRUE(contains(code, "Account(long long owner, long long balance) : "
                             "owner(owner), balance(balance), "
                             "doubled((balance * 2LL)) {}"))
      << code;
  EXPECT_TRUE(contains(code, "return Account(7LL, 3LL).doubled;")) << code;
}

TEST(CppErasure, AProofParameterOfAMethodIsErasedAtEveryCall) {
  std::string code = user_code(
      kLemmas + "class Box(v: int):\n"
                "  method def at(i: int, h: i <= 5): int = v + i\n"
                "  method def twice(): int = at(3, L35()) + self.at(3, L35())\n"
                "def main(): int = Box(1).at(3, L35())\n");
  EXPECT_TRUE(contains(code, "long long at(long long i) const {")) << code;
  EXPECT_TRUE(contains(code, "return (at(3LL) + (*this).at(3LL));")) << code;
  EXPECT_TRUE(contains(code, "return Box(1LL).at(3LL);")) << code;
}

TEST(CppErasure, MethodsOfTheSameNameThatEraseDifferentlyAreAmbiguous) {
  EXPECT_THROW(checked_cpp(kLemmas +
                           "class A(v: int):\n"
                           "  method def at(i: int, h: i <= 5): int = v\n"
                           "class B(v: int):\n"
                           "  method def at(i: int, j: int): int = v\n"
                           "def main(): int = A(1).at(3, L35())\n"),
               CodegenError);
}

// ==== Declarations that are only proofs ====

TEST(CppErasure, ProofsProduceNoCode) {
  std::string code =
      checked_cpp("property LessOrEqual(x: int, y: int):\n"
                  "  such that (x <= y)\n"
                  "lemma Transitive(x: int, y: int, z: int):\n"
                  "  such that (x <= y)\n"
                  "  such that (y <= z)\n"
                  "  prove (x <= z) with proof use z3()\n"
                  "lemma Square(a: int):\n"
                  "  prove (a * a >= 0) with proof use axiom()\n"
                  "lemma Neutral(y: int):\n"
                  "  prove (0 + y == y) with proof use z3()\n"
                  "def sum(x: int, y: int): int = x + y\n"
                  "override def sum(x: int, y: int): int =\n"
                  "  such that (x == 0)\n"
                  "  y\n"
                  "prove equivalence\n"
                  "  use z3()\n"
                  "class Sorted(x: int, y: int, z: int):\n"
                  "  such that (x <= y)\n"
                  "  such that (y <= z)\n"
                  "  prove (x <= z) with proof use Transitive(x, y, z)\n");
  for (const char *proof :
       {"LessOrEqual", "Transitive", "Square", "Neutral", "axiom", "z3"}) {
    EXPECT_FALSE(contains(code, proof)) << proof << " in\n" << code;
  }
  EXPECT_TRUE(contains(code, "long long sum_base(long long x, long long y) {\n"
                             "  return (x + y);\n"))
      << code;
  EXPECT_TRUE(contains(code, "long long sum_override_1(long long x, "
                             "long long y) {\n"
                             "  return y;\n"))
      << code;
  EXPECT_TRUE(contains(code, "Sorted(long long x, long long y, long long z)"))
      << code;
}

// ==== Overridden functions ====

namespace {

const std::string kSum = "def sum(x: int, y: int): int = x + y\n"
                         "override def sum(x: int, y: int): int =\n"
                         "  such that (x == 0)\n"
                         "  y\n"
                         "prove equivalence\n"
                         "  use z3()\n"
                         "override def sum(x: int, y: int): int =\n"
                         "  such that (y == 0)\n"
                         "  x\n"
                         "prove equivalence\n"
                         "  use z3()\n";

} // namespace

TEST(CppOverrides, EachImplementationIsAFunction) {
  std::string code = user_code(kSum);
  EXPECT_TRUE(contains(code, "long long sum_base(long long x, long long y);\n"
                             "long long sum_override_1(long long x, "
                             "long long y);\n"
                             "long long sum_override_2(long long x, "
                             "long long y);\n"))
      << code;
  EXPECT_TRUE(contains(code, "long long sum_override_2(long long x, "
                             "long long y) {\n"
                             "  return x;\n"))
      << code;
}

TEST(CppOverrides, ACallUsesTheLastOverrideWhoseConditionsAreObvious) {
  // sum(0, 0) meets the conditions of both overrides: the last one wins
  std::string code = user_code(kSum + "def main(): int =\n"
                                      "  println((sum(1, 2), sum(0, 2), "
                                      "sum(2, 0), sum(0, 0)))\n");
  EXPECT_TRUE(contains(code, "return println(std::make_tuple(sum_base(1LL, "
                             "2LL), sum_override_1(0LL, 2LL), "
                             "sum_override_2(2LL, 0LL), "
                             "sum_override_2(0LL, 0LL)));"))
      << code;
}

TEST(CppOverrides, ACallUsesTheHypothesesInScope) {
  std::string code = user_code(kSum + "def first(a: int, b: int): int =\n"
                                      "  such that (a == 0)\n"
                                      "  sum(a, b)\n"
                                      "def any(a: int, b: int): int = "
                                      "sum(a, b)\n");
  EXPECT_TRUE(contains(code, "long long first(long long a, long long b) {\n"
                             "  return sum_override_1(a, b);\n"))
      << code;
  EXPECT_TRUE(contains(code, "long long any(long long a, long long b) {\n"
                             "  return sum_base(a, b);\n"))
      << code;
}

TEST(CppOverrides, AFunctionValueIsTheOriginal) {
  std::string code =
      user_code(kSum + "def apply(f: int -> int -> int): int = f(1)(2)\n"
                       "def g(): int = apply(fun (a: int) => fun (b: int) => "
                       "sum(a, b))\n");
  EXPECT_TRUE(contains(code, "return sum_base(a, b);")) << code;
}
