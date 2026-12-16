#include <gtest/gtest.h>

#include <string>

#include "nodle/ast/ast.hpp"
#include "nodle/codegen/expressions.hpp"
#include "nodle/io/file.hpp"
#include "nodle/io/location.hpp"

#include "../parser/grammar/test_helper.hpp"

using namespace nodle::ast;
using nodle::codegen::cpp_expression;
using nodle::codegen::cpp_parameters;
using nodle::codegen::cpp_type;
using nodle::io::SourceFile;
using nodle::io::SourceLocation;

namespace {

// The C++ translation of the Nodle expression `expr`.
std::string expression(const std::string &expr) {
  auto program = parser_test::parse_source("def f(): int = " + expr);
  return cpp_expression(*parser_test::only_function(*program).body,
                        {"Point"});
}

// The C++ translation of the Nodle type `type`.
std::string type(const std::string &type) {
  auto program = parser_test::parse_source("def f(): " + type + " = 1");
  return cpp_type(*parser_test::only_function(*program).return_type,
                  {"Point"});
}

// The C++ translation of the Nodle parameters `params`.
std::string parameters(const std::string &params) {
  auto program = parser_test::parse_source("def f(" + params + "): int = 1");
  return cpp_parameters(parser_test::only_function(*program).params,
                        {"Point"});
}

SourceLocation loc() {
  static SourceFile::Ptr file = SourceFile::from_string("test.nodle", "x");
  return SourceLocation(file, 0, 1);
}

} // namespace

// ==== Types ====

TEST(CppTypes, Primitives) {
  EXPECT_EQ(type("int"), "long long");
  EXPECT_EQ(type("float"), "double");
  EXPECT_EQ(type("bool"), "bool");
}

TEST(CppTypes, TuplesBecomeStdTuples) {
  EXPECT_EQ(type("(int, bool)"), "std::tuple<long long, bool>");
  EXPECT_EQ(type("(int, (bool, float))"),
            "std::tuple<long long, std::tuple<bool, double>>");
}

TEST(CppTypes, ClassesKeepTheirName) { EXPECT_EQ(type("Point"), "Point"); }

// ==== Literals ====

TEST(CppExpressions, IntegersAreLongLong) {
  EXPECT_EQ(expression("42"), "42LL");
  EXPECT_EQ(expression("0"), "0LL");
  EXPECT_EQ(cpp_expression(EInteger(loc(), -7), {}), "-7LL");
}

TEST(CppExpressions, FloatsAlwaysReadAsDoubles) {
  EXPECT_EQ(expression("1.5"), "1.5");
  EXPECT_EQ(expression("2.0"), "2.0");
  EXPECT_EQ(expression("0.1"), "0.1");
  EXPECT_EQ(cpp_expression(EFloat(loc(), -0.5), {}), "-0.5");
  EXPECT_EQ(cpp_expression(EFloat(loc(), 1e20), {}), "1e+20");
}

TEST(CppExpressions, Booleans) {
  EXPECT_EQ(expression("true"), "true");
  EXPECT_EQ(expression("false"), "false");
}

// ==== Operations ====

TEST(CppExpressions, EveryBinaryOperatorKeepsItsSymbol) {
  for (std::string op : {"+", "-", "*", "/", "%", "==", "!=", "<", "<=", ">",
                         ">=", "&&", "||", "^"}) {
    EXPECT_EQ(expression("a " + op + " b"), "(a " + op + " b)") << op;
  }
}

TEST(CppExpressions, OperationsAreParenthesized) {
  EXPECT_EQ(expression("1 + 2 * 3"), "(1LL + (2LL * 3LL))");
  EXPECT_EQ(expression("(1 + 2) * 3"), "((1LL + 2LL) * 3LL)");
  EXPECT_EQ(expression("a < b && !c"), "((a < b) && (!c))");
}

TEST(CppExpressions, IfBecomesAConditionalExpression) {
  EXPECT_EQ(expression("if c then 1 else 2"), "(c ? 1LL : 2LL)");
  EXPECT_EQ(expression("if a then if b then 1 else 2 else 3"),
            "(a ? (b ? 1LL : 2LL) : 3LL)");
}

TEST(CppExpressions, TuplesBecomeMakeTuple) {
  EXPECT_EQ(expression("(1, x)"), "std::make_tuple(1LL, x)");
  EXPECT_EQ(expression("(1, (true, 2.5))"),
            "std::make_tuple(1LL, std::make_tuple(true, 2.5))");
}

// ==== Objects ====

TEST(CppExpressions, CallsFieldsAndMethods) {
  EXPECT_EQ(expression("f(1, 2)"), "f(1LL, 2LL)");
  EXPECT_EQ(expression("f()"), "f()");
  EXPECT_EQ(expression("a.b"), "a.b");
  EXPECT_EQ(expression("a.f(x)"), "a.f(x)");
  EXPECT_EQ(expression("Point(1, 2).x"), "Point(1LL, 2LL).x");
}

TEST(CppExpressions, SelfIsTheCurrentObject) {
  EXPECT_EQ(expression("self"), "(*this)");
  EXPECT_EQ(expression("self.x.g().y"), "(*this).x.g().y");
}

// ==== Parameters ====

TEST(CppParameters, TypeThenName) {
  EXPECT_EQ(parameters(""), "");
  EXPECT_EQ(parameters("x: int"), "long long x");
  EXPECT_EQ(parameters("x: int, p: (bool, Point), z: float"),
            "long long x, std::tuple<bool, Point> p, double z");
}

// ==== Function values ====

TEST(CppExpressions, LambdasBecomeCppLambdas) {
  EXPECT_EQ(expression("fun (x: int) => x + 1"),
            "[=](long long x) { return (x + 1LL); }");
  EXPECT_EQ(expression("fun () => 1"), "[=]() { return 1LL; }");
  EXPECT_EQ(expression("fun (x: int, y: int) => fun (z: int) => x + z"),
            "[=](long long x, long long y) { "
            "return [=](long long z) { return (x + z); }; }");
}

TEST(CppTypes, ArrowsBecomeStdFunctions) {
  EXPECT_EQ(type("int -> bool"), "std::function<bool(long long)>");
  EXPECT_EQ(type("(int -> int) -> Point"),
            "std::function<Point(std::function<long long(long long)>)>");
}
