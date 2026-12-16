#pragma once

namespace nodle::ast {

// Expressions
struct EInteger;
struct EFloat;
struct EBool;
struct Var;
struct ETuple;
struct Self;
struct Universe;
struct EBinOp;
struct Not;
struct If;
struct FieldAccess;
struct Call;
struct Follows;
struct Forall;
struct Exists;
struct Lambda;
struct Annotation;

// Proofs
struct Use;

// Functions
struct Param;
struct Function;

// Members
struct SuchThat;
struct Prove;
struct ValDecl;
struct ValDef;
struct Method;

// Graph components
struct StateComponent;
struct Edge;

// Declarations
struct PropertyDecl;
struct LemmaDecl;
struct ClassDecl;
struct GraphDecl;
struct FunctionDecl;

// Program
struct Program;

struct Visitor {
  virtual ~Visitor() = default;

  // Expressions
  virtual void visit(const EInteger &node) = 0;
  virtual void visit(const EFloat &node) = 0;
  virtual void visit(const EBool &node) = 0;
  virtual void visit(const Var &node) = 0;
  virtual void visit(const ETuple &node) = 0;
  virtual void visit(const Self &node) = 0;
  virtual void visit(const Universe &node) = 0;
  virtual void visit(const EBinOp &node) = 0;
  virtual void visit(const Not &node) = 0;
  virtual void visit(const If &node) = 0;
  virtual void visit(const FieldAccess &node) = 0;
  virtual void visit(const Call &node) = 0;
  virtual void visit(const Follows &node) = 0;
  virtual void visit(const Forall &node) = 0;
  virtual void visit(const Exists &node) = 0;
  virtual void visit(const Lambda &node) = 0;
  virtual void visit(const Annotation &node) = 0;

  // Proofs
  virtual void visit(const Use &node) = 0;

  // Functions
  virtual void visit(const Param &node) = 0;
  virtual void visit(const Function &node) = 0;

  // Members
  virtual void visit(const SuchThat &node) = 0;
  virtual void visit(const Prove &node) = 0;
  virtual void visit(const ValDecl &node) = 0;
  virtual void visit(const ValDef &node) = 0;
  virtual void visit(const Method &node) = 0;

  // Graph components
  virtual void visit(const StateComponent &node) = 0;
  virtual void visit(const Edge &node) = 0;

  // Declarations
  virtual void visit(const PropertyDecl &node) = 0;
  virtual void visit(const LemmaDecl &node) = 0;
  virtual void visit(const ClassDecl &node) = 0;
  virtual void visit(const GraphDecl &node) = 0;
  virtual void visit(const FunctionDecl &node) = 0;

  // Program
  virtual void visit(const Program &node) = 0;
};

} // namespace nodle::ast
