#include "dspr/witness.h"

#include <algorithm>

namespace doom {

namespace {
std::vector<uint8_t> membership(const AF& af, const std::vector<arg_t>& set) {
    std::vector<uint8_t> in(af.n, 0);
    for (arg_t a : set) in[a] = 1;
    return in;
}
}  // namespace

bool contains(const std::vector<arg_t>& set, arg_t a) { return std::find(set.begin(), set.end(), a) != set.end(); }

bool is_conflict_free(const AF& af, const std::vector<arg_t>& set) {
    const auto in = membership(af, set);
    for (arg_t a : set)
        for (arg_t b : af.attackers(a))
            if (in[b]) return false;
    return true;
}

bool is_admissible(const AF& af, const std::vector<arg_t>& set) {
    // defeated[b] = 1 iff the set attacks b
    std::vector<uint8_t> defeated(af.n, 0);
    for (arg_t a : set)
        for (arg_t b : af.attacked_by(a)) defeated[b] = 1;
    for (arg_t a : set) {
        if (defeated[a]) return false;  // conflict inside the set
        for (arg_t b : af.attackers(a))
            if (!defeated[b]) return false;  // undefended attacker
    }
    return true;
}

bool attacks(const AF& af, const std::vector<arg_t>& set, arg_t target) {
    const auto in = membership(af, set);
    for (arg_t b : af.attackers(target))
        if (in[b]) return true;
    return false;
}

}  // namespace doom
