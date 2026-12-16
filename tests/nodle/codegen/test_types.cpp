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
};

} // namespace

TEST_F(CppTypesOfExpressions, PrimitiveNamesBecomeCppTypes) {
  EXPECT_EQ(cpp_type(*var("int")), "long long");
  EXPECT_EQ(cpp_type(*var("float")), "double");
  EXPECT_EQ(cpp_type(*var("bool")), "bool");
}

TEST_F(CppTypesOfExpressions, ClassNamesAreKept) {
  EXPECT_EQ(cpp_type(*var("Point")), "Point");
}

TEST_F(CppTypesOfExpressions, TuplesBecomeStdTuples) {
  vec_ptr<Expression> inner;
  inner.push_back(var("bool"));
  inner.push_back(var("float"));
  vec_ptr<Expression> outer;
  outer.push_back(var("int"));
  outer.push_back(std::make_unique<ETuple>(loc(), std::move(inner), loc()));

  EXPECT_EQ(cpp_type(ETuple(loc(), std::move(outer), loc())),
            "std::tuple<long long, std::tuple<bool, double>>");
}

TEST_F(CppTypesOfExpressions, DependentTypesAreNotCompiled) {
  vec_ptr<Expression> args;
  args.push_back(var("n"));
  Call vec(var("Vec"), std::move(args), loc());

  EXPECT_THROW(cpp_type(vec), CodegenError);
  EXPECT_THROW(cpp_type(*Forall::arrow(var("int"), var("int"))), CodegenError);
  EXPECT_THROW(cpp_type(Universe(loc())), CodegenError);
}

TEST_F(CppTypesOfExpressions, TheUniverseIsNotCompiled) {
  EXPECT_THROW(cpp_expression(Universe(loc())), CodegenError);
}

TEST_F(CppTypesOfExpressions, ParametersUseTheirCppType) {
  Params params;
  params.push_back(std::make_unique<Param>(loc(), "x", var("int")));
  params.push_back(std::make_unique<Param>(loc(), "p", var("Point")));

  EXPECT_EQ(cpp_parameters(params), "long long x, Point p");
}

TEST_F(CppTypesOfExpressions, AnnotationCompilesToItsExpression) {
  EXPECT_EQ(cpp_expression(Annotation(loc(), var("x"), var("int"), loc())),
            "x");
}

TEST_F(CppTypesOfExpressions, BindersInABodyAreNotCompiled) {
  Params params;
  params.push_back(std::make_unique<Param>(loc(), "x", var("int")));
  Lambda lambda(loc(), std::move(params), var("x"));

  EXPECT_THROW(cpp_expression(lambda), CodegenError);
  EXPECT_THROW(cpp_expression(*Forall::arrow(var("int"), var("int"))),
               CodegenError);
}
