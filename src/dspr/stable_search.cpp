#include "dspr/stable_search.h"

#include <algorithm>
#include <cstddef>

namespace doom {

namespace {

constexpr arg_t NONE = UINT32_MAX;

struct Rng {  // splitmix64
    uint64_t s;
    uint64_t next() {
        uint64_t z = (s += 0x9e3779b97f4a7c15ull);
        z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
        z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
        return z ^ (z >> 31);
    }
    uint64_t below(uint64_t n) { return next() % n; }
};

// The current set S is conflict-free throughout. An argument is covered if it is in S or
// attacked by S; S is stable iff everything is covered. A step picks an uncovered argument u
// and adds u or one of its attackers, dropping the members that conflict with it.
class Search {
   public:
    Search(const AF& f, arg_t q, uint64_t seed)
        : f_(f), q_(q), rng_{seed}, in_(f.n, 0), mark_(f.n, 0), cover_(f.n, 0), coverers_(f.n, 0), w_(f.n, 1),
          make_(f.n, 0), crit_(f.n, 0), tabu_(f.n, 0), pos_(f.n, NONE) {
        // undirected conflict lists without duplicates
        off_.reserve(size_t{f.n} + 1);
        off_.push_back(0);
        for (arg_t a = 0; a < f.n; ++a) {
            for (arg_t b : f.attackers(a)) add_neighbour(a, b);
            for (arg_t b : f.attacked_by(a)) add_neighbour(a, b);
            for (size_t i = off_.back(); i < adj_.size(); ++i) mark_[adj_[i]] = 0;
            off_.push_back(adj_.size());
        }
        for (arg_t a = 0; a < f.n; ++a) open(a);
    }

    bool run(uint64_t work_limit, StableSearchStats& st) {
        std::vector<arg_t> best;
        while (!open_.empty()) {
            if (work_ > work_limit) break;
            ++step_;
            const arg_t u = open_[rng_.below(open_.size())];
            best.clear();
            int64_t best_v = INT64_MIN;
            auto consider = [&](arg_t c) {
                if (c == q_ || f_.self_attack[c]) return;
                int64_t v = gain(c);
                if (tabu_[c] > step_) v -= int64_t{1} << 40;
                if (v > best_v) {
                    best_v = v;
                    best.clear();
                }
                if (v == best_v) best.push_back(c);
            };
            consider(u);
            for (arg_t b : f_.attackers(u))
                if (b != u) consider(b);
            if (best.empty()) break;  // u can never be covered: no stable extension without q
            const arg_t c = best[rng_.below(best.size())];
            if (best_v <= 0) bump_weights();
            for (size_t i = off_[c]; i < off_[c + 1]; ++i) {
                const arg_t r = adj_[i];
                if (!in_[r]) continue;
                remove(r);
                tabu_[r] = step_ + 1 + rng_.below(3);  // longer tenures were up to 10x slower
            }
            insert(c);
        }
        st.steps = step_;
        st.work = work_;
        return open_.empty();
    }

    std::vector<arg_t> members() const {
        std::vector<arg_t> s;
        for (arg_t a = 0; a < f_.n; ++a)
            if (in_[a]) s.push_back(a);
        return s;
    }

   private:
    void add_neighbour(arg_t a, arg_t b) {
        if (b == a || mark_[b]) return;
        mark_[b] = 1;
        adj_.push_back(b);
    }

    // Weight newly covered minus weight uncovered by swapping c in. Arguments covered by two or
    // more members that all leave are ignored (rare, and expensive to detect).
    int64_t gain(arg_t c) {
        int64_t v = make_[c];
        out_.clear();
        for (size_t i = off_[c]; i < off_[c + 1]; ++i) {
            const arg_t r = adj_[i];
            if (!in_[r]) continue;
            v -= crit_[r];
            mark_[r] = 1;
            out_.push_back(r);
        }
        work_ += off_[c + 1] - off_[c];
        if (!out_.empty()) {
            auto kept = [&](arg_t x) { return cover_[x] == 1 && mark_[coverers_[x]] ? w_[x] : 0; };
            v += kept(c);
            for (arg_t x : f_.attacked_by(c)) v += kept(x);
            work_ += f_.attacked_by(c).size();
            for (arg_t r : out_) mark_[r] = 0;
        }
        return v;
    }

    void add_make(arg_t x, int64_t d) {
        make_[x] += d;
        for (arg_t b : f_.attackers(x))
            if (b != x) make_[b] += d;
        work_ += f_.attackers(x).size();
    }
    void open(arg_t x) {
        pos_[x] = static_cast<arg_t>(open_.size());
        open_.push_back(x);
        add_make(x, w_[x]);
    }
    void close(arg_t x) {
        const arg_t last = open_.back();
        open_[pos_[x]] = last;
        pos_[last] = pos_[x];
        open_.pop_back();
        pos_[x] = NONE;
        add_make(x, -w_[x]);
    }
    // coverers_[x] is the XOR of the members covering x, i.e. the member itself if there is one
    void cover(arg_t x, arg_t by) {
        if (cover_[x] == 0)
            close(x);
        else if (cover_[x] == 1)
            crit_[coverers_[x]] -= w_[x];
        ++cover_[x];
        coverers_[x] ^= by;
        if (cover_[x] == 1) crit_[by] += w_[x];
    }
    void uncover(arg_t x, arg_t by) {
        if (cover_[x] == 1) crit_[by] -= w_[x];
        --cover_[x];
        coverers_[x] ^= by;
        if (cover_[x] == 0)
            open(x);
        else if (cover_[x] == 1)
            crit_[coverers_[x]] += w_[x];
    }
    void insert(arg_t c) {
        in_[c] = 1;
        cover(c, c);
        for (arg_t x : f_.attacked_by(c)) cover(x, c);
        work_ += f_.attacked_by(c).size();
    }
    void remove(arg_t c) {
        in_[c] = 0;
        uncover(c, c);
        for (arg_t x : f_.attacked_by(c)) uncover(x, c);
        work_ += f_.attacked_by(c).size();
    }
    void bump_weights() {
        for (arg_t x : open_) {
            ++w_[x];
            add_make(x, 1);
        }
    }

    const AF& f_;
    arg_t q_;
    Rng rng_;
    std::vector<size_t> off_;
    std::vector<arg_t> adj_;
    std::vector<uint8_t> in_, mark_;
    std::vector<uint32_t> cover_;
    std::vector<arg_t> coverers_;
    std::vector<int64_t> w_, make_, crit_;
    std::vector<uint64_t> tabu_;
    std::vector<arg_t> pos_, open_, out_;
    uint64_t step_ = 0, work_ = 0;
};

bool is_stable_without(const AF& f, const std::vector<arg_t>& s, arg_t q) {
    std::vector<uint8_t> in(f.n, 0);
    for (arg_t a : s) in[a] = 1;
    if (in[q]) return false;
    for (arg_t a = 0; a < f.n; ++a) {
        const auto att = f.attackers(a);
        const bool hit = std::any_of(att.begin(), att.end(), [&](arg_t b) { return in[b] != 0; });
        if (hit == (in[a] != 0)) return false;
    }
    return true;
}

}  // namespace

std::optional<std::vector<arg_t>> find_stable_without(const AF& f, arg_t q, uint64_t work_limit, uint64_t seed,
                                                      StableSearchStats* stats) {
    StableSearchStats st;
    Search search(f, q, seed);
    const bool found = search.run(work_limit, st);
    if (stats) *stats = st;
    if (!found) return std::nullopt;
    std::vector<arg_t> s = search.members();
    if (!is_stable_without(f, s, q)) return std::nullopt;
    return s;
}

}  // namespace doom
