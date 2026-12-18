// Polynomial-time witness checks (G4: never print an unchecked witness).
#pragma once

#include <vector>

#include "graph/af.h"

namespace doom {

bool is_conflict_free(const AF& af, const std::vector<arg_t>& set);
bool is_admissible(const AF& af, const std::vector<arg_t>& set);
bool attacks(const AF& af, const std::vector<arg_t>& set, arg_t target);
bool contains(const std::vector<arg_t>& set, arg_t a);

// A valid DS-PR NO witness of the "admissible set attacking q" kind.
inline bool is_admissible_attacker_witness(const AF& af, const std::vector<arg_t>& set, arg_t q) {
    return is_admissible(af, set) && attacks(af, set, q);
}

}  // namespace doom
