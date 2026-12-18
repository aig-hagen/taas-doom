// Incomplete search for a stable extension without q (a NO witness: it attacks q).
// Swap-based local search with dynamic argument weights and a short tabu list. It can only
// succeed or give up; it never proves anything. Motivation: most ICCMA "st" instances have
// planted stable extensions that CDCL often misses.
#pragma once

#include <cstdint>
#include <optional>
#include <vector>

#include "graph/af.h"

namespace doom {

struct StableSearchStats {
    uint64_t steps = 0;
    uint64_t work = 0;  // adjacency entries visited
};

// `work_limit` bounds the adjacency entries visited (deterministic for a fixed seed).
// A returned set is verified: conflict-free, attacks every other argument, does not contain q.
std::optional<std::vector<arg_t>> find_stable_without(const AF& f, arg_t q, uint64_t work_limit, uint64_t seed = 1,
                                                      StableSearchStats* stats = nullptr);

}  // namespace doom
