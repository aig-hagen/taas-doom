#include "graph/algorithms.h"

#include <limits>

namespace doom {

std::vector<Label> grounded_labelling(const AF& af) {
    const arg_t n = af.n;
    std::vector<Label> lab(n, Label::UNDEC);
    // undefeated[a] = number of attackers of a not yet labelled OUT
    std::vector<uint64_t> undefeated(n);
    std::vector<arg_t> queue;
    queue.reserve(n);
    for (arg_t a = 0; a < n; ++a) {
        undefeated[a] = af.attackers(a).size();
        if (undefeated[a] == 0) {
            lab[a] = Label::IN;
            queue.push_back(a);
        }
    }
    for (size_t head = 0; head < queue.size(); ++head) {
        const arg_t x = queue[head];  // x is IN
        for (arg_t y : af.attacked_by(x)) {
            if (lab[y] != Label::UNDEC) continue;
            lab[y] = Label::OUT;
            for (arg_t z : af.attacked_by(y)) {
                if (lab[z] != Label::UNDEC) continue;
                if (--undefeated[z] == 0) {
                    lab[z] = Label::IN;
                    queue.push_back(z);
                }
            }
        }
    }
    return lab;
}

std::vector<arg_t> backward_reachable(const AF& af, arg_t target, const std::vector<uint8_t>& allowed) {
    std::vector<arg_t> order;
    if (!allowed[target]) return order;
    std::vector<uint8_t> seen(af.n, 0);
    seen[target] = 1;
    order.push_back(target);
    for (size_t head = 0; head < order.size(); ++head) {
        for (arg_t b : af.attackers(order[head])) {
            if (seen[b] || !allowed[b]) continue;
            seen[b] = 1;
            order.push_back(b);
        }
    }
    return order;
}

arg_t strongly_connected_components(const AF& af, std::vector<arg_t>& comp) {
    constexpr arg_t NONE = std::numeric_limits<arg_t>::max();
    const arg_t n = af.n;
    comp.assign(n, NONE);
    std::vector<arg_t> index(n, NONE), low(n, 0), stack;
    std::vector<uint8_t> on_stack(n, 0);
    struct Frame {
        arg_t v;
        uint64_t edge;  // next position in out_adj
    };
    std::vector<Frame> call;
    arg_t next_index = 0, ncomp = 0;
    for (arg_t root = 0; root < n; ++root) {
        if (index[root] != NONE) continue;
        call.push_back({root, af.out_off[root]});
        index[root] = low[root] = next_index++;
        stack.push_back(root);
        on_stack[root] = 1;
        while (!call.empty()) {
            Frame& f = call.back();
            const arg_t v = f.v;
            if (f.edge < af.out_off[v + 1]) {
                const arg_t w = af.out_adj[f.edge++];
                if (index[w] == NONE) {
                    index[w] = low[w] = next_index++;
                    stack.push_back(w);
                    on_stack[w] = 1;
                    call.push_back({w, af.out_off[w]});
                } else if (on_stack[w] && index[w] < low[v]) {
                    low[v] = index[w];
                }
                continue;
            }
            if (low[v] == index[v]) {
                arg_t w;
                do {
                    w = stack.back();
                    stack.pop_back();
                    on_stack[w] = 0;
                    comp[w] = ncomp;
                } while (w != v);
                ++ncomp;
            }
            call.pop_back();
            if (!call.empty()) {
                const arg_t parent = call.back().v;
                if (low[v] < low[parent]) low[parent] = low[v];
            }
        }
    }
    return ncomp;
}

}  // namespace doom
