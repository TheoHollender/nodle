#include "nodle/types/elaborate.hpp"

#include <algorithm>
#include <cctype>
#include <optional>
#include <unordered_map>

#include "nodle/ast/default_visitor.hpp"

using namespace nodle;
using namespace nodle::types;

namespace {

using Binder = std::pair<std::string, TmP>;
using BinderIt = std::vector<Binder>::const_iterator;

// Wraps `body` in one `Node` per binder, the first binder outermost. `Node` is
// `core::Pi`, `core::Lam` or `core::Sigma`.
template <typename Node>
TmP wrap(BinderIt begin, BinderIt end, TmP body,
         const io::SourceLocation &loc) {
  while (end != begin) {
    --end;
    body = make(Node{end->first, end->second, body}, loc);
  }
  return body;
}

class ElabVisitor : public ast::DefaultVisitor {
public:
  ElabVisitor(const GlobalNames &globals, std::vector<std::string> &scope)
      : globals_(globals), scope_(scope) {}

  TmP term(const ast::Expression &e) {
    e.accept(*this);
    return std::move(result_);
  }

  // `(A, B, C)` in a type position is a tuple type (see `tuple_type`).
  TmP type(const ast::Type &t) {
    if (const auto *tuple = dynamic_cast<const ast::ETuple *>(&t)) {
      return tuple_type(
          components(*tuple, [this](const auto &e) { return type(e); }),
          tuple->source_location);
    }
    return term(t);
  }

  // Binds variables for its lifetime. Each binder's type is elaborated in the
  // scope of the binders before it.
  class Binders {
  public:
    explicit Binders(ElabVisitor &visitor) : visitor_(visitor) {}
    // Delegates so that the destructor still runs if a type fails.
    Binders(ElabVisitor &visitor, const ast::Params &params)
        : Binders(visitor) {
      for (const auto &param : params) {
        add(param->name, visitor_.type(*param->type));
      }
    }
    Binders(const Binders &) = delete;
    Binders &operator=(const Binders &) = delete;
    ~Binders() {
      visitor_.scope_.resize(visitor_.scope_.size() - binders_.size());
    }

    void add(std::string name, TmP type) {
      visitor_.scope_.push_back(name);
      binders_.emplace_back(std::move(name), std::move(type));
    }

    const std::vector<Binder> &binders() const { return binders_; }

    template <typename Node>
    TmP wrap(TmP body, const io::SourceLocation &loc) const {
      return ::wrap<Node>(binders_.begin(), binders_.end(), std::move(body),
                          loc);
    }

  private:
    ElabVisitor &visitor_;
    std::vector<Binder> binders_;
  };

  // Binds `params`. Each `such that` clause refines the last parameter it
  // mentions, or the first one if it mentions none.
  void bind_params(Binders &binders, const ast::Params &params,
                   const ast::vec_ptr<ast::Expression> &clauses) {
    std::vector<std::vector<const ast::Expression *>> refinements(
        params.size());
    for (const auto &clause : clauses) {
      refinements[refined_param(*clause, params)].push_back(clause.get());
    }

    for (std::size_t i = 0; i < params.size(); i++) {
      const ast::Param &param = *params[i];
      TmP type = this->type(*param.type);
      if (!refinements[i].empty()) {
        Binders x(*this);
        x.add(param.name, type);
        type = make(core::Sigma{param.name, type, conjunction(refinements[i])},
                    param.source_location);
      }
      binders.add(param.name, type);
    }
  }

  // `A and B and C` is `AndS A (AndS B C)`.
  TmP conjunction(const std::vector<const ast::Expression *> &clauses) {
    TmP result = type(*clauses.back());
    for (auto it = clauses.rbegin() + 1; it != clauses.rend(); ++it) {
      result = make(core::AndS{type(**it), result}, (*it)->source_location);
    }
    return result;
  }

  // ==== Classes ====

  // In the members of class `C`, a member `m` is `C.m self`.
  void enter_class(const std::string &class_name,
                   const std::vector<std::string> &members) {
    for (const auto &member : members) {
      members_[member] = class_name + "." + member;
    }
  }

  // In the fields of class `C`, a mention of `C` is reported as recursive.
  // `field` names the field being elaborated.
  void forbid_class(const std::string &class_name) {
    forbidden_class_ = class_name;
  }
  void set_field(std::string field) { field_ = std::move(field); }

  // In the invariants of a class, derived `val`s and methods are inlined.
  void allow_inlining(const std::vector<const ast::ValDef *> &vals,
                      const std::vector<const ast::Function *> &methods) {
    for (const auto *val : vals) {
      inline_vals_[val->name] = val->value.get();
    }
    for (const auto *method : methods) {
      inline_methods_[method->name] = method;
    }
  }

  // ==== Literals and names ====

  void visit(const ast::EInteger &node) override {
    result_ = make(core::IntLit{node.value}, node.source_location);
  }

  void visit(const ast::EBool &node) override {
    result_ = make(core::BoolLit{node.value}, node.source_location);
  }

  void visit(const ast::Var &node) override {
    result_ = resolve(node.name, node.source_location);
  }

  void visit(const ast::Self &node) override {
    result_ = self(node.source_location);
  }

  // ==== Operators ====

  void visit(const ast::EBinOp &node) override {
    result_ =
        binary(node.op, term(*node.lhs), term(*node.rhs), node.source_location);
  }

  void visit(const ast::Not &node) override {
    result_ = negate(term(*node.exp), node.source_location);
  }

  void visit(const ast::If &node) override {
    result_ = make(core::If{term(*node.cond), term(*node.then_branch),
                            term(*node.else_branch)},
                   node.source_location);
  }

  // ==== Tuples, fields, calls and follows ====

  // `(a, b, c)` is a tuple (see `tuple_value`).
  void visit(const ast::ETuple &node) override {
    result_ =
        tuple_value(components(node, [this](const auto &e) { return term(e); }),
                    node.source_location);
  }

  // Resolved by the checker from the type of the object.
  void visit(const ast::FieldAccess &node) override {
    const io::SourceLocation &loc = node.source_location;
    TmP object = term(*node.object);
    if (auto index = tuple_index(node.field, loc)) {
      result_ = make(core::ProjS{object, *index}, loc);
    } else {
      result_ = make(core::FieldS{object, node.field}, loc);
    }
  }

  void visit(const ast::Call &node) override {
    if (TmP builtin = builtin_call(node)) {
      result_ = builtin;
      return;
    }
    // A constructor call leaves out the proofs of the invariants, which the
    // checker finds.
    if (TmP fn = constructor(node)) {
      result_ = make(core::ProveS{apply(fn, node.args, node.source_location)},
                     node.source_location);
      return;
    }
    // So does a lemma call with the proofs of its `such that` clauses.
    TmP call = apply(term(*node.object), node.args, node.source_location);
    result_ =
        is_lemma(node) ? make(core::ProveS{call}, node.source_location) : call;
  }

  // Whether `call` calls a lemma or an axiom.
  bool is_lemma(const ast::Call &call) const {
    const ast::Var *fn = called_global(call);
    if (fn == nullptr) {
      return false;
    }
    auto it = globals_.find(fn->name);
    return it != globals_.end() &&
           (it->second == GlobalKind::Lemma || it->second == GlobalKind::Axiom);
  }

  // `x follows P(args)` is `P x args`.
  void visit(const ast::Follows &node) override {
    const io::SourceLocation &loc = node.source_location;
    TmP property = resolve(node.property, loc);
    result_ =
        apply(make(core::App{property, term(*node.e0)}, loc), node.args, loc);
  }

  // ==== Binders ====

  void visit(const ast::Forall &node) override {
    Binders binders(*this, node.binders);
    result_ = binders.wrap<core::Pi>(type(*node.body), node.source_location);
  }

  void visit(const ast::Exists &node) override {
    Binders binders(*this, node.binders);
    result_ = binders.wrap<core::Sigma>(type(*node.body), node.source_location);
  }

  void visit(const ast::Lambda &node) override {
    Binders params(*this, node.params);
    result_ = params.wrap<core::Lam>(term(*node.body), node.source_location);
  }

  void visit(const ast::Annotation &node) override {
    result_ = make(core::Ann{term(*node.exp), type(*node.type)},
                   node.source_location);
  }

  void visit_other(const ast::Node &node) override {
    throw ElabError(node.source_location, "not an expression");
  }

private:
  const GlobalNames &globals_;
  std::vector<std::string> &scope_;
  TmP result_;

  std::unordered_map<std::string, std::string> members_;
  std::string forbidden_class_;
  std::string field_;
  std::unordered_map<std::string, const ast::Expression *> inline_vals_;
  std::unordered_map<std::string, const ast::Function *> inline_methods_;

  // The components of `tuple`, each elaborated, in order.
  template <typename F>
  std::vector<TmP> components(const ast::ETuple &tuple, F elaborate) {
    if (tuple.values.empty()) {
      throw ElabError(tuple.source_location,
                      "the empty tuple is not supported");
    }
    std::vector<TmP> result;
    for (const auto &value : tuple.values) {
      result.push_back(elaborate(*value));
    }
    return result;
  }

  TmP apply(TmP fn, const ast::vec_ptr<ast::Expression> &args,
            const io::SourceLocation &loc) {
    for (const auto &arg : args) {
      fn = make(core::App{fn, term(*arg)}, loc);
    }
    return fn;
  }

  TmP binary(ast::BinOp op, TmP a, TmP b, const io::SourceLocation &loc) {
    auto arith = [&](IntOp int_op) {
      return make(core::IntArith{int_op, a, b}, loc);
    };
    auto cmp = [&](Cmp cmp_op, TmP x, TmP y) {
      return make(core::CmpS{cmp_op, x, y}, loc);
    };

    switch (op) {
    case ast::BinOp::Add:
      return arith(IntOp::Add);
    case ast::BinOp::Sub:
      return arith(IntOp::Sub);
    case ast::BinOp::Mul:
      return arith(IntOp::Mul);
    case ast::BinOp::Div:
      return arith(IntOp::Div);
    case ast::BinOp::Mod:
      return arith(IntOp::Mod);
    case ast::BinOp::Eq:
      return cmp(Cmp::Eq, a, b);
    case ast::BinOp::Lt:
      return cmp(Cmp::Lt, a, b);
    case ast::BinOp::Le:
      return cmp(Cmp::Le, a, b);
    case ast::BinOp::Gt:
      return cmp(Cmp::Lt, b, a);
    case ast::BinOp::Ge:
      return cmp(Cmp::Le, b, a);
    case ast::BinOp::And:
      return make(core::AndS{a, b}, loc);
    // `!=`, `or` and `xor` are only boolean.
    case ast::BinOp::Neq:
      return negate(cmp(Cmp::Eq, a, b), loc);
    case ast::BinOp::Or:
      return make(core::If{a, boolean(true, loc), b}, loc);
    case ast::BinOp::Xor:
      return make(core::If{a, negate(b, loc), b}, loc);
    }
    throw ElabError(loc, "unknown operator");
  }

  TmP boolean(bool value, const io::SourceLocation &loc) {
    return make(core::BoolLit{value}, loc);
  }

  TmP negate(TmP b, const io::SourceLocation &loc) {
    return make(core::If{std::move(b), boolean(false, loc), boolean(true, loc)},
                loc);
  }

  // `e.2` is a projection, `e.x` is a field.
  static std::optional<std::size_t> tuple_index(const std::string &field,
                                                const io::SourceLocation &loc) {
    bool digits = !field.empty() &&
                  std::all_of(field.begin(), field.end(), [](unsigned char c) {
                    return std::isdigit(c) != 0;
                  });
    if (!digits) {
      return std::nullopt;
    }
    try {
      return std::stoul(field);
    } catch (const std::out_of_range &) {
      throw ElabError(loc, "tuple index `" + field + "` is too large");
    }
  }

  // The parameter that a `such that` clause refines.
  std::size_t refined_param(const ast::Expression &clause,
                            const ast::Params &params) {
    if (params.empty()) {
      throw ElabError(clause.source_location,
                      "`such that` needs a parameter to refine");
    }
    TmP elaborated;
    {
      Binders all(*this);
      for (const auto &param : params) {
        all.add(param->name, nullptr);
      }
      elaborated = type(clause);
    }
    for (std::size_t i = params.size(); i-- > 0;) {
      if (mentions(elaborated, params.size() - 1 - i)) {
        return i;
      }
    }
    return 0;
  }

  // ==== Names: locals, class members, built-ins, then globals ====

  TmP resolve(const std::string &name, const io::SourceLocation &loc) {
    if (auto index = local_index(name)) {
      return make(core::Var{*index}, loc);
    }
    if (TmP member = class_member(name, loc)) {
      return member;
    }
    if (TmP inlined = inline_member(name, loc)) {
      return inlined;
    }
    if (TmP builtin = builtin_name(name, loc)) {
      return builtin;
    }
    return global(name, loc);
  }

  std::optional<std::size_t> local_index(const std::string &name) const {
    auto it = std::find(scope_.rbegin(), scope_.rend(), name);
    if (it == scope_.rend()) {
      return std::nullopt;
    }
    return static_cast<std::size_t>(it - scope_.rbegin());
  }

  bool is_local(const std::string &name) const {
    return local_index(name).has_value();
  }

  TmP self(const io::SourceLocation &loc) {
    auto index = local_index("self");
    if (!index) {
      throw ElabError(loc, "`self` outside a method");
    }
    return make(core::Var{*index}, loc);
  }

  TmP class_member(const std::string &name, const io::SourceLocation &loc) {
    auto it = members_.find(name);
    if (it == members_.end()) {
      return nullptr;
    }
    return make(core::App{make(core::Global{it->second}, loc), self(loc)}, loc);
  }

  // A derived `val` is its initializer, a method is `fun (params) => body`.
  // Each is removed while it is elaborated, so that it cannot inline itself.
  TmP inline_member(const std::string &name, const io::SourceLocation &loc) {
    if (auto it = inline_vals_.find(name); it != inline_vals_.end()) {
      const ast::Expression *value = it->second;
      inline_vals_.erase(it);
      TmP result = inlined("val " + name, loc, [&] { return term(*value); });
      inline_vals_[name] = value;
      return result;
    }
    if (auto it = inline_methods_.find(name); it != inline_methods_.end()) {
      const ast::Function *method = it->second;
      inline_methods_.erase(it);
      TmP result = inlined("method " + name, loc, [&] {
        if (method->is_override || !method->conditions.empty()) {
          throw ElabError(method->source_location, "not inlined");
        }
        Binders params(*this, method->params);
        return params.wrap<core::Lam>(term(*method->body), loc);
      });
      inline_methods_[name] = method;
      return result;
    }
    return nullptr;
  }

  template <typename F>
  TmP inlined(const std::string &what, const io::SourceLocation &loc,
              F elaborate) {
    try {
      return elaborate();
    } catch (const Unchecked &) {
      throw;
    } catch (const ElabError &) {
      throw Unchecked(loc, "class invariant mentions " + what);
    }
  }

  TmP builtin_name(const std::string &name, const io::SourceLocation &loc) {
    if (name == "int") {
      return make(core::Int{}, loc);
    }
    if (name == "bool") {
      return make(core::Bool{}, loc);
    }
    if (name == "Nat") {
      return make(core::Nat{}, loc);
    }
    if (name == "Type") {
      return make(core::Universe{}, loc);
    }
    if (name == "zero") {
      return make(core::Zero{}, loc);
    }
    if (name == "succ" || name == "toInt") {
      // Used without an argument: `fun (n: Nat) => succ(n)`.
      TmP n = make(core::Var{0}, loc);
      return make(
          core::Lam{"n", make(core::Nat{}, loc), nat_function(name, n, loc)},
          loc);
    }
    return nullptr;
  }

  // The `Var` called by `call`, unless it is a local or a member.
  const ast::Var *called_global(const ast::Call &call) const {
    const auto *fn = dynamic_cast<const ast::Var *>(call.object.get());
    if (fn == nullptr || is_local(fn->name) || members_.count(fn->name) != 0) {
      return nullptr;
    }
    return fn;
  }

  // `succ(n)`, `toInt(n)` and `println(v)`, or null for any other call.
  // `println` is left to the checker, which knows the type of `v`; a program
  // may define its own instead.
  TmP builtin_call(const ast::Call &call) {
    const ast::Var *fn = called_global(call);
    if (fn == nullptr) {
      return nullptr;
    }
    bool nat = fn->name == "succ" || fn->name == "toInt";
    bool print = fn->name == "println" && globals_.count("println") == 0;
    if (!nat && !print) {
      return nullptr;
    }
    const io::SourceLocation &loc = call.source_location;
    if (call.args.size() != 1) {
      throw ElabError(loc, "`" + fn->name + "` takes one argument");
    }
    TmP arg = term(*call.args.front());
    if (print) {
      return make(core::App{make(core::Global{"println"}, loc), arg}, loc);
    }
    return nat_function(fn->name, arg, loc);
  }

  TmP nat_function(const std::string &name, TmP n,
                   const io::SourceLocation &loc) {
    return name == "succ" ? make(core::Succ{n}, loc)
                          : make(core::ToInt{n}, loc);
  }

  // `C(args)` calls the constructor `C.mk`; null for any other call.
  TmP constructor(const ast::Call &call) {
    const ast::Var *fn = called_global(call);
    if (fn == nullptr) {
      return nullptr;
    }
    auto it = globals_.find(fn->name);
    if (it == globals_.end() || it->second != GlobalKind::Class) {
      return nullptr;
    }
    check_not_forbidden(fn->name, fn->source_location);
    return make(core::Global{fn->name + ".mk"}, fn->source_location);
  }

  void check_not_forbidden(const std::string &name,
                           const io::SourceLocation &loc) const {
    if (name == forbidden_class_) {
      throw Unchecked(loc, "recursive class " + name + ": " + field_ +
                               " mentions " + name);
    }
  }

  TmP global(const std::string &name, const io::SourceLocation &loc) {
    check_not_forbidden(name, loc);
    auto it = globals_.find(name);
    if (it == globals_.end()) {
      throw ElabError(loc, "unknown name `" + name + "`");
    }
    if (it->second == GlobalKind::Axiom) {
      return make(core::Axiom{name}, loc);
    }
    return make(core::Global{name}, loc);
  }
};

using Binders = ElabVisitor::Binders;

std::vector<const ast::Expression *>
property_clauses(const ast::PropertyDecl &decl) {
  std::vector<const ast::Expression *> clauses;
  for (const auto &member : decl.requirements) {
    const auto *clause = dynamic_cast<const ast::SuchThat *>(member.get());
    if (clause == nullptr) {
      throw ElabError(member->source_location,
                      "a property may only contain `such that` clauses");
    }
    clauses.push_back(clause->prop.get());
  }
  if (clauses.empty()) {
    throw ElabError(decl.source_location,
                    "a property needs at least one `such that` clause");
  }
  return clauses;
}

struct LemmaStatement {
  std::vector<const ast::Expression *> preconditions;
  const ast::Expression *goal = nullptr;
};

LemmaStatement lemma_statement(const ast::LemmaDecl &decl) {
  LemmaStatement statement;
  for (const auto &member : decl.statements) {
    if (const auto *clause =
            dynamic_cast<const ast::SuchThat *>(member.get())) {
      statement.preconditions.push_back(clause->prop.get());
    } else if (const auto *prove =
                   dynamic_cast<const ast::Prove *>(member.get());
               prove != nullptr && statement.goal == nullptr) {
      statement.goal = prove->goal.get();
    } else {
      throw ElabError(member->source_location,
                      "a lemma has `such that` clauses and one `prove`");
    }
  }
  if (statement.goal == nullptr) {
    throw ElabError(decl.source_location,
                    "a lemma has `such that` clauses and one `prove`");
  }
  return statement;
}

Definition function_definition(ElabVisitor &visitor, const ast::Function &fn) {
  const io::SourceLocation &loc = fn.source_location;
  if (fn.is_override) {
    throw ElabError(loc, "`override` is not supported yet");
  }
  Binders params(visitor);
  visitor.bind_params(params, fn.params, fn.conditions);
  return {params.wrap<core::Pi>(visitor.type(*fn.return_type), loc),
          params.wrap<core::Lam>(visitor.term(*fn.body), loc)};
}

struct ClassMembers {
  // The parameters, then the `val`s without initializer.
  std::vector<std::pair<std::string, const ast::Type *>> values;
  std::vector<const ast::Expression *> invariants;
  std::vector<const ast::ValDef *> derived;
  std::vector<const ast::Function *> methods;
  std::vector<const ast::Prove *> proofs;

  std::vector<std::string> names() const {
    std::vector<std::string> result;
    for (const auto &value : values) {
      result.push_back(value.first);
    }
    for (const auto *val : derived) {
      result.push_back(val->name);
    }
    for (const auto *method : methods) {
      result.push_back(method->name);
    }
    return result;
  }
};

ClassMembers class_members(const ast::ClassDecl &decl) {
  ClassMembers members;
  for (const auto &param : decl.params) {
    members.values.emplace_back(param->name, param->type.get());
  }
  for (const auto &member : decl.members) {
    const ast::Member *m = member.get();
    if (const auto *val = dynamic_cast<const ast::ValDecl *>(m)) {
      members.values.emplace_back(val->name, val->type.get());
    } else if (const auto *clause = dynamic_cast<const ast::SuchThat *>(m)) {
      members.invariants.push_back(clause->prop.get());
    } else if (const auto *derived = dynamic_cast<const ast::ValDef *>(m)) {
      if (derived->type == nullptr) {
        throw ElabError(derived->source_location,
                        "a `val` with an initializer needs a type");
      }
      members.derived.push_back(derived);
    } else if (const auto *method = dynamic_cast<const ast::Method *>(m)) {
      members.methods.push_back(&method->fn);
    } else if (const auto *prove = dynamic_cast<const ast::Prove *>(m)) {
      members.proofs.push_back(prove);
    } else {
      throw Unchecked(m->source_location, "this class member is not checked");
    }
  }
  if (members.values.empty() && members.invariants.empty()) {
    throw ElabError(decl.source_location, "a class needs at least one field");
  }
  return members;
}

// Field `index` of a record with `count` fields: `Fst (Snd^index record)`, or
// `Snd^index record` for the last field.
TmP projection(TmP record, std::size_t index, std::size_t count,
               const io::SourceLocation &loc) {
  for (std::size_t i = 0; i < index; i++) {
    record = make(core::Snd{record}, loc);
  }
  return index + 1 < count ? make(core::Fst{record}, loc) : record;
}

// `Pair x1 (Pair x2 ... xn)` where `xi` are the last `count` variables.
TmP record_of_variables(std::size_t count, const io::SourceLocation &loc) {
  TmP record = make(core::Var{0}, loc);
  for (std::size_t i = 1; i < count; i++) {
    record = make(core::Pair{make(core::Var{i}, loc), record}, loc);
  }
  return record;
}

} // namespace

Elaborator::Elaborator(const GlobalNames &globals,
                       std::vector<std::string> scope)
    : globals_(globals), scope_(std::move(scope)) {}

TmP Elaborator::term(const ast::Expression &expression) {
  ElabVisitor visitor(globals_, scope_);
  visitor.enter_class(class_name_, class_members_);
  return visitor.term(expression);
}

TmP Elaborator::type(const ast::Type &type) {
  ElabVisitor visitor(globals_, scope_);
  visitor.enter_class(class_name_, class_members_);
  return visitor.type(type);
}

void Elaborator::enter_class(const ast::ClassDecl &decl) {
  class_name_ = decl.name;
  class_members_ = class_members(decl).names();
}

Definition Elaborator::function(const ast::Function &fn) {
  ElabVisitor visitor(globals_, scope_);
  return function_definition(visitor, fn);
}

Definition Elaborator::property(const ast::PropertyDecl &decl) {
  const io::SourceLocation &loc = decl.source_location;
  std::vector<const ast::Expression *> clauses = property_clauses(decl);

  ElabVisitor visitor(globals_, scope_);
  Binders params(visitor, decl.params);
  return {params.wrap<core::Pi>(make(core::Universe{}, loc), loc),
          params.wrap<core::Lam>(visitor.conjunction(clauses), loc)};
}

TmP Elaborator::lemma(const ast::LemmaDecl &decl) {
  const io::SourceLocation &loc = decl.source_location;
  LemmaStatement statement = lemma_statement(decl);

  ElabVisitor visitor(globals_, scope_);
  Binders params(visitor, decl.params);
  Binders hypotheses(visitor);
  for (std::size_t i = 0; i < statement.preconditions.size(); i++) {
    hypotheses.add("p" + std::to_string(i + 1),
                   visitor.type(*statement.preconditions[i]));
  }
  TmP goal = visitor.type(*statement.goal);
  return params.wrap<core::Pi>(hypotheses.wrap<core::Pi>(goal, loc), loc);
}

TmP Elaborator::equivalence(const ast::Function &fn) {
  const io::SourceLocation &loc = fn.source_location;
  ElabVisitor visitor(globals_, scope_);
  Binders params(visitor, fn.params);
  Binders hypotheses(visitor);
  for (std::size_t i = 0; i < fn.conditions.size(); i++) {
    hypotheses.add("p" + std::to_string(i + 1),
                   visitor.type(*fn.conditions[i]));
  }

  // `f(params)`: parameter i is under the parameters after it and the
  // hypotheses.
  std::size_t count = fn.params.size(), skipped = fn.conditions.size();
  TmP call = make(core::Global{fn.name}, loc);
  for (std::size_t i = 0; i < count; i++) {
    call = make(core::App{call, make(core::Var{count - 1 - i + skipped}, loc)},
                loc);
  }
  TmP goal = make(
      core::Eq{visitor.type(*fn.return_type), call, visitor.term(*fn.body)},
      loc);
  return params.wrap<core::Pi>(hypotheses.wrap<core::Pi>(goal, loc), loc);
}

std::vector<NamedDefinition>
Elaborator::class_declaration(const ast::ClassDecl &decl) {
  const io::SourceLocation &loc = decl.source_location;
  const std::string &name = decl.name;
  ClassMembers members = class_members(decl);

  // The fields, where each sees the ones before it and the class itself is
  // forbidden. Proof fields get names that no source name can refer to.
  std::vector<Binder> fields;
  {
    ElabVisitor visitor(globals_, scope_);
    visitor.forbid_class(name);
    visitor.allow_inlining(members.derived, members.methods);
    Binders binders(visitor);
    for (const auto &[field, type] : members.values) {
      visitor.set_field("field " + field);
      binders.add(field, visitor.type(*type));
    }
    for (std::size_t i = 0; i < members.invariants.size(); i++) {
      visitor.set_field("invariant " + std::to_string(i + 1));
      binders.add("inv." + std::to_string(i + 1),
                  visitor.type(*members.invariants[i]));
    }
    fields = binders.binders();
  }
  std::size_t count = fields.size();
  TmP class_type = make(core::Global{name}, loc);

  std::vector<NamedDefinition> result;
  result.push_back({name, GlobalKind::Class, make(core::Universe{}, loc),
                    wrap<core::Sigma>(fields.begin(), fields.end() - 1,
                                      fields.back().second, loc)});
  result.push_back(
      {name + ".mk", GlobalKind::Definition,
       wrap<core::Pi>(fields.begin(), fields.end(), class_type, loc),
       wrap<core::Lam>(fields.begin(), fields.end(),
                       record_of_variables(count, loc), loc),
       true});

  // Every other member takes `self: C` first and sees the members by name.
  ElabVisitor visitor(globals_, scope_);
  visitor.enter_class(name, members.names());
  Binders self(visitor);
  self.add("self", class_type);
  auto add_member = [&](const std::string &member, TmP type, TmP value,
                        bool sees_class_body) {
    result.push_back({name + "." + member, GlobalKind::Definition,
                      self.wrap<core::Pi>(type, loc),
                      self.wrap<core::Lam>(value, loc), sees_class_body});
  };

  for (std::size_t i = 0; i < members.values.size(); i++) {
    const auto &[field, type] = members.values[i];
    add_member(field, visitor.type(*type),
               projection(make(core::Var{0}, loc), i, count, loc), true);
  }
  for (const auto *val : members.derived) {
    add_member(val->name, visitor.type(*val->type), visitor.term(*val->value),
               false);
  }
  for (const auto *method : members.methods) {
    Definition fn = function_definition(visitor, *method);
    add_member(method->name, fn.type, fn.value, false);
  }
  for (std::size_t i = 0; i < members.proofs.size(); i++) {
    const ast::Prove *prove = members.proofs[i];
    result.push_back({name + ".prove." + std::to_string(i + 1),
                      GlobalKind::Lemma,
                      self.wrap<core::Pi>(visitor.type(*prove->goal), loc),
                      nullptr, false, prove});
  }
  return result;
}
