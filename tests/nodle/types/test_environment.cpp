#include <gtest/gtest.h>

#include <memory>
#include <string>
#include <vector>

#include "nodle/ast/ast.hpp"
#include "nodle/io/file.hpp"
#include "nodle/io/location.hpp"
#include "nodle/lexer/lexer.hpp"
#include "nodle/parser/parser.hpp"
#include "nodle/types/diagnostic.hpp"
#include "nodle/types/environment.hpp"
#include "nodle/types/term.hpp"

using namespace nodle::types;
using nodle::io::SourceFile;
using nodle::io::SourceLocation;

namespace {

class EnvironmentTest : public ::testing::Test {
protected:
  Environment env_;
  Diagnostics diagnostics_;
  std::vector<SourceFile::Ptr> files_;
  std::vector<std::unique_ptr<nodle::ast::Program>> programs_;

  // Parses `source` as the file `path`; `check` adds every parsed file.
  void file(const std::string &path, const std::string &source) {
    files_.push_back(SourceFile::from_string(path, source));
    auto tokens = nodle::lexer::Lexer().lex(files_.back());
    programs_.push_back(nodle::parser::Parser().parse(
        std::make_shared<nodle::parser::ParserContext>(std::move(tokens))));
  }

  void check() {
    std::vector<const nodle::ast::Program *> programs;
    for (const auto &program : programs_) {
      programs.push_back(program.get());
    }
    env_.add(programs, diagnostics_);
  }

  // The messages, each prefixed by `error: ` or `warning: `.
  std::vector<std::string> messages() const {
    std::vector<std::string> result;
    for (const Diagnostic &d : diagnostics_.all()) {
      result.push_back(
          (d.severity == Severity::Error ? "error: " : "warning: ") +
          d.message);
    }
    return result;
  }

  std::string type_of(const std::string &name) const {
    const GlobalEntry *entry = env_.find(name);
    return entry == nullptr ? "<missing>" : to_string(entry->type);
  }
};

using Messages = std::vector<std::string>;

} // namespace

// ==== Declarations ====

TEST_F(EnvironmentTest, EachDeclarationKindIsAdded) {
  file("prog.nodle", "def f(x: int): int = x + 1\n"
                     "property Small(x: int):\n"
                     "  such that (x <= 10)\n"
                     "lemma L(x: int):\n"
                     "  such that (x <= 1)\n"
                     "  prove (x <= 2) with proof ()");
  check();

  EXPECT_EQ(messages(), Messages{});
  ASSERT_NE(env_.find("f"), nullptr);
  EXPECT_EQ(env_.find("f")->kind, GlobalKind::Definition);
  EXPECT_NE(env_.find("f")->value, nullptr);
  EXPECT_EQ(env_.find("Small")->kind, GlobalKind::Property);
  EXPECT_EQ(env_.find("L")->kind, GlobalKind::Lemma);
  EXPECT_EQ(env_.find("L")->value, nullptr);
  EXPECT_EQ(type_of("f"), "(int -> int)");
  EXPECT_EQ(env_.find("missing"), nullptr);
}

TEST_F(EnvironmentTest, AClassAddsTheGlobalsItGenerates) {
  file("prog.nodle", "class Point(x: int, y: int):\n"
                     "  method def norm1(): int = x + y");
  check();

  EXPECT_EQ(messages(), Messages{});
  for (const char *name :
       {"Point", "Point.mk", "Point.x", "Point.y", "Point.norm1"}) {
    EXPECT_NE(env_.find(name), nullptr) << name;
  }
  EXPECT_EQ(env_.find("Point")->kind, GlobalKind::Class);
}

TEST_F(EnvironmentTest, ClassesAreAddedFirst) {
  file("prog.nodle", "def origin(): Point = Point(0, 0)\n"
                     "class Point(x: int, y: int):\n"
                     "  val z: int = x");
  check();

  EXPECT_EQ(messages(), Messages{});
  ASSERT_FALSE(env_.globals().empty());
  EXPECT_EQ(env_.globals().front().name, "Point");
  EXPECT_EQ(env_.globals().back().name, "origin");
}

// ==== Names ====

TEST_F(EnvironmentTest, ADeclarationMayMentionALaterOne) {
  file("prog.nodle", "def f(x: int): int = g(x)\n"
                     "def g(x: int): int = x");
  check();

  EXPECT_EQ(messages(), Messages{});
  EXPECT_NE(env_.find("f"), nullptr);
}

TEST_F(EnvironmentTest, NamesAreSharedAcrossFiles) {
  file("lib.nodle", "property Small(x: int):\n"
                    "  such that (x <= 10)");
  file("prog.nodle", "lemma L(x: int):\n"
                     "  such that (x follows Small())\n"
                     "  prove (x <= 10) with proof ()");
  check();

  EXPECT_EQ(messages(), Messages{});
  EXPECT_EQ(type_of("L"), "(forall (x: int). (Small(x) -> (x <= 10)))");
}

TEST_F(EnvironmentTest, ADuplicateIsAnErrorAtTheSecondDeclaration) {
  file("lib.nodle", "def f(x: int): int = x");
  file("prog.nodle", "def f(x: int): int = x + 1");
  check();

  EXPECT_EQ(messages(), Messages{"error: duplicate name `f`"});
  EXPECT_EQ(diagnostics_.all()[0].location.file()->path().string(),
            "prog.nodle");
  // the first one is kept
  EXPECT_EQ(to_string(env_.find("f")->value), "(fun (x: int) => x)");
}

TEST_F(EnvironmentTest, AnUnknownNameIsAnErrorAndTheRestIsAdded) {
  file("prog.nodle", "def f(x: int): int = y\n"
                     "def g(x: int): int = x");
  check();

  EXPECT_EQ(messages(), Messages{"error: unknown name `y`"});
  EXPECT_EQ(diagnostics_.all()[0].location.text(), "y");
  EXPECT_EQ(env_.find("f"), nullptr);
  EXPECT_NE(env_.find("g"), nullptr);
}

// ==== Axioms ====

TEST_F(EnvironmentTest, AxiomsAreCountedPerFile) {
  file("lib.nodle", "lemma A(x: int):\n"
                    "  prove (x * x >= 0) with proof use axiom()\n"
                    "lemma B(x: int):\n"
                    "  prove (x <= x) with proof ()\n"
                    "lemma C(x: int):\n"
                    "  prove (x + x >= 0) with proof use axiom()");
  file("prog.nodle", "def f(x: int): int = x");
  check();

  EXPECT_EQ(messages(), Messages{});
  EXPECT_EQ(env_.find("A")->kind, GlobalKind::Axiom);
  EXPECT_EQ(env_.find("B")->kind, GlobalKind::Lemma);
  EXPECT_EQ(env_.axiom_count(*files_[0]), 2u);
  EXPECT_EQ(env_.axiom_count(*files_[1]), 0u);
}

TEST_F(EnvironmentTest, AxiomMustBeTheWholeProof) {
  file("prog.nodle", "lemma A(x: int):\n"
                     "  prove (x <= x) with proof use B(x); use axiom()\n"
                     "lemma B(x: int):\n"
                     "  prove (x <= x) with proof use axiom(x)");
  check();

  EXPECT_EQ(messages(), (Messages{"error: `use axiom()` must be the whole "
                                  "proof",
                                  "error: `use axiom()` takes no argument"}));
  EXPECT_EQ(env_.find("A")->kind, GlobalKind::Lemma);
  EXPECT_EQ(env_.axiom_count(*files_[0]), 0u);
}

TEST_F(EnvironmentTest, AnOverrideIsALemmaAndNotADuplicate) {
  file("prog.nodle", "def sum(x: int, y: int): int = x + y\n"
                     "override def sum(x: int, y: int): int =\n"
                     "  such that (x == 0)\n"
                     "  y\n"
                     "prove equivalence\n"
                     "  use ZeroIsNeutral(y)");
  check();

  EXPECT_EQ(messages(), Messages{});
  EXPECT_EQ(to_string(env_.find("sum")->value),
            "(fun (x: int) => (fun (y: int) => (x + y)))");
  const GlobalEntry *lemma = env_.find("sum.override.1");
  ASSERT_NE(lemma, nullptr);
  EXPECT_EQ(lemma->kind, GlobalKind::Lemma);
  EXPECT_EQ(to_string(lemma->type),
            "(forall (x: int). (forall (y: int). ((x == 0) -> "
            "Eq(int, sum(x, y), y))))");
}

TEST_F(EnvironmentTest, AnOverrideNeedsAFunction) {
  file("prog.nodle", "override def sum(x: int, y: int): int =\n"
                     "  such that (x == 0)\n"
                     "  y\n"
                     "prove equivalence\n"
                     "  use z3()");
  check();

  EXPECT_EQ(messages(),
            Messages{"error: `override` of `sum`, which is not a function"});
}

// ==== Declarations that are not checked ====

TEST_F(EnvironmentTest, AGraphIsNotChecked) {
  auto file = SourceFile::from_string("prog.nodle", "graph G");
  nodle::ast::Program program(SourceLocation(file, 0, 7));
  auto graph =
      std::make_unique<nodle::ast::GraphDecl>(SourceLocation(file, 0, 7));
  graph->name = "G";
  program.decls.push_back(std::move(graph));
  env_.add({&program}, diagnostics_);

  EXPECT_EQ(messages(), Messages{"warning: graph `G` is not checked"});
  EXPECT_EQ(env_.find("G"), nullptr);
}

TEST_F(EnvironmentTest, AnUncheckedClassIsAWarning) {
  file("prog.nodle", "class Node(next: Node):\n"
                     "  val value: int = 1");
  check();

  EXPECT_EQ(messages(), Messages{"warning: class `Node` is not checked: "
                                 "recursive class Node: field next mentions "
                                 "Node"});
  EXPECT_EQ(env_.find("Node"), nullptr);
}

// ==== Failures from the plan (step 4) ====

TEST_F(EnvironmentTest, AnUnknownVariableInALemmaIsReportedAtItsLocation) {
  file("prog.nodle", "lemma L(x: int):\n"
                     "  prove (x <= z) with proof ()");
  check();

  EXPECT_EQ(messages(), Messages{"error: unknown name `z`"});
  EXPECT_EQ(diagnostics_.all()[0].location.text(), "z");
  EXPECT_EQ(env_.find("L"), nullptr);
}

TEST_F(EnvironmentTest, AnUnknownPropertyIsReportedAtItsLocation) {
  file("prog.nodle", "lemma L(x: int):\n"
                     "  such that (x follows Small())\n"
                     "  prove (x <= 10) with proof ()");
  check();

  EXPECT_EQ(messages(), Messages{"error: unknown name `Small`"});
  EXPECT_EQ(diagnostics_.all()[0].location.text(), "(x follows Small())");
}

TEST_F(EnvironmentTest, ADuplicateLemmaAcrossFiles) {
  file("lib.nodle", "lemma L(x: int):\n"
                    "  prove (x <= x) with proof ()");
  file("prog.nodle", "def f(x: int): int = x\n"
                     "lemma L(y: int):\n"
                     "  prove (y >= y) with proof ()");
  check();

  EXPECT_EQ(messages(), Messages{"error: duplicate name `L`"});
  const Diagnostic &duplicate = diagnostics_.all()[0];
  EXPECT_EQ(duplicate.location.file()->path().string(), "prog.nodle");
  EXPECT_EQ(duplicate.location.text().substr(0, 7), "lemma L");
  EXPECT_EQ(type_of("L"), "(forall (x: int). (x <= x))");
}
