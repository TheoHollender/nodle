#pragma once

#include "nodle/ast/ast.hpp"
#include "nodle/ast/ast_visitor.hpp"

namespace nodle::ast {

/**
 * A visitor that sends every node to `visit_other`, so that a pass only
 * overrides the `visit` methods of the nodes it handles.
 */
struct DefaultVisitor : public Visitor {
  /**
   * Called for every node whose `visit` method is not overridden.
   */
  virtual void visit_other(const Node &node) = 0;

  // Types
  void visit(const TInteger &node) override { visit_other(node); }
  void visit(const TFloat &node) override { visit_other(node); }
  void visit(const TBoolean &node) override { visit_other(node); }
  void visit(const TTuple &node) override { visit_other(node); }
  void visit(const TNamed &node) override { visit_other(node); }

  // Expressions
  void visit(const EInteger &node) override { visit_other(node); }
  void visit(const EFloat &node) override { visit_other(node); }
  void visit(const EBool &node) override { visit_other(node); }
  void visit(const Var &node) override { visit_other(node); }
  void visit(const ETuple &node) override { visit_other(node); }
  void visit(const Self &node) override { visit_other(node); }
  void visit(const EBinOp &node) override { visit_other(node); }
  void visit(const Not &node) override { visit_other(node); }
  void visit(const If &node) override { visit_other(node); }
  void visit(const FieldAccess &node) override { visit_other(node); }
  void visit(const Call &node) override { visit_other(node); }

  // Propositions and proofs
  void visit(const PExp &node) override { visit_other(node); }
  void visit(const PFollows &node) override { visit_other(node); }
  void visit(const Use &node) override { visit_other(node); }

  // Functions
  void visit(const Param &node) override { visit_other(node); }
  void visit(const Function &node) override { visit_other(node); }

  // Members
  void visit(const SuchThat &node) override { visit_other(node); }
  void visit(const Prove &node) override { visit_other(node); }
  void visit(const ValDecl &node) override { visit_other(node); }
  void visit(const ValDef &node) override { visit_other(node); }
  void visit(const Method &node) override { visit_other(node); }

  // Graph components
  void visit(const StateComponent &node) override { visit_other(node); }
  void visit(const Edge &node) override { visit_other(node); }

  // Declarations
  void visit(const PropertyDecl &node) override { visit_other(node); }
  void visit(const LemmaDecl &node) override { visit_other(node); }
  void visit(const ClassDecl &node) override { visit_other(node); }
  void visit(const GraphDecl &node) override { visit_other(node); }
  void visit(const FunctionDecl &node) override { visit_other(node); }

  // Program
  void visit(const Program &node) override { visit_other(node); }
};

} // namespace nodle::ast
