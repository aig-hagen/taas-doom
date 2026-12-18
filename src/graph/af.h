// Abstract argumentation framework in compressed sparse row (CSR) form.
// Arguments are 0-based internally; the ICCMA format is 1-based.
#pragma once

#include <cstdint>
#include <vector>

namespace doom {

using arg_t = uint32_t;

struct AF {
    arg_t n = 0;
    // attackers of a: in_adj[in_off[a] .. in_off[a+1])
    std::vector<uint64_t> in_off;
    std::vector<arg_t> in_adj;
    // arguments attacked by a: out_adj[out_off[a] .. out_off[a+1])
    std::vector<uint64_t> out_off;
    std::vector<arg_t> out_adj;
    std::vector<uint8_t> self_attack;

    uint64_t num_attacks() const { return in_adj.size(); }

    struct Range {
        const arg_t* b;
        const arg_t* e;
        const arg_t* begin() const { return b; }
        const arg_t* end() const { return e; }
        uint64_t size() const { return static_cast<uint64_t>(e - b); }
        bool empty() const { return b == e; }
    };
    Range attackers(arg_t a) const { return {in_adj.data() + in_off[a], in_adj.data() + in_off[a + 1]}; }
    Range attacked_by(arg_t a) const { return {out_adj.data() + out_off[a], out_adj.data() + out_off[a + 1]}; }
};

// Builds the CSR representation from an edge list (src[i] attacks dst[i]).
// Duplicate attacks are removed. Runs in O(n + m) time.
AF build_af(arg_t n, const std::vector<arg_t>& src, const std::vector<arg_t>& dst);

// Induced sub-framework on `keep` (old ids, any order). Returns the sub-AF with ids
// 0..keep.size()-1 in the order of `keep`; `old_to_new` must have size parent.n and
// is filled with the new id or UINT32_MAX for dropped arguments.
AF induced_subframework(const AF& parent, const std::vector<arg_t>& keep, std::vector<arg_t>& old_to_new);

}  // namespace doom
