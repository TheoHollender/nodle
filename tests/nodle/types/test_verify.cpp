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
#include "nodle/types/term.hpp"
#include "nodle/types/verify.hpp"

using namespace nodle::types;
using nodle::io::SourceFile;

namespace {

class Verify : public ::testing::Test {
protected:
  Environment env_;
  Diagnostics diagnostics_;
  Globals globals_;
  std::unique_ptr<nodle::ast::Program> program_;

  void verify_source(const std::string &source) {
    auto file = SourceFile::from_string("prog.nodle", source);
    auto tokens = nodle::lexer::Lexer().lex(file);
    program_ = nodle::parser::Parser().parse(
        std::make_shared<nodle::parser::ParserContext>(std::move(tokens)));
    env_.add({program_.get()}, diagnostics_);
    globals_ = verify(env_, diagnostics_);
  }

  std::vector<std::string> messages() const {
    std::vector<std::string> result;
    for (const Diagnostic &d : diagnostics_.all()) {
      result.push_back(d.message);
    }
    return result;
  }

  // The normal form of the global `name`, printed.
  std::string value_of(const std::string &name) {
    Normalizer norm(globals_);
    return to_string(
        norm.normalize({}, make(nodle::types::core::Global{name})));
  }
};

using Messages = std::vector<std::string>;

} // namespace

TEST_F(Verify, TypesAndValuesAreChecked) {
  verify_source("def inc(x: int): int = x + 1\n"
                "def two(): int = inc(1)");

  EXPECT_EQ(messages(), Messages{});
  ASSERT_EQ(globals_.count("inc"), 1u);
  EXPECT_TRUE(globals_["inc"].transparent);
  EXPECT_EQ(to_string(globals_["inc"].type), "(int -> int)");
  EXPECT_EQ(value_of("two"), "2");
}

TEST_F(Verify, AValueOfTheWrongTypeIsAnErrorAtTheValue) {
  verify_source("def f(): int = true\n"
                "def g(): int = f() + 1");

  EXPECT_EQ(messages(), Messages{"expected int, got bool"});
  EXPECT_EQ(diagnostics_.all()[0].location.text(), "true");
  // f keeps its type, so g still checks; f has no value.
  EXPECT_EQ(globals_["f"].value, nullptr);
  EXPECT_NE(globals_["g"].value, nullptr);
}

TEST_F(Verify, ACallToARefinedFunctionNeedsItsPrecondition) {
  // pred(one()) needs `0 < one()`: no hypothesis proves it, and z3 does not
  // exist yet.
  verify_source("def pred(x: int): int =\n"
                "  such that (0 < x)\n"
                "  x - 1\n"
                "def one(): int = 1\n"
                "def f(): int = pred(one())");

  EXPECT_EQ(messages(), Messages{"expected (exists (x: int). Lt(0, x)), "
                                 "could not prove Lt(0, 1)"});
}

TEST_F(Verify, AnEqualityPreconditionIsProvedByUnfolding) {
  // `one() == 1` holds by computation once `one` is checked: it is earlier.
  verify_source("def one(): int = 1\n"
                "def only_one(x: int): int =\n"
                "  such that (x == 1)\n"
                "  x\n"
                "def f(): int = only_one(one())");

  EXPECT_EQ(messages(), Messages{});
  EXPECT_EQ(value_of("f"), "1");
}

TEST_F(Verify, ADefinitionOnlyUnfoldsTheOnesCheckedBeforeIt) {
  // `one` is checked after `f`, so it is opaque while `f` is checked.
  verify_source("def only_one(x: int): int =\n"
                "  such that (x == 1)\n"
                "  x\n"
                "def f(): int = only_one(one())\n"
                "def one(): int = 1");

  EXPECT_EQ(messages(), Messages{"expected (exists (x: int). Eq(int, x, 1)), "
                                 "could not prove Eq(int, one, 1)"});
}

TEST_F(Verify, ARecursiveDefinitionDoesNotMakeTheCheckLoop) {
  // Rejected by the cycle check; here it is only checked against its type.
  verify_source("def f(x: int): int = f(x - 1)");
  EXPECT_EQ(messages(), Messages{});
}

TEST_F(Verify, AClassIsOpaqueAndItsConstructorComputes) {
  verify_source("class Point(x: int, y: int):\n"
                "  val norm1: int = x + y\n"
                "def three(): int = Point(3, 2).x\n"
                "def five(): int = Point(3, 2).norm1");

  EXPECT_EQ(messages(), Messages{});
  EXPECT_FALSE(globals_["Point"].transparent);
  EXPECT_NE(globals_["Point"].value, nullptr);
  EXPECT_TRUE(globals_["Point.mk"].transparent);
  EXPECT_EQ(value_of("three"), "3");
  EXPECT_EQ(value_of("five"), "5");
}

TEST_F(Verify, LemmasOnlyHaveTheirStatementChecked) {
  verify_source("lemma L(x: int):\n"
                "  such that (x <= 1)\n"
                "  prove (x <= 2) with proof ()");

  EXPECT_EQ(messages(), Messages{});
  EXPECT_EQ(to_string(globals_["L"].type),
            "(forall (x: int). (Le(x, 1) -> Le(x, 2)))");
  EXPECT_EQ(globals_["L"].value, nullptr);
}

TEST_F(Verify, AStatementThatIsNotATypeIsAnError) {
  verify_source("lemma L(x: int):\n"
                "  prove (x + 1) with proof ()");
  EXPECT_EQ(messages(), Messages{"expected Type, got int"});
  EXPECT_EQ(globals_.count("L"), 0u);
}

// ---- Built-in functions ---------------------------------------------------

TEST_F(Verify, PrintlnTakesAnyPrintableValue) {
  verify_source("def a(): int = println(42)\n"
                "def b(): int = println(true)\n"
                "def c(): int = println((1, (true, 2)))\n"
                "def d(x: int): int = such that (x > 0) println(x)\n");

  EXPECT_EQ(messages(), Messages{});
  EXPECT_EQ(to_string(globals_["a"].value), "builtin.println(int, 42)");
}

TEST_F(Verify, PrintlnRejectsAValueItCannotPrint) {
  verify_source("class P(x: int):\n"
                "    val y: int = x\n"
                "def f(p: P): int = println(p)\n");

  EXPECT_EQ(messages(), Messages{"cannot print a value of type P"});
}

TEST_F(Verify, AProgramMayDefineItsOwnPrintln) {
  verify_source("def println(x: int): int = x + 1\n"
                "def two(): int = println(1)\n");

  EXPECT_EQ(messages(), Messages{});
  EXPECT_EQ(value_of("two"), "2");
}
