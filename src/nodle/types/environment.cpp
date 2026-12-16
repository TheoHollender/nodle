#include "nodle/types/environment.hpp"

#include <optional>
#include <stdexcept>
#include <utility>

namespace nodle::types {

namespace {

// `class `C``, `function `f``, ...: how a message names a declaration.
std::string describe(const ast::Declaration &decl) {
  if (const auto *fn = dynamic_cast<const ast::FunctionDecl *>(&decl)) {
    return "function `" + fn->fn.name + "`";
  }
  if (const auto *cls = dynamic_cast<const ast::ClassDecl *>(&decl)) {
    return "class `" + cls->name + "`";
  }
  if (const auto *prop = dynamic_cast<const ast::PropertyDecl *>(&decl)) {
    return "property `" + prop->name + "`";
  }
  if (const auto *lemma = dynamic_cast<const ast::LemmaDecl *>(&decl)) {
    return "lemma `" + lemma->name + "`";
  }
  if (const auto *graph = dynamic_cast<const ast::GraphDecl *>(&decl)) {
    return "graph `" + graph->name + "`";
  }
  throw std::logic_error("unknown declaration kind");
}

// Whether the whole proof of `lemma` is `use axiom()`. A `use axiom` that is
// not the whole proof, or that has arguments, is an error.
bool is_axiom(const ast::LemmaDecl &lemma, Diagnostics &diagnostics) {
  bool axiom = false;
  for (const auto &statement : lemma.statements) {
    const auto *prove = dynamic_cast<const ast::Prove *>(statement.get());
    if (prove == nullptr) {
      continue;
    }
    for (const auto &use : prove->proof) {
      if (use->name != "axiom") {
        continue;
      }
      if (!use->args.empty()) {
        diagnostics.error(use->source_location,
                          "`use axiom()` takes no argument");
      } else if (prove->proof.size() != 1) {
        diagnostics.error(use->source_location,
                          "`use axiom()` must be the whole proof");
      } else {
        axiom = true;
      }
    }
  }
  return axiom;
}

// The name a declaration adds, and its kind. Empty for a declaration that is
// not checked, which gets a warning.
std::optional<std::pair<std::string, GlobalKind>>
declared_name(const ast::Declaration &decl, Diagnostics &diagnostics) {
  if (const auto *fn = dynamic_cast<const ast::FunctionDecl *>(&decl)) {
    return std::pair{fn->fn.name, GlobalKind::Definition};
  }
  if (const auto *cls = dynamic_cast<const ast::ClassDecl *>(&decl)) {
    return std::pair{cls->name, GlobalKind::Class};
  }
  if (const auto *prop = dynamic_cast<const ast::PropertyDecl *>(&decl)) {
    return std::pair{prop->name, GlobalKind::Property};
  }
  if (const auto *lemma = dynamic_cast<const ast::LemmaDecl *>(&decl)) {
    return std::pair{lemma->name, is_axiom(*lemma, diagnostics)
                                      ? GlobalKind::Axiom
                                      : GlobalKind::Lemma};
  }
  if (dynamic_cast<const ast::GraphDecl *>(&decl) != nullptr) {
    diagnostics.warning(decl.source_location,
                        describe(decl) + " is not checked");
    return std::nullopt;
  }
  throw std::logic_error("unknown declaration kind");
}

} // namespace

void Environment::add(const std::vector<const ast::Program *> &programs,
                      Diagnostics &diagnostics) {
  // Pass 1: the names. A duplicate is left out of the later passes. An
  // override adds no name: it refers to the function it overrides.
  std::vector<const ast::Declaration *> declared;
  std::vector<const ast::FunctionDecl *> overrides;
  for (const ast::Program *program : programs) {
    for (const auto &decl : program->decls) {
      if (const auto *fn = dynamic_cast<const ast::FunctionDecl *>(decl.get());
          fn != nullptr && fn->fn.is_override) {
        overrides.push_back(fn);
      } else if (declare(*decl, diagnostics)) {
        declared.push_back(decl.get());
      }
    }
  }

  // Pass 2: the classes.
  for (const ast::Declaration *decl : declared) {
    if (const auto *cls = dynamic_cast<const ast::ClassDecl *>(decl)) {
      define_class(*cls, diagnostics);
    }
  }

  // Pass 3: everything else.
  for (const ast::Declaration *decl : declared) {
    if (dynamic_cast<const ast::ClassDecl *>(decl) == nullptr) {
      define(*decl, diagnostics);
    }
  }
  for (const ast::FunctionDecl *decl : overrides) {
    define_override(*decl, diagnostics);
  }
}

void Environment::define_override(const ast::FunctionDecl &decl,
                                  Diagnostics &diagnostics) {
  const ast::Function &fn = decl.fn;
  const io::SourceLocation &loc = decl.source_location;
  auto it = names_.find(fn.name);
  if (it == names_.end() || it->second != GlobalKind::Definition) {
    diagnostics.error(loc, "`override` of `" + fn.name +
                               "`, which is not a function");
    return;
  }
  try {
    std::string name =
        fn.name + ".override." + std::to_string(++overrides_[fn.name]);
    push({std::move(name), GlobalKind::Lemma,
          Elaborator(names_).equivalence(fn), nullptr, loc, false, nullptr,
          nullptr, nullptr, &fn});
  } catch (const Unchecked &err) {
    diagnostics.warning(err.location, "override of `" + fn.name +
                                          "` is not checked: " + err.what());
  } catch (const ElabError &err) {
    diagnostics.error(err.location, err.what());
  }
}

const GlobalEntry *Environment::find(const std::string &name) const {
  auto it = index_.find(name);
  return it == index_.end() ? nullptr : &globals_[it->second];
}

const std::vector<GlobalEntry> &Environment::globals() const {
  return globals_;
}

const GlobalNames &Environment::names() const { return names_; }

std::size_t Environment::axiom_count(const io::SourceFile &file) const {
  auto it = axioms_.find(&file);
  return it == axioms_.end() ? 0 : it->second;
}

bool Environment::declare(const ast::Declaration &decl,
                          Diagnostics &diagnostics) {
  auto name = declared_name(decl, diagnostics);
  if (!name) {
    return false;
  }
  const auto &[declared, kind] = *name;
  if (names_.contains(declared)) {
    diagnostics.error(decl.source_location,
                      "duplicate name `" + declared + "`");
    return false;
  }
  names_[declared] = kind;
  if (kind == GlobalKind::Axiom) {
    axioms_[decl.source_location.file().get()]++;
  }
  return true;
}

void Environment::define_class(const ast::ClassDecl &decl,
                               Diagnostics &diagnostics) {
  try {
    for (NamedDefinition &global : Elaborator(names_).class_declaration(decl)) {
      if (global.proof != nullptr) {
        push({std::move(global.name), global.kind, std::move(global.type),
              nullptr, global.proof->source_location, false, nullptr,
              global.proof, &decl});
      } else {
        push({std::move(global.name), global.kind, std::move(global.type),
              std::move(global.value), decl.source_location,
              global.sees_class_body});
      }
    }
  } catch (const Unchecked &err) {
    diagnostics.warning(err.location,
                        describe(decl) + " is not checked: " + err.what());
  } catch (const ElabError &err) {
    diagnostics.error(err.location, err.what());
  }
}

void Environment::define(const ast::Declaration &decl,
                         Diagnostics &diagnostics) {
  const io::SourceLocation &loc = decl.source_location;
  Elaborator elaborator(names_);
  try {
    if (const auto *fn = dynamic_cast<const ast::FunctionDecl *>(&decl)) {
      Definition def = elaborator.function(fn->fn);
      push({fn->fn.name, GlobalKind::Definition, def.type, def.value, loc});
    } else if (const auto *prop =
                   dynamic_cast<const ast::PropertyDecl *>(&decl)) {
      Definition def = elaborator.property(*prop);
      push({prop->name, GlobalKind::Property, def.type, def.value, loc});
    } else if (const auto *lemma =
                   dynamic_cast<const ast::LemmaDecl *>(&decl)) {
      push({lemma->name, names_.at(lemma->name), elaborator.lemma(*lemma),
            nullptr, loc, false, lemma});
    } else {
      throw std::logic_error("unknown declaration kind");
    }
  } catch (const Unchecked &err) {
    diagnostics.warning(err.location,
                        describe(decl) + " is not checked: " + err.what());
  } catch (const ElabError &err) {
    diagnostics.error(err.location, err.what());
  }
}

void Environment::push(GlobalEntry entry) {
  index_[entry.name] = globals_.size();
  globals_.push_back(std::move(entry));
}

} // namespace nodle::types
