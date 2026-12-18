#include "dspr/refute.h"

#include <algorithm>

namespace doom {

ViabilityResult viable_arguments(const AF& f, arg_t max_n, uint64_t work_limit) {
    ViabilityResult res;
    const arg_t n = f.n;
    if (n == 0 || n > max_n) return res;
    // cost of one pass: sum over attacks (b -> a) of |attackers(b)|
    uint64_t work = 0;
    for (arg_t b = 0; b < n; ++b) work += f.attackers(b).size() * f.attacked_by(b).size();
    if (work > work_limit) return res;

    // conflict matrix: adj[x] has bit y iff x attacks y or y attacks x
    const size_t words = (n + 63) / 64;
    std::vector<uint64_t> adj(static_cast<size_t>(n) * words, 0);
    auto set_bit = [&](arg_t x, arg_t y) { adj[x * words + y / 64] |= uint64_t{1} << (y % 64); };
    for (arg_t a = 0; a < n; ++a)
        for (arg_t b : f.attackers(a)) {
            set_bit(a, b);
            set_bit(b, a);
        }
    auto conflict = [&](arg_t x, arg_t y) { return (adj[x * words + y / 64] >> (y % 64)) & 1U; };

    res.ran = true;
    res.viable.assign(n, 1);
    for (arg_t a = 0; a < n; ++a)
        if (f.self_attack[a]) {
            res.viable[a] = 0;
            ++res.removed;
        }
    bool changed = true;
    while (changed) {
        changed = false;
        ++res.passes;
        for (arg_t a = 0; a < n; ++a) {
            if (!res.viable[a]) continue;
            bool ok = true;
            for (arg_t b : f.attackers(a)) {
                bool defended = false;
                for (arg_t c : f.attackers(b))
                    if (res.viable[c] && (c == a || !conflict(a, c))) {
                        defended = true;
                        break;
                    }
                if (!defended) {
                    ok = false;
                    break;
                }
            }
            if (!ok) {
                res.viable[a] = 0;
                ++res.removed;
                changed = true;
            }
        }
    }
    return res;
}

std::vector<arg_t> split_order(const AF& f) {
    std::vector<arg_t> order(f.n);
    for (arg_t a = 0; a < f.n; ++a) order[a] = a;
    std::stable_sort(order.begin(), order.end(),
                     [&](arg_t x, arg_t y) { return f.attackers(x).size() > f.attackers(y).size(); });
    return order;
}

}  // namespace doom
