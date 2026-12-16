#include "nodle/types/verify.hpp"

#include <string>

#include "nodle/types/check.hpp"

namespace nodle::types {

namespace {

void report(const KernelError &err, const GlobalEntry &entry,
            Diagnostics &diagnostics) {
  diagnostics.error(err.location.value_or(entry.location), err.what());
}

// The table in which `entry` is checked: `globals` itself, or for `C.mk` and
// the projections of `C`, a copy in which `C` unfolds.
Globals with_class_body(const Globals &globals, const GlobalEntry &entry) {
  Globals unfolded = globals;
  std::string class_name = entry.name.substr(0, entry.name.find('.'));
  if (auto it = unfolded.find(class_name); it != unfolded.end()) {
    it->second.transparent = true;
  }
  return unfolded;
}

} // namespace

Globals verify(const Environment &env, Diagnostics &diagnostics) {
  Globals globals;
  add_builtins(globals);

  // 1. The types.
  for (const GlobalEntry &entry : env.globals()) {
    try {
      CheckedGlobal checked = Checker(globals).definition(entry.type, nullptr);
      globals[entry.name] = {checked.type, nullptr, false};
    } catch (const KernelError &err) {
      report(err, entry, diagnostics);
    }
  }

  // 2. The values.
  for (const GlobalEntry &entry : env.globals()) {
    auto it = globals.find(entry.name);
    if (entry.value == nullptr || it == globals.end()) {
      continue;
    }
    try {
      CheckedGlobal checked;
      if (entry.sees_class_body) {
        Globals unfolded = with_class_body(globals, entry);
        checked = Checker(unfolded).definition(it->second.type, entry.value);
      } else {
        checked = Checker(globals).definition(it->second.type, entry.value);
      }
      it->second.value = checked.value;
      it->second.transparent = entry.kind != GlobalKind::Class;
    } catch (const KernelError &err) {
      report(err, entry, diagnostics);
    }
  }
  return globals;
}

} // namespace nodle::types
