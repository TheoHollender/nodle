#include <gtest/gtest.h>

#include <memory>
#include <string>

#include "nodle/ast/ast.hpp"
#include "nodle/codegen/program.hpp"
#include "nodle/io/file.hpp"
#include "nodle/io/location.hpp"

#include "../parser/grammar/test_helper.hpp"

using namespace nodle::ast;
using nodle::codegen::CodegenError;
using nodle::codegen::to_cpp;
using nodle::io::SourceFile;
using nodle::io::SourceLocation;

namespace {

// The whole C++ file generated for `source`.
std::string translation(const std::string &source) {
  return to_cpp(*parser_test::parse_source(source));
}

// The code generated inside `namespace nodle_program`, without the blank
// lines around it.
std::string user_code(const std::string &source) {
  const std::string code = translation(source);
  const std::string begin = "namespace nodle_program {\n";
  const std::string end = "} // namespace nodle_program\n";

  auto from = code.find(begin) + begin.size();
  std::string inside = code.substr(from, code.find(end) - from);

  auto first = inside.find_first_not_of('\n');
  if (first == std::string::npos) {
    return "";
  }
  auto last = inside.find_last_not_of('\n');
  return inside.substr(first, last - first + 1) + "\n";
}

bool contains(const std::string &text, const std::string &part) {
  return text.find(part) != std::string::npos;
}

} // namespace

// ==== Functions ====

TEST(CppProgram, FunctionIsDeclaredThenDefined) {
  EXPECT_EQ(user_code("def sum(x: int, y: int): int = x + y"),
            R"(long long sum(long long x, long long y);

long long sum(long long x, long long y) {
  return (x + y);
}
)");
}

TEST(CppProgram, FunctionsCanBeUsedBeforeTheirDefinition) {
  EXPECT_EQ(user_code("def f(): int = g(1)\n"
                      "def g(x: int): (int, bool) = (x, true)"),
            R"(long long f();
std::tuple<long long, bool> g(long long x);

long long f() {
  return g(1LL);
}

std::tuple<long long, bool> g(long long x) {
  return std::make_tuple(x, true);
}
)");
}

// ==== Classes ====

TEST(CppProgram, ClassBecomesAStruct) {
  EXPECT_EQ(user_code("class Point(x: int, y: int):\n"
                      "  val norm1: int = x + y\n"
                      "  method def dot(other: Point): int =\n"
                      "    x * other.x + self.y * other.y"),
            R"(struct Point;

struct Point {
  long long x;
  long long y;
  long long norm1;

  Point(long long x, long long y) : x(x), y(y), norm1((x + y)) {}

  long long dot(Point other) const {
    return ((x * other.x) + ((*this).y * other.y));
  }
};
)");
}

TEST(CppProgram, AValWithoutInitializerIsAFieldTheConstructorTakes) {
  // after the parameters, before the `val`s with an initializer, which may
  // read it
  EXPECT_EQ(user_code("class Account(owner: int):\n"
                      "  val doubled: int = balance * 2\n"
                      "  val balance: int\n"),
            R"(struct Account;

struct Account {
  long long owner;
  long long balance;
  long long doubled;

  Account(long long owner, long long balance) : owner(owner), balance(balance), doubled((balance * 2LL)) {}
};
)");
}

TEST(CppProgram, ClassWithoutFields) {
  EXPECT_EQ(user_code("class Origin():\n"
                      "  method def zero(): int = 0"),
            R"(struct Origin;

struct Origin {
  Origin() {}

  long long zero() const {
    return 0LL;
  }
};
)");
}

TEST(CppProgram, ClassesComeBeforeTheFunctionsThatUseThem) {
  EXPECT_EQ(user_code("def area(r: Rect): int = r.w * r.h\n"
                      "class Rect(w: int, h: int):\n"
                      "  method def area(): int = area(self)"),
            R"(struct Rect;

long long area(Rect r);

struct Rect {
  long long w;
  long long h;

  Rect(long long w, long long h) : w(w), h(h) {}

  long long area() const {
    return area((*this));
  }
};

long long area(Rect r) {
  return (r.w * r.h);
}
)");
}

// ==== Function values ====

TEST(CppProgram, FunctionsTakeAndReturnFunctionValues) {
  EXPECT_EQ(
      user_code("def twice(f: int -> int, x: int): int = f(f(x))\n"
                "def adder(n: int): int -> int = fun (x: int) => x + n"),
      R"(long long twice(std::function<long long(long long)> f, long long x);
std::function<long long(long long)> adder(long long n);

long long twice(std::function<long long(long long)> f, long long x) {
  return f(f(x));
}

std::function<long long(long long)> adder(long long n) {
  return [=](long long x) { return (x + n); };
}
)");
}

TEST(CppProgram, LambdasInAClassCaptureTheObject) {
  std::string code = user_code("class Counter(n: int):\n"
                               "  val inc: int -> int = fun (x: int) => x + n\n"
                               "  method def add(): int -> int =\n"
                               "    fun (x: int) => x + self.n");

  EXPECT_TRUE(
      contains(code, "inc([=, this](long long x) { return (x + n); })"));
  EXPECT_TRUE(contains(code, "return [=, this](long long x) { "
                             "return (x + (*this).n); };"));
}

// ==== Overridden functions ====

TEST(CppProgram, WithoutTheCheckEveryCallUsesTheOriginal) {
  std::string code = user_code("def sum(x: int, y: int): int = x + y\n"
                               "override def sum(x: int, y: int): int =\n"
                               "  such that (x == 0)\n"
                               "  y\n"
                               "prove equivalence ()\n"
                               "def main(): int = sum(0, 2)\n");
  EXPECT_TRUE(contains(code, "long long sum_override_1(long long x, "
                             "long long y) {\n  return y;\n"))
      << code;
  EXPECT_TRUE(contains(code, "return sum_base(0LL, 2LL);")) << code;
}

// ==== Verification ====

// An overridden function has one C++ function per implementation; the method
// overrides are not compiled yet.
TEST(CppProgram, VerificationIsSkipped) {
  EXPECT_EQ(user_code("property Small(x: int):\n"
                      "  such that (x < 10)\n"
                      "lemma Trivial(x: int):\n"
                      "  prove (x == x) with proof ()\n"
                      "def f(x: int): int =\n"
                      "  such that x follows Small()\n"
                      "  x\n"
                      "override def f(x: int): int =\n"
                      "  such that (x == 0)\n"
                      "  0\n"
                      "prove equivalence ()\n"
                      "class C(x: int):\n"
                      "  such that x follows Small()\n"
                      "  prove (x == x) with proof use Trivial(x)\n"
                      "  method def g(): int = x\n"
                      "  method override def g(): int =\n"
                      "    such that (x == 0)\n"
                      "    0\n"
                      "  prove equivalence ()"),
            R"(struct C;

long long f_base(long long x);
long long f_override_1(long long x);

struct C {
  long long x;

  C(long long x) : x(x) {}

  long long g() const {
    return x;
  }
};

long long f_base(long long x) {
  return x;
}

long long f_override_1(long long x) {
  return 0LL;
}
)");
}

TEST(CppProgram, ProgramWithOnlyVerification) {
  EXPECT_EQ(user_code("lemma Trivial(x: int):\n"
                      "  prove (x == x) with proof ()"),
            "");
}

// ==== Whole file ====

TEST(CppProgram, StartsWithThePrelude) {
  std::string code = translation("def f(): int = 1");

  EXPECT_EQ(code.rfind("// Generated by the Nodle compiler from t.nodle.\n", 0),
            0u);
  EXPECT_TRUE(contains(code, "#include <iostream>"));
  EXPECT_TRUE(contains(code, "long long println(const T &value)"));
}

TEST(CppProgram, MainIsTheEntryPoint) {
  std::string entry_point = "\nint main() { return nodle_program::main(); }\n";

  EXPECT_TRUE(translation("def main(): int = println(42)")
                  .ends_with("} // namespace nodle_program\n" + entry_point));
  EXPECT_FALSE(contains(translation("def f(): int = 1"), entry_point));
  EXPECT_FALSE(contains(translation("def main(x: int): int = x"), entry_point));
}

// ==== Several files ====

namespace {

std::unique_ptr<Program> parse_file(const std::string &path,
                                    const std::string &source) {
  nodle::lexer::Lexer lexer;
  auto ctx = std::make_shared<nodle::parser::ParserContext>(
      lexer.lex(SourceFile::from_string(path, source)));
  return nodle::parser::Parser().parse(ctx);
}

} // namespace

TEST(CppProgram, SeveralFilesMakeOneTranslationUnit) {
  // `Point` is declared in the second file and used in the first
  auto main = parse_file("main.nodle", "def main(): int = norm(Point(1, 2))");
  auto lib = parse_file("lib.nodle", "class Point(x: int, y: int):\n"
                                     "  val sum: int = x + y\n"
                                     "def norm(p: Point): int = p.sum");
  std::string code = to_cpp({main.get(), lib.get()});

  EXPECT_EQ(code.rfind("// Generated by the Nodle compiler from main.nodle, "
                       "lib.nodle.\n",
                       0),
            0u)
      << code;
  EXPECT_TRUE(contains(code, "struct Point;\n\nlong long main();\n"
                             "long long norm(Point p);\n"))
      << code;
  EXPECT_TRUE(contains(code, "int main() { return nodle_program::main(); }"));
}

// ==== Types without a C++ representation ====

TEST(CppProgram, TypeParametersAreNotCompiled) {
  EXPECT_THROW(translation("def id(A: Type, x: A): A = x"), CodegenError);
}

TEST(CppProgram, UnknownTypeNamesAreNotCompiled) {
  // `Matrix` is not a class of the program
  EXPECT_THROW(translation("def f(m: Matrix): int = 1"), CodegenError);
  EXPECT_THROW(translation("def f(): Matrix = 1"), CodegenError);
  EXPECT_THROW(translation("class C(m: Matrix):\n  val x: int = 1"),
               CodegenError);
  EXPECT_THROW(translation("class C():\n  val m: Matrix = 1"), CodegenError);
  EXPECT_THROW(translation("class C():\n"
                           "  method def f(m: Matrix): int = 1"),
               CodegenError);
}

TEST(CppProgram, DependentTypesAreNotCompiled) {
  EXPECT_THROW(translation("class Vec(n: int):\n  val size: int = n\n"
                           "def f(n: int): Vec(n) = Vec(n)"),
               CodegenError);
  EXPECT_THROW(translation("def f(x: int, h: x <= 1): int = x"), CodegenError);
}

TEST(CppProgram, GraphsAreAnErrorAtTheirLocation) {
  auto file = SourceFile::from_string("test.nodle", "def f(): int = 1 graph");
  SourceLocation graph(file, 17, 5);
  Program program(SourceLocation(file, 0, 22));
  program.decls.push_back(std::make_unique<GraphDecl>(graph));

  try {
    to_cpp(program);
    FAIL() << "expected a CodegenError";
  } catch (const CodegenError &err) {
    EXPECT_EQ(err.location.offset(), graph.offset());
    EXPECT_EQ(err.location.length(), graph.length());
  }
}
