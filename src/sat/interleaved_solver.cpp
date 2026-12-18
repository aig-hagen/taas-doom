#include "sat/interleaved_solver.h"

#include <stdexcept>

namespace doom {

InterleavedSolver::InterleavedSolver(std::string backend, std::vector<Configure> configs, int64_t first_slice)
    : backend_(std::move(backend)), first_slice_(first_slice < 1 ? 1 : first_slice) {
    if (configs.empty()) throw std::invalid_argument("InterleavedSolver: no configuration");
    for (auto& c : configs) members_.push_back(Member{std::move(c), nullptr, false, 0});
    create(members_[0]);
}

void InterleavedSolver::create(Member& m) {
    m.solver = make_sat_solver(backend_);
    m.solver->reserve_vars(num_vars_);
    size_t start = 0;
    for (size_t i = 0; i < log_.size(); ++i)
        if (log_[i] == 0) {
            m.solver->add_clause(std::span<const int>(log_.data() + start, i - start));
            start = i + 1;
        }
}

void InterleavedSolver::reserve_vars(int n) {
    if (n <= num_vars_) return;
    num_vars_ = n;
    for (auto& m : members_)
        if (m.solver) m.solver->reserve_vars(n);
}

void InterleavedSolver::add_clause(std::span<const int> lits) {
    if (members_.size() > 1) {
        log_.insert(log_.end(), lits.begin(), lits.end());
        log_.push_back(0);
    }
    for (auto& m : members_)
        if (m.solver) m.solver->add_clause(lits);
}

int InterleavedSolver::solve_limited(std::span<const int> assumptions, int64_t /*conflicts*/) {
    ++calls_;
    const size_t k = members_.size();
    int64_t budget = first_slice_;
    for (size_t turn = 0;; ++turn) {
        const size_t i = (winner_ + turn) % k;
        Member& m = members_[i];
        if (!m.solver) create(m);
        if (!m.configured) {
            if (m.configure) m.configure(*m.solver);
            m.configured = true;
        }
        const int r = k == 1 ? m.solver->solve(assumptions) : m.solver->solve_limited(assumptions, budget);
        if (r != UNKNOWN) {
            winner_ = i;
            ++m.wins;
            return r;
        }
        ++slices_;
        if ((turn + 1) % k == 0 && budget < (int64_t{1} << 40)) budget *= 2;
    }
}

void InterleavedSolver::set_phase(int lit) {
    for (auto& m : members_)
        if (m.solver) m.solver->set_phase(lit);
}

void InterleavedSolver::clear_phase(int var) {
    for (auto& m : members_)
        if (m.solver) m.solver->clear_phase(var);
}

size_t InterleavedSolver::created() const {
    size_t c = 0;
    for (const auto& m : members_) c += m.solver != nullptr;
    return c;
}

}  // namespace doom
