#include <gtest/gtest.h>

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "nodle/ast/ast.hpp"
#include "nodle/io/file.hpp"
#include "nodle/io/location.hpp"
#include "nodle/types/elaborate.hpp"
#include "nodle/types/term.hpp"

using namespace nodle::ast;
using nodle::io::SourceFile;
using nodle::io::SourceLocation;
using nodle::types::Definition;
using nodle::types::ElabError;
using nodle::types::Elaborator;
using nodle::types::GlobalKind;
using nodle::types::GlobalNames;
using nodle::types::make;
using nodle::types::same_term;
using nodle::types::TmP;
using nodle::types::Unchecked;
namespace core = nodle::types::core;

namespace {

class Elaboration : public ::testing::Test {
protected:
  SourceFile::Ptr file_ = SourceFile::from_string("test.nodle", "x");
  GlobalNames globals_ = {{"f", GlobalKind::Definition},
                          {"LessOrEqual", GlobalKind::Property},
                          {"MulNonneg", GlobalKind::Axiom},
                          {"Point", GlobalKind::Class}};

  SourceLocation loc() const { return SourceLocation(file_, 0, 1); }

  using E = std::unique_ptr<Expression>;

  E num(long long n) const { return std::make_unique<EInteger>(loc(), n); }
  E var(std::string name) const {
    return std::make_unique<Var>(loc(), std::move(name));
  }
  E binop(BinOp op, E a, E b) const {
    return std::make_unique<EBinOp>(op, std::move(a), std::move(b));
  }
  template <typename... Args> E call(std::string f, Args... args) const {
    vec_ptr<Expression> list;
    (list.push_back(std::move(args)), ...);
    return std::make_unique<Call>(var(std::move(f)), std::move(list), loc());
  }
  template <typename... Items> static vec_ptr<Expression> exprs(Items... xs) {
    vec_ptr<Expression> list;
    (list.push_back(std::move(xs)), ...);
    return list;
  }
  std::unique_ptr<Param> param(std::string name, E type) const {
    return std::make_unique<Param>(loc(), std::move(name), std::move(type));
  }
  template <typename... Ps> static Params params(Ps... ps) {
    Params list;
    (list.push_back(std::move(ps)), ...);
    return list;
  }

  std::string term(const Expression &e, std::vector<std::string> scope = {}) {
    return to_string(Elaborator(globals_, scope).term(e), scope);
  }
  std::string type(const Expression &e, std::vector<std::string> scope = {}) {
    return to_string(Elaborator(globals_, scope).type(e), scope);
  }
};

} // namespace

// ==== Literals and operators ====

TEST_F(Elaboration, LiteralsAndArithmetic) {
  EXPECT_EQ(term(*num(3)), "3");
  EXPECT_EQ(term(EBool(loc(), true)), "true");
  EXPECT_EQ(term(*binop(BinOp::Mod, binop(BinOp::Add, num(1), num(2)), num(3))),
            "((1 + 2) % 3)");
}

TEST_F(Elaboration, ComparisonsStaySurfaceNodes) {
  EXPECT_EQ(term(*binop(BinOp::Le, var("a"), var("b")), {"a", "b"}),
            "(a <= b)");
  EXPECT_EQ(term(*binop(BinOp::Eq, var("a"), var("b")), {"a", "b"}),
            "(a == b)");
  EXPECT_EQ(term(*binop(BinOp::And, var("a"), var("b")), {"a", "b"}),
            "(a and b)");
}

TEST_F(Elaboration, GreaterThanSwapsItsOperands) {
  EXPECT_EQ(term(*binop(BinOp::Gt, var("a"), var("b")), {"a", "b"}), "(b < a)");
  EXPECT_EQ(term(*binop(BinOp::Ge, var("a"), var("b")), {"a", "b"}),
            "(b <= a)");
}

TEST_F(Elaboration, BooleanOnlyOperatorsBecomeIf) {
  EXPECT_EQ(term(*binop(BinOp::Neq, var("a"), var("b")), {"a", "b"}),
            "(if (a == b) then false else true)");
  EXPECT_EQ(term(*binop(BinOp::Or, var("a"), var("b")), {"a", "b"}),
            "(if a then true else b)");
  EXPECT_EQ(term(Not(loc(), var("a")), {"a"}), "(if a then false else true)");
  EXPECT_EQ(term(If(loc(), var("c"), num(1), num(2)), {"c"}),
            "(if c then 1 else 2)");
}

// ==== Names ====

TEST_F(Elaboration, LocalsBecomeDeBruijnIndices) {
  TmP t = Elaborator(globals_, {"a", "b"})
              .term(*binop(BinOp::Sub, var("a"), var("b")));
  TmP expected = make(core::IntArith{nodle::types::IntOp::Sub,
                                     make(core::Var{1}), make(core::Var{0})});
  EXPECT_TRUE(same_term(t, expected));
}

TEST_F(Elaboration, InnerBindersShadowOuterOnes) {
  // x is bound twice: the body refers to the inner one.
  Forall forall(loc(), params(param("x", var("int"))), var("x"));
  TmP t = Elaborator(globals_, {"x"}).type(forall);
  TmP expected = make(core::Pi{"x", make(core::Int{}), make(core::Var{0})});
  EXPECT_TRUE(same_term(t, expected));
}

TEST_F(Elaboration, TypeNamesAndBuiltinsAreCoreTerms) {
  EXPECT_EQ(type(*var("int")), "int");
  EXPECT_EQ(type(*var("bool")), "bool");
  EXPECT_EQ(type(*var("Nat")), "Nat");
  EXPECT_EQ(type(*var("Type")), "Type");
  EXPECT_EQ(term(*call("succ", var("zero"))), "succ(zero)");
  EXPECT_EQ(term(*call("toInt", var("n")), {"n"}), "toInt(n)");
  EXPECT_EQ(term(*var("succ")), "(fun (n: Nat) => succ(n))");
}

TEST_F(Elaboration, LocalsShadowBuiltins) {
  EXPECT_EQ(term(*call("succ", num(1)), {"succ"}), "succ(1)");
  TmP t = Elaborator(globals_, {"succ"}).term(*call("succ", num(1)));
  EXPECT_NE(t->as<core::App>(), nullptr);
}

TEST_F(Elaboration, GlobalsAndAxioms) {
  TmP f = Elaborator(globals_).term(*var("f"));
  TmP axiom = Elaborator(globals_).term(*var("MulNonneg"));
  ASSERT_NE(f->as<core::Global>(), nullptr);
  ASSERT_NE(axiom->as<core::Axiom>(), nullptr);
  EXPECT_EQ(axiom->as<core::Axiom>()->name, "MulNonneg");
}

TEST_F(Elaboration, UnknownNameReportsItsLocation) {
  auto file = SourceFile::from_string("test.nodle", "1 + missing");
  Var missing(SourceLocation(file, 4, 7), "missing");
  try {
    Elaborator(globals_).term(missing);
    FAIL() << "expected an ElabError";
  } catch (const ElabError &err) {
    EXPECT_EQ(std::string(err.what()), "unknown name `missing`");
    EXPECT_EQ(err.location.text(), "missing");
  }
}

TEST_F(Elaboration, FloatIsAnUnknownName) {
  try {
    Elaborator(globals_).type(*var("float"));
    FAIL() << "expected an ElabError";
  } catch (const Unchecked &) {
    FAIL() << "float is not part of the language";
  } catch (const ElabError &err) {
    EXPECT_EQ(std::string(err.what()), "unknown name `float`");
  }
}

TEST_F(Elaboration, ClassNameIsAGlobalAndACallBuildsARecord) {
  EXPECT_EQ(type(*var("Point")), "Point");
  EXPECT_EQ(term(*call("Point", num(1), num(2))), "Prove(Point.mk(1, 2))");
}

TEST_F(Elaboration, FieldsAndProjectionsAreLeftToTheChecker) {
  TmP field =
      Elaborator(globals_, {"p"}).term(FieldAccess(var("p"), loc(), "x"));
  ASSERT_NE(field->as<core::FieldS>(), nullptr);
  EXPECT_EQ(to_string(field, {"p"}), "p.x");

  TmP projection =
      Elaborator(globals_, {"t"}).term(FieldAccess(var("t"), loc(), "1"));
  ASSERT_NE(projection->as<core::ProjS>(), nullptr);
  EXPECT_EQ(projection->as<core::ProjS>()->index, 1u);
}

TEST_F(Elaboration, SelfIsALocal) {
  EXPECT_EQ(
      term(FieldAccess(std::make_unique<Self>(loc()), loc(), "x"), {"self"}),
      "self.x");
  try {
    Elaborator(globals_).term(Self(loc()));
    FAIL() << "expected an ElabError";
  } catch (const ElabError &err) {
    EXPECT_EQ(std::string(err.what()), "`self` outside a method");
  }
}

// ==== Calls, tuples and follows ====

TEST_F(Elaboration, CallsBecomeNestedApplications) {
  TmP t = Elaborator(globals_).term(*call("f", num(1), num(2)));
  const auto *outer = t->as<core::App>();
  ASSERT_NE(outer, nullptr);
  ASSERT_NE(outer->fn->as<core::App>(), nullptr);
  EXPECT_EQ(to_string(t), "f(1, 2)");

  EXPECT_EQ(term(*call("f")), "f");
}

TEST_F(Elaboration, TuplesStoreTheirLengthFirst) {
  ETuple values(loc(), exprs(num(1), num(2), num(3)), loc());
  EXPECT_EQ(term(values), "Pair(Refl(3), Pair(1, Pair(2, 3)))");

  ETuple types(loc(), exprs(var("int"), var("bool")), loc());
  EXPECT_EQ(type(types), "And(Eq(int, 2, 2), And(int, bool))");

  // (1, (2, 3)) keeps both lengths, so it differs from (1, 2, 3).
  ETuple nested(loc(),
                exprs(num(1), std::make_unique<ETuple>(
                                  loc(), exprs(num(2), num(3)), loc())),
                loc());
  EXPECT_EQ(term(nested), "Pair(Refl(2), Pair(1, Pair(Refl(2), Pair(2, 3))))");

  EXPECT_THROW(Elaborator(globals_).term(ETuple(loc(), {}, loc())), ElabError);
}

TEST_F(Elaboration, FollowsAppliesThePropertyToTheValueFirst) {
  Follows follows(var("x"), "LessOrEqual", exprs(var("y")), loc());
  EXPECT_EQ(term(follows, {"x", "y"}), "LessOrEqual(x, y)");
}

// ==== Binders ====

TEST_F(Elaboration, ForallBecomesNestedPis) {
  // forall (x: int, h: x > 0). x >= 1
  Forall forall(loc(),
                params(param("x", var("int")),
                       param("h", binop(BinOp::Gt, var("x"), num(0)))),
                binop(BinOp::Ge, var("x"), num(1)));
  EXPECT_EQ(type(forall), "(forall (x: int). ((0 < x) -> (1 <= x)))");

  TmP t = Elaborator(globals_).type(forall);
  const auto *outer = t->as<core::Pi>();
  ASSERT_NE(outer, nullptr);
  const auto *inner = outer->codomain->as<core::Pi>();
  ASSERT_NE(inner, nullptr);
  EXPECT_EQ(inner->name, "h");
  // In the body, x is under both binders.
  const auto *body = inner->codomain->as<core::CmpS>();
  ASSERT_NE(body, nullptr);
  EXPECT_EQ(body->rhs->as<core::Var>()->index, 1u);
}

TEST_F(Elaboration, ArrowBindsAnUnnamedVariable) {
  auto arrow =
      Forall::arrow(var("int"), Forall::arrow(var("bool"), var("int")));
  EXPECT_EQ(type(*arrow), "(int -> (bool -> int))");

  // A name in the codomain still refers past the unnamed binder.
  auto dependent = Forall::arrow(var("int"), var("T"));
  TmP t = Elaborator(globals_, {"T"}).type(*dependent);
  EXPECT_EQ(t->as<core::Pi>()->codomain->as<core::Var>()->index, 1u);
}

TEST_F(Elaboration, TupleTypeInABinderIsAnAnd) {
  Forall forall(
      loc(),
      params(param("p", std::make_unique<ETuple>(
                            loc(), exprs(var("int"), var("int")), loc()))),
      var("bool"));
  EXPECT_EQ(type(forall), "(And(Eq(int, 2, 2), And(int, int)) -> bool)");
}

TEST_F(Elaboration, ExistsLambdaAndAnnotation) {
  // exists (z: int). x * z == 4
  Exists exists(
      loc(), params(param("z", var("int"))),
      binop(BinOp::Eq, binop(BinOp::Mul, var("x"), var("z")), num(4)));
  EXPECT_EQ(type(exists, {"x"}), "(exists (z: int). ((x * z) == 4))");

  Lambda lambda(loc(), params(param("n", var("Nat"))), var("Type"));
  EXPECT_EQ(term(lambda), "(fun (n: Nat) => Type)");

  Annotation annotation(loc(), num(0), var("int"), loc());
  EXPECT_EQ(term(annotation), "(0 : int)");
}

TEST_F(Elaboration, ScopeIsRestoredAfterABinder) {
  // (fun (x: int) => x, x): the second x is the outer one.
  auto lambda =
      std::make_unique<Lambda>(loc(), params(param("x", var("int"))), var("x"));
  ETuple pair(loc(), exprs(std::move(lambda), var("x")), loc());
  TmP t = Elaborator(globals_, {"x"}).term(pair);
  // (length, Pair(lambda, x))
  const auto *values = t->as<core::Pair>()->snd->as<core::Pair>();
  ASSERT_NE(values, nullptr);
  EXPECT_EQ(values->snd->as<core::Var>()->index, 0u);
}

TEST_F(Elaboration, ScopeIsRestoredAfterAnError) {
  Elaborator elab(globals_);
  Forall bad(loc(), params(param("x", var("int"))), var("missing"));
  EXPECT_THROW(elab.type(bad), ElabError);
  EXPECT_THROW(elab.term(*var("x")), ElabError);
}

TEST_F(Elaboration, ScopeIsRestoredWhenABinderTypeFails) {
  Elaborator elab(globals_);
  Forall bad(loc(), params(param("x", var("int")), param("y", var("missing"))),
             var("x"));
  EXPECT_THROW(elab.type(bad), ElabError);
  EXPECT_THROW(elab.term(*var("x")), ElabError);
}

// ==== Declarations ====

TEST_F(Elaboration, FunctionIsAPiTypeAndALambda) {
  Function fn(loc());
  fn.name = "sum";
  fn.params = params(param("x", var("int")), param("y", var("int")));
  fn.return_type = var("int");
  fn.body = binop(BinOp::Add, var("x"), var("y"));

  Definition def = Elaborator(globals_).function(fn);
  EXPECT_EQ(to_string(def.type), "(int -> (int -> int))");
  EXPECT_EQ(to_string(def.value),
            "(fun (x: int) => (fun (y: int) => (x + y)))");
}

TEST_F(Elaboration, ReturnTypeCanMentionAParameter) {
  GlobalNames globals = {{"Vec", GlobalKind::Definition}};
  Function fn(loc());
  fn.name = "f";
  fn.params = params(param("n", var("int")));
  fn.return_type = call("Vec", var("n"));
  fn.body = call("Vec", var("n"));

  Definition def = Elaborator(globals).function(fn);
  EXPECT_EQ(to_string(def.type), "(forall (n: int). Vec(n))");
}

TEST_F(Elaboration, FunctionWithoutParametersIsItsBody) {
  Function fn(loc());
  fn.name = "main";
  fn.return_type = var("int");
  fn.body = num(42);

  Definition def = Elaborator(globals_).function(fn);
  EXPECT_EQ(to_string(def.type), "int");
  EXPECT_EQ(to_string(def.value), "42");
}

TEST_F(Elaboration, RecursiveCallIsAGlobal) {
  // def gcd(a: int, b: int): int = if b == 0 then a else gcd(b, a % b)
  // The cycle check of the checker reports the recursion.
  Function fn(loc());
  fn.name = "gcd";
  fn.params = params(param("a", var("int")), param("b", var("int")));
  fn.return_type = var("int");
  fn.body = std::make_unique<If>(
      loc(), binop(BinOp::Eq, var("b"), num(0)), var("a"),
      call("gcd", var("b"), binop(BinOp::Mod, var("a"), var("b"))));

  GlobalNames globals = {{"gcd", GlobalKind::Definition}};
  Definition def = Elaborator(globals).function(fn);
  EXPECT_EQ(to_string(def.value),
            "(fun (a: int) => (fun (b: int) => (if (b == 0) then a else "
            "gcd(b, (a % b)))))");
}

TEST_F(Elaboration, SuchThatRefinesTheLastParameterItMentions) {
  // def f(x: int, y: int, z: int): int = x such that x < y such that 0 <= x
  Function fn(loc());
  fn.name = "f";
  fn.params = params(param("x", var("int")), param("y", var("int")),
                     param("z", var("int")));
  fn.return_type = var("int");
  fn.body = var("x");
  fn.conditions = exprs(binop(BinOp::Lt, var("x"), var("y")),
                        binop(BinOp::Le, num(0), var("x")));

  Definition def = Elaborator(globals_).function(fn);
  EXPECT_EQ(to_string(def.type),
            "(forall (x: (exists (x: int). (0 <= x))). ((exists (y: int). "
            "(x < y)) -> (int -> int)))");
}

TEST_F(Elaboration, SuchThatWithoutParametersRefinesTheFirstOne) {
  Function fn(loc());
  fn.name = "f";
  fn.params = params(param("a", var("int")), param("b", var("int")));
  fn.return_type = var("int");
  fn.body = var("a");
  fn.conditions = exprs(std::make_unique<EBool>(loc(), true),
                        std::make_unique<EBool>(loc(), false));

  Definition def = Elaborator(globals_).function(fn);
  EXPECT_EQ(to_string(def.type),
            "((exists (a: int). (true and false)) -> (int -> int))");
}

TEST_F(Elaboration, SuchThatNeedsAParameter) {
  Function fn(loc());
  fn.name = "f";
  fn.return_type = var("int");
  fn.body = num(0);
  fn.conditions = exprs(std::make_unique<EBool>(loc(), true));
  EXPECT_THROW(Elaborator(globals_).function(fn), ElabError);
}

TEST_F(Elaboration, PropertyIsAFamilyOfTypes) {
  // property Between(x: int, lo: int, hi: int):
  //   such that (lo <= x); such that (x < hi)
  PropertyDecl decl(loc());
  decl.name = "Between";
  decl.params = params(param("x", var("int")), param("lo", var("int")),
                       param("hi", var("int")));
  decl.requirements.push_back(
      std::make_unique<SuchThat>(loc(), binop(BinOp::Le, var("lo"), var("x"))));
  decl.requirements.push_back(
      std::make_unique<SuchThat>(loc(), binop(BinOp::Lt, var("x"), var("hi"))));

  Definition def = Elaborator(globals_).property(decl);
  EXPECT_EQ(to_string(def.type), "(int -> (int -> (int -> Type)))");
  EXPECT_EQ(to_string(def.value), "(fun (x: int) => (fun (lo: int) => (fun "
                                  "(hi: int) => ((lo <= x) and (x < hi)))))");
}

TEST_F(Elaboration, PropertyWithValIsRejected) {
  PropertyDecl decl(loc());
  decl.name = "P";
  decl.requirements.push_back(
      std::make_unique<ValDecl>(loc(), "v", var("int")));
  EXPECT_THROW(Elaborator(globals_).property(decl), ElabError);
}

TEST_F(Elaboration, LemmaStatementTakesItsPreconditionsAsHypotheses) {
  // lemma LessOrEqualIsTransitive(x: int, y: int, z: int):
  //   such that (x <= y); such that (y <= z); prove (x <= z) with proof ()
  LemmaDecl decl(loc());
  decl.name = "LessOrEqualIsTransitive";
  decl.params = params(param("x", var("int")), param("y", var("int")),
                       param("z", var("int")));
  decl.statements.push_back(
      std::make_unique<SuchThat>(loc(), binop(BinOp::Le, var("x"), var("y"))));
  decl.statements.push_back(
      std::make_unique<SuchThat>(loc(), binop(BinOp::Le, var("y"), var("z"))));
  decl.statements.push_back(std::make_unique<Prove>(
      loc(), binop(BinOp::Le, var("x"), var("z")), Proof{}));

  TmP statement = Elaborator(globals_).lemma(decl);
  EXPECT_EQ(to_string(statement),
            "(forall (x: int). (forall (y: int). (forall (z: int). "
            "((x <= y) -> ((y <= z) -> (x <= z))))))");
}

TEST_F(Elaboration, LemmaNeedsExactlyOneGoal) {
  LemmaDecl decl(loc());
  decl.name = "l";
  EXPECT_THROW(Elaborator(globals_).lemma(decl), ElabError);
}

// ==== Classes ====

namespace {

class ClassElaboration : public Elaboration {
protected:
  ClassElaboration() {
    globals_["Point"] = GlobalKind::Class;
    globals_["Node"] = GlobalKind::Class;
  }

  // class Point(x: int, y: int)
  ClassDecl point() const {
    ClassDecl decl(loc());
    decl.name = "Point";
    decl.params = params(param("x", var("int")), param("y", var("int")));
    return decl;
  }

  void add(ClassDecl &decl, std::unique_ptr<Member> member) const {
    decl.members.push_back(std::move(member));
  }

  std::unique_ptr<Member> method(std::string name, Params ps, E type,
                                 E body) const {
    Function fn(loc());
    fn.name = std::move(name);
    fn.params = std::move(ps);
    fn.return_type = std::move(type);
    fn.body = std::move(body);
    return std::make_unique<Method>(std::move(fn));
  }

  std::unique_ptr<Member> such_that(E prop) const {
    return std::make_unique<SuchThat>(loc(), std::move(prop));
  }

  // "name: type = value" for each global.
  std::vector<std::string> globals(const ClassDecl &decl) {
    std::vector<std::string> out;
    for (const auto &def : Elaborator(globals_).class_declaration(decl)) {
      out.push_back(def.name + ": " + to_string(def.type) + " = " +
                    to_string(def.value));
    }
    return out;
  }

  std::string unchecked(const ClassDecl &decl) {
    try {
      Elaborator(globals_).class_declaration(decl);
    } catch (const Unchecked &err) {
      return err.what();
    }
    return "<checked>";
  }
};

} // namespace

TEST_F(ClassElaboration, ClassIsASigmaWithAConstructorAndProjections) {
  // class Point(x: int, y: int):
  //   val z: int
  //   val sum: int = x + y
  //   such that 0 <= sum
  //   def shifted(d: int): int = self.x + d
  ClassDecl decl = point();
  add(decl, std::make_unique<ValDecl>(loc(), "z", var("int")));
  add(decl, std::make_unique<ValDef>(loc(), "sum", var("int"),
                                     binop(BinOp::Add, var("x"), var("y"))));
  add(decl, such_that(binop(BinOp::Le, num(0), var("sum"))));
  add(decl, method("shifted", params(param("d", var("int"))), var("int"),
                   binop(BinOp::Add,
                         std::make_unique<FieldAccess>(
                             std::make_unique<Self>(loc()), loc(), "x"),
                         var("d"))));

  std::vector<std::string> expected = {
      "Point: Type = (exists (x: int). (exists (y: int). (exists (z: int). "
      "(0 <= (x + y)))))",
      "Point.mk: (forall (x: int). (forall (y: int). (int -> ((0 <= (x + y)) "
      "-> Point)))) = (fun (x: int) => (fun (y: int) => (fun (z: int) => (fun "
      "(inv.1: (0 <= (x + y))) => Pair(x, Pair(y, Pair(z, inv.1)))))))",
      "Point.x: (Point -> int) = (fun (self: Point) => Fst(self))",
      "Point.y: (Point -> int) = (fun (self: Point) => Fst(Snd(self)))",
      "Point.z: (Point -> int) = (fun (self: Point) => Fst(Snd(Snd(self))))",
      "Point.sum: (Point -> int) = (fun (self: Point) => (Point.x(self) + "
      "Point.y(self)))",
      "Point.shifted: (Point -> (int -> int)) = (fun (self: Point) => (fun "
      "(d: int) => (self.x + d)))",
  };
  EXPECT_EQ(globals(decl), expected);
}

TEST_F(ClassElaboration, LastFieldIsASndChain) {
  // class Point(x: int, y: int): no invariant, so y is the last component.
  EXPECT_EQ(globals(point())[3],
            "Point.y: (Point -> int) = (fun (self: Point) => Snd(self))");
}

TEST_F(ClassElaboration, MembersCallEachOtherWithSelf) {
  // def norm(): int = x * x;  def twice(): int = norm() + norm()
  ClassDecl decl = point();
  add(decl,
      method("norm", {}, var("int"), binop(BinOp::Mul, var("x"), var("x"))));
  add(decl, method("twice", {}, var("int"),
                   binop(BinOp::Add, call("norm"), call("norm"))));
  EXPECT_EQ(globals(decl).back(),
            "Point.twice: (Point -> int) = (fun (self: Point) => "
            "(Point.norm(self) + Point.norm(self)))");
}

TEST_F(ClassElaboration, ConstructorCallUsesMk) {
  EXPECT_EQ(term(FieldAccess(call("Point", num(3), num(2)), loc(), "x")),
            "Prove(Point.mk(3, 2)).x");
}

TEST_F(ClassElaboration, InvariantInlinesAMethod) {
  // def double(): int = x * 2;  such that 0 <= double()
  ClassDecl decl = point();
  add(decl,
      method("double", {}, var("int"), binop(BinOp::Mul, var("x"), num(2))));
  add(decl, such_that(binop(BinOp::Le, num(0), call("double"))));
  EXPECT_EQ(globals(decl)[0], "Point: Type = (exists (x: int). (exists (y: "
                              "int). (0 <= (x * 2))))");
}

TEST_F(ClassElaboration, InvariantCannotInlineAMethodUsingSelf) {
  ClassDecl decl = point();
  add(decl, method("first", {}, var("int"),
                   std::make_unique<FieldAccess>(std::make_unique<Self>(loc()),
                                                 loc(), "x")));
  add(decl, such_that(binop(BinOp::Le, num(0), call("first"))));
  EXPECT_EQ(unchecked(decl), "class invariant mentions method first");
}

TEST_F(ClassElaboration, InvariantCannotInlineARecursiveMethod) {
  ClassDecl decl = point();
  add(decl, method("loop", {}, var("int"), call("loop")));
  add(decl, such_that(binop(BinOp::Le, num(0), call("loop"))));
  EXPECT_EQ(unchecked(decl), "class invariant mentions method loop");
}

TEST_F(ClassElaboration, RecursiveClassIsUnchecked) {
  // class Node(value: int, next: Node)
  ClassDecl decl(loc());
  decl.name = "Node";
  decl.params = params(param("value", var("int")), param("next", var("Node")));
  EXPECT_EQ(unchecked(decl), "recursive class Node: field next mentions Node");

  // such that forall (a: Node). true
  ClassDecl quantified(loc());
  quantified.name = "Node";
  quantified.params = params(param("value", var("int")));
  add(quantified, such_that(std::make_unique<Forall>(
                      loc(), params(param("a", var("Node"))),
                      std::make_unique<EBool>(loc(), true))));
  EXPECT_EQ(unchecked(quantified),
            "recursive class Node: invariant 1 mentions Node");
}

TEST_F(ClassElaboration, MethodsMayMentionTheClass) {
  // def same(other: Point): Point = other
  ClassDecl decl = point();
  add(decl, method("same", params(param("other", var("Point"))), var("Point"),
                   var("other")));
  EXPECT_EQ(globals(decl).back(),
            "Point.same: (Point -> (Point -> Point)) = (fun (self: Point) => "
            "(fun (other: Point) => other))");
}

TEST_F(ClassElaboration, AProveMemberIsALemmaOnSelfWithoutValue) {
  ClassDecl decl = point();
  add(decl, std::make_unique<Prove>(loc(), std::make_unique<EBool>(loc(), true),
                                    Proof{}));
  const auto *prove = dynamic_cast<const Prove *>(decl.members.back().get());

  std::vector<nodle::types::NamedDefinition> defs =
      Elaborator(globals_).class_declaration(decl);

  const nodle::types::NamedDefinition &lemma = defs.back();
  EXPECT_EQ(lemma.name, "Point.prove.1");
  EXPECT_EQ(lemma.kind, nodle::types::GlobalKind::Lemma);
  EXPECT_EQ(nodle::types::to_string(lemma.type), "(Point -> true)");
  EXPECT_EQ(lemma.value, nullptr);
  EXPECT_EQ(lemma.proof, prove);
}
