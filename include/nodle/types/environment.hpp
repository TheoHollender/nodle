#pragma once

#include <cstddef>
#include <string>
#include <unordered_map>
#include <vector>

#include "nodle/ast/ast.hpp"
#include "nodle/io/file.hpp"
#include "nodle/io/location.hpp"
#include "nodle/types/diagnostic.hpp"
#include "nodle/types/elaborate.hpp"
#include "nodle/types/term.hpp"

namespace nodle::types {

/**
 * A global of the environment: a declaration, or one of the globals a class
 * generates (`C`, `C.mk`, `C.x`, `C.m`).
 */
struct GlobalEntry {
  std::string name;
  GlobalKind kind;
  TmP type;
  // The definition; null for a lemma or an axiom.
  TmP value;
  io::SourceLocation location;
  // See `NamedDefinition::sees_class_body`.
  bool sees_class_body = false;
  // For a lemma or an axiom: its declaration, whose proof gives its value.
  const ast::LemmaDecl *lemma = nullptr;
  // For the lemma `C.prove.k` of a `prove` member: the member, and the class
  // `C`, whose invariants its proof may use.
  const ast::Prove *proof = nullptr;
  const ast::ClassDecl *owner = nullptr;
  // For the lemma `f.override.k` of the k-th override of `f`: the override,
  // whose `prove equivalence` gives the value.
  const ast::Function *overriding = nullptr;
};

/**
 * The globals of every file on the command line, shared by all of them.
 */
class Environment {
public:
  /**
   * Adds the declarations of `programs`, given in command-line order, in
   * three passes over all of them:
   *
   * 1. the names, so that a declaration may mention any other one, in any
   *    file. A lemma whose whole proof is `use axiom()` is an axiom;
   * 2. the classes, with the globals each generates;
   * 3. the functions, the properties, the statements of the lemmas, and for
   *    each `override def f`, the lemma `f.override.k` its `prove
   *    equivalence` proves (see `Elaborator::equivalence`).
   *
   * Errors and warnings go to `diagnostics`. A declaration that fails is
   * left out, and the others are still added.
   */
  void add(const std::vector<const ast::Program *> &programs,
           Diagnostics &diagnostics);

  /**
   * The global called `name`, or null if there is none.
   */
  const GlobalEntry *find(const std::string &name) const;

  /**
   * Every global, in the order it was added.
   */
  const std::vector<GlobalEntry> &globals() const;

  /**
   * The names of the declarations, as the elaborator resolves them.
   */
  const GlobalNames &names() const;

  /**
   * The number of axioms declared in `file`.
   */
  std::size_t axiom_count(const io::SourceFile &file) const;

private:
  std::vector<GlobalEntry> globals_;
  std::unordered_map<std::string, std::size_t> index_;
  GlobalNames names_;
  std::unordered_map<const io::SourceFile *, std::size_t> axioms_;
  // The number of overrides of each function so far.
  std::unordered_map<std::string, std::size_t> overrides_;

  // Pass 1 for `decl`: whether it goes on to the later passes.
  bool declare(const ast::Declaration &decl, Diagnostics &diagnostics);
  void define_class(const ast::ClassDecl &decl, Diagnostics &diagnostics);
  void define(const ast::Declaration &decl, Diagnostics &diagnostics);
  void define_override(const ast::FunctionDecl &decl, Diagnostics &diagnostics);
  void push(GlobalEntry entry);
};

} // namespace nodle::types
