#include "nodle/codegen/prelude.hpp"

namespace {

const char *nodle_prelude = R"(

#include <functional>
#include <iostream>
#include <tuple>

// ---- Built-in functions of Nodle ----

void print(long long value) { std::cout << value; }
void print(double value) { std::cout << value; }
void print(bool value) { std::cout << (value ? "true" : "false"); }

template <typename... Items> void print(const std::tuple<Items...> &tuple) {
  std::cout << '(';
  std::apply(
      [](const auto &first, const auto &...rest) {
        print(first);
        ((std::cout << ", ", print(rest)), ...);
      },
      tuple);
  std::cout << ')';
}

template <typename T> long long println(const T &value) {
  print(value);
  std::cout << '\n';
  return 0;
}

)";

};

std::string_view nodle::codegen::cpp_prelude() { return nodle_prelude; }
