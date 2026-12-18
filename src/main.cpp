// taas-doom: DS-PR solver for ICCMA 2027 (Main track).
//
// Interface (ICCMA 2027):
//   taas-doom                              -> author and version
//   taas-doom --problems                   -> supported problems
//   taas-doom -p DS-PR -f <file> -a <q>    -> YES | NO + "w <ids>"
// Development flags:
//   --stats                 "c key=value" statistics on stderr
//   --backend cadical|glucose   SAT backend (default cadical)
//   --algo war|reducto      residual algorithm (default reducto)
//   --r2                    add R2 constraints (WAR; off by default)
//   --phase off|hint|interleave   decision phases of the residual solver
//   --slice N               first conflict budget for --phase interleave
//   --no-phase              same as --phase off (default: hint)
//   --no-min                disable DefClose minimisation (WAR)
//   --no-filter             disable the viability filter (P3)
//   --split-after N         conflicts before argument-wise splitting (-1: never; 0: at once)
//   --split-slice N         per-argument budget of the first split round
//   --split-mono R          split : monolithic time ratio while splitting (default 0 = none; 2 = a third of the time)
//   --split-mono-max N      cap on the conflicts of all monolithic turns (default none)
//   --no-scc                no SCC-wise construction before the global loop
//   --stable-work N         budget of the local search for a stable extension (default 1e10; 0: off)
//   --split-depth D         cube splitting on defenders, up to depth D (default 0)
//   --trace                 print every SAT call with its time
//   --verify                SAT-check maximality of preferred witnesses before printing
#include <sys/resource.h>

#include <chrono>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>

#include "dspr/dspr_solver.h"
#include "dspr/preprocess.h"
#include "dspr/witness.h"
#include "io/parser.h"

namespace {

constexpr const char* VERSION = "taas-doom v0.1.0 (development)";
constexpr const char* AUTHORS = "Matthias Thimm";


double seconds_since(std::chrono::steady_clock::time_point t0) {
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
}

long peak_rss_mb() {
    struct rusage ru {};
    getrusage(RUSAGE_SELF, &ru);
#ifdef __APPLE__
    return ru.ru_maxrss / (1024 * 1024);  // bytes on macOS
#else
    return ru.ru_maxrss / 1024;  // kilobytes on Linux
#endif
}

void print_no_with_witness(const std::vector<doom::arg_t>& witness) {
    std::string out = "NO\nw";
    out.reserve(witness.size() * 8 + 8);
    for (doom::arg_t a : witness) {
        out.push_back(' ');
        out += std::to_string(a + 1);
    }
    out.push_back('\n');
    std::fwrite(out.data(), 1, out.size(), stdout);
}

int usage() {
    std::fprintf(stderr,
                 "usage: taas-doom [--problems] | -p DS-PR -f <file> -a <argument> [--stats] [--backend cadical|glucose]"
                 " [--algo war|reducto] [--r2] [--phase off|hint|interleave] [--slice N] [--no-min] [--trace]"
                 " [--no-filter] [--split-after N] [--split-slice N] [--split-mono R] [--split-mono-max N] [--split-depth D] [--stable-work N] [--no-scc] [--verify]\n");
    return 1;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc == 1) {
        std::printf("%s\n%s\n", VERSION, AUTHORS);
        return 0;
    }
    std::string problem, file, query_str;
    bool stats = false, verify = false;
    doom::DsprOptions opt;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--problems") {
            std::printf("[DS-PR]\n");
            return 0;
        } else if (a == "-p" && i + 1 < argc) {
            problem = argv[++i];
        } else if (a == "-f" && i + 1 < argc) {
            file = argv[++i];
        } else if (a == "-a" && i + 1 < argc) {
            query_str = argv[++i];
        } else if (a == "--stats") {
            stats = true;
        } else if (a == "--verify") {
            verify = true;
        } else if (a == "--backend" && i + 1 < argc) {
            opt.backend = argv[++i];
        } else if (a == "--algo" && i + 1 < argc) {
            const std::string algo = argv[++i];
            if (algo == "war")
                opt.algo = doom::DsprOptions::Algo::WAR;
            else if (algo == "reducto")
                opt.algo = doom::DsprOptions::Algo::REDUCTO;
            else
                return usage();
        } else if (a == "--no-r2") {
            opt.r2 = false;
        } else if (a == "--r2") {
            opt.r2 = true;
        } else if (a == "--no-phase") {
            opt.phase = doom::DsprOptions::Phase::OFF;
        } else if (a == "--phase" && i + 1 < argc) {
            const std::string ph = argv[++i];
            if (ph == "off")
                opt.phase = doom::DsprOptions::Phase::OFF;
            else if (ph == "hint")
                opt.phase = doom::DsprOptions::Phase::HINT;
            else if (ph == "interleave")
                opt.phase = doom::DsprOptions::Phase::INTERLEAVE;
            else
                return usage();
        } else if (a == "--slice" && i + 1 < argc) {
            opt.slice_conflicts = std::stoll(argv[++i]);
            if (opt.slice_conflicts < 1) return usage();
        } else if (a == "--no-filter") {
            opt.filter = false;
        } else if (a == "--split-after" && i + 1 < argc) {
            opt.split_after = std::stoll(argv[++i]);
        } else if (a == "--split-slice" && i + 1 < argc) {
            opt.split_slice = std::stoll(argv[++i]);
            if (opt.split_slice < 1) return usage();
        } else if (a == "--split-mono" && i + 1 < argc) {
            opt.split_mono = std::stod(argv[++i]);
            if (opt.split_mono < 0) return usage();
        } else if (a == "--split-mono-max" && i + 1 < argc) {
            opt.split_mono_max = std::stoll(argv[++i]);
        } else if (a == "--no-scc") {
            opt.scc = false;
        } else if (a == "--stable-work" && i + 1 < argc) {
            opt.stable_work = static_cast<int64_t>(std::stod(argv[++i]));
        } else if (a == "--split-depth" && i + 1 < argc) {
            opt.split_depth = std::stoi(argv[++i]);
        } else if (a == "--trace") {
            opt.trace = true;
        } else if (a == "--no-min") {
            opt.minimize_w = false;
        } else {
            return usage();
        }
    }
    if (problem != "DS-PR" || file.empty() || query_str.empty()) return usage();

    const auto t0 = std::chrono::steady_clock::now();
    try {
        const doom::AF af = doom::parse_af_file(file);
        const double t_parse = seconds_since(t0);
        const unsigned long q1 = std::stoul(query_str);
        if (q1 < 1 || q1 > af.n) throw std::runtime_error("query argument out of range");
        const doom::arg_t q = static_cast<doom::arg_t>(q1 - 1);

        const auto t1 = std::chrono::steady_clock::now();
        const doom::PreprocessResult pre = doom::preprocess_dspr(af, q);
        const double t_pre = seconds_since(t1);

        if (stats) {
            std::fprintf(stderr,
                         "c n=%u m=%llu parse_s=%.3f pre_s=%.3f status=%s grounded_in=%zu grounded_out=%llu "
                         "residual_n=%u residual_m=%llu scc=%u max_scc=%u rss_mb=%ld\n",
                         af.n, static_cast<unsigned long long>(af.num_attacks()), t_parse, t_pre,
                         doom::to_string(pre.status), pre.grounded.size(),
                         static_cast<unsigned long long>(pre.num_grounded_out), pre.residual.n,
                         static_cast<unsigned long long>(pre.residual.num_attacks()), pre.num_scc, pre.max_scc,
                         peak_rss_mb());
        }

        const auto t2 = std::chrono::steady_clock::now();
        const doom::DsprResult res = doom::solve_dspr(af, q, pre, opt);
        const double t_solve = seconds_since(t2);
        if (stats)
            std::fprintf(stderr,
                         "c answer=%s witness=%s iterations=%llu sat_calls=%llu slices=%llu hint_wins=%llu filter_removed=%llu "
                         "split_rounds=%llu split_refuted=%llu split_cubes=%llu split_mono=%llu scc_descent=%d stable_steps=%llu stable_found=%llu ref_clauses=%llu ref_lits=%llu "
                         "loop_s=%.3f witness_s=%.3f solve_s=%.3f total_s=%.3f rss_mb=%ld\n",
                         res.accepted ? "YES" : "NO", res.stats.witness_kind.empty() ? "-" : res.stats.witness_kind.c_str(),
                         static_cast<unsigned long long>(res.stats.iterations),
                         static_cast<unsigned long long>(res.stats.sat_calls),
                         static_cast<unsigned long long>(res.stats.slices),
                         static_cast<unsigned long long>(res.stats.hint_wins),
                         static_cast<unsigned long long>(res.stats.filter_removed),
                         static_cast<unsigned long long>(res.stats.split_rounds),
                         static_cast<unsigned long long>(res.stats.split_refuted),
                         static_cast<unsigned long long>(res.stats.split_cubes),
                         static_cast<unsigned long long>(res.stats.split_mono),
                         res.stats.scc_descent, static_cast<unsigned long long>(res.stats.stable_steps),
                         static_cast<unsigned long long>(res.stats.stable_found),
                         static_cast<unsigned long long>(res.stats.refinement_clauses),
                         static_cast<unsigned long long>(res.stats.refinement_literals), res.stats.loop_s,
                         res.stats.witness_s, t_solve, seconds_since(t0), peak_rss_mb());
        if (res.accepted) {
            std::printf("YES\n");
            return 0;
        }
        // Never print an unchecked witness.
        const bool attacker = doom::is_admissible_attacker_witness(af, res.witness, q);
        const bool preferred_ok = !attacker && doom::is_admissible(af, res.witness) &&
                                  !doom::contains(res.witness, q) &&
                                  (!verify || doom::is_preferred(af, res.witness, opt.backend));
        if (!attacker && !preferred_ok) throw std::logic_error("internal error: witness failed the check");
        print_no_with_witness(res.witness);
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "error: %s\n", e.what());
        return 1;
    }
    return 1;
}
