// DS-PR on the residual AF produced by preprocessing, plus witness construction.
//
// Algorithms:
//   WAR      Witness-Attack Refinement: candidates are complete
//            labellings with q not IN; each witnessed admissible W ∋ q yields the clause
//            "the counterexample contains an attacker of W".
//   REDUCTO  Baseline re-implementation of reducto's loop (KR'25): non-empty complete
//            candidates without q, subset-blocking clauses, superset (reduct) check.
//
// Witnesses: an admissible set attacking q when one is found; otherwise a preferred extension
// of the full AF: G ∪ P (P preferred in the residual) completed by a preferred extension of
// the reduct F^{G ∪ P}.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "dspr/preprocess.h"
#include "graph/af.h"

namespace doom {

struct DsprOptions {
    enum class Algo { WAR, REDUCTO };
    // Decision phases of the residual SAT solver:
    //   OFF         solver defaults
    //   HINT        q OUT and the attackers of q IN (pushes towards counterexamples)
    //   INTERLEAVE  one solver instance per configuration (OFF, HINT), run in turn with
    //               conflict budgets that double after each round (sat/interleaved_solver.h);
    //               the instance that finished the previous call goes first. Alternating
    //               phases inside a single instance was measured to be worse than either.
    enum class Phase { OFF, HINT, INTERLEAVE };
    std::string backend = "cadical";
    // Defaults = best configuration measured on the ICCMA'25 dev set.
    Algo algo = Algo::REDUCTO;
    bool r2 = false;         // add R2 constraints (WAR only); measured to hurt on ICCMA'25
    Phase phase = Phase::HINT;  // best at 1200 s on the hard dev subset
    int64_t slice_conflicts = 1000;  // first slice budget for Phase::INTERLEAVE
    bool scc = true;  // SCC-wise construction of one preferred extension before the global loop
    // P3 refutation engine, applied to the first candidate call
    // ("a non-empty complete extension without q"):
    bool filter = true;              // viability (arc-consistency) filter -> units "a is not IN"
    int64_t split_after = 300000;    // conflicts of the monolithic call before switching to
                                     // argument-wise splitting (< 0: never split)
    int64_t split_slice = 10000000;  // conflict budget per argument in the first split round;
                                     // doubled every round
    double split_mono = 0;           // time ratio split : monolithic turns while splitting (0: none)
    int64_t split_mono_max = int64_t{1} << 50;  // conflicts of all monolithic turns together
    // Local search for a stable extension without q (dspr/stable_search.h), run after the
    // monolithic call gave up and before splitting; budget in visited adjacency entries (0: off)
    int64_t stable_work = 10000000000;
    int split_depth = 0;             // cube splitting on defenders below an undecided sub-call
    bool minimize_w = true;  // DefClose minimisation (WAR); otherwise W = E'
    bool trace = false;      // print every SAT call (label, result, seconds) to stderr
};

struct DsprStats {
    uint64_t iterations = 0;
    uint64_t sat_calls = 0;
    uint64_t refinement_clauses = 0;
    uint64_t refinement_literals = 0;
    uint64_t slices = 0;       // budgeted solve calls that ran out of conflicts (INTERLEAVE)
    uint64_t hint_wins = 0;    // residual calls finished with HINT phases (INTERLEAVE)
    uint64_t filter_removed = 0;  // arguments removed by the viability filter
    uint64_t split_rounds = 0;    // split rounds started (0: no splitting)
    uint64_t split_refuted = 0;   // arguments refuted by split sub-calls
    uint64_t split_cubes = 0;     // sub-calls split further on defenders
    // SCC descent: 0 not tried, 1 decided NO, 2 decided YES (upstream choice unique), 3 inconclusive
    int scc_descent = 0;
    uint64_t stable_steps = 0;    // steps of the stable-extension local search
    uint64_t stable_found = 0;    // 1 if it produced the witness
    uint64_t split_mono = 0;      // monolithic turns during splitting
    std::string witness_kind;  // "grounded", "attacker", "preferred", or "" for YES
    double loop_s = 0, witness_s = 0;
};

struct DsprResult {
    bool accepted = false;
    std::vector<arg_t> witness;  // original ids, sorted (NO only)
    DsprStats stats;
};

DsprResult solve_dspr(const AF& af, arg_t q, const PreprocessResult& pre, const DsprOptions& opt);

// A preferred extension of `f` (ids of f): grounded extension + SAT maximisation on its reduct,
// SCC by SCC with `scc`.
std::vector<arg_t> some_preferred_extension(const AF& f, const std::string& backend, uint64_t* sat_calls = nullptr,
                                            bool trace = false, bool scc = true);

// SAT check that an admissible `set` of `af` is ⊆-maximal (i.e. preferred).
bool is_preferred(const AF& af, const std::vector<arg_t>& set, const std::string& backend);

}  // namespace doom
