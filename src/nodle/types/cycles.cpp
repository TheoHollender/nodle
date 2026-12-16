#include "nodle/types/cycles.hpp"

#include <algorithm>
#include <cstddef>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

#include "nodle/types/term.hpp"

namespace nodle::types {

namespace {

class CycleFinder {
public:
  CycleFinder(const Environment &env, Globals &globals,
              Diagnostics &diagnostics)
      : env_(env), globals_(globals), diagnostics_(diagnostics) {
    const auto &entries = env.globals();
    for (std::size_t i = 0; i < entries.size(); i++) {
      if (value(i) != nullptr) {
        node_[entries[i].name] = i;
      }
    }
    for (const auto &[name, node] : node_) {
      edges_[node] = callees(node);
    }
  }

  void run() {
    for (const auto &[name, node] : sorted_nodes()) {
      if (state_[node] == State::New) {
        visit(node);
      }
    }
    // A global on a cycle no longer unfolds.
    for (std::size_t n = 0; n < reported_.size(); n++) {
      if (reported_[n]) {
        globals_[env_.globals()[n].name].transparent = false;
      }
    }
  }

private:
  enum class State { New, OnStack, Done };

  const Environment &env_;
  Globals &globals_;
  Diagnostics &diagnostics_;
  std::unordered_map<std::string, std::size_t> node_;
  std::unordered_map<std::size_t, std::vector<std::size_t>> edges_;
  std::unordered_map<std::size_t, State> state_;
  std::vector<std::size_t> stack_;
  std::vector<bool> reported_ = std::vector<bool>(env_.globals().size());

  // The checked value of entry `i` if it unfolds, else null.
  TmP value(std::size_t i) const {
    auto it = globals_.find(env_.globals()[i].name);
    if (it == globals_.end() || !it->second.transparent) {
      return nullptr;
    }
    return it->second.value;
  }

  // The globals that unfold and that entry `node` mentions in its value, in
  // the order they first appear.
  std::vector<std::size_t> callees(std::size_t node) const {
    std::vector<std::size_t> result;
    for (const TmP &sub : subterms(value(node))) {
      if (sub->as<core::FieldS>() != nullptr) {
        throw std::logic_error("a checked value has an unresolved field");
      }
      const auto *global = sub->as<core::Global>();
      if (global == nullptr) {
        continue;
      }
      auto it = node_.find(global->name);
      if (it != node_.end() &&
          std::find(result.begin(), result.end(), it->second) == result.end()) {
        result.push_back(it->second);
      }
    }
    return result;
  }

  // The nodes in declaration order, so that the reports are deterministic.
  std::vector<std::pair<std::string, std::size_t>> sorted_nodes() const {
    std::vector<std::pair<std::string, std::size_t>> nodes(node_.begin(),
                                                           node_.end());
    std::sort(nodes.begin(), nodes.end(),
              [](const auto &a, const auto &b) { return a.second < b.second; });
    return nodes;
  }

  void visit(std::size_t node) {
    state_[node] = State::OnStack;
    stack_.push_back(node);
    for (std::size_t callee : edges_[node]) {
      if (state_[callee] == State::OnStack) {
        report(callee);
      } else if (state_[callee] == State::New) {
        visit(callee);
      }
    }
    stack_.pop_back();
    state_[node] = State::Done;
  }

  // The cycle from `start`, which is on the stack, to the top of the stack.
  // A cycle that shares a definition with one already reported is not
  // reported again.
  void report(std::size_t start) {
    auto from = std::find(stack_.begin(), stack_.end(), start);
    std::vector<std::size_t> cycle(from, stack_.end());
    if (std::any_of(cycle.begin(), cycle.end(),
                    [this](std::size_t n) { return reported_[n]; })) {
      return;
    }
    std::string path;
    for (std::size_t n : cycle) {
      reported_[n] = true;
      path += env_.globals()[n].name + " -> ";
    }
    path += env_.globals()[start].name;
    diagnostics_.error(env_.globals()[start].location,
                       "recursive definitions are not supported: " + path);
  }
};

} // namespace

void check_cycles(const Environment &env, Globals &globals,
                  Diagnostics &diagnostics) {
  CycleFinder(env, globals, diagnostics).run();
}

} // namespace nodle::types
