#include "sat/sat_solver.h"

#include <algorithm>
#include <cstdint>
#include <stdexcept>

#include "cadical.hpp"
#include "core/Solver.h"

namespace doom {

namespace {

class CadicalSolver final : public SatSolver {
   public:
    void reserve_vars(int n) override {
        if (n > num_vars_) {
            solver_.reserve(n);
            num_vars_ = n;
        }
    }
    void add_clause(std::span<const int> lits) override {
        for (int l : lits) solver_.add(l);
        solver_.add(0);
    }
    int solve(std::span<const int> assumptions) override {
        ++calls_;
        for (int l : assumptions) solver_.assume(l);
        const int r = solver_.solve();
        if (r != SAT && r != UNSAT) throw std::runtime_error("CaDiCaL returned unknown");
        return r;
    }
    int solve_limited(std::span<const int> assumptions, int64_t conflicts) override {
        ++calls_;
        for (int l : assumptions) solver_.assume(l);
        const int lim = conflicts < 0 ? -1 : static_cast<int>(std::min<int64_t>(conflicts, INT32_MAX));
        solver_.limit("conflicts", lim);  // reset by CaDiCaL after every solve call
        const int r = solver_.solve();
        return r == SAT || r == UNSAT ? r : UNKNOWN;
    }
    bool model_true(int var) const override { return const_cast<CaDiCaL::Solver&>(solver_).val(var) > 0; }
    void set_phase(int lit) override { solver_.phase(lit); }
    void clear_phase(int var) override { solver_.unphase(var); }
    const char* name() const override { return "cadical"; }

   private:
    CaDiCaL::Solver solver_;
};

class GlucoseSolver final : public SatSolver {
   public:
    void reserve_vars(int n) override {
        while (solver_.nVars() < n) solver_.newVar();
        if (n > num_vars_) num_vars_ = n;
    }
    void add_clause(std::span<const int> lits) override {
        Glucose::vec<Glucose::Lit> c;
        for (int l : lits) c.push(to_lit(l));
        solver_.addClause_(c);
    }
    int solve(std::span<const int> assumptions) override {
        ++calls_;
        Glucose::vec<Glucose::Lit> a;
        for (int l : assumptions) a.push(to_lit(l));
        return solver_.solve(a) ? SAT : UNSAT;
    }
    int solve_limited(std::span<const int> assumptions, int64_t conflicts) override {
        ++calls_;
        Glucose::vec<Glucose::Lit> a;
        for (int l : assumptions) a.push(to_lit(l));
        if (conflicts < 0)
            solver_.budgetOff();
        else
            solver_.setConfBudget(conflicts);
        const Glucose::lbool r = solver_.solveLimited(a);
        solver_.budgetOff();
        if (r == l_True) return SAT;
        if (r == l_False) return UNSAT;
        return UNKNOWN;
    }
    bool model_true(int var) const override { return solver_.model[var - 1] == Glucose::lbool(true); }
    void set_phase(int lit) override { solver_.setPolarity(std::abs(lit) - 1, lit < 0); }
    const char* name() const override { return "glucose"; }

   private:
    static Glucose::Lit to_lit(int l) { return Glucose::mkLit(std::abs(l) - 1, l < 0); }
    Glucose::Solver solver_;
};

}  // namespace

std::unique_ptr<SatSolver> make_sat_solver(const std::string& backend) {
    if (backend == "cadical") return std::make_unique<CadicalSolver>();
    if (backend == "glucose") return std::make_unique<GlucoseSolver>();
    throw std::invalid_argument("unknown SAT backend: " + backend);
}

}  // namespace doom
