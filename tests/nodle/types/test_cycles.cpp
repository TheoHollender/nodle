#include <gtest/gtest.h>

#include <memory>
#include <string>
#include <vector>

#include "nodle/ast/ast.hpp"
#include "nodle/io/file.hpp"
#include "nodle/lexer/lexer.hpp"
#include "nodle/parser/parser.hpp"
#include "nodle/types/cycles.hpp"
#include "nodle/types/diagnostic.hpp"
#include "nodle/types/elaborate.hpp"
#include "nodle/types/environment.hpp"

using namespace nodle::types;
using nodle::io::SourceFile;

namespace {

class CycleCheck : public ::testing::Test {
protected:
  Environment env_;
  Diagnostics diagnostics_;
  std::unique_ptr<nodle::ast::Program> program_;

  // Adds `source` to the environment, then runs the cycle check. The
  // environment itself must report nothing.
  void check(const std::string &source) {
    auto file = SourceFile::from_string("prog.nodle", source);
    auto tokens = nodle::lexer::Lexer().lex(file);
    program_ = nodle::parser::Parser().parse(
        std::make_shared<nodle::parser::ParserContext>(std::move(tokens)));
    env_.add({program_.get()}, diagnostics_);
    ASSERT_TRUE(diagnostics_.all().empty());
    check_cycles(env_, diagnostics_);
  }

  std::vector<std::string> messages() const {
    std::vector<std::string> result;
    for (const Diagnostic &d : diagnostics_.all()) {
      result.push_back(d.message);
    }
    return result;
  }
};

using Messages = std::vector<std::string>;

} // namespace

TEST_F(CycleCheck, CallsWithoutACycleAreAccepted) {
  check("def f(x: int): int = g(x) + h(x)\n"
        "def g(x: int): int = h(x)\n"
        "def h(x: int): int = x");
  EXPECT_EQ(messages(), Messages{});
}

TEST_F(CycleCheck, AFunctionThatCallsItself) {
  check("def f(x: int): int = f(x - 1)");
  EXPECT_EQ(messages(),
            Messages{"recursive definitions are not supported: f -> f"});
}

TEST_F(CycleCheck, MutualRecursionIsReportedOnceAtTheFirstDefinition) {
  check("def h(x: int): int = x\n"
        "def f(x: int): int = g(x)\n"
        "def g(x: int): int = h(f(x))");
  EXPECT_EQ(messages(),
            Messages{"recursive definitions are not supported: f -> g -> f"});
  EXPECT_EQ(diagnostics_.all()[0].location.text().substr(0, 5), "def f");
}

TEST_F(CycleCheck, APropertyThatFollowsItself) {
  check("property P(x: int):\n"
        "  such that (x follows P())");
  EXPECT_EQ(messages(),
            Messages{"recursive definitions are not supported: P -> P"});
}

TEST_F(CycleCheck, MethodsOfAClass) {
  check("class C(x: int):\n"
        "  method def m(): int = n()\n"
        "  method def n(): int = m()");
  EXPECT_EQ(messages(), Messages{"recursive definitions are not supported: "
                                 "C.m -> C.n -> C.m"});
}

TEST_F(CycleCheck, AMethodMayCallAFunctionThatTakesTheClass) {
  check("def surface(r: Rect): int = 0\n"
        "def make(): Rect = Rect(1, 2)\n"
        "class Rect(w: int, h: int):\n"
        "  method def area(): int = surface(self)");
  EXPECT_EQ(messages(), Messages{});
}

TEST_F(CycleCheck, LemmasAreNotDefinitions) {
  check("def f(x: int): int = x\n"
        "lemma L(x: int):\n"
        "  prove (f(x) == f(x)) with proof use L(x)");
  EXPECT_EQ(messages(), Messages{});
}

TEST_F(CycleCheck, AFieldAccessIsNotSupportedYet) {
  auto file = SourceFile::from_string("prog.nodle", "class P(x: int):\n"
                                                    "  val y: int = x\n"
                                                    "def f(p: P): int = p.x");
  auto tokens = nodle::lexer::Lexer().lex(file);
  program_ = nodle::parser::Parser().parse(
      std::make_shared<nodle::parser::ParserContext>(std::move(tokens)));
  env_.add({program_.get()}, diagnostics_);

  try {
    check_cycles(env_, diagnostics_);
    FAIL() << "expected an ElabError";
  } catch (const ElabError &err) {
    EXPECT_EQ(std::string(err.what()),
              "`.x` in a definition is not supported by the recursion check "
              "yet");
    EXPECT_EQ(err.location.text(), "p.x");
  }
}
