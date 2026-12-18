// P3 helpers for refuting "the residual has a non-empty admissible set".
#pragma once

#include <cstdint>
#include <vector>

#include "graph/af.h"

namespace doom {

struct ViabilityResult {
    bool ran = false;               // false: skipped (too large / over the work limit)
    std::vector<uint8_t> viable;    // viable[a] = 0: a is in no admissible set of f
    uint64_t removed = 0;
    uint64_t passes = 0;
};

// Arc-consistency filter for admissibility. An argument stays viable only if it is not
// self-attacking and each of its attackers b is attacked by some viable c that is not in
// conflict with it (c may be a itself). Iterated to a fixpoint; every admissible set
// consists of viable arguments only. Skipped when f.n > max_n (needs an n x n bit matrix)
// or when one pass would cost more than `work_limit` steps.
ViabilityResult viable_arguments(const AF& f, arg_t max_n = 20000, uint64_t work_limit = 2'000'000'000ULL);

// Order for argument-wise splitting: most attackers first (ties: lower id).
std::vector<arg_t> split_order(const AF& f);

}  // namespace doom
