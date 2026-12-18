// Polynomial-time graph algorithms used before any SAT call. All run in O(n + m).
#pragma once

#include <vector>

#include "graph/af.h"

namespace doom {

enum class Label : uint8_t { UNDEC = 0, IN = 1, OUT = 2 };

// Grounded labelling (least fixpoint of the characteristic function), queue-based.
std::vector<Label> grounded_labelling(const AF& af);

// Arguments from which `target` is reachable via attacks (including `target`), restricted
// to arguments with allowed[a] != 0. Returned in BFS order starting with `target`.
std::vector<arg_t> backward_reachable(const AF& af, arg_t target, const std::vector<uint8_t>& allowed);

// Strongly connected components (iterative Tarjan). comp[a] = component id; components are
// numbered in reverse topological order of the condensation (sinks first). Returns #components.
arg_t strongly_connected_components(const AF& af, std::vector<arg_t>& comp);

}  // namespace doom
