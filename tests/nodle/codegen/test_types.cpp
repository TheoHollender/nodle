#include <gtest/gtest.h>

#include <memory>
#include <string>
#include <utility>

#include "nodle/ast/ast.hpp"
#include "nodle/codegen/expressions.hpp"
#include "nodle/codegen/program.hpp"
#include "nodle/io/file.hpp"
#include "nodle/io/location.hpp"

using namespace nodle::ast;
using nodle::codegen::CodegenError;
using nodle::codegen::cpp_expression;
using nodle::codegen::cpp_parameters;
using nodle::codegen::cpp_type;
using nodle::io::SourceFile;
using nodle::io::SourceLocation;

namespace {

class CppTypesOfExpressions : public ::testing::Test {
protected:
  SourceFile::Ptr file_ = SourceFile::from_string("test.nodle", "x");

  SourceLocation loc() const { return SourceLocation(file_, 0, 1); }

  std::unique_ptr<Expression> var(std::string name) const {
    return std::make_unique<Var>(loc(), std::move(name));
  }

  // the classes declared in the program under test
  nodle::codegen::ClassNames classes_ = {"Point"};

  // the message of the CodegenError thrown for `type` ("" if none)
  std::string error_of(const Type &type) const {
    try {
      cpp_type(type, classes_);
    } catch (const CodegenError &err) {
      return err.what();
    }
    return "";
  }
};

} // namespace

TEST_F(CppTypesOfExpressions, PrimitiveNamesBecomeCppTypes) {
  EXPECT_EQ(cpp_type(*var("int"), classes_), "long long");
  EXPECT_EQ(cpp_type(*var("bool"), classes_), "bool");
}

TEST_F(CppTypesOfExpressions, ClassNamesAreKept) {
  EXPECT_EQ(cpp_type(*var("Point"), classes_), "Point");
}

TEST_F(CppTypesOfExpressions, TuplesBecomeStdTuples) {
  vec_ptr<Expression> inner;
  inner.push_back(var("bool"));
  inner.push_back(var("Point"));
  vec_ptr<Expression> outer;
  outer.push_back(var("int"));
  outer.push_back(std::make_unique<ETuple>(loc(), std::move(inner), loc()));

  EXPECT_EQ(cpp_type(ETuple(loc(), std::move(outer), loc()), classes_),
            "std::tuple<long long, std::tuple<bool, Point>>");
}

TEST_F(CppTypesOfExpressions, DependentTypesAreNotCompiled) {
  vec_ptr<Expression> args;
  args.push_back(var("n"));
  Call vec(var("Vec"), std::move(args), loc());
  EXPECT_EQ(error_of(vec), "dependent types are not compiled");

  // forall (n: int). int
  Params binders;
  binders.push_back(std::make_unique<Param>(loc(), "n", var("int")));
  Forall named(loc(), std::move(binders), var("int"));
  EXPECT_EQ(error_of(named), "dependent types are not compiled");
}

TEST_F(CppTypesOfExpressions, ArrowsBecomeStdFunctions) {
  EXPECT_EQ(cpp_type(*Forall::arrow(var("int"), var("bool")), classes_),
            "std::function<bool(long long)>");
  EXPECT_EQ(cpp_type(*Forall::arrow(var("Point"), var("int")), classes_),
            "std::function<long long(Point)>");
}

TEST_F(CppTypesOfExpressions, ArrowsNestToTheRight) {
  // int -> int -> int
  auto curried =
      Forall::arrow(var("int"), Forall::arrow(var("int"), var("int")));
  EXPECT_EQ(cpp_type(*curried, classes_),
            "std::function<std::function<long long(long long)>(long long)>");

  // (int -> int) -> int
  auto higher =
      Forall::arrow(Forall::arrow(var("int"), var("int")), var("int"));
  EXPECT_EQ(cpp_type(*higher, classes_),
            "std::function<long long(std::function<long long(long long)>)>");
}

TEST_F(CppTypesOfExpressions, AnArrowFromAPropositionIsNotCompiled) {
  // x <= y -> int
  auto from_proof = Forall::arrow(
      std::make_unique<EBinOp>(BinOp::Le, var("x"), var("y")), var("int"));
  EXPECT_EQ(error_of(*from_proof), "dependent types are not compiled");
}

TEST_F(CppTypesOfExpressions, UnknownNamesHaveNoCppType) {
  // a name that is not a class of the program, such as the parameter `A` of
  // `A: Type`, or `Nat`; `float` is not part of the language
  EXPECT_EQ(error_of(*var("A")),
            "type `A` has no C++ representation: it is not int, bool or a "
            "class of the program");
  EXPECT_EQ(error_of(*var("Nat")),
            "type `Nat` has no C++ representation: it is not int, bool or a "
            "class of the program");
  EXPECT_EQ(error_of(*var("float")),
            "type `float` has no C++ representation: it is not int, bool or "
            "a class of the program");
}

TEST_F(CppTypesOfExpressions, UnknownNamesInsideATupleHaveNoCppType) {
  vec_ptr<Expression> values;
  values.push_back(var("int"));
  values.push_back(var("A"));
  EXPECT_THROW(cpp_type(ETuple(loc(), std::move(values), loc()), classes_),
               CodegenError);
}

TEST_F(CppTypesOfExpressions, TheUniverseHasNoCppType) {
  EXPECT_EQ(error_of(Universe(loc())),
            "type `Type` has no C++ representation: types are not run-time "
            "values");
}

TEST_F(CppTypesOfExpressions, APropositionHasNoCppType) {
  EBinOp le(BinOp::Le, var("x"), var("y"));
  EXPECT_EQ(error_of(le), "dependent types are not compiled");
}

TEST_F(CppTypesOfExpressions, TheErrorPointsAtTheType) {
  SourceFile::Ptr file = SourceFile::from_string("t.nodle", "x: Matrix");
  Var matrix(SourceLocation(file, 3, 6), "Matrix");
  try {
    cpp_type(matrix, classes_);
    FAIL() << "expected a CodegenError";
  } catch (const CodegenError &err) {
    EXPECT_EQ(err.location.offset(), 3u);
    EXPECT_EQ(err.location.length(), 6u);
  }
}

TEST_F(CppTypesOfExpressions, TheUniverseIsNotCompiled) {
  EXPECT_THROW(cpp_expression(Universe(loc()), classes_), CodegenError);
}

TEST_F(CppTypesOfExpressions, ParametersUseTheirCppType) {
  Params params;
  params.push_back(std::make_unique<Param>(loc(), "x", var("int")));
  params.push_back(std::make_unique<Param>(loc(), "p", var("Point")));

  EXPECT_EQ(cpp_parameters(params, classes_), "long long x, Point p");
}

TEST_F(CppTypesOfExpressions, AnnotationCompilesToItsExpression) {
  EXPECT_EQ(
      cpp_expression(Annotation(loc(), var("x"), var("int"), loc()), classes_),
      "x");
}

TEST_F(CppTypesOfExpressions, LambdasBecomeCppLambdas) {
  Params params;
  params.push_back(std::make_unique<Param>(loc(), "x", var("int")));
  params.push_back(std::make_unique<Param>(loc(), "p", var("Point")));
  Lambda lambda(loc(), std::move(params), var("x"));

  EXPECT_EQ(cpp_expression(lambda, classes_),
            "[=](long long x, Point p) { return x; }");
  EXPECT_EQ(cpp_expression(lambda, {classes_, nullptr, "Point", {}}),
            "[=, this](long long x, Point p) { return x; }");
}

TEST_F(CppTypesOfExpressions, ALambdaWithAnUnknownParameterTypeIsNotCompiled) {
  Params params;
  params.push_back(std::make_unique<Param>(loc(), "x", var("A")));
  Lambda lambda(loc(), std::move(params), var("x"));

  EXPECT_THROW(cpp_expression(lambda, classes_), CodegenError);
}

TEST_F(CppTypesOfExpressions, TypesInABodyAreNotCompiled) {
  EXPECT_THROW(cpp_expression(*Forall::arrow(var("int"), var("int")), classes_),
               CodegenError);
}
