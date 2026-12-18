#include "nodle/codegen/expressions.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <optional>
#include <stdexcept>
#include <utility>
#include <vector>

#include "nodle/ast/default_visitor.hpp"
#include "nodle/codegen/program.hpp"

using namespace nodle::ast;

namespace {

std::string cpp_operator(BinOp op) {
  switch (op) {
  case BinOp::Add:
    return "+";
  case BinOp::Sub:
    return "-";
  case BinOp::Mul:
    return "*";
  case BinOp::Div:
    return "/";
  case BinOp::Mod:
    return "%";
  case BinOp::Eq:
    return "==";
  case BinOp::Neq:
    return "!=";
  case BinOp::Lt:
    return "<";
  case BinOp::Le:
    return "<=";
  case BinOp::Gt:
    return ">";
  case BinOp::Ge:
    return ">=";
  case BinOp::And:
    return "&&";
  case BinOp::Or:
    return "||";
  case BinOp::Xor:
    return "^";
  }
  throw std::logic_error("unknown binary operator");
}

using nodle::codegen::ClassNames;
using nodle::codegen::CodegenError;
using nodle::codegen::Scope;

class TypeTranslator : public DefaultVisitor {
public:
  explicit TypeTranslator(const ClassNames &classes) : classes_(classes) {}

  std::string translate(const Type &type) {
    type.accept(*this);
    return std::move(result_);
  }

  void visit(const Var &node) override {
    if (node.name == "int") {
      result_ = "long long";
    } else if (node.name == "bool") {
      result_ = "bool";
    } else if (classes_.contains(node.name)) {
      result_ = node.name;
    } else {
      throw CodegenError(node.source_location,
                         "type `" + node.name +
                             "` has no C++ representation: it is not int, "
                             "bool or a class of the program");
    }
  }

  void visit(const Universe &node) override {
    throw CodegenError(node.source_location,
                       "type `Type` has no C++ representation: types are not "
                       "run-time values");
  }

  // forall (n: int). Vec(n) can make the codomain depend on the binder
  void visit(const Forall &node) override {
    if (!node.is_arrow()) {
      visit_other(node);
      return;
    }
    std::string domain =
        TypeTranslator(classes_).translate(*node.binders.front()->type);
    std::string codomain = TypeTranslator(classes_).translate(*node.body);
    result_ = "std::function<" + codomain + "(" + domain + ")>";
  }

  void visit(const ETuple &node) override {
    std::string list;
    for (const auto &value : node.values) {
      if (!list.empty()) {
        list += ", ";
      }
      list += TypeTranslator(classes_).translate(*value);
    }
    result_ = "std::tuple<" + list + ">";
  }

  void visit_other(const Node &node) override {
    throw CodegenError(node.source_location,
                       "dependent types are not compiled");
  }

private:
  const ClassNames &classes_;
  std::string result_;
};

class Translator : public DefaultVisitor {
public:
  explicit Translator(nodle::codegen::Scope scope) : scope_(std::move(scope)) {}

  std::string translate(const Node &node) {
    node.accept(*this);
    return std::move(result_);
  }

  template <typename T> std::string translate_all(const vec_ptr<T> &nodes) {
    std::string list;
    for (const auto &node : nodes) {
      if (!list.empty()) {
        list += ", ";
      }
      list += translate(*node);
    }
    return list;
  }

  // ==== Expressions ====

  void visit(const EInteger &node) override {
    result_ = std::to_string(node.value) + "LL";
  }

  void visit(const EBool &node) override {
    result_ = node.value ? "true" : "false";
  }

  void visit(const Var &node) override { result_ = cpp_name(node); }
  void visit(const Self &) override { result_ = "(*this)"; }

  // Components whose type is a proof are erased; a single one left is the
  // value itself, as for the type (see repr).
  void visit(const ETuple &node) override {
    const std::vector<bool> *erased = erased_components(node);
    std::vector<const Expression *> kept;
    for (std::size_t i = 0; i < node.values.size(); i++) {
      if (erased == nullptr || i >= erased->size() || !(*erased)[i]) {
        kept.push_back(node.values[i].get());
      }
    }
    if (kept.empty()) {
      not_compiled(node, "a tuple of proofs");
    }
    if (kept.size() == 1 && erased != nullptr) {
      result_ = translate(*kept.front());
      return;
    }
    std::string list;
    for (const Expression *value : kept) {
      list += (list.empty() ? "" : ", ") + translate(*value);
    }
    result_ = "std::make_tuple(" + list + ")";
  }

  void visit(const EBinOp &node) override {
    result_ = "(" + translate(*node.lhs) + " " + cpp_operator(node.op) + " " +
              translate(*node.rhs) + ")";
  }

  void visit(const Not &node) override {
    result_ = "(!" + translate(*node.exp) + ")";
  }

  void visit(const If &node) override {
    result_ = "(" + translate(*node.cond) + " ? " +
              translate(*node.then_branch) + " : " +
              translate(*node.else_branch) + ")";
  }

  void visit(const FieldAccess &node) override {
    std::optional<std::size_t> index = tuple_index(node);
    if (!index) {
      result_ = translate(*node.object) + "." + node.field;
      return;
    }
    // The C++ index skips the erased components before this one.
    std::size_t position = *index;
    const std::vector<bool> *erased = erased_components(node);
    if (erased != nullptr && *index < erased->size()) {
      if ((*erased)[*index]) {
        not_compiled(node, "a proof component of a tuple");
      }
      position = static_cast<std::size_t>(
          std::count(erased->begin(), erased->begin() + *index, false));
      if (std::count(erased->begin(), erased->end(), false) == 1) {
        result_ = translate(*node.object);
        return;
      }
    }
    result_ = "std::get<" + std::to_string(position) + ">(" +
              translate(*node.object) + ")";
  }

  void visit(const Call &node) override {
    const std::vector<bool> *erased = erased_params(*node.object);
    std::string list;
    for (std::size_t i = 0; i < node.args.size(); i++) {
      if (erased != nullptr && i < erased->size() && (*erased)[i]) {
        continue;
      }
      if (!list.empty()) {
        list += ", ";
      }
      list += translate(*node.args[i]);
    }
    result_ = callee(node) + "(" + list + ")";
  }

  void visit(const Annotation &node) override {
    result_ = translate(*node.exp);
  }

  void visit(const Follows &node) override { not_compiled(node, "`follows`"); }
  void visit(const Forall &node) override { not_compiled(node, "`forall`"); }
  void visit(const Exists &node) override { not_compiled(node, "`exists`"); }
  // capture `this` explicitly, implicit capture via [=] is deprecated in C++20
  void visit(const Lambda &node) override {
    nodle::codegen::Scope body = scope_;
    for (const auto &param : node.params) {
      body.locals.insert(param->name);
    }
    result_ = std::string(scope_.class_name.empty() ? "[=]" : "[=, this]") +
              "(" + translate_all(node.params) + ") { return " +
              Translator(std::move(body)).translate(*node.body) + "; }";
  }
  void visit(const Universe &node) override { not_compiled(node, "`Type`"); }

  // ==== Parameters ====

  void visit(const Param &node) override {
    result_ =
        TypeTranslator(scope_.classes).translate(*node.type) + " " + node.name;
  }

  void visit_other(const Node &) override {
    throw std::logic_error("not an expression or a parameter");
  }

private:
  nodle::codegen::Scope scope_;
  std::string result_;

  const std::vector<bool> *erased_params(const Expression &object) const {
    if (scope_.callees == nullptr) {
      return nullptr;
    }
    if (const auto *var = dynamic_cast<const Var *>(&object)) {
      if (scope_.locals.contains(var->name)) {
        return nullptr;
      }
      if (!scope_.class_name.empty()) {
        if (const auto *method = find(scope_.class_name + "." + var->name)) {
          return method;
        }
      }
      return find(var->name);
    }
    if (const auto *access = dynamic_cast<const FieldAccess *>(&object)) {
      if (dynamic_cast<const Self *>(access->object.get()) != nullptr &&
          !scope_.class_name.empty()) {
        return find(scope_.class_name + "." + access->field);
      }
      if (scope_.callees->ambiguous.contains(access->field)) {
        throw CodegenError(access->source_location,
                           "methods named `" + access->field +
                               "` erase different parameters in different "
                               "classes, and codegen does not know the "
                               "class of this object");
      }
      return find("." + access->field);
    }
    return nullptr;
  }

  // Null without the check (nothing is erased then).
  const std::vector<bool> *erased_components(const Expression &node) const {
    if (scope_.callees == nullptr) {
      return nullptr;
    }
    auto it =
        scope_.callees->tuples.find(nodle::io::key_of(node.source_location));
    return it == scope_.callees->tuples.end() ? nullptr : &it->second;
  }

  // `t.0`, `t.1`... as the elaborator reads them
  static std::optional<std::size_t> tuple_index(const FieldAccess &node) {
    const std::string &field = node.field;
    if (field.empty() ||
        !std::all_of(field.begin(), field.end(),
                     [](unsigned char c) { return std::isdigit(c) != 0; })) {
      return std::nullopt;
    }
    try {
      return std::stoul(field);
    } catch (const std::out_of_range &) {
      throw CodegenError(node.source_location,
                         "tuple index `" + field + "` is too large");
    }
  }

  const std::vector<bool> *find(const std::string &callee) const {
    auto it = scope_.callees->erased.find(callee);
    return it == scope_.callees->erased.end() ? nullptr : &it->second;
  }

  bool is_global(const Var &var) const {
    return scope_.callees != nullptr && !scope_.locals.contains(var.name);
  }

  std::string cpp_name(const Var &var) const {
    if (is_global(var)) {
      auto it = scope_.callees->names.find(var.name);
      if (it != scope_.callees->names.end()) {
        return it->second;
      }
    }
    return var.name;
  }

  std::string callee(const Call &call) {
    const auto *var = dynamic_cast<const Var *>(call.object.get());
    if (var != nullptr && is_global(*var)) {
      auto it =
          scope_.callees->targets.find(nodle::io::key_of(call.source_location));
      if (it != scope_.callees->targets.end()) {
        return it->second;
      }
    }
    return translate(*call.object);
  }

  [[noreturn]] static void not_compiled(const Node &node,
                                        const std::string &construct) {
    throw CodegenError(node.source_location, construct + " is not compiled");
  }
};

} // namespace

std::string nodle::codegen::cpp_type(const Type &type,
                                     const ClassNames &classes) {
  return TypeTranslator(classes).translate(type);
}

std::string nodle::codegen::cpp_expression(const Expression &expression,
                                           const ClassNames &classes) {
  return Translator(Scope{classes, nullptr, "", {}}).translate(expression);
}

std::string nodle::codegen::cpp_expression(const Expression &expression,
                                           const Scope &scope) {
  return Translator(scope).translate(expression);
}

std::string nodle::codegen::cpp_parameters(const Params &params,
                                           const ClassNames &classes) {
  return Translator(Scope{classes, nullptr, "", {}}).translate_all(params);
}
