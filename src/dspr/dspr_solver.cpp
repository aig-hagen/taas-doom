#include "dspr/dspr_solver.h"

#include <algorithm>
#include <chrono>
#include <limits>
#include <memory>
#include <optional>
#include <cstdio>
#include <functional>
#include <initializer_list>
#include <span>
#include <stdexcept>

#include "dspr/encoding.h"
#include "dspr/refute.h"
#include "dspr/stable_search.h"
#include "graph/algorithms.h"
#include "sat/interleaved_solver.h"

namespace doom {

namespace {

using Clock = std::chrono::steady_clock;
double secs(Clock::time_point t0) { return std::chrono::duration<double>(Clock::now() - t0).count(); }

std::vector<int> in_literals(const LabellingVars& v, const std::vector<arg_t>& set) {
    std::vector<int> lits;
    lits.reserve(set.size() + 1);
    for (arg_t a : set) lits.push_back(v.in(a));
    return lits;
}

bool set_attacks(const AF& f, const std::vector<arg_t>& set, arg_t target, std::vector<uint8_t>& mark) {
    for (arg_t a : set) mark[a] = 1;
    bool hit = false;
    for (arg_t b : f.attackers(target))
        if (mark[b]) {
            hit = true;
            break;
        }
    for (arg_t a : set) mark[a] = 0;
    return hit;
}

// Grows the complete set `cur` to a ⊆-maximal one among the models of `s` (under `extra`
// assumptions). Each step adds a guarded clause "some argument outside cur is IN".
std::vector<arg_t> maximise(SatSolver& s, const LabellingVars& v, std::vector<arg_t> cur, const std::vector<int>& extra,
                            bool trace = false,
                            const std::function<bool(const std::vector<arg_t>&)>& stop = nullptr) {
    std::vector<uint8_t> member(v.n, 0);
    while (true) {
        std::fill(member.begin(), member.end(), 0);
        for (arg_t a : cur) member[a] = 1;
        const int act = s.new_var();
        std::vector<int> clause{-act};
        for (arg_t a = 0; a < v.n; ++a)
            if (!member[a]) clause.push_back(v.in(a));
        if (clause.size() == 1) break;  // everything is already IN
        s.add_clause(clause);
        std::vector<int> assumptions = in_literals(v, cur);
        assumptions.push_back(act);
        assumptions.insert(assumptions.end(), extra.begin(), extra.end());
        const auto t = Clock::now();
        const int r = s.solve(assumptions);
        if (trace)
            std::fprintf(stderr, "c trace %-12s %s %.3fs (|cur| %zu)\n", "max:step", r == SatSolver::SAT ? "SAT  " : "UNSAT",
                         secs(t), cur.size());
        if (r == SatSolver::SAT) cur = model_in_set(s, v);  // read before adding clauses
        s.add_unit(-act);                                   // retire the guarded clause
        if (r == SatSolver::UNSAT) break;
        if (stop && stop(cur)) break;
    }
    return cur;
}

// Admissible W ⊆ E' with q ∈ W: defence closure of {q} inside the admissible set E'.
std::vector<arg_t> def_close(const AF& f, arg_t q, const std::vector<arg_t>& eprime, bool minimise) {
    if (!minimise) return eprime;
    std::vector<uint8_t> in_e(f.n, 0), in_w(f.n, 0), attacked_by_w(f.n, 0);
    for (arg_t a : eprime) in_e[a] = 1;
    std::vector<arg_t> w{q};
    in_w[q] = 1;
    for (arg_t x : f.attacked_by(q)) attacked_by_w[x] = 1;
    for (size_t head = 0; head < w.size(); ++head) {
        const arg_t x = w[head];
        for (arg_t b : f.attackers(x)) {
            if (attacked_by_w[b]) continue;
            // choose a defender c ∈ E' attacking b; prefer few attackers (shorter clauses later)
            arg_t best = std::numeric_limits<arg_t>::max();
            uint64_t best_deg = std::numeric_limits<uint64_t>::max();
            for (arg_t c : f.attackers(b)) {
                if (!in_e[c]) continue;
                const uint64_t d = f.attackers(c).size();
                if (d < best_deg) {
                    best_deg = d;
                    best = c;
                }
            }
            if (best == std::numeric_limits<arg_t>::max()) throw std::logic_error("def_close: E' not admissible");
            if (!in_w[best]) {
                in_w[best] = 1;
                w.push_back(best);
                for (arg_t y : f.attacked_by(best)) attacked_by_w[y] = 1;
            }
        }
    }
    return w;
}

// Clause C(W): some attacker of W is IN.
std::vector<int> attack_clause(const AF& f, const LabellingVars& v, const std::vector<arg_t>& w,
                               std::vector<uint8_t>& mark) {
    std::vector<int> clause;
    for (arg_t x : w)
        for (arg_t b : f.attackers(x))
            if (!mark[b]) {
                mark[b] = 1;
                clause.push_back(v.in(b));
            }
    for (int l : clause) mark[static_cast<arg_t>(l - 1)] = 0;
    return clause;
}

// Outcome of the residual stage.
struct ResidualOutcome {
    enum class Kind { YES, ATTACKER, PREFERRED, EXCLUDES_Q } kind = Kind::YES;
    std::vector<arg_t> set;  // residual ids
};

class ResidualSolver {
   public:
    ResidualSolver(const AF& r, const DsprOptions& opt, DsprStats& st)
        : r_(r), opt_(opt), st_(st), mark_(r.n, 0), refuted_(r.n, 0), refuted_noq_(r.n, 0) {
        if (opt.phase == DsprOptions::Phase::INTERLEAVE) {
            // instance 0: solver defaults; instance 1: phase hints (created on demand)
            auto hinted = [this](SatSolver& s) {
                for (int l : hint_lits_) s.set_phase(l);
            };
            auto inter = std::make_unique<InterleavedSolver>(
                opt.backend, std::vector<InterleavedSolver::Configure>{nullptr, hinted}, opt.slice_conflicts);
            inter_ = inter.get();
            s_ = std::move(inter);
        } else {
            s_ = make_sat_solver(opt.backend);
        }
        v_ = add_complete_encoding(*s_, r_);
    }

    ResidualOutcome run_war(arg_t q) {
        if (opt_.r2) add_r2_constraints(*s_, r_, v_);
        init_phases(q);
        if (apply_filter(q)) return {ResidualOutcome::Kind::EXCLUDES_Q, {}};
        // Until the first refinement clause exists, candidates must be non-empty (guarded clause).
        // Credulous acceptance of q is only checked if no non-empty candidate exists at all.
        const int act_ne = s_->new_var();
        std::vector<int> ne{-act_ne};
        for (arg_t a = 0; a < r_.n; ++a) ne.push_back(v_.in(a));
        s_->add_clause(ne);
        bool have_w = false;
        while (true) {
            ++st_.iterations;
            // line 5: candidate counterexample (complete, q not IN)
            const int r = have_w ? solve("war:cand", {-v_.in(q)}) : first_candidate(q, act_ne, "war:cand0");
            if (r == SatSolver::UNSAT) {
                // No non-empty preferred extension without q. If q is credulously accepted, ∅ is not
                // preferred either, so q is in every preferred extension.
                if (!have_w && !credulous(q, "war:cred"))
                    return {ResidualOutcome::Kind::EXCLUDES_Q, {}};
                return {ResidualOutcome::Kind::YES, {}};
            }
            std::vector<arg_t> e = take_model();
            if (set_attacks(r_, e, q, mark_)) return {ResidualOutcome::Kind::ATTACKER, e};
            // line 8: can q be added on top of E?
            std::vector<int> a = in_literals(v_, e);
            a.push_back(v_.in(q));
            if (solve("war:extend", a) == SatSolver::UNSAT) return {ResidualOutcome::Kind::EXCLUDES_Q, e};
            learn(q, model_in_set(*s_, v_));
            if (!have_w) {
                have_w = true;
                s_->add_unit(-act_ne);  // C(W) now excludes ∅
            }
        }
    }

    ResidualOutcome run_reducto(arg_t q) {
        init_phases(q);
        if (apply_filter(q)) return {ResidualOutcome::Kind::EXCLUDES_Q, {}};
        const int act_ne = s_->new_var();
        std::vector<int> ne{-act_ne};
        for (arg_t a = 0; a < r_.n; ++a) ne.push_back(v_.in(a));
        s_->add_clause(ne);
        bool first = true;
        while (true) {
            ++st_.iterations;
            const int rc = first ? first_candidate(q, act_ne, "red:cand") : solve("red:cand", {-v_.in(q), act_ne});
            if (rc == SatSolver::UNSAT) {
                if (first && !credulous(q, "red:cred"))
                    return {ResidualOutcome::Kind::EXCLUDES_Q, {}};
                return {ResidualOutcome::Kind::YES, {}};
            }
            first = false;
            std::vector<arg_t> e = take_model();
            if (set_attacks(r_, e, q, mark_)) return {ResidualOutcome::Kind::ATTACKER, e};
            add_subset_blocking(e);
            if (solve("red:super", in_literals(v_, e)) == SatSolver::UNSAT) return {ResidualOutcome::Kind::PREFERRED, e};
            std::vector<arg_t> t = model_in_set(*s_, v_);
            if (set_attacks(r_, t, q, mark_)) return {ResidualOutcome::Kind::ATTACKER, t};
            if (std::find(t.begin(), t.end(), q) != t.end()) add_subset_blocking(t);
        }
    }

    // Witness search for an outcome EXCLUDES_Q(E): every preferred ⊇ E excludes q.
    // Maximises E; stops early with an admissible attacker as soon as the current set attacks q.
    ResidualOutcome witness_from(arg_t q, const std::vector<arg_t>& e) {
        if (set_attacks(r_, e, q, mark_)) return {ResidualOutcome::Kind::ATTACKER, e};
        bool attacker = false;
        std::vector<arg_t> p = maximise(*s_, v_, e, {}, opt_.trace, [&](const std::vector<arg_t>& cur) {
            return attacker = set_attacks(r_, cur, q, mark_);
        });
        return {attacker ? ResidualOutcome::Kind::ATTACKER : ResidualOutcome::Kind::PREFERRED, std::move(p)};
    }

    uint64_t sat_calls() const { return s_->num_solve_calls(); }
    void fill_stats() const {
        if (!inter_) return;
        st_.slices = inter_->slices();
        st_.hint_wins = inter_->wins(1);
    }

   private:
    int solve(const char* label, std::span<const int> assumptions) {
        const auto t = Clock::now();
        const uint64_t slices0 = inter_ ? inter_->slices() : 0;
        const int r = s_->solve(assumptions);
        if (opt_.trace)
            std::fprintf(stderr, "c trace %-12s %s %.3fs (assumptions %zu, slices %llu, by %s)\n", label,
                         r == SatSolver::SAT ? "SAT  " : "UNSAT", secs(t), assumptions.size(),
                         static_cast<unsigned long long>(inter_ ? inter_->slices() - slices0 : 0),
                         opt_.phase == DsprOptions::Phase::HINT ? "hint"
                         : inter_ && inter_->wins(1) > hint_wins_seen_ ? "hint"
                                                                        : "off");
        if (inter_) hint_wins_seen_ = inter_->wins(1);
        return r;
    }
    int solve(const char* label, std::initializer_list<int> assumptions) {
        return solve(label, std::span<const int>(assumptions.begin(), assumptions.size()));
    }
    int solve_budget(const char* label, std::span<const int> assumptions, int64_t conflicts, bool trace = true) {
        const auto t = Clock::now();
        const int r = s_->solve_limited(assumptions, conflicts);
        if (opt_.trace && trace)
            std::fprintf(stderr, "c trace %-12s %s %.3fs (assumptions %zu, budget %lld)\n", label,
                         r == SatSolver::SAT ? "SAT  " : r == SatSolver::UNSAT ? "UNSAT" : "UNKN ", secs(t),
                         assumptions.size(), static_cast<long long>(conflicts));
        return r;
    }

    // Units "a is not IN" for arguments in no admissible set. Returns true if no argument
    // survives (no non-empty complete extension; q is not credulously accepted).
    bool apply_filter(arg_t q) {
        if (!opt_.filter) return false;
        const auto t = Clock::now();
        const ViabilityResult vr = viable_arguments(r_);
        if (opt_.trace)
            std::fprintf(stderr, "c trace %-12s %s %.3fs (removed %llu of %u, passes %llu)\n", "filter",
                         vr.ran ? "done " : "skip ", secs(t), static_cast<unsigned long long>(vr.removed), r_.n,
                         static_cast<unsigned long long>(vr.passes));
        if (!vr.ran) return false;
        st_.filter_removed = vr.removed;
        for (arg_t a = 0; a < r_.n; ++a)
            if (!vr.viable[a]) {
                s_->add_unit(-v_.in(a));
                refuted_[a] = 1;
            }
        if (!vr.viable[q]) q_cred_ = false;
        return vr.removed == r_.n;
    }

    // Is q in some complete extension of the residual? Cached once known.
    bool credulous(arg_t q, const char* label) {
        if (!q_cred_) q_cred_ = solve(label, {v_.in(q)}) == SatSolver::SAT;
        return *q_cred_;
    }

    // First candidate call: a non-empty complete extension without q. Monolithic for
    // `split_after` conflicts, then argument-wise splitting with unit learning (P3).
    int first_candidate(arg_t q, int act_ne, const char* label) {
        const int a[2] = {-v_.in(q), act_ne};
        if (opt_.split_after < 0 || inter_) return solve(label, std::span<const int>(a, 2));
        const int r = solve_budget(label, std::span<const int>(a, 2), opt_.split_after);
        if (r != SatSolver::UNKNOWN) return r;
        if (stable_search(q)) return SatSolver::SAT;
        return split(q, act_ne, label);
    }

    // A stable extension of the residual without q is complete, non-empty and attacks q.
    bool stable_search(arg_t q) {
        if (opt_.stable_work <= 0) return false;
        const auto t = Clock::now();
        StableSearchStats ss;
        split_model_ = find_stable_without(r_, q, static_cast<uint64_t>(opt_.stable_work), 1, &ss);
        st_.stable_steps += ss.steps;
        st_.stable_found += split_model_.has_value();
        if (opt_.trace)
            std::fprintf(stderr, "c trace stable       %s %.3fs (steps %llu)\n", split_model_ ? "SAT  " : "UNKN ", secs(t),
                         static_cast<unsigned long long>(ss.steps));
        return split_model_.has_value();
    }

    // Model of the last candidate call (from local search, the split engine or the main solver).
    std::vector<arg_t> take_model() {
        if (split_model_) {
            std::vector<arg_t> e = std::move(*split_model_);
            split_model_.reset();
            return e;
        }
        return model_in_set(*s_, v_);
    }

    // One split sub-call on a fresh solver: complete encoding of the residual with root-level
    // units (CaDiCaL simplifies them away for good; as assumptions in the incremental solver
    // the same calls were measured 2-3x slower). Every argument of `cube` IN; with `noq`, q not
    // IN and the facts that hold only under "q not IN" are added too. Returns
    // SAT/UNSAT/UNKNOWN; on SAT, `model` holds the IN set.
    int fresh_call(int64_t budget, const std::vector<arg_t>& cube, bool noq, arg_t q, std::vector<arg_t>& model) {
        auto f = make_sat_solver(opt_.backend);
        const LabellingVars v = add_complete_encoding(*f, r_);
        if (opt_.phase == DsprOptions::Phase::HINT || opt_.phase == DsprOptions::Phase::INTERLEAVE)
            for (int l : hint_lits_) f->set_phase(l);
        for (arg_t a : cube) f->add_unit(v.in(a));
        if (noq) f->add_unit(-v.in(q));
        for (arg_t b = 0; b < r_.n; ++b)
            if (refuted_[b] || (noq && refuted_noq_[b])) f->add_unit(-v.in(b));
        std::vector<int> c;
        auto add_learned = [&](const std::vector<std::vector<arg_t>>& cubes) {
            for (const auto& lc : cubes) {
                c.clear();
                for (arg_t a : lc) c.push_back(-v.in(a));
                f->add_clause(c);
            }
        };
        add_learned(learned_);
        if (noq) add_learned(learned_noq_);
        const int r = f->solve_limited(std::span<const int>(), budget);
        if (r == SatSolver::SAT) model = model_in_set(*f, v);
        return r;
    }

    // Refutes "some complete extension contains all of `cube`" (and not q, with `noq`). A call
    // that exceeds its budget is split on the defenders of one undefended attacker b of the
    // cube (the one with the fewest eligible defenders): every admissible superset of the cube
    // contains some c attacking b. Refuted sub-cubes are learned as clauses.
    int refute_cube(const std::vector<arg_t>& cube, bool noq, arg_t q, int64_t budget, int depth,
                    std::vector<arg_t>& model) {
        const auto t = Clock::now();
        int r = fresh_call(budget, cube, noq, q, model);
        if (opt_.trace && depth > 0 && depth <= 2)
            std::fprintf(stderr, "c trace %*scube d%d |%zu| %s %.3fs\n", 2 * depth, "", depth, cube.size(),
                         r == SatSolver::SAT ? "SAT  " : r == SatSolver::UNSAT ? "UNSAT" : "UNKN ", secs(t));
        if (r != SatSolver::UNKNOWN || depth >= opt_.split_depth) return r;
        ++st_.split_cubes;
        // conflict marks of the cube; attackers of the cube that it does not attack
        std::vector<uint8_t>& conflict = mark_;
        std::vector<arg_t> touched;
        auto touch = [&](arg_t x) {
            if (!conflict[x]) {
                conflict[x] = 1;
                touched.push_back(x);
            }
        };
        std::vector<uint8_t> attacked(r_.n, 0);
        for (arg_t a : cube) {
            for (arg_t b : r_.attackers(a)) touch(b);
            for (arg_t b : r_.attacked_by(a)) {
                touch(b);
                attacked[b] = 1;
            }
        }
        auto eligible = [&](arg_t c) {
            return !r_.self_attack[c] && !conflict[c] && !refuted_[c] && !(noq && (refuted_noq_[c] || c == q));
        };
        arg_t best_b = 0;
        size_t best = SIZE_MAX;
        for (arg_t a : cube)
            for (arg_t b : r_.attackers(a)) {
                if (attacked[b]) continue;
                size_t k = 0;
                for (arg_t c : r_.attackers(b)) k += eligible(c);
                if (k < best) {
                    best = k;
                    best_b = b;
                }
            }
        std::vector<arg_t> defenders;
        if (best != SIZE_MAX)
            for (arg_t c : r_.attackers(best_b))
                if (eligible(c)) defenders.push_back(c);
        for (arg_t x : touched) conflict[x] = 0;
        if (best == SIZE_MAX) return SatSolver::UNKNOWN;  // cube admissible already; leave to a bigger budget
        // fewest attackers first (cheapest to refute or to satisfy)
        std::stable_sort(defenders.begin(), defenders.end(),
                         [&](arg_t x, arg_t y) { return r_.attackers(x).size() < r_.attackers(y).size(); });
        bool open = false;
        for (arg_t c : defenders) {
            std::vector<arg_t> child = cube;
            child.push_back(c);
            r = refute_cube(child, noq, q, budget, depth + 1, model);
            if (r == SatSolver::SAT) return r;
            if (r == SatSolver::UNKNOWN) open = true;
        }
        if (open) return SatSolver::UNKNOWN;
        if (cube.size() > 1) learn_cube(cube, noq, q);
        return SatSolver::UNSAT;
    }

    // "Not all of `cube` IN" (with `noq`: or q IN), in the main solver and for later sub-calls.
    void learn_cube(const std::vector<arg_t>& cube, bool noq, arg_t q) {
        std::vector<int> c;
        for (arg_t a : cube) c.push_back(-v_.in(a));
        if (noq) c.push_back(v_.in(q));
        s_->add_clause(c);
        (noq ? learned_noq_ : learned_).push_back(cube);
    }

    // Decides "some complete extension contains an argument a != q but not q" as the
    // disjunction over a, most-attacked first. Sub-call (fresh solver) {a IN, q not IN}:
    // UNSAT -> clause (a not IN or q IN) in the main solver, a unit once q is refuted (q goes
    // first: {q IN} UNSAT -> unit "q not IN"); SAT -> that model is the candidate. Undecided
    // sub-calls are retried in the next round with twice the budget. The q sub-call (credulity
    // of q, sometimes far harder than the rest) starts with a tenth of the budget.
    // Time is shared with the monolithic candidate call in the main solver, which gets every
    // unit and clause the split learns: it runs again (budget doubling from split_after)
    // whenever the split has used more than split_mono times its time (0: never), until its
    // turns have used split_mono_max conflicts in all. The turns serve candidates the
    // monolithic call would find soon; long split runs (the ER refutations) lose little.
    int split(arg_t q, int act_ne, const char* label) {
        // q first, then the attackers of q (the usual NO witness attacks q), then the rest;
        // most attacked first within each group
        std::vector<arg_t> pending{q};
        const std::vector<arg_t> order = split_order(r_);
        std::vector<uint8_t> attacks_q(r_.n, 0);
        for (arg_t b : r_.attackers(q)) attacks_q[b] = 1;
        for (int pass = 1; pass >= 0; --pass)
            for (arg_t a : order)
                if (attacks_q[a] == pass && a != q && !refuted_[a] && !refuted_noq_[a]) pending.push_back(a);
        int64_t budget = opt_.split_slice;
        int64_t q_budget = std::max<int64_t>(1, opt_.split_slice / 10);
        int64_t mono_budget = std::max<int64_t>(1, opt_.split_after);
        double split_s = 0, mono_s = 0;
        int64_t mono_used = 0;
        const int cand[2] = {-v_.in(q), act_ne};
        // monolithic turns while the split is ahead; returns SAT/UNSAT once decided
        auto mono_turns = [&]() {
            while (opt_.split_mono > 0 && mono_used + mono_budget <= opt_.split_mono_max &&
                   split_s > opt_.split_mono * mono_s) {
                const auto tm = Clock::now();
                const int r = solve_budget(label, std::span<const int>(cand, 2), mono_budget);
                mono_s += secs(tm);
                mono_used += mono_budget;
                ++st_.split_mono;
                budget_double(mono_budget);
                if (r != SatSolver::UNKNOWN) return r;
            }
            return static_cast<int>(SatSolver::UNKNOWN);
        };
        std::vector<arg_t> model;
        while (!pending.empty()) {
            ++st_.split_rounds;
            const auto t = Clock::now();
            std::vector<arg_t> next;
            uint64_t refuted = 0;
            for (arg_t a : pending) {
                const auto tc = Clock::now();
                if (a == q) {
                    if (q_cred_) continue;
                    const int r = refute_cube({q}, false, q, q_budget, 0, model);
                    split_s += secs(tc);
                    if (opt_.trace) trace_split("split:q", r, tc, q);
                    if (r == SatSolver::UNSAT) {
                        s_->add_unit(-v_.in(q));
                        refuted_[q] = 1;
                        q_cred_ = false;
                        // the facts that held under "q not IN" are now unconditional
                        for (arg_t b = 0; b < r_.n; ++b)
                            if (refuted_noq_[b]) {
                                s_->add_unit(-v_.in(b));
                                refuted_[b] = 1;
                            }
                        for (auto& lc : learned_noq_) learned_.push_back(std::move(lc));
                        learned_noq_.clear();
                    } else if (r == SatSolver::SAT) {
                        q_cred_ = true;
                    } else {
                        next.push_back(q);
                    }
                    if (const int rm = mono_turns(); rm != SatSolver::UNKNOWN) return rm;
                    continue;
                }
                const int r = refute_cube({a}, true, q, budget, 0, model);
                split_s += secs(tc);
                if (opt_.trace) trace_split("split:arg", r, tc, a);
                if (r == SatSolver::SAT) {
                    split_model_ = std::move(model);
                    return SatSolver::SAT;
                }
                if (r == SatSolver::UNSAT) {
                    if (q_cred_ && !*q_cred_) {
                        s_->add_unit(-v_.in(a));
                        refuted_[a] = 1;
                    } else {
                        const int c[2] = {-v_.in(a), v_.in(q)};
                        s_->add_clause(std::span<const int>(c, 2));
                        refuted_noq_[a] = 1;
                    }
                    ++refuted;
                    ++st_.split_refuted;
                } else {
                    next.push_back(a);
                }
                if (const int rm = mono_turns(); rm != SatSolver::UNKNOWN) return rm;
            }
            if (opt_.trace)
                std::fprintf(stderr, "c trace split round %llu: budget %lld, refuted %llu, open %zu, %.3fs\n",
                             static_cast<unsigned long long>(st_.split_rounds), static_cast<long long>(budget),
                             static_cast<unsigned long long>(refuted), next.size(), secs(t));
            pending.swap(next);
            budget_double(budget);
            budget_double(q_budget);
        }
        return SatSolver::UNSAT;
    }

    static void budget_double(int64_t& b) {
        if (b < (int64_t{1} << 40)) b *= 2;
    }

    void trace_split(const char* label, int r, Clock::time_point t, arg_t a) const {
        std::fprintf(stderr, "c trace %-12s %s %.3fs (argument %u, %llu attackers)\n", label,
                     r == SatSolver::SAT ? "SAT  " : r == SatSolver::UNSAT ? "UNSAT" : "UNKN ", secs(t), a,
                     static_cast<unsigned long long>(r_.attackers(a).size()));
    }

    // Phase hints towards counterexamples: q OUT, attackers of q IN.
    void init_phases(arg_t q) {
        hint_lits_.clear();
        hint_lits_.push_back(v_.out(q));
        for (arg_t b : r_.attackers(q)) hint_lits_.push_back(v_.in(b));
        if (opt_.phase == DsprOptions::Phase::HINT)
            for (int l : hint_lits_) s_->set_phase(l);
    }
    void learn(arg_t q, const std::vector<arg_t>& eprime) {
        const std::vector<arg_t> w = def_close(r_, q, eprime, opt_.minimize_w);
        const std::vector<int> c = attack_clause(r_, v_, w, mark_);
        ++st_.refinement_clauses;
        st_.refinement_literals += c.size();
        s_->add_clause(c);
    }
    void add_subset_blocking(const std::vector<arg_t>& e) {
        for (arg_t a : e) mark_[a] = 1;
        std::vector<int> c;
        for (arg_t a = 0; a < r_.n; ++a)
            if (!mark_[a]) c.push_back(v_.in(a));
        for (arg_t a : e) mark_[a] = 0;
        ++st_.refinement_clauses;
        st_.refinement_literals += c.size();
        s_->add_clause(c);
    }

    const AF& r_;
    const DsprOptions& opt_;
    DsprStats& st_;
    std::unique_ptr<SatSolver> s_;
    LabellingVars v_;
    std::vector<uint8_t> mark_;
    std::vector<uint8_t> refuted_;        // a is in no complete extension (filter/split)
    std::vector<uint8_t> refuted_noq_;    // a is in no complete extension without q (split)
    std::optional<bool> q_cred_;          // q in some complete extension, once known
    std::optional<std::vector<arg_t>> split_model_;  // candidate found by the split engine
    std::vector<std::vector<arg_t>> learned_;        // refuted cubes (no complete ext contains them)
    std::vector<std::vector<arg_t>> learned_noq_;    // refuted cubes, valid under "q not IN"
    InterleavedSolver* inter_ = nullptr;  // s_ when phase == INTERLEAVE
    std::vector<int> hint_lits_;
    uint64_t hint_wins_seen_ = 0;
};

// Reduct F^S as an induced sub-AF (arguments neither in S nor attacked by S).
AF reduct_of(const AF& af, const std::vector<arg_t>& s, std::vector<arg_t>& keep) {
    std::vector<uint8_t> gone(af.n, 0);
    for (arg_t a : s) {
        gone[a] = 1;
        for (arg_t b : af.attacked_by(a)) gone[b] = 1;
    }
    keep.clear();
    for (arg_t a = 0; a < af.n; ++a)
        if (!gone[a]) keep.push_back(a);
    std::vector<arg_t> old_to_new;
    return induced_subframework(af, keep, old_to_new);
}


struct Completion {
    AF af;                   // F^S without the residual leftovers, plus a dummy argument
    std::vector<arg_t> keep; // af id -> original id (the dummy has id keep.size())
};

Completion completion_af(const AF& af, const std::vector<arg_t>& s, const std::vector<arg_t>& residual) {
    constexpr arg_t NONE = std::numeric_limits<arg_t>::max();
    std::vector<uint8_t> gone(af.n, 0), in_u(af.n, 0);
    for (arg_t a : s) {
        gone[a] = 1;
        for (arg_t b : af.attacked_by(a)) gone[b] = 1;
    }
    for (arg_t a : residual) in_u[a] = 1;
    Completion c;
    std::vector<arg_t> id(af.n, NONE);
    for (arg_t a = 0; a < af.n; ++a)
        if (!gone[a] && !in_u[a]) {
            id[a] = static_cast<arg_t>(c.keep.size());
            c.keep.push_back(a);
        }
    const arg_t dummy = static_cast<arg_t>(c.keep.size());
    std::vector<arg_t> src{dummy}, dst{dummy};
    for (arg_t a : c.keep) {
        for (arg_t b : af.attackers(a)) {
            if (id[b] != NONE) {
                src.push_back(id[b]);
                dst.push_back(id[a]);
            } else if (in_u[b] && !gone[b]) {  // attacked by a residual leftover
                src.push_back(dummy);
                dst.push_back(id[a]);
            }
        }
    }
    c.af = build_af(dummy + 1, src, dst);
    return c;
}

}  // namespace

namespace {

// SCC-recursiveness of preferred semantics (Baroni, Giacomin, Guida 2005): going through the
// SCCs of `r` sources first, a preferred extension restricted to a component C is a maximal
// admissible set of C minus the arguments attacked from upstream, where arguments attacked by
// an upstream undecided argument cannot be accepted (modelled by a self-attacking dummy).
// Builds one preferred extension this way; the last component is the one of q and is solved
// as a DS-PR query of its own, so q is kept out if the upstream choices allow it.
// Returns the outcome, or nothing if q is in every extension compatible with the upstream
// choices and those were not unique. With q = NO_QUERY, just a preferred extension of `r`.
constexpr arg_t NO_QUERY = std::numeric_limits<arg_t>::max();

std::optional<ResidualOutcome> scc_descent(const AF& r, arg_t q, const DsprOptions& opt, DsprStats& st) {
    constexpr arg_t NONE = std::numeric_limits<arg_t>::max();
    std::vector<arg_t> comp;
    const arg_t k = strongly_connected_components(r, comp);  // sinks first
    std::vector<std::vector<arg_t>> members(k);
    for (arg_t a = 0; a < r.n; ++a) members[comp[a]].push_back(a);
    std::vector<Label> lab(r.n, Label::UNDEC);
    std::vector<arg_t> ext, id(r.n, NONE);
    bool unique = true;
    for (arg_t c = k; c-- > 0;) {
        std::vector<arg_t> keep;
        for (arg_t a : members[c])
            if (lab[a] != Label::OUT) {
                id[a] = static_cast<arg_t>(keep.size());
                keep.push_back(a);
            }
        const bool last = q != NO_QUERY && comp[q] == c;
        if (last && lab[q] == Label::OUT) return ResidualOutcome{ResidualOutcome::Kind::ATTACKER, ext};
        if (keep.empty()) continue;
        const arg_t dummy = static_cast<arg_t>(keep.size());
        std::vector<arg_t> src, dst;
        bool blocked = false;
        for (arg_t a : keep) {
            bool hit = false;
            for (arg_t b : r.attackers(a)) {
                if (id[b] != NONE) {
                    src.push_back(id[b]);
                    dst.push_back(id[a]);
                } else if (comp[b] != c && lab[b] == Label::UNDEC) {
                    hit = true;
                }
            }
            if (hit) {
                src.push_back(dummy);
                dst.push_back(id[a]);
                blocked = true;
            }
        }
        if (blocked) {
            src.push_back(dummy);
            dst.push_back(dummy);
        }
        const AF sub = build_af(dummy + (blocked ? 1 : 0), src, dst);
        const auto t = Clock::now();
        std::vector<arg_t> e;
        bool attacker = false;
        if (last) {
            DsprOptions sub_opt = opt;
            sub_opt.scc = sub.n < r.n;  // the dummy can reproduce r itself: no endless recursion
            const DsprResult d = solve_dspr(sub, id[q], preprocess_dspr(sub, id[q]), sub_opt);
            st.sat_calls += d.stats.sat_calls;
            st.iterations += d.stats.iterations;
            if (opt.trace) std::fprintf(stderr, "c trace scc:q        %s %.3fs (%u arguments)\n", d.accepted ? "in   " : "NO   ", secs(t), sub.n);
            if (d.accepted) {
                if (unique) return ResidualOutcome{ResidualOutcome::Kind::YES, {}};
                return std::nullopt;
            }
            e = d.witness;
            attacker = d.stats.witness_kind != "preferred";
        } else {
            e = some_preferred_extension(sub, opt.backend, &st.sat_calls, false, sub.n < r.n);
            size_t grounded = 0;
            for (Label l : grounded_labelling(sub)) grounded += l == Label::IN;
            unique = unique && e.size() == grounded;  // grounded and preferred: the only one
            if (opt.trace && secs(t) > 0.1) std::fprintf(stderr, "c trace scc:pref           %.3fs (%u arguments, extension %zu)\n", secs(t), sub.n, e.size());
        }
        for (arg_t i : e) {
            const arg_t a = keep[i];
            ext.push_back(a);
            lab[a] = Label::IN;
            for (arg_t b : r.attacked_by(a)) lab[b] = Label::OUT;
        }
        if (last) return ResidualOutcome{attacker ? ResidualOutcome::Kind::ATTACKER : ResidualOutcome::Kind::PREFERRED, ext};
        for (arg_t a : keep) id[a] = NONE;
    }
    return ResidualOutcome{ResidualOutcome::Kind::PREFERRED, ext};
}

}  // namespace

std::vector<arg_t> some_preferred_extension(const AF& f, const std::string& backend, uint64_t* sat_calls, bool trace,
                                            bool scc) {
    const std::vector<Label> lab = grounded_labelling(f);
    std::vector<arg_t> ext, undec;
    for (arg_t a = 0; a < f.n; ++a) {
        if (lab[a] == Label::IN) ext.push_back(a);
        if (lab[a] == Label::UNDEC) undec.push_back(a);
    }
    if (undec.empty()) return ext;
    std::vector<arg_t> old_to_new;
    const AF r = induced_subframework(f, undec, old_to_new);
    if (std::all_of(undec.begin(), undec.end(), [&](arg_t a) { return f.self_attack[a] != 0; })) return ext;
    if (scc) {
        std::vector<arg_t> comp;
        if (strongly_connected_components(r, comp) > 1) {
            DsprOptions opt;
            opt.backend = backend;
            opt.trace = trace;
            DsprStats st;
            const std::optional<ResidualOutcome> o = scc_descent(r, NO_QUERY, opt, st);  // outlives the loop
            for (arg_t a : o->set) ext.push_back(undec[a]);
            if (sat_calls) *sat_calls += st.sat_calls;
            std::sort(ext.begin(), ext.end());
            return ext;
        }
    }
    auto s = make_sat_solver(backend);
    const LabellingVars v = add_complete_encoding(*s, r);
    add_r2_constraints(*s, r, v);  // valid for every preferred labelling
    if (trace) std::fprintf(stderr, "c trace completion on reduct with %u arguments\n", r.n);
    for (arg_t a : maximise(*s, v, {}, {}, trace)) ext.push_back(undec[a]);
    if (sat_calls) *sat_calls += s->num_solve_calls();
    std::sort(ext.begin(), ext.end());
    return ext;
}

bool is_preferred(const AF& af, const std::vector<arg_t>& set, const std::string& backend) {
    std::vector<arg_t> keep;
    const AF red = reduct_of(af, set, keep);
    if (red.n == 0) return true;
    const std::vector<Label> lab = grounded_labelling(red);
    for (Label l : lab)
        if (l == Label::IN) return false;
    auto s = make_sat_solver(backend);
    const LabellingVars v = add_complete_encoding(*s, red);
    std::vector<int> ne;
    for (arg_t a = 0; a < red.n; ++a) ne.push_back(v.in(a));
    s->add_clause(ne);
    return s->solve() == SatSolver::UNSAT;
}

DsprResult solve_dspr(const AF& af, arg_t q, const PreprocessResult& pre, const DsprOptions& opt) {
    DsprResult res;
    if (pre.status != PreprocessResult::Status::YES && pre.status != PreprocessResult::Status::NO_WITNESS &&
        pre.residual_to_orig[pre.q_residual] != q)
        throw std::logic_error("solve_dspr: preprocessing result does not match the query");
    using S = PreprocessResult::Status;
    if (pre.status == S::YES) {
        res.accepted = true;
        return res;
    }
    if (pre.status == S::NO_WITNESS) {
        res.witness = pre.witness;
        res.stats.witness_kind = "grounded";
        return res;
    }

    const auto t0 = Clock::now();
    const arg_t rq = pre.q_residual;
    ResidualOutcome out;
    std::optional<ResidualOutcome> by_scc;
    if (opt.scc && pre.num_scc > 1 && !pre.residual.self_attack[rq]) {
        by_scc = scc_descent(pre.residual, rq, opt, res.stats);
        res.stats.scc_descent = !by_scc ? 3 : by_scc->kind == ResidualOutcome::Kind::YES ? 2 : 1;
    }
    const uint64_t scc_calls = res.stats.sat_calls;
    std::optional<ResidualSolver> rs_opt;
    if (!by_scc) rs_opt.emplace(pre.residual, opt, res.stats);
    if (by_scc)
        out = std::move(*by_scc);
    else if (pre.status == S::NO_NEEDS_WITNESS)
        out = {ResidualOutcome::Kind::EXCLUDES_Q, {}};  // q self-attacking: answer NO
    else
        out = opt.algo == DsprOptions::Algo::WAR ? rs_opt->run_war(rq) : rs_opt->run_reducto(rq);
    res.stats.loop_s = secs(t0);

    if (rs_opt) rs_opt->fill_stats();
    if (out.kind == ResidualOutcome::Kind::YES) {
        res.accepted = true;
        if (rs_opt) res.stats.sat_calls = scc_calls + rs_opt->sat_calls();
        return res;
    }

    const auto t1 = Clock::now();
    if (out.kind == ResidualOutcome::Kind::EXCLUDES_Q) out = rs_opt->witness_from(rq, out.set);
    if (out.kind == ResidualOutcome::Kind::ATTACKER) {
        res.witness = pre.lift(out.set);
        res.stats.witness_kind = "attacker";
    } else {
        // S = G ∪ P is admissible in F; complete it with a preferred extension of F^S. Residual
        // arguments left in F^S (L) can never be accepted (P is preferred in the residual and the
        // residual is closed under attackers), and neither can anything they attack. So the
        // completion runs on F^S without L, where a dummy self-attacking argument attacks every
        // argument attacked by L.
        std::vector<arg_t> s = pre.lift(out.set);
        const Completion h = completion_af(af, s, pre.residual_to_orig);
        uint64_t calls = 0;
        for (arg_t a : some_preferred_extension(h.af, opt.backend, &calls, opt.trace, opt.scc))
            if (a < h.keep.size()) s.push_back(h.keep[a]);
        std::sort(s.begin(), s.end());
        res.witness = std::move(s);
        res.stats.witness_kind = "preferred";
        res.stats.sat_calls += calls;
    }
    if (rs_opt) {
        rs_opt->fill_stats();
        res.stats.sat_calls += rs_opt->sat_calls();
    }
    res.stats.witness_s = secs(t1);
    return res;
}

}  // namespace doom
