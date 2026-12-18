// P1: polynomial-time preprocessing for DS-PR.
//
// 1. Grounded labelling G: q IN -> YES; q OUT -> NO with witness G (admissible, attacks q).
// 2. Grounded reduct F^G (undecided arguments only) restricted to the ancestors of q.
//    By directionality of preferred semantics, DS-PR(F, q) = DS-PR(residual, q), and every
//    admissible set E of the residual lifts to the admissible set G ∪ E of F.
// 3. SCC statistics of the residual.
#pragma once

#include <string>
#include <vector>

#include "graph/af.h"

namespace doom {

struct PreprocessResult {
    enum class Status {
        YES,               // q in the grounded extension
        NO_WITNESS,        // q attacked by the grounded extension; witness = G
        NO_NEEDS_WITNESS,  // q self-attacking (answer NO) but a witness still has to be found
        UNDECIDED          // residual must be solved
    };
    Status status = Status::UNDECIDED;
    std::vector<arg_t> grounded;  // original ids, sorted
    std::vector<arg_t> witness;   // original ids (for NO_WITNESS)

    AF residual;                          // ancestors of q in F^G
    std::vector<arg_t> residual_to_orig;  // residual id -> original id
    arg_t q_residual = 0;                 // always 0 (BFS order starts at q)

    // statistics
    uint64_t num_grounded_out = 0;
    arg_t num_scc = 0;
    arg_t max_scc = 0;

    // Lifts a set of residual ids to original ids and adds the grounded extension.
    std::vector<arg_t> lift(const std::vector<arg_t>& residual_set) const;
};

PreprocessResult preprocess_dspr(const AF& af, arg_t q);

const char* to_string(PreprocessResult::Status s);

}  // namespace doom
