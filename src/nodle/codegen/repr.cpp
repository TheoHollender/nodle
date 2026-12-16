#include "nodle/codegen/repr.hpp"

#include <optional>
#include <stdexcept>
#include <utility>

#include "nodle/types/term.hpp"

using namespace nodle::types;

namespace {

// Thrown with the reason a type has no C++ representation.
struct NoRepr : public std::runtime_error {
  using std::runtime_error::runtime_error;
};

class Representer {
public:
  Representer(Normalizer &norm, const nodle::codegen::ClassNames &classes,
              std::vector<std::string> names)
      : norm_(norm), classes_(classes), names_(std::move(names)) {}

private:
  // `f` of the body of `closure`, with its variable `name` bound.
  template <typename F>
  auto under(const std::string &name, const Closure &closure, F f) {
    ValP body = norm_.apply(closure, variable(names_.size()));
    names_.push_back(name);
    struct Pop {
      std::vector<std::string> &names;
      ~Pop() { names.pop_back(); }
    } pop{names_};
    return f(body);
  }

public:
  bool proof(const ValP &type) {
    if (const auto *con = type->as<val::Con>()) {
      switch (con->ctor) {
      case Ctor::Eq:
      case Ctor::Le:
      case Ctor::Lt:
        return true;
      case Ctor::And:
        return proof(con->args[0]) && proof(con->args[1]);
      default:
        return false;
      }
    }
    if (const auto *sigma = type->as<val::Sigma>()) {
      return proof(sigma->fst_type) &&
             under(sigma->name, sigma->snd_type,
                   [this](const ValP &snd) { return proof(snd); });
    }
    if (const auto *pi = type->as<val::Pi>()) {
      return under(pi->name, pi->codomain,
                   [this](const ValP &codomain) { return proof(codomain); });
    }
    return false;
  }

  // Empty for a proof.
  std::optional<std::string> repr(const ValP &type) {
    if (proof(type)) {
      return std::nullopt;
    }
    if (const auto *con = type->as<val::Con>()) {
      return constructor(type, *con);
    }
    if (const auto *pi = type->as<val::Pi>()) {
      std::optional<std::string> codomain = dependent(pi->name, pi->codomain);
      if (proof(pi->domain)) {
        return codomain;
      }
      return "std::function<" + *codomain + "(" + *repr(pi->domain) + ")>";
    }
    if (const auto *sigma = type->as<val::Sigma>()) {
      return pair(repr(sigma->fst_type),
                  dependent(sigma->name, sigma->snd_type));
    }
    if (const auto *neutral = type->as<val::Neutral>()) {
      const auto *global = std::get_if<head::Global>(&neutral->head);
      if (global != nullptr && neutral->spine.empty() &&
          classes_.contains(global->name)) {
        return global->name;
      }
      if (std::holds_alternative<head::Var>(neutral->head) &&
          neutral->spine.empty()) {
        fail(type, "it is a type variable");
      }
    }
    fail(type, "it is not int, bool, Nat, a class, a tuple, a function or a "
               "proof");
  }

  std::string show(const ValP &value) {
    return to_string(norm_.quote(names_.size(), value), names_);
  }

private:
  Normalizer &norm_;
  const nodle::codegen::ClassNames &classes_;
  std::vector<std::string> names_;

  [[noreturn]] void fail(const ValP &type, const std::string &reason) {
    throw NoRepr("type " + show(type) +
                 " has no C++ representation: " + reason);
  }

  // The representation of the body of `closure`. A body that depends on the
  // variable, such as `Vec(n)`, is stuck on it and has none.
  std::optional<std::string> dependent(const std::string &name,
                                       const Closure &closure) {
    return under(name, closure,
                 [this](const ValP &body) { return repr(body); });
  }

  static std::optional<std::string> pair(std::optional<std::string> fst,
                                         std::optional<std::string> snd) {
    if (!fst) {
      return snd;
    }
    if (!snd) {
      return fst;
    }
    return "std::pair<" + *fst + ", " + *snd + ">";
  }

  std::optional<std::string> constructor(const ValP &type,
                                         const val::Con &con) {
    switch (con.ctor) {
    case Ctor::Int:
      return "long long";
    case Ctor::Bool:
      return "bool";
    case Ctor::Nat:
      return "unsigned long long";
    case Ctor::Universe:
      fail(type, "types are not run-time values");
    case Ctor::And:
      if (auto length = tuple_length(con)) {
        return tuple(type, con.args[1], *length);
      }
      return pair(repr(con.args[0]), repr(con.args[1]));
    default:
      fail(type, "it is not a type");
    }
  }

  // `n` for the type of the tuples of n components, `And(Eq(int, n, n), ..)`.
  static std::optional<long long> tuple_length(const val::Con &con) {
    const auto *length = con.args[0]->as<val::Con>();
    if (length == nullptr || length->ctor != Ctor::Eq) {
      return std::nullopt;
    }
    const auto *a = length->args[1]->as<val::IntLit>();
    const auto *b = length->args[2]->as<val::IntLit>();
    if (a == nullptr || b == nullptr || a->value != b->value || a->value < 1) {
      return std::nullopt;
    }
    return a->value;
  }

  // `std::tuple<...>` of the `length` components nested to the right in
  // `values`. A tuple that is all proofs is erased before this.
  std::string tuple(const ValP &type, ValP values, long long length) {
    std::string list;
    for (long long i = 0; i < length; i++) {
      ValP component = values;
      if (i + 1 < length) {
        const auto *rest = values->as<val::Con>();
        if (rest == nullptr || rest->ctor != Ctor::And) {
          fail(type, "it is not a well-formed tuple type");
        }
        component = rest->args[0];
        values = rest->args[1];
      }
      std::optional<std::string> item = repr(component);
      if (!item) {
        fail(type, "a tuple with a proof component is not compiled");
      }
      list += (list.empty() ? "" : ", ") + *item;
    }
    return "std::tuple<" + list + ">";
  }
};

} // namespace

namespace nodle::codegen {

bool is_proof(Normalizer &norm, const ValP &type,
              std::vector<std::string> names) {
  return Representer(norm, {}, std::move(names)).proof(type);
}

Repr repr(Normalizer &norm, const ValP &type, const ClassNames &classes,
          std::vector<std::string> names) {
  try {
    std::optional<std::string> text =
        Representer(norm, classes, std::move(names)).repr(type);
    if (!text) {
      return {Repr::Kind::Erased, ""};
    }
    return {Repr::Kind::Type, *text};
  } catch (const NoRepr &err) {
    return {Repr::Kind::None, err.what()};
  }
}

} // namespace nodle::codegen
