#include <gtest/gtest.h>

#include <memory>
#include <vector>

#include "nodle/ast/ast.hpp"
#include "nodle/ast/default_visitor.hpp"
#include "nodle/io/file.hpp"
#include "nodle/io/location.hpp"

using namespace nodle::ast;
using nodle::io::SourceFile;
using nodle::io::SourceLocation;

namespace {

// Handles integer literals and records every other node it is given.
struct IntegerVisitor : public DefaultVisitor {
  std::vector<long long> integers;
  std::vector<const Node *> others;

  void visit(const EInteger &node) override { integers.push_back(node.value); }
  void visit_other(const Node &node) override { others.push_back(&node); }
};

class DefaultVisitorTest : public ::testing::Test {
protected:
  SourceFile::Ptr file_ = SourceFile::from_string("test.nodle", "x");

  SourceLocation loc() const { return SourceLocation(file_, 0, 1); }
};

} // namespace

TEST_F(DefaultVisitorTest, OverriddenVisitsAreCalled) {
  IntegerVisitor visitor;
  EInteger(loc(), 4).accept(visitor);

  EXPECT_EQ(visitor.integers, std::vector<long long>{4});
  EXPECT_TRUE(visitor.others.empty());
}

TEST_F(DefaultVisitorTest, OtherNodesGoToVisitOther) {
  IntegerVisitor visitor;
  EBool boolean(loc(), true);
  Annotation type(loc(), std::make_unique<Var>(loc(), "x"),
                  std::make_unique<Var>(loc(), "int"), loc());
  Program program(loc());

  boolean.accept(visitor);
  type.accept(visitor);
  program.accept(visitor);

  EXPECT_TRUE(visitor.integers.empty());
  EXPECT_EQ(visitor.others,
            (std::vector<const Node *>{&boolean, &type, &program}));
}

TEST_F(DefaultVisitorTest, ChildrenAreNotVisitedAutomatically) {
  IntegerVisitor visitor;
  EBinOp sum(BinOp::Add, std::make_unique<EInteger>(loc(), 1),
             std::make_unique<EInteger>(loc(), 2));
  sum.accept(visitor);

  EXPECT_TRUE(visitor.integers.empty());
  EXPECT_EQ(visitor.others, std::vector<const Node *>{&sum});
}
