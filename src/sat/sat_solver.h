// Minimal incremental SAT interface (DIMACS-style literals: var > 0, negation = -var).
// Backends: CaDiCaL 2.x and Glucose 4.2 via their C++ APIs.
#pragma once

#include <cstdint>
#include <memory>
#include <span>
#include <string>

namespace doom {

class SatSolver {
   public:
    static constexpr int UNKNOWN = 0;
    static constexpr int SAT = 10;
    static constexpr int UNSAT = 20;

    virtual ~SatSolver() = default;

    // Ensures variables 1..n exist.
    virtual void reserve_vars(int n) = 0;
    // Returns a fresh variable.
    int new_var() {
        reserve_vars(num_vars_ + 1);
        return num_vars_;
    }
    int num_vars() const { return num_vars_; }

    virtual void add_clause(std::span<const int> lits) = 0;
    void add_unit(int lit) { add_clause(std::span<const int>(&lit, 1)); }
    // Solves under assumptions; returns SAT or UNSAT.
    virtual int solve(std::span<const int> assumptions) = 0;
    int solve() { return solve(std::span<const int>()); }
    // Solves under assumptions with a budget of `conflicts` conflicts (< 0: unlimited);
    // returns SAT, UNSAT or UNKNOWN. Learned clauses are kept, so the call can be resumed.
    virtual int solve_limited(std::span<const int> assumptions, int64_t conflicts) = 0;
    // Model value of a variable after SAT.
    virtual bool model_true(int var) const = 0;
    // Optional decision-phase hint (prefer lit to be true).
    virtual void set_phase(int lit) { (void)lit; }
    // Removes a phase hint set with set_phase (no-op where hints are not sticky).
    virtual void clear_phase(int var) { (void)var; }
    virtual const char* name() const = 0;

    uint64_t num_solve_calls() const { return calls_; }

   protected:
    int num_vars_ = 0;
    uint64_t calls_ = 0;
};

// backend: "cadical" or "glucose". Throws std::invalid_argument for unknown names.
std::unique_ptr<SatSolver> make_sat_solver(const std::string& backend);

}  // namespace doom
