#include "nodle/codegen/expressions.hpp"

#include <array>
#include <charconv>
#include <stdexcept>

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

std::string float_literal(double value) {
  std::array<char, 32> buffer;
  char *end =
      std::to_chars(buffer.data(), buffer.data() + buffer.size(), value).ptr;
  std::string text(buffer.data(), end);
  bool looks_like_an_integer = text.find_first_of(".e") == std::string::npos;
  return looks_like_an_integer ? text + ".0" : text;
}

class TypeTranslator : public DefaultVisitor {
public:
  std::string translate(const Type &type) {
    type.accept(*this);
    return std::move(result_);
  }

  void visit(const Var &node) override {
    if (node.name == "int") {
      result_ = "long long";
    } else if (node.name == "float") {
      result_ = "double";
    } else if (node.name == "bool") {
      result_ = "bool";
    } else {
      result_ = node.name;
    }
  }

  void visit(const ETuple &node) override {
    std::string list;
    for (const auto &value : node.values) {
      if (!list.empty()) {
        list += ", ";
      }
      list += TypeTranslator().translate(*value);
    }
    result_ = "std::tuple<" + list + ">";
  }

  void visit_other(const Node &node) override {
    throw nodle::codegen::CodegenError(node.source_location,
                                       "dependent types are not compiled");
  }

private:
  std::string result_;
};

class Translator : public DefaultVisitor {
public:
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

  void visit(const EFloat &node) override {
    result_ = float_literal(node.value);
  }

  void visit(const EBool &node) override {
    result_ = node.value ? "true" : "false";
  }

  void visit(const Var &node) override { result_ = node.name; }
  void visit(const Self &) override { result_ = "(*this)"; }

  void visit(const ETuple &node) override {
    result_ = "std::make_tuple(" + translate_all(node.values) + ")";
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
    result_ = translate(*node.object) + "." + node.field;
  }

  void visit(const Call &node) override {
    result_ = translate(*node.object) + "(" + translate_all(node.args) + ")";
  }

  void visit(const Annotation &node) override {
    result_ = translate(*node.exp);
  }

  void visit(const Follows &node) override { not_compiled(node, "`follows`"); }
  void visit(const Forall &node) override { not_compiled(node, "`forall`"); }
  void visit(const Exists &node) override { not_compiled(node, "`exists`"); }
  void visit(const Lambda &node) override { not_compiled(node, "`fun`"); }
  void visit(const Universe &node) override { not_compiled(node, "`Type`"); }

  // ==== Parameters ====

  void visit(const Param &node) override {
    result_ = TypeTranslator().translate(*node.type) + " " + node.name;
  }

  void visit_other(const Node &) override {
    throw std::logic_error("not an expression or a parameter");
  }

private:
  std::string result_;

  [[noreturn]] static void not_compiled(const Node &node,
                                        const std::string &construct) {
    throw nodle::codegen::CodegenError(node.source_location,
                                       construct + " is not compiled");
  }
};

} // namespace

std::string nodle::codegen::cpp_type(const Type &type) {
  return TypeTranslator().translate(type);
}

std::string nodle::codegen::cpp_expression(const Expression &expression) {
  return Translator().translate(expression);
}

std::string nodle::codegen::cpp_parameters(const Params &params) {
  return Translator().translate_all(params);
}
