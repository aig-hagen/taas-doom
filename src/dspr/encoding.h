// Complete-labelling encoding of an AF (in/out variables per argument).
//   in(a)  = a + 1
//   out(a) = n + a + 1
// Clauses: ¬in∨¬out; in_a → out_b (b attacks a); in_b → out_a; out_a → ∨ in_b;
// completeness: in_a ∨ ∨_{b attacks a} ¬out_b.
// Optional R2 ("1-vacuity", valid for every preferred labelling): for non-self-attacking a,
//   in_a ∨ out_a ∨ ∨_{b ∈ a⁻ \ a⁺} ¬out_b.
#pragma once

#include <vector>

#include "graph/af.h"
#include "sat/sat_solver.h"

namespace doom {

struct LabellingVars {
    arg_t n = 0;
    int in(arg_t a) const { return static_cast<int>(a) + 1; }
    int out(arg_t a) const { return static_cast<int>(n + a) + 1; }
};

LabellingVars add_complete_encoding(SatSolver& s, const AF& af);
void add_r2_constraints(SatSolver& s, const AF& af, const LabellingVars& v);

// Arguments labelled IN in the current model.
std::vector<arg_t> model_in_set(const SatSolver& s, const LabellingVars& v);

}  // namespace doom
