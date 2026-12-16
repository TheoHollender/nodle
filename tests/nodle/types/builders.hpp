#pragma once

#include <string>
#include <utility>

#include "nodle/types/term.hpp"

// Short constructors for core terms in tests.
namespace nodle::types::build {

inline TmP var(std::size_t index) { return make(core::Var{index}); }
inline TmP global(std::string name) {
  return make(core::Global{std::move(name)});
}
inline TmP lit(long long n) { return make(core::IntLit{n}); }
inline TmP boolean(bool b) { return make(core::BoolLit{b}); }
inline TmP type() { return make(core::Universe{}); }
inline TmP int_type() { return make(core::Int{}); }
inline TmP bool_type() { return make(core::Bool{}); }
inline TmP nat_type() { return make(core::Nat{}); }
inline TmP lam(std::string name, TmP domain, TmP body) {
  return make(core::Lam{std::move(name), std::move(domain), std::move(body)});
}
inline TmP pi(std::string name, TmP domain, TmP codomain) {
  return make(
      core::Pi{std::move(name), std::move(domain), std::move(codomain)});
}
inline TmP sigma(std::string name, TmP fst_type, TmP snd_type) {
  return make(
      core::Sigma{std::move(name), std::move(fst_type), std::move(snd_type)});
}
inline TmP app(TmP fn, TmP arg) {
  return make(core::App{std::move(fn), std::move(arg)});
}
inline TmP arith(IntOp op, TmP a, TmP b) {
  return make(core::IntArith{op, std::move(a), std::move(b)});
}
inline TmP add(TmP a, TmP b) {
  return arith(IntOp::Add, std::move(a), std::move(b));
}
inline TmP zero() { return make(core::Zero{}); }
inline TmP succ(TmP n) { return make(core::Succ{std::move(n)}); }
inline TmP nat(int n) { return n == 0 ? zero() : succ(nat(n - 1)); }
inline TmP eq(TmP a, TmP b) {
  return make(core::Eq{int_type(), std::move(a), std::move(b)});
}
inline TmP le(TmP a, TmP b) {
  return make(core::Le{std::move(a), std::move(b)});
}
inline TmP pair(TmP a, TmP b) {
  return make(core::Pair{std::move(a), std::move(b)});
}
inline TmP cmp(Cmp op, TmP a, TmP b) {
  return make(core::CmpS{op, std::move(a), std::move(b)});
}

} // namespace nodle::types::build
