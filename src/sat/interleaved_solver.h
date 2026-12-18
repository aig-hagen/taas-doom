// One SAT "solver" made of several independent instances of the same backend that differ
// only in their configuration (e.g. decision phases). Clauses go to every instance; a solve
// call runs the instances in turn with conflict budgets that double after each round, and the
// instance that finished the previous call goes first. Instances other than the first are
// created on their first turn and catch up by replaying a clause log.
//
// This is not a solver portfolio in the ICCMA sense: it is one search strategy inside one
// argumentation solver, run sequentially on one core.
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "sat/sat_solver.h"

namespace doom {

class InterleavedSolver final : public SatSolver {
   public:
    // `configure` is applied to an instance right before its first solve call.
    using Configure = std::function<void(SatSolver&)>;

    InterleavedSolver(std::string backend, std::vector<Configure> configs, int64_t first_slice);

    void reserve_vars(int n) override;
    void add_clause(std::span<const int> lits) override;
    int solve(std::span<const int> assumptions) override { return solve_limited(assumptions, -1); }
    // `conflicts` is ignored: the call runs until one instance finishes.
    int solve_limited(std::span<const int> assumptions, int64_t conflicts) override;
    bool model_true(int var) const override { return members_[winner_].solver->model_true(var); }
    void set_phase(int lit) override;
    void clear_phase(int var) override;
    const char* name() const override { return "interleaved"; }

    uint64_t slices() const { return slices_; }                  // budgeted calls that ran out
    uint64_t wins(size_t i) const { return members_[i].wins; }   // calls finished by instance i
    size_t created() const;                                      // instances created so far

   private:
    struct Member {
        Configure configure;
        std::unique_ptr<SatSolver> solver;
        bool configured = false;
        uint64_t wins = 0;
    };
    void create(Member& m);

    std::string backend_;
    std::vector<Member> members_;
    std::vector<int> log_;  // clauses, 0-terminated
    int64_t first_slice_;
    size_t winner_ = 0;
    uint64_t slices_ = 0;
};

}  // namespace doom
