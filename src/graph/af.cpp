#include "graph/af.h"

#include <limits>

namespace doom {

namespace {

// Counting-sort the edge list by `key` into CSR, dropping duplicate (key, val) pairs.
void build_csr(arg_t n, const std::vector<arg_t>& key, const std::vector<arg_t>& val, std::vector<uint64_t>& off,
               std::vector<arg_t>& adj) {
    const uint64_t m = key.size();
    std::vector<uint64_t> cnt(static_cast<size_t>(n) + 1, 0);
    for (uint64_t i = 0; i < m; ++i) ++cnt[key[i] + 1];
    for (arg_t a = 0; a < n; ++a) cnt[a + 1] += cnt[a];
    std::vector<arg_t> tmp(m);
    std::vector<uint64_t> pos(cnt.begin(), cnt.end() - 1);
    for (uint64_t i = 0; i < m; ++i) tmp[pos[key[i]]++] = val[i];

    // Linear-time duplicate removal using a stamp array.
    std::vector<arg_t> stamp(n, std::numeric_limits<arg_t>::max());
    off.assign(static_cast<size_t>(n) + 1, 0);
    adj.clear();
    adj.reserve(m);
    for (arg_t a = 0; a < n; ++a) {
        for (uint64_t i = cnt[a]; i < cnt[a + 1]; ++i) {
            const arg_t v = tmp[i];
            if (stamp[v] == a) continue;
            stamp[v] = a;
            adj.push_back(v);
        }
        off[a + 1] = adj.size();
    }
    adj.shrink_to_fit();
}

}  // namespace

AF build_af(arg_t n, const std::vector<arg_t>& src, const std::vector<arg_t>& dst) {
    AF af;
    af.n = n;
    build_csr(n, dst, src, af.in_off, af.in_adj);
    build_csr(n, src, dst, af.out_off, af.out_adj);
    af.self_attack.assign(n, 0);
    for (arg_t a = 0; a < n; ++a)
        for (arg_t b : af.attackers(a))
            if (b == a) af.self_attack[a] = 1;
    return af;
}

AF induced_subframework(const AF& parent, const std::vector<arg_t>& keep, std::vector<arg_t>& old_to_new) {
    constexpr arg_t NONE = std::numeric_limits<arg_t>::max();
    old_to_new.assign(parent.n, NONE);
    for (size_t i = 0; i < keep.size(); ++i) old_to_new[keep[i]] = static_cast<arg_t>(i);

    AF sub;
    sub.n = static_cast<arg_t>(keep.size());
    sub.in_off.assign(static_cast<size_t>(sub.n) + 1, 0);
    sub.out_off.assign(static_cast<size_t>(sub.n) + 1, 0);
    for (arg_t i = 0; i < sub.n; ++i) {
        for (arg_t b : parent.attackers(keep[i]))
            if (old_to_new[b] != NONE) sub.in_adj.push_back(old_to_new[b]);
        sub.in_off[i + 1] = sub.in_adj.size();
        for (arg_t b : parent.attacked_by(keep[i]))
            if (old_to_new[b] != NONE) sub.out_adj.push_back(old_to_new[b]);
        sub.out_off[i + 1] = sub.out_adj.size();
    }
    sub.self_attack.assign(sub.n, 0);
    for (arg_t i = 0; i < sub.n; ++i) sub.self_attack[i] = parent.self_attack[keep[i]];
    return sub;
}

}  // namespace doom
