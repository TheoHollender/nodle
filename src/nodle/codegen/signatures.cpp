#include "nodle/codegen/signatures.hpp"

#include <utility>

namespace nodle::codegen {

std::vector<bool> Signature::erased() const {
  std::vector<bool> result;
  for (const Repr &param : params) {
    result.push_back(param.erased());
  }
  return result;
}

CheckedTypes::CheckedTypes(types::Globals globals, ClassNames classes,
                           Calls calls, Tuples tuples)
    : globals_(std::move(globals)), classes_(std::move(classes)),
      calls_(std::move(calls)), tuples_(std::move(tuples)) {}

CheckedTypes CheckedTypes::of(const types::Environment &env,
                              types::Globals globals, Calls calls,
                              Tuples tuples) {
  ClassNames classes;
  for (const types::GlobalEntry &entry : env.globals()) {
    if (entry.kind == types::GlobalKind::Class) {
      classes.insert(entry.name);
    }
  }
  return CheckedTypes(std::move(globals), std::move(classes), std::move(calls),
                      std::move(tuples));
}

std::map<io::LocationKey, std::vector<bool>>
CheckedTypes::erased_components() const {
  std::map<io::LocationKey, std::vector<bool>> result;
  types::Normalizer norm(globals_);
  for (const auto &[site, tuple] : tuples_) {
    // the names only show up in error messages
    std::vector<std::string> names(tuple.level, "_");
    std::vector<bool> erased;
    try {
      for (const types::ValP &component : tuple.components) {
        erased.push_back(is_proof(norm, component, names));
      }
    } catch (const types::KernelError &) {
      continue;
    }
    result[site] = std::move(erased);
  }
  return result;
}

std::optional<Signature> CheckedTypes::signature(const std::string &name,
                                                 std::size_t arity) const {
  auto it = globals_.find(name);
  if (it == globals_.end() || it->second.type == nullptr) {
    return std::nullopt;
  }
  try {
    types::Normalizer norm(globals_);
    types::ValP type = norm.eval({}, it->second.type);
    std::vector<std::string> names;
    Signature result;
    for (std::size_t i = 0; i < arity; i++) {
      const auto *pi = type->as<types::val::Pi>();
      if (pi == nullptr) {
        return std::nullopt;
      }
      result.params.push_back(repr(norm, pi->domain, classes_, names));
      type = norm.apply(pi->codomain, types::variable(names.size()));
      names.push_back(pi->name);
    }
    result.result = repr(norm, type, classes_, names);
    return result;
  } catch (const types::KernelError &) {
    return std::nullopt;
  }
}

} // namespace nodle::codegen
