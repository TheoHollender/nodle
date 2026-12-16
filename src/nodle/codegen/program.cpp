#include "nodle/codegen/program.hpp"

#include <map>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <utility>
#include <vector>

#include "nodle/codegen/expressions.hpp"
#include "nodle/codegen/prelude.hpp"
#include "nodle/codegen/signatures.hpp"

using namespace nodle::ast;
using namespace nodle::codegen;

namespace {

std::string join(const std::vector<std::string> &items,
                 const std::string &separator) {
  std::string text;
  for (const auto &item : items) {
    if (!text.empty()) {
      text += separator;
    }
    text += item;
  }
  return text;
}

std::string indent(const std::string &text) {
  std::istringstream lines(text);
  std::string indented;
  std::string line;
  while (std::getline(lines, line)) {
    indented += (line.empty() ? "" : "  " + line) + "\n";
  }
  return indented;
}

// Declarations that exist only for the proof system: they produce no code. An
// axiom declaration joins this list when it is added to the AST.
bool is_erased(const Declaration &decl) {
  return dynamic_cast<const LemmaDecl *>(&decl) != nullptr ||
         dynamic_cast<const PropertyDecl *>(&decl) != nullptr;
}

// Class members that are proofs: `such that` invariants and `prove`
// statements.
bool is_erased(const Member &member) {
  return dynamic_cast<const SuchThat *>(&member) != nullptr ||
         dynamic_cast<const Prove *>(&member) != nullptr;
}

// A field that the constructor takes: a parameter of the class, or a `val`
// without an initializer.
struct Value {
  std::string name;
  const Type *type;
};

// The values of `cls`, in the order of the arguments of its constructor: the
// parameters, then the `val`s without an initializer.
std::vector<Value> values(const ClassDecl &cls) {
  std::vector<Value> result;
  for (const auto &param : cls.params) {
    result.push_back({param->name, param->type.get()});
  }
  for (const auto &member : cls.members) {
    if (const auto *val = dynamic_cast<const ValDecl *>(member.get())) {
      result.push_back({val->name, val->type.get()});
    }
  }
  return result;
}

// The number of arguments of the constructor of `cls`: its values, then a
// proof of each invariant.
std::size_t constructor_arity(const ClassDecl &cls) {
  std::size_t arity = values(cls).size();
  for (const auto &member : cls.members) {
    arity += dynamic_cast<const SuchThat *>(member.get()) != nullptr;
  }
  return arity;
}

// The C++ name of implementation `k` of the overridden function `name`: the
// original definition for 0, else the k-th override.
std::string implementation_name(const std::string &name, std::size_t k) {
  return k == 0 ? name + "_base" : name + "_override_" + std::to_string(k);
}

class ProgramTranslator {
public:
  ProgramTranslator(const std::vector<const Program *> &programs,
                    const CheckedTypes *types)
      : programs_(programs), types_(types) {
    // a type may name a class declared later, or in another file
    for (const Program *program : programs_) {
      for (const auto &decl : program->decls) {
        if (const auto *cls = dynamic_cast<const ClassDecl *>(decl.get())) {
          classes_.insert(cls->name);
        }
      }
    }
    collect_overridden();
    if (types_ != nullptr) {
      collect_erased_params();
      for (const auto &[site, choice] : types_->calls()) {
        callees_.targets[site] =
            implementation_name(choice.function, choice.implementation);
      }
    }
  }

  std::string translate() const {
    std::string struct_declarations;
    std::string prototypes;
    std::string classes;
    std::string functions;
    bool has_main = false;
    // The number of overrides of each function so far.
    std::map<std::string, std::size_t> overrides;

    for (const Program *program : programs_) {
      for (const auto &decl : program->decls) {
        if (const auto *cls = dynamic_cast<const ClassDecl *>(decl.get())) {
          struct_declarations += "struct " + cls->name + ";\n";
          classes += "\n" + translate_class(*cls);
        } else if (const auto *fn =
                       dynamic_cast<const FunctionDecl *>(decl.get())) {
          // An overridden function `f` has one C++ function per
          // implementation: `f_base`, then `f_override_k` for its k-th
          // override, which `prove equivalence` checks against `f`.
          std::string name = fn->fn.name;
          if (fn->fn.is_override) {
            name = implementation_name(name, ++overrides[name]);
          } else if (auto it = callees_.names.find(name);
                     it != callees_.names.end()) {
            name = it->second;
          }
          std::optional<std::string> head = signature(
              fn->fn, checked(fn->fn.name, fn->fn.params.size()), 0, name);
          if (!head) {
            continue;
          }
          prototypes += *head + ";\n";
          functions += "\n" + definition(*head, fn->fn, "", {});
          has_main |= name == "main" && fn->fn.params.empty();
        } else if (dynamic_cast<const GraphDecl *>(decl.get()) != nullptr) {
          throw CodegenError(decl->source_location,
                             "graphs are not supported by the C++ backend yet");
        } else if (!is_erased(*decl)) {
          throw std::logic_error("unknown declaration kind");
        }
      }
    }

    std::vector<std::string> paths;
    for (const Program *program : programs_) {
      paths.push_back(program->source_location.file()->path().string());
    }
    std::string code = "// Generated by the Nodle compiler from " +
                       join(paths, ", ") + ".\n\n";
    code += cpp_prelude();
    code += "\nnamespace nodle_program {\n";
    if (!struct_declarations.empty()) {
      code += "\n" + struct_declarations;
    }
    if (!prototypes.empty()) {
      code += "\n" + prototypes;
    }
    code += classes + functions;
    code += "\n} // namespace nodle_program\n";
    if (has_main) {
      code += "\nint main() { return nodle_program::main(); }\n";
    }
    return code;
  }

private:
  const std::vector<const Program *> &programs_;
  const CheckedTypes *types_;
  ClassNames classes_;
  Callees callees_;

  // The checked signature of global `name`, if the check ran and covered it.
  std::optional<Signature> checked(const std::string &name,
                                   std::size_t arity) const {
    if (types_ == nullptr) {
      return std::nullopt;
    }
    return types_->signature(name, arity);
  }

  // An overridden function `f` is `f_base` in C++.
  void collect_overridden() {
    for (const Program *program : programs_) {
      for (const auto &decl : program->decls) {
        const auto *fn = dynamic_cast<const FunctionDecl *>(decl.get());
        if (fn != nullptr && fn->fn.is_override) {
          callees_.names[fn->fn.name] = implementation_name(fn->fn.name, 0);
        }
      }
    }
  }

  // The parameters each callee erases.
  void collect_erased_params() {
    for (const Program *program : programs_) {
      for (const auto &decl : program->decls) {
        if (const auto *fn = dynamic_cast<const FunctionDecl *>(decl.get())) {
          if (fn->fn.is_override) {
            continue;
          }
          if (auto sig = checked(fn->fn.name, fn->fn.params.size())) {
            callees_.erased[fn->fn.name] = sig->erased();
          }
        } else if (const auto *cls =
                       dynamic_cast<const ClassDecl *>(decl.get())) {
          if (auto sig = checked(cls->name + ".mk", constructor_arity(*cls))) {
            callees_.erased[cls->name] = sig->erased();
          }
          for (const auto &member : cls->members) {
            const auto *method = dynamic_cast<const Method *>(member.get());
            if (method != nullptr && !method->fn.is_override) {
              collect_method(cls->name, method->fn);
            }
          }
        }
      }
    }
  }

  // A method `m` called on an object is looked up by its name alone, which
  // is ambiguous if two classes erase different parameters of their `m`.
  void collect_method(const std::string &cls, const Function &fn) {
    auto sig = checked(cls + "." + fn.name, fn.params.size() + 1);
    if (!sig) {
      return;
    }
    // the first parameter is `self`
    std::vector<bool> erased = sig->erased();
    erased.erase(erased.begin());
    callees_.erased[cls + "." + fn.name] = erased;

    auto [it, added] = callees_.erased.emplace("." + fn.name, erased);
    if (!added && it->second != erased) {
      callees_.ambiguous.insert(fn.name);
    }
  }

  // The C++ type of `type`, from its checked form `checked` when there is
  // one, which must not be erased.
  std::string type_text(const Type &type, const Repr *checked) const {
    if (checked == nullptr) {
      return cpp_type(type, classes_);
    }
    if (checked->kind == Repr::Kind::None) {
      throw CodegenError(type.source_location, checked->text);
    }
    return checked->text;
  }

  // `R f(A a, B b)`, without the erased parameters; empty if the result is
  // erased. The parameters of `sig` start at `offset`: a method takes `self`
  // first. `name` replaces the name of `fn` if it is not empty.
  std::optional<std::string> signature(const Function &fn,
                                       const std::optional<Signature> &sig,
                                       std::size_t offset = 0,
                                       const std::string &name = "") const {
    if (sig && sig->result.erased()) {
      return std::nullopt;
    }
    std::vector<std::string> params;
    for (std::size_t i = 0; i < fn.params.size(); i++) {
      const Param &param = *fn.params[i];
      const Repr *checked = sig ? &sig->params[offset + i] : nullptr;
      if (checked != nullptr && checked->erased()) {
        continue;
      }
      params.push_back(type_text(*param.type, checked) + " " + param.name);
    }
    return type_text(*fn.return_type, sig ? &sig->result : nullptr) + " " +
           (name.empty() ? fn.name : name) + "(" + join(params, ", ") + ")";
  }

  Scope scope(const std::string &class_name,
              std::set<std::string> locals) const {
    return Scope{classes_, &callees_, class_name, std::move(locals)};
  }

  // `head` and the body of `fn`. `members` are the fields of its class.
  std::string definition(const std::string &head, const Function &fn,
                         const std::string &class_name,
                         std::set<std::string> members) const {
    for (const auto &param : fn.params) {
      members.insert(param->name);
    }
    return head + " {\n  return " +
           cpp_expression(*fn.body, scope(class_name, std::move(members))) +
           ";\n}\n";
  }

  std::string translate_class(const ClassDecl &cls) const {
    std::vector<std::string> fields;
    std::vector<std::string> params;
    std::vector<std::string> initializers;
    std::string methods;

    const std::vector<Value> all = values(cls);
    std::set<std::string> members;
    for (const Value &value : all) {
      members.insert(value.name);
    }
    for (const auto &member : cls.members) {
      if (const auto *val = dynamic_cast<const ValDef *>(member.get())) {
        members.insert(val->name);
      }
    }

    // The values come first, so that a `val` initializer may read any of
    // them.
    std::optional<Signature> constructor =
        checked(cls.name + ".mk", constructor_arity(cls));
    for (std::size_t i = 0; i < all.size(); i++) {
      const Repr *checked = constructor ? &constructor->params[i] : nullptr;
      if (checked != nullptr && checked->erased()) {
        continue;
      }
      std::string type = type_text(*all[i].type, checked);
      fields.push_back(type + " " + all[i].name + ";");
      params.push_back(type + " " + all[i].name);
      initializers.push_back(all[i].name + "(" + all[i].name + ")");
    }

    for (const auto &member : cls.members) {
      if (const auto *val = dynamic_cast<const ValDef *>(member.get())) {
        if (val->type == nullptr) {
          throw CodegenError(val->source_location,
                             "a `val` with an initializer needs a type");
        }
        std::optional<Signature> sig = checked(cls.name + "." + val->name, 1);
        if (sig && sig->result.erased()) {
          continue;
        }
        fields.push_back(type_text(*val->type, sig ? &sig->result : nullptr) +
                         " " + val->name + ";");
        initializers.push_back(
            val->name + "(" +
            cpp_expression(*val->value, scope(cls.name, members)) + ")");
      } else if (const auto *method =
                     dynamic_cast<const Method *>(member.get())) {
        const Function &fn = method->fn;
        if (fn.is_override) {
          continue;
        }
        std::optional<std::string> head = signature(
            fn, checked(cls.name + "." + fn.name, fn.params.size() + 1), 1);
        if (head) {
          methods += "\n" + definition(*head + " const", fn, cls.name, members);
        }
      } else if (dynamic_cast<const ValDecl *>(member.get()) == nullptr &&
                 !is_erased(*member)) {
        throw std::logic_error("unknown class member kind");
      }
    }

    std::string constructor_code = cls.name + "(" + join(params, ", ") + ")";
    if (!initializers.empty()) {
      constructor_code += " : " + join(initializers, ", ");
    }

    std::string body;
    for (const auto &field : fields) {
      body += field + "\n";
    }
    if (!fields.empty()) {
      body += "\n";
    }
    body += constructor_code + " {}\n" + methods;

    return "struct " + cls.name + " {\n" + indent(body) + "};\n";
  }
};

} // namespace

std::string nodle::codegen::to_cpp(const Program &program) {
  return to_cpp(std::vector<const Program *>{&program});
}

std::string nodle::codegen::to_cpp(const std::vector<const Program *> &programs,
                                   const CheckedTypes *types) {
  return ProgramTranslator(programs, types).translate();
}
