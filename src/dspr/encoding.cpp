#include "dspr/encoding.h"

namespace doom {

LabellingVars add_complete_encoding(SatSolver& s, const AF& af) {
    LabellingVars v{af.n};
    s.reserve_vars(static_cast<int>(2 * af.n));
    std::vector<int> c;
    for (arg_t a = 0; a < af.n; ++a) {
        const int in_a = v.in(a), out_a = v.out(a);
        s.add_clause(std::vector<int>{-in_a, -out_a});
        // out_a -> some attacker in
        c.assign(1, -out_a);
        for (arg_t b : af.attackers(a)) c.push_back(v.in(b));
        s.add_clause(c);
        // completeness: all attackers out -> in_a
        c.assign(1, in_a);
        for (arg_t b : af.attackers(a)) c.push_back(-v.out(b));
        s.add_clause(c);
        for (arg_t b : af.attackers(a)) {
            s.add_clause(std::vector<int>{-in_a, v.out(b)});  // in_a -> attacker b out
            s.add_clause(std::vector<int>{-v.in(b), out_a});  // in_b -> a out
        }
    }
    return v;
}

void add_r2_constraints(SatSolver& s, const AF& af, const LabellingVars& v) {
    std::vector<uint8_t> attacked_by_a(af.n, 0);
    std::vector<int> c;
    for (arg_t a = 0; a < af.n; ++a) {
        if (af.self_attack[a]) continue;
        for (arg_t x : af.attacked_by(a)) attacked_by_a[x] = 1;
        c.assign({v.in(a), v.out(a)});
        for (arg_t b : af.attackers(a))
            if (!attacked_by_a[b]) c.push_back(-v.out(b));
        s.add_clause(c);
        for (arg_t x : af.attacked_by(a)) attacked_by_a[x] = 0;
    }
}

std::vector<arg_t> model_in_set(const SatSolver& s, const LabellingVars& v) {
    std::vector<arg_t> set;
    for (arg_t a = 0; a < v.n; ++a)
        if (s.model_true(v.in(a))) set.push_back(a);
    return set;
}

}  // namespace doom
