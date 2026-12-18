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

// Something the checker doesn't support yet (e.g. recursive classes): reported
// as unchecked instead of rejected.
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
  // C.mk and the projections of C need to see C's Sigma.
  bool sees_class_body = false;
  const ast::Prove *proof = nullptr;
};

// AST -> core terms. `scope` = locals already bound, innermost last.
class Elaborator {
public:
  explicit Elaborator(const GlobalNames &globals,
                      std::vector<std::string> scope = {});

  TmP term(const ast::Expression &expression);
  TmP type(const ast::Type &type);

  // such that clauses refine the last parameter they mention (or the first).
  Definition function(const ast::Function &fn);

  Definition property(const ast::PropertyDecl &decl);

  TmP lemma(const ast::LemmaDecl &decl);

  // Pi params. Pi conditions. f(params) == body
  TmP equivalence(const ast::Function &fn);

  // C, C.mk, the projections, vals/methods, then C.prove.k for each prove
  // member.
  std::vector<NamedDefinition> class_declaration(const ast::ClassDecl &decl);

  // Members of decl are elaborated as `C.m self` from here on.
  void enter_class(const ast::ClassDecl &decl);

private:
  const GlobalNames &globals_;
  std::vector<std::string> scope_;
  std::string class_name_;
  std::vector<std::string> class_members_;
};

} // namespace nodle::types
