#pragma once

#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

#include "nodle/ast/ast.hpp"
#include "nodle/io/location.hpp"
#include "nodle/types/term.hpp"

namespace nodle::types {

enum class GlobalKind { Definition, Property, Lemma, Axiom, Class };

using GlobalNames = std::unordered_map<std::string, GlobalKind>;

struct ElabError : public std::runtime_error {
  ElabError(io::SourceLocation location, const std::string &message)
      : std::runtime_error(message), location(std::move(location)) {}

  io::SourceLocation location;
};

// A construct the checker does not cover, such as a recursive class: the
// declaration is reported as unchecked rather than rejected.
struct Unchecked : public ElabError {
  using ElabError::ElabError;
};

struct Definition {
  TmP type;
  TmP value;
};

struct NamedDefinition {
  std::string name;
  GlobalKind kind;
  TmP type;
  TmP value;
  // For `C.mk` and the projections of a class `C`: their values build and
  // take apart the `Sigma` that `C` stands for, so they are checked with `C`
  // unfolded. Every other global sees `C` as opaque.
  bool sees_class_body = false;
  // For the lemma of a `prove` member: the member, whose proof gives the
  // value.
  const ast::Prove *proof = nullptr;
};

/**
 * Translates the AST to core terms. `scope` names the local variables already
 * bound, innermost last.
 *
 * @throws ElabError or Unchecked.
 */
class Elaborator {
public:
  explicit Elaborator(const GlobalNames &globals,
                      std::vector<std::string> scope = {});

  TmP term(const ast::Expression &expression);
  TmP type(const ast::Type &type);

  /**
   * `def f(params): R = body` is `Π params. R` with value `λ params. body`.
   * Each `such that` clause refines the last parameter it mentions, or the
   * first one if it mentions none: `x: {x: T | P}` is `Sigma x: T. P`.
   */
  Definition function(const ast::Function &fn);

  /**
   * `property P(params): such that A; such that B` is `Π params. Type` with
   * value `λ params. A and B`.
   */
  Definition property(const ast::PropertyDecl &decl);

  /**
   * The statement `Π params. Π (p1: pre1) ... goal` of a lemma.
   */
  TmP lemma(const ast::LemmaDecl &decl);

  /**
   * What `override def f(params): R = such that (c1) ... body` must prove:
   * `Π params. Π (p1: c1) ... f(params) == body`, at type `R`. Its `such that`
   * clauses are hypotheses, as in a lemma, so they may hold of several
   * parameters together.
   */
  TmP equivalence(const ast::Function &fn);

  /**
   * The globals of a class `C`, in this order: `C` itself, the `Sigma` of its
   * fields (parameters, then `val`s without initializer, then `such that`
   * proofs); the constructor `C.mk`; one projection `C.f` per value field;
   * then `C.v` per `val` with initializer and `C.m` per method; then the
   * lemma `C.prove.k : Π(self: C). goal` per `prove` member, with no value:
   * its proof is checked with the lemmas. All but `C` and `C.mk` take
   * `self: C` first.
   */
  std::vector<NamedDefinition> class_declaration(const ast::ClassDecl &decl);

  /**
   * From now on, terms are elaborated as in the members of `decl`: a member
   * `m` is `C.m self`, where `self` must be in the scope.
   */
  void enter_class(const ast::ClassDecl &decl);

private:
  const GlobalNames &globals_;
  std::vector<std::string> scope_;
  // Set by `enter_class`.
  std::string class_name_;
  std::vector<std::string> class_members_;
};

} // namespace nodle::types
