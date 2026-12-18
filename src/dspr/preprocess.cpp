#include "dspr/preprocess.h"

#include <algorithm>

#include "graph/algorithms.h"

namespace doom {

const char* to_string(PreprocessResult::Status s) {
    switch (s) {
        case PreprocessResult::Status::YES:
            return "YES";
        case PreprocessResult::Status::NO_WITNESS:
            return "NO_WITNESS";
        case PreprocessResult::Status::NO_NEEDS_WITNESS:
            return "NO_NEEDS_WITNESS";
        case PreprocessResult::Status::UNDECIDED:
            return "UNDECIDED";
    }
    return "?";
}

std::vector<arg_t> PreprocessResult::lift(const std::vector<arg_t>& residual_set) const {
    std::vector<arg_t> out = grounded;
    out.reserve(grounded.size() + residual_set.size());
    for (arg_t a : residual_set) out.push_back(residual_to_orig[a]);
    std::sort(out.begin(), out.end());
    return out;
}

PreprocessResult preprocess_dspr(const AF& af, arg_t q) {
    PreprocessResult r;
    const std::vector<Label> lab = grounded_labelling(af);
    std::vector<uint8_t> undec(af.n, 0);
    for (arg_t a = 0; a < af.n; ++a) {
        if (lab[a] == Label::IN)
            r.grounded.push_back(a);
        else if (lab[a] == Label::OUT)
            ++r.num_grounded_out;
        else
            undec[a] = 1;
    }
    if (lab[q] == Label::IN) {
        r.status = PreprocessResult::Status::YES;
        return r;
    }
    if (lab[q] == Label::OUT) {
        r.status = PreprocessResult::Status::NO_WITNESS;
        r.witness = r.grounded;
        return r;
    }

    // Residual: ancestors of q among the undecided arguments (= the relevant part of F^G).
    r.residual_to_orig = backward_reachable(af, q, undec);
    std::vector<arg_t> old_to_new;
    r.residual = induced_subframework(af, r.residual_to_orig, old_to_new);
    r.q_residual = 0;

    std::vector<arg_t> comp;
    r.num_scc = strongly_connected_components(r.residual, comp);
    std::vector<arg_t> size(r.num_scc, 0);
    for (arg_t c : comp) r.max_scc = std::max(r.max_scc, ++size[c]);

    r.status = af.self_attack[q] ? PreprocessResult::Status::NO_NEEDS_WITNESS : PreprocessResult::Status::UNDECIDED;
    return r;
}

}  // namespace doom
